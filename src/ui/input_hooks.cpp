#include "input_hooks.hpp"
#include "input.hpp"
#include <intrin.h>
#include <xmmintrin.h>
namespace pmw3_trainer::ui {
namespace {
void* poll_trampoline = nullptr; void* control_trampoline = nullptr;
std::uintptr_t poll_continue = 0, control_continue = 0;
// Forward the float argument as an opaque stack word, avoiding an extra x87
// load/store or SSE temporary outside the helper's preservation scopes.
using Poll = int(__cdecl*)(std::uint32_t);
Poll native_poll = nullptr;
struct FloatingPoint {
    alignas(16) unsigned char saved[512];
    FloatingPoint() { _fxsave(saved); __asm fninit
        _mm_setcsr(0x1F80); }
    ~FloatingPoint() { _fxrstor(saved); }
};
int __cdecl PollBridge(std::uint32_t delta_bits) {
    const DWORD error = GetLastError();
    { FloatingPoint saved; BeginInputPoll(); } SetLastError(error);
    const int result = native_poll(delta_bits);
    const DWORD native_error = GetLastError();
    bool blocked = false;
    { FloatingPoint saved; blocked = EndInputPoll(); } SetLastError(native_error);
    return blocked ? 0 : result;
}
void __stdcall Filter(void* control) {
    _mm_setcsr(0x1F80);
    const DWORD error = GetLastError(); FilterInputControl(control); SetLastError(error);
}
__declspec(naked) void PollStub() {
    __asm { call PollBridge
            jmp dword ptr [poll_continue] }
}
__declspec(naked) void ControlStub() {
    __asm {
        pushfd
        cmp dword ptr [input_blocked], 0
        je native
        pushad
        mov ebx, esp
        sub esp, 220h
        and esp, 0FFFFFFF0h
        fxsave [esp]
        fninit
        cld
        push esi
        call Filter
        fxrstor [esp]
        mov esp, ebx
        popad
    native:
        popfd
        mov esi, [esp + 30h]
        mov eax, [esp + 24h]
        jmp dword ptr [control_continue]
    }
}
}
std::vector<hooks::HookSpec> InputHooks(std::uint32_t base, std::uint32_t poll_site,
                                      std::uint32_t poll_function, std::uint32_t control_site) {
    poll_continue = std::uintptr_t{base} + poll_site + 5;
    control_continue = std::uintptr_t{base} + control_site + 8;
    native_poll = reinterpret_cast<Poll>(std::uintptr_t{base} + poll_function);
    std::vector<std::uint8_t> call{0xE8};
    const auto displacement = poll_function - poll_site - 5;
    for (unsigned shift = 0; shift < 32; shift += 8) call.push_back(static_cast<std::uint8_t>(displacement >> shift));
    return {{"input-poll", "InputPollStub", poll_site, reinterpret_cast<void*>(std::uintptr_t{base} + poll_site),
                reinterpret_cast<void*>(&PollStub), &poll_trampoline, std::move(call)},
            {"input-control", "InputControlStub", control_site, reinterpret_cast<void*>(std::uintptr_t{base} + control_site),
                reinterpret_cast<void*>(&ControlStub), &control_trampoline,
                {0x8B,0x74,0x24,0x30,0x8B,0x44,0x24,0x24,0x8B,0x48,0x04}}};
}
}
