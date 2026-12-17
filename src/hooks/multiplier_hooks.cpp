#include "multiplier_hooks.hpp"

#include "feature_sites.hpp"

#include <limits>

namespace pmw3_trainer::hooks {
namespace {

volatile LONG speed_bits = protocol::kIdentityMultiplierBits;
volatile LONG jump_bits = protocol::kIdentityMultiplierBits;
volatile LONG bounce_bits = protocol::kIdentityMultiplierBits;
std::uintptr_t player_root_slot = 0;
std::uint32_t player_pointer_offset = 0;
void* original_speed = nullptr;
void* original_jump = nullptr;
void* original_bounce_launch = nullptr;
void* original_bounce_update = nullptr;
void* speed_continue = nullptr;
void* jump_continue = nullptr;
void* bounce_launch_continue = nullptr;
void* bounce_update_continue = nullptr;
void* speed_operand = nullptr;
volatile LONG diagnostics_enabled = 0;
std::uint64_t qpc_frequency = 0;
struct alignas(8) SiteCounters {
    volatile LONG calls = 0, matches = 0, reads = 0, timed_calls = 0;
    volatile LONG64 ticks = 0;
};
SiteCounters counters[protocol::kMultiplierSiteCount];
#ifdef PMW3_TRAINER_TEST_SEAMS
MultiplierFilterTestHelper filter_test_helper = nullptr;
#endif

bool ReadPointer(std::uintptr_t address, std::uint32_t& value, std::uint32_t* attempts) {
    if (attempts != nullptr) ++*attempts;
    SIZE_T read = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                             &value, sizeof(value), &read) && read == sizeof(value);
}

std::uint32_t ReadCurrentPlayer(std::uint32_t* attempts = nullptr) {
    const DWORD saved_error = GetLastError();
    std::uint32_t root = 0, player = 0;
    const bool valid = player_root_slot != 0 &&
        ReadPointer(player_root_slot, root, attempts) && root != 0 &&
        root <= std::numeric_limits<std::uint32_t>::max() - player_pointer_offset &&
        ReadPointer(root + player_pointer_offset, player, attempts);
    SetLastError(saved_error);
    return valid ? player : 0;
}

// Every call from an instruction stub is enclosed by FXSAVE/FXRSTOR and
// PUSHAD/PUSHFD. Windows/CRT code never sees the game's live x87 stack.
std::uint32_t __stdcall IsCurrentPlayer(std::uint32_t candidate, std::uint32_t site) {
    std::uint32_t matched = 0;
    if (InterlockedCompareExchange(&diagnostics_enabled, 0, 0) != 0) {
        const DWORD saved_error = GetLastError();
        LARGE_INTEGER start{}, end{};
        const bool started = QueryPerformanceCounter(&start) != 0;
        std::uint32_t reads = 0;
        matched = candidate != 0 && candidate == ReadCurrentPlayer(&reads) ? 1u : 0u;
        const bool timed = started && QueryPerformanceCounter(&end) != 0 && end.QuadPart >= start.QuadPart;
        auto& count = counters[site];
        InterlockedIncrement(&count.calls);
        if (matched != 0) InterlockedIncrement(&count.matches);
        InterlockedExchangeAdd(&count.reads, static_cast<LONG>(reads));
        if (timed) {
            InterlockedExchangeAdd64(&count.ticks, end.QuadPart - start.QuadPart);
            InterlockedIncrement(&count.timed_calls);
        }
        SetLastError(saved_error);
    } else {
        matched = candidate != 0 && candidate == ReadCurrentPlayer() ? 1u : 0u;
    }
#ifdef PMW3_TRAINER_TEST_SEAMS
    if (filter_test_helper != nullptr) return filter_test_helper(matched);
#endif
    return matched;
}

__declspec(naked) void Speed() {
    __asm {
        pushfd
        cmp dword ptr [speed_bits], 3F800000h
        jne scale
        popfd
        jmp dword ptr [original_speed]
    scale:
        pushad
        mov edx, [speed_operand]
        fmul dword ptr [edx]             // Native FMUL, exactly once.
        mov ebx, esp
        sub esp, 220h
        and esp, 0FFFFFFF0h
        fxsave [esp]
        fninit
        cld
        push 0                         // MultiplierSite::Speed.
        push esi
        call IsCurrentPlayer
        fxrstor [esp]
        test eax, eax
        je done
        fmul dword ptr [speed_bits]      // Transient ST(0), never stored velocity.
    done:
        mov esp, ebx
        popad
        popfd
        jmp dword ptr [speed_continue]
    }
}

__declspec(naked) void Jump() {
    __asm {
        pushfd
        cmp dword ptr [jump_bits], 3F800000h
        jne scale
        popfd
        jmp dword ptr [original_jump]
    scale:
        mov ecx, [esi+478h]             // Native output bits before PUSHAD.
        pushad
        mov ebx, esp
        sub esp, 220h
        and esp, 0FFFFFFF0h
        fxsave [esp]
        fninit
        cld
        push 1                         // MultiplierSite::Jump.
        push esi
        call IsCurrentPlayer
        test eax, eax
        je done
        // Use private empty x87 state with native precision/rounding and
        // masked exceptions. Restore the entire original FP state afterwards.
        fninit
        mov ax, [esp]
        or ax, 3Fh
        mov [esp+200h], ax
        fldcw word ptr [esp+200h]
        fld dword ptr [ebx+24]          // Saved ECX holds the native float bits.
        fmul dword ptr [jump_bits]
        fstp dword ptr [esp+204h]
        mov eax, [esp+204h]
        mov edx, eax
        and edx, 7F800000h
        cmp edx, 7F800000h
        je done                        // Nonfinite result keeps native ECX.
        mov [ebx+24], eax
    done:
        fxrstor [esp]
        mov esp, ebx
        popad
        popfd
        jmp dword ptr [jump_continue]
    }
}

__declspec(naked) void BounceLaunch() {
    __asm {
        pushfd
        cmp dword ptr [bounce_bits], 3F800000h
        jne scale
        popfd
        jmp dword ptr [original_bounce_launch]
    scale:
        fld dword ptr [esi+478h]        // Same one-entry stack growth as native.
        pushad
        mov ebx, esp
        sub esp, 220h
        and esp, 0FFFFFFF0h
        fxsave [esp]
        fninit
        cld
        push 2                         // MultiplierSite::BounceLaunch.
        push esi
        call IsCurrentPlayer
        fxrstor [esp]
        test eax, eax
        je done
        fmul dword ptr [bounce_bits]
    done:
        mov esp, ebx
        popad
        popfd
        jmp dword ptr [bounce_launch_continue]
    }
}

__declspec(naked) void BounceUpdate() {
    __asm {
        pushfd
        cmp dword ptr [bounce_bits], 3F800000h
        jne scale
        popfd
        jmp dword ptr [original_bounce_update]
    scale:
        mov edx, [esi+478h]
        pushad
        mov ebx, esp
        sub esp, 220h
        and esp, 0FFFFFFF0h
        fxsave [esp]
        fninit
        cld
        push 3                         // MultiplierSite::BounceUpdate.
        push esi
        call IsCurrentPlayer
        test eax, eax
        je done
        fninit
        mov ax, [esp]
        or ax, 3Fh
        mov [esp+200h], ax
        fldcw word ptr [esp+200h]
        fld dword ptr [ebx+20]          // Saved EDX, not a persistent parameter.
        fmul dword ptr [bounce_bits]
        fstp dword ptr [esp+204h]
        mov eax, [esp+204h]
        mov edx, eax
        and edx, 7F800000h
        cmp edx, 7F800000h
        je done
        mov [ebx+20], eax
    done:
        fxrstor [esp]
        mov esp, ebx
        popad
        popfd
        jmp dword ptr [bounce_update_continue]
    }
}

volatile LONG* BitsFor(protocol::FeatureId feature) {
    switch (feature) {
        case protocol::FeatureId::SuperSpeed: return &speed_bits;
        case protocol::FeatureId::SuperJump: return &jump_bits;
        case protocol::FeatureId::SuperBounce: return &bounce_bits;
        default: return nullptr;
    }
}

}  // namespace

