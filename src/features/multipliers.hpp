#pragma once

#include "command_queue.hpp"
#include "protocol/multipliers.hpp"

#include <array>

namespace pmw3_trainer::features {

class Multipliers {
public:
    void Configure(std::uintptr_t root_slot, std::uint32_t player_offset);
    // Called during session setup before hooks can dispatch on the game thread.
    void RestoreSettings(const std::array<std::uint32_t, protocol::kFeatureStatusCount>& settings);
    protocol::CommandOutcome Execute(const runtime::QueuedCommand& command, bool gameplay);
    void Tick(bool gameplay);
    void Reset(std::uint32_t sequence);
    const std::array<protocol::FeatureStatus, 3>& Statuses() const { return statuses_; }

private:
    std::array<protocol::FeatureStatus, 3> statuses_{};
};

}  // namespace pmw3_trainer::features
