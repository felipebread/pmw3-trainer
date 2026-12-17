#pragma once
#include "hook_registry.hpp"
namespace pmw3_trainer::ui {
std::vector<hooks::HookSpec> InputHooks(std::uint32_t base, std::uint32_t poll_site,
                                      std::uint32_t poll_function, std::uint32_t control_site);
}
