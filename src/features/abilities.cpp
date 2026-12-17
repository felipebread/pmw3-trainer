#include "abilities.hpp"

#include "ability_hooks.hpp"
#include "multiplier_hooks.hpp"

namespace pmw3_trainer::features {
static_assert(static_cast<std::uint32_t>(protocol::FeatureId::InfiniteBouncing) == 10 &&
              static_cast<std::uint32_t>(protocol::FeatureId::AlwaysStrongestBounce) == 11 &&
              static_cast<std::uint32_t>(protocol::FeatureId::InstantRevRollCharging) == 12 &&
              static_cast<std::uint32_t>(protocol::FeatureId::InfiniteRevRollTime) == 13);

bool Abilities::IsAbility(protocol::FeatureId feature) {
    return feature == protocol::FeatureId::InfiniteBouncing || feature == protocol::FeatureId::AlwaysStrongestBounce ||
           feature == protocol::FeatureId::InstantRevRollCharging || feature == protocol::FeatureId::InfiniteRevRollTime;
}

void Abilities::Configure(std::uintptr_t bounce_flag_address) {
    statuses_ = {};
    for (std::size_t index = 0; index < statuses_.size(); ++index) {
        statuses_[index].feature = static_cast<protocol::FeatureId>(
            static_cast<std::uint32_t>(protocol::FeatureId::InfiniteBouncing) + static_cast<std::uint32_t>(index));
    }
    hooks::ConfigureAbilityFlag(bounce_flag_address);
}

void Abilities::Tick(bool gameplay) {
    for (auto& status : statuses_) {
        const bool available = gameplay && (status.feature != protocol::FeatureId::AlwaysStrongestBounce ||
                                            hooks::MultiplierPlayerAvailable());
        const bool wanted = available && status.enabled_requested != 0;
        // A failed native-global write is terminal until an explicit command.
        // Do not retry it every frame or arm a failed enable for later replay.
        if (status.error != protocol::FeatureError::MemoryWriteFailed) {
            if (!hooks::SetAbilityFlag(status.feature, wanted)) {
                status.error = protocol::FeatureError::MemoryWriteFailed;
            } else {
                status.error = !available && status.enabled_requested != 0
                    ? protocol::FeatureError::ContextUnavailable : protocol::FeatureError::None;
            }
        }
        status.enabled_applied = hooks::AbilityFlag(status.feature) ? 1u : 0u;
        status.applied_value = static_cast<std::int32_t>(status.enabled_applied);
        status.observed_value = status.applied_value;
        if (status.feature == protocol::FeatureId::InfiniteBouncing) {
            std::int32_t native_flag = 0;
            if (hooks::ReadBounceFlag(native_flag)) status.observed_value = native_flag;
        }
        status.requested_value = static_cast<std::int32_t>(status.enabled_requested);
        status.availability = available ? protocol::FeatureAvailability::Available
                                       : protocol::FeatureAvailability::Unavailable;
        status.apply_state = status.error == protocol::FeatureError::MemoryWriteFailed ? protocol::FeatureApplyState::Error
            : status.enabled_requested == 0 ? protocol::FeatureApplyState::Idle
            : status.enabled_applied != 0 ? protocol::FeatureApplyState::Applied : protocol::FeatureApplyState::Pending;
    }
}

protocol::CommandOutcome Abilities::Execute(const runtime::QueuedCommand& command, bool gameplay) {
    if (!IsAbility(command.feature)) return protocol::CommandOutcome::Unsupported;
    const auto index = static_cast<std::uint32_t>(command.feature) -
                       static_cast<std::uint32_t>(protocol::FeatureId::InfiniteBouncing);
    auto& status = statuses_[index];
    status.last_sequence = command.sequence;
    if (command.action != protocol::CommandAction::SetEnabled || command.payload[0] > 1) {
        return status.last_outcome = protocol::CommandOutcome::Invalid;
    }
    if (command.payload[0] == 1 && (!gameplay ||
        (command.feature == protocol::FeatureId::AlwaysStrongestBounce && !hooks::MultiplierPlayerAvailable()))) {
        Tick(gameplay);
        return status.last_outcome = protocol::CommandOutcome::Unavailable;
    }
    const auto previous = status.enabled_requested;
    status.enabled_requested = command.payload[0];
    status.error = protocol::FeatureError::None; // Explicit command permits one new attempt.
    Tick(gameplay);
    if (status.error == protocol::FeatureError::MemoryWriteFailed) {
        if (command.payload[0] != 0) status.enabled_requested = previous;
        status.requested_value = static_cast<std::int32_t>(status.enabled_requested);
        return status.last_outcome = protocol::CommandOutcome::Failed;
    }
    return status.last_outcome = protocol::CommandOutcome::Applied;
}

protocol::CommandOutcome Abilities::Reset(std::uint32_t sequence) {
    const bool restored = hooks::ClearAbilityFlags();
    for (auto& status : statuses_) {
        status.enabled_requested = status.enabled_applied = 0;
        status.requested_value = status.applied_value = status.observed_value = 0;
        status.error = protocol::FeatureError::None;
        status.apply_state = protocol::FeatureApplyState::Idle;
        status.last_sequence = sequence;
        status.last_outcome = protocol::CommandOutcome::Applied;
    }
    if (!restored) {
        auto& status = statuses_[0];
        status.error = protocol::FeatureError::MemoryWriteFailed;
        status.apply_state = protocol::FeatureApplyState::Error;
        status.last_outcome = protocol::CommandOutcome::Failed;
        hooks::ReadBounceFlag(status.observed_value);
    }
    return restored ? protocol::CommandOutcome::Applied : protocol::CommandOutcome::Failed;
}
}  // namespace pmw3_trainer::features
