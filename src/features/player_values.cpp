#include "player_values.hpp"

namespace pmw3_trainer::features {

namespace {

bool ReadPointer(std::uintptr_t address, std::uintptr_t& value) {
    std::uint32_t raw = 0;
    SIZE_T read = 0;
    if (address == 0 || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                                           &raw, sizeof(raw), &read) || read != sizeof(raw) || raw == 0) {
        return false;
    }
    value = raw;
    return true;
}

}  // namespace

void PlayerValues::Configure(std::uint32_t module_base, const PlayerValueLayout& layout) {
    module_base_ = module_base;
    layout_ = layout;
    statuses_ = {};
    failures_ = {};
    statuses_[0].feature = protocol::FeatureId::Hp;
    statuses_[1].feature = protocol::FeatureId::Lives;
}

std::size_t PlayerValues::Index(protocol::FeatureId feature) {
    return feature == protocol::FeatureId::Lives ? 1u : 0u;
}

bool PlayerValues::IsValueFeature(protocol::FeatureId feature) {
    return feature == protocol::FeatureId::Hp || feature == protocol::FeatureId::Lives;
}

bool PlayerValues::Resolve(Resolved& resolved) const {
    resolved = {};
    std::uintptr_t root = 0;
    std::uintptr_t health_root = 0;
    std::uintptr_t container = 0;
    if (module_base_ == 0 || layout_.stats_root_rva == 0 ||
        !ReadPointer(std::uintptr_t{module_base_} + layout_.stats_root_rva, root) ||
        !ReadPointer(root + layout_.health_root_offset, health_root) ||
        !ReadPointer(health_root + layout_.health_container_offset, container)) {
        return false;
    }
    resolved.hp = container + layout_.hp_offset;
    resolved.lives = container + layout_.lives_offset;
    return true;
}

bool PlayerValues::ReadValue(std::uintptr_t address, std::int32_t& value) {
    SIZE_T read = 0;
    return address != 0 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                                             &value, sizeof(value), &read) && read == sizeof(value);
}

