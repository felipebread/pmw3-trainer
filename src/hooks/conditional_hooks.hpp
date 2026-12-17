#pragma once

#include "hook_registry.hpp"
#include "protocol/runtime.hpp"

namespace pmw3_trainer::hooks {

// All storage below is process-lifetime once activation has been attempted.
// Prepare alongside the two entry dispatchers, never add/remove hooks on toggles.
std::vector<HookSpec> ConditionalHooks(std::uint32_t base, std::uint32_t damage_rva,
                                     std::uint32_t timer_rva, std::vector<std::uint8_t> damage_expected);
void SetBehaviorFlag(protocol::FeatureId feature, bool enabled);
bool BehaviorFlag(protocol::FeatureId feature);
void ClearBehaviorFlags();

}  // namespace pmw3_trainer::hooks