void ConfigureMultiplierFilter(std::uintptr_t root_slot, std::uint32_t player_offset) {
    player_root_slot = root_slot;
    player_pointer_offset = player_offset;
    LARGE_INTEGER frequency{};
    qpc_frequency = QueryPerformanceFrequency(&frequency) ? static_cast<std::uint64_t>(frequency.QuadPart) : 0;
    SetMultiplierDiagnostics(false);
    ClearMultiplierFlags();
}

void SetMultiplierDiagnostics(bool enabled) { InterlockedExchange(&diagnostics_enabled, enabled ? 1 : 0); }

protocol::MultiplierDiagnostics ReadMultiplierDiagnostics() {
    protocol::MultiplierDiagnostics result{};
    result.enabled = static_cast<std::uint32_t>(InterlockedCompareExchange(&diagnostics_enabled, 0, 0));
    result.qpc_frequency = qpc_frequency;
    for (std::size_t index = 0; index < protocol::kMultiplierSiteCount; ++index) {
        auto& count = counters[index];
        auto& site = result.sites[index];
        site.nonidentity_calls = static_cast<std::uint32_t>(InterlockedCompareExchange(&count.calls, 0, 0));
        site.player_matches = static_cast<std::uint32_t>(InterlockedCompareExchange(&count.matches, 0, 0));
        site.read_attempts = static_cast<std::uint32_t>(InterlockedCompareExchange(&count.reads, 0, 0));
        site.timed_calls = static_cast<std::uint32_t>(InterlockedCompareExchange(&count.timed_calls, 0, 0));
        site.filter_qpc_ticks = static_cast<std::uint64_t>(InterlockedCompareExchange64(&count.ticks, 0, 0));
    }
    return result;
}

