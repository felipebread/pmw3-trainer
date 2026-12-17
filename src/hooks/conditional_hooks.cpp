#include "conditional_hooks.hpp"

#include "feature_sites.hpp"

#include <utility>

namespace pmw3_trainer::hooks {
namespace {

volatile LONG damage_enabled = 0;
volatile LONG duration_enabled = 0;
void* original_damage = nullptr;
void* original_timer = nullptr;
void* damage_return = nullptr;
void* timer_continue = nullptr;

// EAX points to Game; ESI is already Pac-Man. Preserve the incoming state and
// let the trampoline execute the original TEST when disabled. Enabled takes
// exactly the native early-return path selected by CT's EB 09 at +D0672.
__declspec(naked) void DamageGuard() {
    __asm {
        pushfd
        cmp dword ptr [damage_enabled], 0
        jne enabled
        popfd
        jmp dword ptr [original_damage]
    enabled:
        popfd
        jmp dword ptr [damage_return]
    }
}

// Both paths consume exactly one x87 stack value. No C++ call, additional
// float operation, register clobber, or write to the base timer is introduced.
__declspec(naked) void PowerUpTimer() {
    __asm {
        pushfd
        cmp dword ptr [duration_enabled], 0
        jne enabled
        popfd
        jmp dword ptr [original_timer]
    enabled:
        popfd
        fstp st(0)
        jmp dword ptr [timer_continue]
    }
}

}  // namespace

std::vector<HookSpec> ConditionalHooks(std::uint32_t base, std::uint32_t damage_rva,
                                     std::uint32_t timer_rva, std::vector<std::uint8_t> damage_expected) {
    damage_return = reinterpret_cast<void*>(base + damage_rva + feature_sites::kDamageReturnOffset);
    timer_continue = reinterpret_cast<void*>(base + timer_rva + feature_sites::kTimerContinueOffset);
    return {
        {"disable-damage", "Disable Damage", damage_rva, reinterpret_cast<void*>(base + damage_rva),
         reinterpret_cast<void*>(&DamageGuard), &original_damage, std::move(damage_expected)},
        {"powerup-duration", "Infinite Power-up Duration", timer_rva, reinterpret_cast<void*>(base + timer_rva),
         reinterpret_cast<void*>(&PowerUpTimer), &original_timer,
         {feature_sites::kPowerUpTimerBytes.begin(), feature_sites::kPowerUpTimerBytes.end()}},
    };
}

void SetBehaviorFlag(protocol::FeatureId feature, bool enabled) {
    InterlockedExchange(feature == protocol::FeatureId::DisableDamage ? &damage_enabled : &duration_enabled,
                        enabled ? 1 : 0);
}

bool BehaviorFlag(protocol::FeatureId feature) {
    return InterlockedCompareExchange(feature == protocol::FeatureId::DisableDamage ? &damage_enabled : &duration_enabled,
                                      0, 0) != 0;
}

void ClearBehaviorFlags() {
    InterlockedExchange(&damage_enabled, 0);
    InterlockedExchange(&duration_enabled, 0);
}

}  // namespace pmw3_trainer::hooks
