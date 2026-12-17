#pragma once
#include <array>
#include <cstdint>
#include <iterator>
namespace pmw3_trainer::protocol {
enum class RenderStage : std::uint32_t { Frame, Capture, Initialize, UiBuild, Backend, Restore, Count };
inline constexpr const char* kRenderStageNames[]{"frame","outer_capture","initialize","resources_ui_build","backend_inclusive","outer_restore"};
inline constexpr std::size_t kRenderStageCount = static_cast<std::size_t>(RenderStage::Count);
static_assert(std::size(kRenderStageNames) == kRenderStageCount);
struct RenderTimingMetric { std::uint64_t samples = 0, total_ticks = 0, maximum_ticks = 0; };
struct RenderDiagnostics {
    std::uint32_t enabled = 0, coherent = 0, generation = 0, dropped = 0;
    std::uint64_t frequency = 0;
    std::array<RenderTimingMetric,kRenderStageCount> stages{};
};
static_assert(sizeof(RenderDiagnostics) == 168);
}
