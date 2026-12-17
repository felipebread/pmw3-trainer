#pragma once
#include <Windows.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include "protocol/rendering.hpp"

namespace pmw3_trainer::ui {
using protocol::RenderStage;
using protocol::kRenderStageNames;
using protocol::kRenderStageCount;
using RenderProfileMetric = protocol::RenderTimingMetric;
struct RenderProfileSnapshot {
    bool enabled = false, coherent = false;
    std::uint32_t generation = 0, dropped = 0;
    std::uint64_t frequency = 0;
    std::array<RenderProfileMetric,kRenderStageCount> stages{};
};

// Off by default. Configuration/read paths may run on a control thread. The
// render thread never waits for a reader or reset, and disabled timers do not
// query QPC. No graphics state or protocol layout is owned by this profiler.
void EnableRenderProfiling(bool enabled);
bool ResetRenderProfile();
RenderProfileSnapshot ReadRenderProfile();
class RenderProfileTimer {
public:
    explicit RenderProfileTimer(RenderStage stage);
    ~RenderProfileTimer();
    RenderProfileTimer(const RenderProfileTimer&) = delete;
    RenderProfileTimer& operator=(const RenderProfileTimer&) = delete;
private:
    RenderStage stage_;
    std::uint32_t generation_ = 0;
    LARGE_INTEGER start_{};
    bool active_ = false;
};
}
