#include "multipliers.hpp"

#include "multiplier_hooks.hpp"

namespace pmw3_trainer::features {

static_assert(static_cast<std::uint32_t>(protocol::FeatureId::SuperSpeed) == 7 &&
              static_cast<std::uint32_t>(protocol::FeatureId::SuperJump) == 8 &&
              static_cast<std::uint32_t>(protocol::FeatureId::SuperBounce) == 9,
              "Multiplier status indexing requires consecutive feature IDs 7, 8 and 9.");

void Multipliers::Configure(std::uintptr_t root_slot, std::uint32_t player_offset) {
    statuses_ = {};
    statuses_[0].feature = protocol::FeatureId::SuperSpeed;
    statuses_[1].feature = protocol::FeatureId::SuperJump;
    statuses_[2].feature = protocol::FeatureId::SuperBounce;
    hooks::ConfigureMultiplierFilter(root_slot, player_offset);
    Reset(0);
    for (auto& status : statuses_) status.last_outcome = protocol::CommandOutcome::None;
}

void Multipliers::RestoreSettings(const std::array<std::uint32_t, protocol::kFeatureStatusCount>& settings) {
    for (auto& status : statuses_) {
        const auto value = settings[protocol::StatusIndex(status.feature)];
        status.requested_value = static_cast<std::int32_t>(protocol::ValidMultiplierBits(value)
            ? value : protocol::DefaultMultiplierBits(status.feature));
    }
}

void Multipliers::Tick(bool gameplay) {
    const bool available = gameplay && hooks::MultiplierPlayerAvailable();
    for (auto& status : statuses_) {
        const bool active = available && status.enabled_requested != 0;
        const auto bits = active ? static_cast<std::uint32_t>(status.requested_value)
                                 : protocol::kIdentityMultiplierBits;
        hooks::SetMultiplierBits(status.feature, bits);
        status.enabled_applied = active ? 1u : 0u;
        status.observed_value = static_cast<std::int32_t>(hooks::ActiveMultiplierBits(status.feature));
        status.applied_value = status.observed_value;
        status.availability = available ? protocol::FeatureAvailability::Available
                                        : protocol::FeatureAvailability::Unavailable;
        status.apply_state = status.enabled_requested == 0 ? protocol::FeatureApplyState::Idle
                             : active ? protocol::FeatureApplyState::Applied : protocol::FeatureApplyState::Pending;
        status.error = !available && status.enabled_requested != 0 ? protocol::FeatureError::ContextUnavailable
                                                                 : protocol::FeatureError::None;
    }
}

protocol::CommandOutcome Multipliers::Execute(const runtime::QueuedCommand& command, bool gameplay) {
    if (!protocol::IsMultiplierFeature(command.feature)) return protocol::CommandOutcome::Unsupported;
    const auto index = static_cast<std::uint32_t>(command.feature) -
                       static_cast<std::uint32_t>(protocol::FeatureId::SuperSpeed);
    auto& status = statuses_[index];
    status.last_sequence = command.sequence;
    if (command.action == protocol::CommandAction::SetMultiplier && protocol::ValidMultiplierBits(command.payload[0])) {
        // Editing a disabled feature's setting is allowed without arming it.
        status.requested_value = static_cast<std::int32_t>(command.payload[0]);
        status.last_outcome = protocol::CommandOutcome::Applied;
    } else if (command.action == protocol::CommandAction::SetEnabled && command.payload[0] <= 1) {
        if (command.payload[0] == 1 && (!gameplay || !hooks::MultiplierPlayerAvailable())) {
            status.last_outcome = protocol::CommandOutcome::Unavailable;
        } else {
            status.enabled_requested = command.payload[0];
            status.last_outcome = protocol::CommandOutcome::Applied;
        }
    } else {
        status.last_outcome = protocol::CommandOutcome::Invalid;
        return status.last_outcome;
    }
    Tick(gameplay);
    return status.last_outcome;
}

void Multipliers::Reset(std::uint32_t sequence) {
    for (auto& status : statuses_) {
        status.requested_value = static_cast<std::int32_t>(protocol::DefaultMultiplierBits(status.feature));
        status.applied_value = status.observed_value = static_cast<std::int32_t>(protocol::kIdentityMultiplierBits);
        status.enabled_requested = status.enabled_applied = 0;
        status.apply_state = protocol::FeatureApplyState::Idle;
        status.error = protocol::FeatureError::None;
        status.last_sequence = sequence;
        status.last_outcome = protocol::CommandOutcome::Applied;
    }
    hooks::ClearMultiplierFlags();
    hooks::SetMultiplierDiagnostics(false);
}

}  // namespace pmw3_trainer::features