bool PlayerValues::WriteValue(std::uintptr_t address, std::int32_t value) {
    MEMORY_BASIC_INFORMATION region{};
    if (address == 0 || address % alignof(std::int32_t) != 0 ||
        VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region)) != sizeof(region) ||
        region.State != MEM_COMMIT || region.Type != MEM_PRIVATE || region.Protect != PAGE_READWRITE) {
        return false;
    }
    const auto start = reinterpret_cast<std::uintptr_t>(region.BaseAddress);
    if (address < start || region.RegionSize < sizeof(value) ||
        address - start > region.RegionSize - sizeof(value)) return false;
    // Do not use WriteProcessMemory: it may temporarily relax page protection.
    // The guarded store also fails safely if protection changes after VirtualQuery.
    __try {
        *reinterpret_cast<volatile std::int32_t*>(address) = value;
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_GUARD_PAGE
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

protocol::CommandOutcome PlayerValues::ApplyValue(protocol::FeatureStatus& status, std::uintptr_t address) {
    status.error = protocol::FeatureError::None;
    if (!WriteValue(address, status.requested_value)) {
        status.apply_state = protocol::FeatureApplyState::Error;
        status.error = protocol::FeatureError::MemoryWriteFailed;
        status.lock_applied = 0;
        return protocol::CommandOutcome::Failed;
    }
    std::int32_t observed = 0;
    if (!ReadValue(address, observed)) {
        status.apply_state = protocol::FeatureApplyState::Error;
        status.error = protocol::FeatureError::MemoryReadFailed;
        status.lock_applied = 0;
        return protocol::CommandOutcome::Failed;
    }
    status.observed_value = observed;
    if (observed != status.requested_value) {
        status.apply_state = protocol::FeatureApplyState::Error;
        status.error = protocol::FeatureError::ReadbackMismatch;
        status.lock_applied = 0;
        return protocol::CommandOutcome::Failed;
    }
    status.applied_value = observed;
    status.apply_state = protocol::FeatureApplyState::Applied;
    status.lock_applied = status.lock_requested;
    return protocol::CommandOutcome::Applied;
}

void PlayerValues::MarkUnavailable(protocol::FeatureStatus& status) {
    status.availability = protocol::FeatureAvailability::Unavailable;
    status.lock_applied = 0;
    if (status.lock_requested != 0) {
        status.apply_state = protocol::FeatureApplyState::Pending;
        status.error = protocol::FeatureError::ContextUnavailable;
    }
}

protocol::CommandOutcome PlayerValues::Execute(const runtime::QueuedCommand& command, bool gameplay_active) {
    if (command.feature == protocol::FeatureId::RuntimeControl &&
        command.action == protocol::CommandAction::ResetAll) {
        Reset();
        for (auto& status : statuses_) status.last_sequence = command.sequence;
        return protocol::CommandOutcome::Applied;
    }
    if (!IsValueFeature(command.feature)) return protocol::CommandOutcome::Unsupported;
    auto& status = statuses_[Index(command.feature)];
    status.last_sequence = command.sequence;
    if (command.action == protocol::CommandAction::ClearLock) {
        failures_[Index(command.feature)] = 0;
        status.lock_requested = 0;
        status.lock_applied = 0;
        status.apply_state = protocol::FeatureApplyState::Idle;
        status.error = protocol::FeatureError::None;
        status.last_outcome = protocol::CommandOutcome::Applied;
        return status.last_outcome;
    }
    if (command.action != protocol::CommandAction::SetValue &&
        command.action != protocol::CommandAction::SetLock) {
        status.apply_state = protocol::FeatureApplyState::Rejected;
        status.last_outcome = protocol::CommandOutcome::Unsupported;
        return status.last_outcome;
    }
    const auto value = static_cast<std::int32_t>(command.payload[0]);
    if (value < 0) {
        status.apply_state = protocol::FeatureApplyState::Rejected;
        status.error = protocol::FeatureError::InvalidValue;
        status.last_outcome = protocol::CommandOutcome::Invalid;
        return status.last_outcome;
    }
    Resolved resolved{};
    if (!gameplay_active || !Resolve(resolved)) {
        status.availability = protocol::FeatureAvailability::Unavailable;
        status.lock_applied = 0;
        status.apply_state = status.lock_requested != 0 ? protocol::FeatureApplyState::Pending
                                                        : protocol::FeatureApplyState::Rejected;
        status.error = protocol::FeatureError::ContextUnavailable;
        status.last_outcome = protocol::CommandOutcome::Unavailable;
        return status.last_outcome;
    }
    // A rejected command must not change an existing lock's target or arm a
    // new lock for a future context. Only commit the request after resolution.
    status.requested_value = value;
    if (command.action == protocol::CommandAction::SetLock) status.lock_requested = 1;
    failures_[Index(command.feature)] = 0;
    status.availability = protocol::FeatureAvailability::Available;
    status.last_outcome = ApplyValue(status, command.feature == protocol::FeatureId::Hp ? resolved.hp : resolved.lives);
    if (status.last_outcome == protocol::CommandOutcome::Failed) {
        // A failed enable is never left armed. Another explicit command is
        // required to retry, rather than silently turning on later.
        status.lock_requested = 0;
    }
    return status.last_outcome;
}

void PlayerValues::Tick(bool gameplay_active) {
    Resolved resolved{};
    if (!gameplay_active || !Resolve(resolved)) {
        for (auto& status : statuses_) MarkUnavailable(status);
        return;
    }
    const std::array<std::uintptr_t, 2> addresses{resolved.hp, resolved.lives};
    for (std::size_t index = 0; index < statuses_.size(); ++index) {
        auto& status = statuses_[index];
        status.availability = protocol::FeatureAvailability::Available;
        std::int32_t observed = 0;
        if (!ReadValue(addresses[index], observed)) {
            status.availability = protocol::FeatureAvailability::Unavailable;
            status.lock_applied = 0;
            status.error = protocol::FeatureError::MemoryReadFailed;
            if (status.lock_requested != 0) status.apply_state = protocol::FeatureApplyState::Pending;
            continue;
        }
        status.observed_value = observed;
        if (status.lock_requested != 0) {
            if (observed != status.requested_value) {
                if (ApplyValue(status, addresses[index]) == protocol::CommandOutcome::Failed) {
                    if (++failures_[index] >= 3) status.lock_requested = 0;
                } else {
                    failures_[index] = 0;
                }
            } else {
                status.applied_value = observed;
                status.lock_applied = 1;
                status.apply_state = protocol::FeatureApplyState::Applied;
                status.error = protocol::FeatureError::None;
                failures_[index] = 0;
            }
        }
    }
}

void PlayerValues::Reset() {
    failures_ = {};
    for (auto& status : statuses_) {
        status.lock_requested = 0;
        status.lock_applied = 0;
        status.requested_value = 0;
        status.applied_value = 0;
        status.apply_state = protocol::FeatureApplyState::Idle;
        status.error = protocol::FeatureError::None;
        status.last_outcome = protocol::CommandOutcome::Applied;
    }
}

}  // namespace pmw3_trainer::features
