#include "feature_controls.hpp"
#include "protocol/multipliers.hpp"
#include "protocol/engine_commands.hpp"
#include <charconv>
#include <cstring>
#include <cstdio>
#include <stdexcept>
#include <system_error>

namespace pmw3_trainer::ui {
using namespace protocol;
bool FailureMarker(CommandOutcome outcome) { return outcome == CommandOutcome::Invalid || outcome == CommandOutcome::Failed || outcome == CommandOutcome::Unconfirmed; }
const char* OutcomeText(CommandOutcome outcome) {
    switch (outcome) {
    case CommandOutcome::None: return "Ready";
    case CommandOutcome::Accepted: return "Pending";
    case CommandOutcome::Applied: return "Applied";
    case CommandOutcome::Invalid: return "Invalid value";
    case CommandOutcome::Unsupported: return "Unsupported";
    case CommandOutcome::Duplicate: return "Duplicate; check current state";
    case CommandOutcome::StaleSession: return "Session changed; try again";
    case CommandOutcome::StaleWorld: return "World changed; try again";
    case CommandOutcome::Expired: return "Expired before application";
    case CommandOutcome::Busy: return "Busy; try again";
    case CommandOutcome::Unavailable: return "Unavailable in current context";
    case CommandOutcome::Failed: return "Failed; check feature details";
    case CommandOutcome::Unconfirmed: return "Unconfirmed; check state before retrying";
    }
    return "Unknown result";
}
const char* FeatureErrorText(FeatureError error) {
    switch (error) {
    case FeatureError::None: return "None";
    case FeatureError::InvalidValue: return "Invalid value";
    case FeatureError::ContextUnavailable: return "Unavailable in current context";
    case FeatureError::MemoryReadFailed: return "Could not read current value";
    case FeatureError::MemoryWriteFailed: return "Could not write value";
    case FeatureError::ReadbackMismatch: return "Value did not match after writing";
    case FeatureError::NativeCallFailed: return "Native activation failed; restart the game";
    case FeatureError::LevelTableMismatch: return "Level table could not be verified";
    case FeatureError::TransitionInterrupted: return "Level transition interrupted";
    case FeatureError::TransitionUnconfirmed: return "Level arrival unconfirmed";
    }
    return "Unknown error";
}
void FeatureControls::Bind(FeatureSource source) {
    source_ = source; snapshot_ = {}; controls_ = {}; connected_ = false;
    // Independent command identities; collisions with CLI requests are rejected
    // by the shared queue and are never retried automatically.
    LARGE_INTEGER counter{}; QueryPerformanceCounter(&counter);
    next_sequence_ = static_cast<std::uint32_t>(counter.QuadPart)^GetCurrentThreadId();
    strcpy_s(message_,"Waiting for runtime");
}
const FeatureStatus* FeatureControls::Status(FeatureId feature) const {
    if (connected_) for (const auto& item : snapshot_.features) if (item.feature == feature) return &item;
    return nullptr;
}
FeatureControl& FeatureControls::Control(FeatureId feature) {
    return Control(feature,DefaultControl(feature));
}
FeatureControl& FeatureControls::Control(FeatureId feature,ControlKind kind) {
    for (auto& item : controls_) if (item.feature == feature && item.kind == kind) return item;
    for (auto& item : controls_) if (static_cast<unsigned>(item.feature) == 0) {
        item.feature = feature; item.kind = kind;
        const auto* descriptor = FindFeature(feature);
        item.selection = descriptor && descriptor->value == ValueKind::Level ? 2u : 0u; return item;
    }
    throw std::length_error("Feature UI control capacity exceeded");
}
void FeatureControls::Report(FeatureId feature,CommandOutcome outcome) {
    const char* name = FeatureName(feature);
    const char* text = feature == FeatureId::ChangeLevel && outcome == CommandOutcome::Applied ? "Loaded" : OutcomeText(outcome);
    std::snprintf(message_,sizeof(message_),"%s: %s",name,text);
}
void FeatureControls::Refresh(std::uint64_t now) {
    FeatureSnapshot next{};
    connected_ = source_.read && source_.submit && source_.receipt && source_.read(source_.context,next) && next.session != 0;
    if (!connected_) { strcpy_s(message_,"Waiting for runtime"); return; }
    if (next.session != snapshot_.session) { controls_ = {}; strcpy_s(message_,"Ready"); }
    snapshot_ = next;
    for (auto& control : controls_) {
        bool completed = false;
        if (control.pending) {
            const auto receipt = source_.receipt(source_.context,control.sequence);
            if (receipt.command_sequence == control.sequence && receipt.state == CommandReceiptState::Complete) {
                // The first read preceded receipt lookup. Fetch again after
                // completion so this frame cannot release a draft into old state.
                FeatureSnapshot published{};
                if (!source_.read(source_.context,published) || published.session != snapshot_.session) return;
                snapshot_ = published;
                if (control.feature != FeatureId::RuntimeControl && !Status(control.feature)) continue;
                control.pending = false; control.result = receipt.outcome; Report(control.feature,control.result);
                completed = true;
                if (control.result == CommandOutcome::Applied) {
                    if (control.kind == ControlKind::Value || control.kind == ControlKind::Multiplier) control.dirty = false;
                    if (control.feature == FeatureId::RuntimeControl) for (auto& item : controls_) item.dirty = false;
                }
            } else if (now >= control.deadline || (receipt.command_sequence == control.sequence && receipt.state == CommandReceiptState::Unknown)) {
                control.pending = false; control.result = CommandOutcome::Unconfirmed; Report(control.feature,control.result);
            }
        }
        const auto* status = Status(control.feature);
        if (status) {
            if (!completed && !control.pending && control.has_snapshot && FailureMarker(control.result) &&
                std::memcmp(&control.snapshot_seen,status,sizeof(*status)) != 0) control.result = CommandOutcome::None;
            control.snapshot_seen = *status; control.has_snapshot = true;
        }
        if (status && !control.dirty && !control.pending) {
            if (control.kind == ControlKind::Multiplier) std::snprintf(control.edit,sizeof(control.edit),"%.6g",MultiplierFloat(static_cast<std::uint32_t>(status->requested_value)));
            else if (control.kind == ControlKind::Value) {
                if (status->availability == FeatureAvailability::Available) std::snprintf(control.edit,sizeof(control.edit),"%d",status->observed_value);
                else control.edit[0] = '\0';
            }
        }
    }
}
bool FeatureControls::Allowed(FeatureId feature,CommandAction action) const {
    const auto* spec = FindAction(feature,action);
    if (!connected_ || !spec) return false;
    for (const auto& item : controls_) if (item.pending && ((item.feature == feature && item.kind == spec->control) || item.kind == ControlKind::Reset)) return false;
    if (feature == FeatureId::RuntimeControl) return action == CommandAction::ResetAll;
    const auto* status = Status(feature);
    if (!status) return false;
    if (action == CommandAction::SetMultiplier) return true; // Configuration is allowed outside gameplay.
    if (IsEngineCommand(feature) && status->apply_state == FeatureApplyState::Pending) return false;
    if ((action == CommandAction::ClearLock && status->lock_requested) || (action == CommandAction::SetEnabled && status->enabled_requested)) return true;
    return status->availability == FeatureAvailability::Available;
}
bool FeatureControls::Send(FeatureId feature,CommandAction action,std::uint32_t payload,std::uint64_t now) {
    const auto* spec = FindAction(feature,action);
    if (!spec) return false;
    auto& control = Control(feature,spec->control);
    if (!Allowed(feature,action)) return false;
    if (++next_sequence_ == 0) ++next_sequence_;
    CommandRequestMessage request{};
    request.header = {sizeof(request),kVersion,MessageType::CommandRequest,next_sequence_};
    request.command_sequence = next_sequence_; request.feature = feature; request.action = action;
    request.expected_session_id = snapshot_.session; request.expected_world_epoch = snapshot_.epoch;
    request.expires_at_tick = now+kCliCommandLifetimeMs; SetCommandPayload(request,payload);
    control.sequence = next_sequence_; control.result = source_.submit(source_.context,request,now);
    control.pending = control.result == CommandOutcome::Accepted;
    control.deadline = request.expires_at_tick+kCliCommandReceiptGraceMs+(feature == FeatureId::ChangeLevel ? kLevelTransitionTimeoutMs : 0);
    Report(feature,control.result);
    return control.pending;
}
bool FeatureControls::Apply(FeatureId feature,ControlKind kind,std::uint64_t now) {
    const auto* spec = FindControl(feature,kind);
    if (!spec) return false;
    auto& control = Control(feature,kind);
    const auto& edit = Control(feature,kind == ControlKind::Lock ? ControlKind::Value : kind);
    std::uint32_t payload = 0;
    const bool valid = ParsePayload(spec->payload,edit.edit,payload);
    if (!valid) { control.result = CommandOutcome::Invalid; Report(feature,control.result); return false; }
    return Send(feature,spec->action,payload,now);
}
}
