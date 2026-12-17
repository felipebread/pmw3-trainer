#include "conditional_behaviors.hpp"

#include "conditional_hooks.hpp"

namespace pmw3_trainer::features {

bool ConditionalBehaviors::IsBehavior(protocol::FeatureId feature) {
    return feature == protocol::FeatureId::DisableDamage || feature == protocol::FeatureId::InfinitePowerUpDuration;
}

void ConditionalBehaviors::Configure() {
    statuses_ = {};
    statuses_[0].feature = protocol::FeatureId::DisableDamage;
    statuses_[1].feature = protocol::FeatureId::InfinitePowerUpDuration;
    hooks::ClearBehaviorFlags();
}

void ConditionalBehaviors::Tick(bool gameplay) {
    for (auto& status : statuses_) {
        const bool active = gameplay && status.requested_value == 1;
        hooks::SetBehaviorFlag(status.feature, active);
        status.observed_value = hooks::BehaviorFlag(status.feature) ? 1 : 0;
        status.applied_value = status.observed_value;
        status.enabled_requested = status.requested_value == 1 ? 1u : 0u;
        status.enabled_applied = active ? 1u : 0u;
        status.availability = gameplay ? protocol::FeatureAvailability::Available
                                       : protocol::FeatureAvailability::Unavailable;
        status.apply_state = status.requested_value == 0 ? protocol::FeatureApplyState::Idle
                             : active ? protocol::FeatureApplyState::Applied : protocol::FeatureApplyState::Pending;
        status.error = !gameplay && status.requested_value != 0 ? protocol::FeatureError::ContextUnavailable
                                                                : protocol::FeatureError::None;
        // Last command result is immutable between explicit commands.
    }
}

protocol::CommandOutcome ConditionalBehaviors::Execute(const runtime::QueuedCommand& command, bool gameplay) {
    if (!IsBehavior(command.feature)) return protocol::CommandOutcome::Unsupported;
    auto& status = statuses_[command.feature == protocol::FeatureId::DisableDamage ? 0 : 1];
    status.last_sequence = command.sequence;
    if (command.action != protocol::CommandAction::SetEnabled || command.payload[0] > 1) {
        status.last_outcome = protocol::CommandOutcome::Invalid;
        return status.last_outcome;
    }
    if (command.payload[0] == 1 && !gameplay) {
        // Failed enables never become active later. Existing requests retain
        // their former value and follow normal loading suspension.
        status.last_outcome = protocol::CommandOutcome::Unavailable;
    } else {
        status.requested_value = static_cast<std::int32_t>(command.payload[0]);
        status.last_outcome = protocol::CommandOutcome::Applied;
    }
    Tick(gameplay);
    return status.last_outcome;
}

void ConditionalBehaviors::Reset(std::uint32_t sequence) {
    for (auto& status : statuses_) {
        status.requested_value = 0;
        status.enabled_requested = status.enabled_applied = 0;
        status.last_sequence = sequence;
        status.last_outcome = protocol::CommandOutcome::Applied;
    }
    hooks::ClearBehaviorFlags();
}

}  // namespace pmw3_trainer::features
