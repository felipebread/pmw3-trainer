#pragma once
#include "hook_registry.hpp"
#include <cstdint>
namespace pmw3_trainer::ui {
std::vector<hooks::HookSpec> RenderHooks(std::uint32_t base, std::uint32_t present_rva,
                                      std::uint32_t reset_rva, std::uint32_t parameters_rva);
std::vector<hooks::HookSpec> DeviceReleaseHooks(std::uint32_t base,std::uint32_t normal_rva,
    std::uint32_t create_failure_a_rva,std::uint32_t create_failure_b_rva);
}
