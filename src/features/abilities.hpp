#pragma once

#include "command_queue.hpp"

#include <array>

namespace pmw3_trainer::features {
class Abilities {
public:
    void Configure(std::uintptr_t bounce_flag_address);
    static bool IsAbility(protocol::FeatureId feature);
    protocol::CommandOutcome Execute(const runtime::QueuedCommand& command, bool gameplay);
    void Tick(bool gameplay);
    protocol::CommandOutcome Reset(std::uint32_t sequence);
    const std::array<protocol::FeatureStatus, 4>& Statuses() const { return statuses_; }
private:
    std::array<protocol::FeatureStatus, 4> statuses_{};
};
}  // namespace pmw3_trainer::features
