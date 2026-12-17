#pragma once

#include "command_queue.hpp"

#include <array>

namespace pmw3_trainer::features {

class ConditionalBehaviors {
public:
    void Configure();
    protocol::CommandOutcome Execute(const runtime::QueuedCommand& command, bool gameplay);
    void Tick(bool gameplay);
    void Reset(std::uint32_t sequence);
    const std::array<protocol::FeatureStatus, 2>& Statuses() const { return statuses_; }
    static bool IsBehavior(protocol::FeatureId feature);

private:
    std::array<protocol::FeatureStatus, 2> statuses_{};
};

}  // namespace pmw3_trainer::features
