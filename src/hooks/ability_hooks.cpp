#include "ability_hooks.hpp"

#include "feature_sites.hpp"
#include "multiplier_hooks.hpp"

namespace pmw3_trainer::hooks {
namespace {
volatile LONG infinite_bounce = 0, strongest_bounce = 0, instant_charge = 0, infinite_roll = 0;
bool bounce_owned = false;  // Game Update is the only control writer.
std::uintptr_t bounce_flag_address = 0;
void* rev_vtable = nullptr;
void* full_charge_address = nullptr;
void* air_gate_address = nullptr;
void* original_bounce_entry = nullptr;
void* original_strongest = nullptr;
void* original_charge = nullptr;
void* original_ground = nullptr;
void* original_air = nullptr;
void* bounce_continue = nullptr;
void* strongest_continue = nullptr;
void* ground_continue = nullptr;
void* air_input = nullptr;

bool StoreBounceFlag(std::int32_t value) {
    // This is one verified image .data variable, not a player pointer chain.
    // Tests may bind ordinary private memory; no protection is ever relaxed.
    MEMORY_BASIC_INFORMATION region{};
    const auto address = bounce_flag_address;
    if (address == 0 || address % alignof(std::int32_t) != 0 ||
        VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region)) != sizeof(region) ||
        region.State != MEM_COMMIT || (region.Type != MEM_IMAGE && region.Type != MEM_PRIVATE) ||
        (region.Protect != PAGE_READWRITE &&
         !(region.Type == MEM_IMAGE && region.Protect == PAGE_WRITECOPY)) || region.RegionSize < sizeof(value) ||
        address < reinterpret_cast<std::uintptr_t>(region.BaseAddress) ||
        address - reinterpret_cast<std::uintptr_t>(region.BaseAddress) > region.RegionSize - sizeof(value)) return false;
    __try {
        auto* target = reinterpret_cast<volatile std::int32_t*>(address);
        *target = value;
        return *target == value;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

__declspec(naked) void BounceEntry() {
    __asm {
        pushfd
        cmp dword ptr [infinite_bounce], 0
        jne enabled
        popfd
        jmp dword ptr [original_bounce_entry]
    enabled:
        popfd
        cmp [esi+7E0h], ebp             // Native flags feed the unchanged JNE.
        push edx
        mov edx, [bounce_flag_address]
        mov [edx], eax                 // Native EAX=1; leave the counter alone.
        pop edx
        jmp dword ptr [bounce_continue]
    }
}

__declspec(naked) void StrongestBounce() {
    __asm {
        pushfd
        cmp dword ptr [strongest_bounce], 0
        jne enabled
        popfd
        jmp dword ptr [original_strongest]
    enabled:
        mov eax, [edi+0D0h]
        pushad
        mov ebx, esp
        sub esp, 220h
        and esp, 0FFFFFFF0h
        fxsave [esp]
        fninit
        cld
        push esi
        call CurrentPlayerMatches
        fxrstor [esp]
        test eax, eax
        je done
        mov dword ptr [ebx+28], 2       // Saved EAX is the only native output.
    done:
        mov esp, ebx
        popad
        popfd
        jmp dword ptr [strongest_continue]
    }
}

__declspec(naked) void InstantCharge() {
    __asm {
        pushfd
        cmp dword ptr [instant_charge], 0
        je original
        push eax
        cmp [ebx+8E4h], ebp
        jne done
        mov eax, [rev_vtable]
        cmp [ebp], eax
        jne done
        cmp dword ptr [ebp+10h], 0
        jne done
        mov eax, [full_charge_address]
        mov eax, [eax]
        mov [ebp+14h], eax              // No x87 operation or retained state pointer.
    done:
        pop eax
    original:
        popfd
        jmp dword ptr [original_charge] // Native EDX load, exactly once.
    }
}

__declspec(naked) void RollGround() {
    __asm {
        pushfd
        cmp dword ptr [infinite_roll], 0
        je original
        push eax
        cmp [ebx+8E4h], ebp
        jne mismatch
        mov eax, [rev_vtable]
        cmp [ebp], eax
        jne mismatch
        cmp dword ptr [ebp+10h], 1
        je rolling
        // The phase-1 jump path has already changed the phase to 3 before
        // reaching this same timeout check. Keep the expired roll alive.
        cmp dword ptr [ebp+10h], 3
        jne mismatch
    rolling:
        pop eax
        popfd
        jmp dword ptr [ground_continue] // Skip timeout only; native input follows.
    mismatch:
        pop eax
    original:
        popfd
        jmp dword ptr [original_ground]
    }
}

__declspec(naked) void RollAir() {
    __asm {
        pushfd
        cmp dword ptr [infinite_roll], 0
        je original
        push eax
        cmp [ebx+8E4h], ebp
        jne mismatch
        mov eax, [rev_vtable]
        cmp [ebp], eax
        jne mismatch
        cmp dword ptr [ebp+10h], 3
        jne mismatch
        pop eax
        popfd
        mov eax, [air_gate_address]
        mov eax, [eax]
        test eax, eax                  // CT preserves native MOV/TEST, forces JE.
        jmp dword ptr [air_input]      // No displaced FLD, no timer reset/freeze.
    mismatch:
        pop eax
    original:
        popfd
        jmp dword ptr [original_air]
    }
}

volatile LONG* FlagFor(protocol::FeatureId feature) {
    switch (feature) {
        case protocol::FeatureId::InfiniteBouncing: return &infinite_bounce;
        case protocol::FeatureId::AlwaysStrongestBounce: return &strongest_bounce;
        case protocol::FeatureId::InstantRevRollCharging: return &instant_charge;
        case protocol::FeatureId::InfiniteRevRollTime: return &infinite_roll;
        default: return nullptr;
    }
}
}  // namespace

void ConfigureAbilityFlag(std::uintptr_t address) {
    bounce_flag_address = address;
    bounce_owned = false;
    InterlockedExchange(&infinite_bounce, 0);
    InterlockedExchange(&strongest_bounce, 0);
    InterlockedExchange(&instant_charge, 0);
    InterlockedExchange(&infinite_roll, 0);
}

bool SetAbilityFlag(protocol::FeatureId feature, bool enabled) {
    auto* flag = FlagFor(feature);
    if (flag == nullptr) return false;
    if (feature == protocol::FeatureId::InfiniteBouncing) {
        if (enabled) {
            if (!AbilityFlag(feature)) {
                if (!StoreBounceFlag(1)) return false;
                bounce_owned = true;
            }
        } else {
            InterlockedExchange(flag, 0); // Stop overrides even if restoring data fails.
            if (bounce_owned) {
                if (!StoreBounceFlag(0)) return false;
                bounce_owned = false;
            }
        }
    }
    InterlockedExchange(flag, enabled ? 1 : 0);
    return true;
}

bool AbilityFlag(protocol::FeatureId feature) {
    auto* flag = FlagFor(feature);
    return flag != nullptr && InterlockedCompareExchange(flag, 0, 0) != 0;
}

bool ReadBounceFlag(std::int32_t& value) {
    const DWORD saved_error = GetLastError();
    SIZE_T read = 0;
    const bool success = bounce_flag_address != 0 &&
        ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(bounce_flag_address),
                          &value, sizeof(value), &read) && read == sizeof(value);
    SetLastError(saved_error);
    return success;
}