#ifdef PMW3_TRAINER_TEST_SEAMS
void SetMultiplierFilterTestHelper(MultiplierFilterTestHelper helper) { filter_test_helper = helper; }
#endif

bool MultiplierPlayerAvailable() { return ReadCurrentPlayer() != 0; }

std::uint32_t __stdcall CurrentPlayerMatches(std::uint32_t candidate) {
    const auto matched = candidate != 0 && candidate == ReadCurrentPlayer() ? 1u : 0u;
#ifdef PMW3_TRAINER_TEST_SEAMS
    if (filter_test_helper != nullptr) return filter_test_helper(matched);
#endif
    return matched;
}

bool SetMultiplierBits(protocol::FeatureId feature, std::uint32_t bits) {
    auto* target = BitsFor(feature);
    if (target == nullptr || !protocol::ValidMultiplierBits(bits)) return false;
    InterlockedExchange(target, static_cast<LONG>(bits));
    return true;
}

std::uint32_t ActiveMultiplierBits(protocol::FeatureId feature) {
    auto* target = BitsFor(feature);
    return target == nullptr ? protocol::kIdentityMultiplierBits
                             : static_cast<std::uint32_t>(InterlockedCompareExchange(target, 0, 0));
}

void ClearMultiplierFlags() {
    InterlockedExchange(&speed_bits, protocol::kIdentityMultiplierBits);
    InterlockedExchange(&jump_bits, protocol::kIdentityMultiplierBits);
    InterlockedExchange(&bounce_bits, protocol::kIdentityMultiplierBits);
}

std::vector<HookSpec> MultiplierHooks(std::uint32_t base, const MultiplierHookSites& sites) {
    using namespace feature_sites;
    speed_continue = reinterpret_cast<void*>(base + sites.speed_rva + kMultiplierInstructionSize);
    jump_continue = reinterpret_cast<void*>(base + sites.jump_rva + kMultiplierInstructionSize);
    bounce_launch_continue = reinterpret_cast<void*>(base + sites.bounce_launch_rva + kMultiplierInstructionSize);
    bounce_update_continue = reinterpret_cast<void*>(base + sites.bounce_update_rva + kMultiplierInstructionSize);
    speed_operand = reinterpret_cast<void*>(base + sites.speed_operand_rva);
    const auto speed = SpeedBytes(base + sites.speed_operand_rva);
    return {
        {"super-speed", "Super Speed", sites.speed_rva, reinterpret_cast<void*>(base + sites.speed_rva),
         reinterpret_cast<void*>(&Speed), &original_speed, {speed.begin(), speed.end()}},
        {"super-jump", "Super Jump", sites.jump_rva, reinterpret_cast<void*>(base + sites.jump_rva),
         reinterpret_cast<void*>(&Jump), &original_jump, {kJumpBytes.begin(), kJumpBytes.end()}},
        {"super-bounce-launch", "Super Bounce launch", sites.bounce_launch_rva,
         reinterpret_cast<void*>(base + sites.bounce_launch_rva), reinterpret_cast<void*>(&BounceLaunch),
         &original_bounce_launch, {kBounceLaunchBytes.begin(), kBounceLaunchBytes.end()}},
        {"super-bounce-update", "Super Bounce update", sites.bounce_update_rva,
         reinterpret_cast<void*>(base + sites.bounce_update_rva), reinterpret_cast<void*>(&BounceUpdate),
         &original_bounce_update, {kBounceUpdateBytes.begin(), kBounceUpdateBytes.end()}},
    };
}

}  // namespace pmw3_trainer::hooks
