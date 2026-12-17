#pragma once
#include "runtime.hpp"
#include "multipliers.hpp"
namespace pmw3_trainer::protocol {
// A bounded client-side status wait complements receipt publication. A newer
// command may supersede this one; absence of a match is not permission to retry.
inline bool StatusReflectsCommand(const RuntimeStatus& status,const CommandRequestMessage& request) {
    if (status.session_id != request.expected_session_id) return false;
    if (request.action == CommandAction::ResetAll) {
        if (status.feature_count != kFeatureStatusCount || status.render_diagnostics.enabled) return false;
        for (const auto& row : status.features) {
            if (row.enabled_requested || row.lock_requested) return false;
            if (IsMultiplierFeature(row.feature) && static_cast<std::uint32_t>(row.requested_value) != DefaultMultiplierBits(row.feature)) return false;
        }
        return true;
    }
    if (request.action == CommandAction::SetRendererDiagnostics) return status.render_diagnostics.enabled == request.payload[0];
    if (request.action == CommandAction::SetMultiplierDiagnostics) return status.multiplier_diagnostics.enabled == request.payload[0];
    for (const auto& row : status.features) if (row.feature == request.feature) {
        if (row.last_sequence != request.command_sequence || row.last_outcome != CommandOutcome::Applied) return false;
        switch (request.action) {
        case CommandAction::SetEnabled: return row.enabled_requested == request.payload[0];
        case CommandAction::SetLock: return row.lock_requested && static_cast<std::uint32_t>(row.requested_value) == request.payload[0];
        case CommandAction::ClearLock: return !row.lock_requested && !row.lock_applied;
        case CommandAction::SetValue: case CommandAction::SetMultiplier: case CommandAction::Invoke:
            return static_cast<std::uint32_t>(row.applied_value) == request.payload[0];
        default: return true;
        }
    }
    return false;
}
}