bool ClearAbilityFlags() {
    const bool restored = SetAbilityFlag(protocol::FeatureId::InfiniteBouncing, false);
    SetAbilityFlag(protocol::FeatureId::AlwaysStrongestBounce, false);
    SetAbilityFlag(protocol::FeatureId::InstantRevRollCharging, false);
    SetAbilityFlag(protocol::FeatureId::InfiniteRevRollTime, false);
    return restored;
}

std::vector<HookSpec> AbilityHooks(std::uint32_t base, const AbilityHookSites& sites) {
    using namespace feature_sites;
    full_charge_address = reinterpret_cast<void*>(base + sites.full_charge_rva);
    rev_vtable = reinterpret_cast<void*>(base + sites.rev_vtable_rva);
    air_gate_address = reinterpret_cast<void*>(base + sites.air_gate_rva);
    bounce_continue = reinterpret_cast<void*>(base + sites.bounce_entry_rva + kBounceEntryContinueOffset);
    strongest_continue = reinterpret_cast<void*>(base + sites.strongest_bounce_rva + kStrongestBounceBytes.size());
    ground_continue = reinterpret_cast<void*>(base + sites.roll_ground_rva + kRollGroundContinueOffset);
    air_input = reinterpret_cast<void*>(base + sites.roll_air_input_rva);
    const auto charge = AbsoluteEdxLoadBytes(base + sites.charge_input_rva);
    const auto ground = GroundExpiryBytes(base + sites.roll_ground_rva, base + sites.roll_ground_stop_rva);
    const auto air = AbsoluteEaxLoadBytes(base + sites.air_gate_rva);
    std::vector<std::uint8_t> air_span{air.begin(), air.end()};
    air_span.insert(air_span.end(), {0x85, 0xC0}); // The following native TEST also remains owned stock.
    return {
        {"infinite-bouncing", "Infinite Bouncing", sites.bounce_entry_rva,
         reinterpret_cast<void*>(base + sites.bounce_entry_rva), reinterpret_cast<void*>(&BounceEntry),
         &original_bounce_entry, {kBounceEntryBytes.begin(), kBounceEntryBytes.end()}},
        {"strongest-bounce", "Always Strongest Bounce", sites.strongest_bounce_rva,
         reinterpret_cast<void*>(base + sites.strongest_bounce_rva), reinterpret_cast<void*>(&StrongestBounce),
         &original_strongest, {kStrongestBounceBytes.begin(), kStrongestBounceBytes.end()}},
        {"instant-rev-charge", "Instant Rev Roll Charging", sites.charge_rva,
         reinterpret_cast<void*>(base + sites.charge_rva), reinterpret_cast<void*>(&InstantCharge),
         &original_charge, {charge.begin(), charge.end()}},
        {"infinite-rev-ground", "Infinite Rev Roll Time ground", sites.roll_ground_rva,
         reinterpret_cast<void*>(base + sites.roll_ground_rva), reinterpret_cast<void*>(&RollGround),
         &original_ground, {ground.begin(), ground.end()}},
        {"infinite-rev-air", "Infinite Rev Roll Time air", sites.roll_air_rva,
         reinterpret_cast<void*>(base + sites.roll_air_rva), reinterpret_cast<void*>(&RollAir),
         &original_air, std::move(air_span)},
    };
}
}  // namespace pmw3_trainer::hooks
