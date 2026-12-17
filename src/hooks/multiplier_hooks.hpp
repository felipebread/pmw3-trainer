#pragma once

#include "hook_registry.hpp"
#include "protocol/multipliers.hpp"

namespace pmw3_trainer::hooks {

struct MultiplierHookSites {
    std::uint32_t speed_rva = 0;
    std::uint32_t jump_rva = 0;
    std::uint32_t bounce_launch_rva = 0;
    std::uint32_t bounce_update_rva = 0;
    std::uint32_t speed_operand_rva = 0;
};

std::vector<HookSpec> MultiplierHooks(std::uint32_t base, const MultiplierHookSites& sites);
// The root slot's address is immutable after initialization, but its contents
// and the +24 link are resolved anew. No final player pointer is retained.
void ConfigureMultiplierFilter(std::uintptr_t root_slot, std::uint32_t player_offset);
bool MultiplierPlayerAvailable();
std::uint32_t __stdcall CurrentPlayerMatches(std::uint32_t candidate);
bool SetMultiplierBits(protocol::FeatureId feature, std::uint32_t bits);
std::uint32_t ActiveMultiplierBits(protocol::FeatureId feature);
void ClearMultiplierFlags();
void SetMultiplierDiagnostics(bool enabled);
protocol::MultiplierDiagnostics ReadMultiplierDiagnostics();

#ifdef PMW3_TRAINER_TEST_SEAMS
// Only the instruction-test executable includes this adversarial callback.
using MultiplierFilterTestHelper = std::uint32_t(__stdcall*)(std::uint32_t matched);
void SetMultiplierFilterTestHelper(MultiplierFilterTestHelper helper);
#endif

}  // namespace pmw3_trainer::hooks
