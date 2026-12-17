#include "render_hooks.hpp"
#include "renderer.hpp"

namespace pmw3_trainer::ui {
namespace {
void* present_trampoline = nullptr;
void* reset_trampoline = nullptr;
std::uintptr_t present_continue = 0, reset_continue = 0, reset_parameters = 0;
void* release_trampolines[3]{};
std::uintptr_t release_continue = 0, release_a_continue = 0, release_b_continue = 0;
ULONG __stdcall ReleaseBridge(IDirect3DDevice9* device) {
    BeforeDeviceRelease(device);
    return device->Release(); // Exactly one native Release; the game's loop owns repetition.
}
__declspec(naked) void ReleaseStub() {
    __asm { push eax
        call ReleaseBridge
        test eax,eax
        jmp dword ptr [release_continue] }
}
__declspec(naked) void ReleaseAStub() {
    __asm { push eax
        call ReleaseBridge
        test eax,eax
        jmp dword ptr [release_a_continue] }
}
__declspec(naked) void ReleaseBStub() {
    __asm { push eax
        call ReleaseBridge
        test eax,eax
        jmp dword ptr [release_b_continue] }
}
HRESULT __stdcall PresentBridge(IDirect3DDevice9* device) {
    DrawRenderer(device);
    const auto result = device->Present(nullptr, nullptr, nullptr, nullptr);
    AfterDevicePresent(device, result); return result;
}
HRESULT __stdcall ResetBridge(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters) {
    BeforeDeviceReset(device);
    const auto result = device->Reset(parameters);
    AfterDeviceReset(device, result); return result;
}
// Entry-boundary COM calls: all arguments are reconstructed and cleaned by
// the bridge's stdcall ABI. Original methods still dispatch via the real
// device vtable (including graphics proxies). No system DLL code is patched.
__declspec(naked) void PresentStub() {
    __asm {
        push eax
        call PresentBridge
        jmp dword ptr [present_continue]
    }
}
__declspec(naked) void ResetStub() {
    __asm {
        push dword ptr [reset_parameters]
        push eax
        call ResetBridge
        jmp dword ptr [reset_continue]
    }
}
}
std::vector<hooks::HookSpec> RenderHooks(std::uint32_t base, std::uint32_t present_rva,
                                       std::uint32_t reset_rva, std::uint32_t parameters_rva) {
    present_continue = std::uintptr_t{base} + present_rva + 12;
    reset_continue = std::uintptr_t{base} + reset_rva + 9;
    reset_parameters = std::uintptr_t{base} + parameters_rva;
    std::vector<std::uint8_t> reset{0x68};
    const auto parameters = static_cast<std::uint32_t>(reset_parameters);
    for (std::uint32_t shift = 0; shift < 32; shift += 8) reset.push_back(static_cast<std::uint8_t>(parameters >> shift));
    reset.insert(reset.end(), {0x50, 0xFF, 0x51, 0x40});
    return {
        {"dx9-present", "PresentStub", present_rva, reinterpret_cast<void*>(std::uintptr_t{base} + present_rva),
            reinterpret_cast<void*>(&PresentStub), &present_trampoline, {0x6A,0,0x6A,0,0x6A,0,0x6A,0,0x50,0xFF,0x51,0x44}},
        {"dx9-reset", "ResetStub", reset_rva, reinterpret_cast<void*>(std::uintptr_t{base} + reset_rva),
            reinterpret_cast<void*>(&ResetStub), &reset_trampoline, std::move(reset)},
    };
}
std::vector<hooks::HookSpec> DeviceReleaseHooks(std::uint32_t base,std::uint32_t normal_rva,
    std::uint32_t create_failure_a_rva,std::uint32_t create_failure_b_rva) {
    release_continue = std::uintptr_t{base}+normal_rva+6;
    release_a_continue = std::uintptr_t{base}+create_failure_a_rva+6;
    release_b_continue = std::uintptr_t{base}+create_failure_b_rva+6;
    return {
        {"dx9-release","ReleaseStub",normal_rva,reinterpret_cast<void*>(std::uintptr_t{base}+normal_rva),
            reinterpret_cast<void*>(&ReleaseStub),&release_trampolines[0],{0x50,0xFF,0x51,0x08,0x85,0xC0}},
        {"dx9-release-create-a","ReleaseAStub",create_failure_a_rva,reinterpret_cast<void*>(std::uintptr_t{base}+create_failure_a_rva),
            reinterpret_cast<void*>(&ReleaseAStub),&release_trampolines[1],{0x50,0xFF,0x52,0x08,0x85,0xC0}},
        {"dx9-release-create-b","ReleaseBStub",create_failure_b_rva,reinterpret_cast<void*>(std::uintptr_t{base}+create_failure_b_rva),
            reinterpret_cast<void*>(&ReleaseBStub),&release_trampolines[2],{0x50,0xFF,0x51,0x08,0x85,0xC0}}};
}
}
