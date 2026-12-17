#pragma once

#include "hook_registry.hpp"
#include "protocol/runtime.hpp"

namespace pmw3_trainer::hooks {

struct AbilityHookSites {
    std::uint32_t bounce_entry_rva = 0, strongest_bounce_rva = 0, charge_rva = 0;
    std::uint32_t roll_ground_rva = 0, roll_air_rva = 0;
    std::uint32_t full_charge_rva = 0, charge_input_rva = 0, rev_vtable_rva = 0;
    std::uint32_t air_gate_rva = 0, roll_ground_stop_rva = 0, roll_air_input_rva = 0;
};

std::vector<HookSpec> AbilityHooks(std::uint32_t base, const AbilityHookSites& sites);
// Sole binding for the verified native global, configured from GameLayout
// before activation. Hook preparation neither binds nor writes this address.
void ConfigureAbilityFlag(std::uintptr_t address);
bool SetAbilityFlag(protocol::FeatureId feature, bool enabled);
bool AbilityFlag(protocol::FeatureId feature);
bool ReadBounceFlag(std::int32_t& value);
bool ClearAbilityFlags();

}  // namespace pmw3_trainer::hooks
