#pragma once
#include "protocol/runtime.hpp"
#include <array>

namespace pmw3_trainer::ui {
struct FeatureSnapshot {
    std::uint64_t session = 0, epoch = 0;
    std::array<protocol::FeatureStatus,protocol::kFeatureStatusCount> features{};
};
// Configured before renderer activation; all callbacks must be bounded and must
// not execute feature work or native game methods on the render thread.
struct FeatureSource {
    void* context = nullptr;
    bool (*read)(void*,FeatureSnapshot&) = nullptr;
    protocol::CommandOutcome (*submit)(void*,const protocol::CommandRequestMessage&,std::uint64_t) = nullptr;
    protocol::CommandResultReplyMessage (*receipt)(void*,std::uint32_t) = nullptr;
};
struct FeatureControl {
    protocol::FeatureId feature{};
    protocol::ControlKind kind = protocol::ControlKind::Probe;
    char edit[48]{};
    bool dirty = false, pending = false;
    std::uint32_t selection = 0, sequence = 0;
    std::uint64_t deadline = 0;
    protocol::CommandOutcome result = protocol::CommandOutcome::None;
    protocol::FeatureStatus snapshot_seen{};
    bool has_snapshot = false;
};
class FeatureControls {
public:
    void Bind(FeatureSource source);
    void Refresh(std::uint64_t now);
    bool Connected() const { return connected_; }
    const protocol::FeatureStatus* Status(protocol::FeatureId feature) const;
    FeatureControl& Control(protocol::FeatureId feature);
    FeatureControl& Control(protocol::FeatureId feature,protocol::ControlKind kind);
    bool Allowed(protocol::FeatureId feature,protocol::CommandAction action) const;
    bool Send(protocol::FeatureId feature,protocol::CommandAction action,std::uint32_t payload,std::uint64_t now);
    bool Apply(protocol::FeatureId feature,protocol::ControlKind kind,std::uint64_t now);
    const char* Message() const { return message_; }
private:
    FeatureSource source_{};
    FeatureSnapshot snapshot_{};
    bool connected_ = false;
    std::uint32_t next_sequence_ = 0;
    std::array<FeatureControl,protocol::kFeatureControlCount> controls_{};
    char message_[160] = "Waiting for runtime";
    void Report(protocol::FeatureId feature,protocol::CommandOutcome outcome);
};
const char* OutcomeText(protocol::CommandOutcome outcome);
const char* FeatureErrorText(protocol::FeatureError error);
bool FailureMarker(protocol::CommandOutcome outcome);
}
