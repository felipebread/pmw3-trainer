#include "render_profile.hpp"
#include <algorithm>

namespace pmw3_trainer::ui {
namespace {
volatile LONG enabled = 0, generation = 0, dropped = 0;
SRWLOCK profile_lock = SRWLOCK_INIT;
std::array<RenderProfileMetric,kRenderStageCount> metrics{};
void Record(RenderStage stage,std::uint32_t timer_generation,std::uint64_t ticks) {
    if (timer_generation != static_cast<std::uint32_t>(InterlockedCompareExchange(&generation,0,0))) return;
    if (!TryAcquireSRWLockExclusive(&profile_lock)) { InterlockedIncrement(&dropped); return; }
    if (timer_generation == static_cast<std::uint32_t>(InterlockedCompareExchange(&generation,0,0))) {
        auto& metric = metrics[static_cast<std::size_t>(stage)];
        ++metric.samples; metric.total_ticks += ticks; metric.maximum_ticks = std::max(metric.maximum_ticks,ticks);
    }
    ReleaseSRWLockExclusive(&profile_lock);
}
}
void EnableRenderProfiling(bool value) { InterlockedExchange(&enabled,value ? 1 : 0); }
bool ResetRenderProfile() {
    if (!TryAcquireSRWLockExclusive(&profile_lock)) return false;
    InterlockedIncrement(&generation); metrics = {}; InterlockedExchange(&dropped,0);
    ReleaseSRWLockExclusive(&profile_lock); return true;
}
RenderProfileSnapshot ReadRenderProfile() {
    // Each reader retains its own coherent fallback; it never shares a mutable
    // cache with the render thread or waits behind a frozen writer.
    thread_local RenderProfileSnapshot last{};
    RenderProfileSnapshot copy = last; copy.coherent = false;
    if (TryAcquireSRWLockShared(&profile_lock)) {
        copy.stages = metrics;
        copy.generation = static_cast<std::uint32_t>(InterlockedCompareExchange(&generation,0,0));
        copy.coherent = true;
        ReleaseSRWLockShared(&profile_lock);
    }
    copy.enabled = InterlockedCompareExchange(&enabled,0,0) != 0;
    copy.dropped = static_cast<std::uint32_t>(InterlockedCompareExchange(&dropped,0,0));
    LARGE_INTEGER frequency{}; QueryPerformanceFrequency(&frequency); copy.frequency = static_cast<std::uint64_t>(frequency.QuadPart);
    if (copy.coherent) last = copy;
    return copy;
}
RenderProfileTimer::RenderProfileTimer(RenderStage stage) : stage_(stage) {
    active_ = static_cast<std::size_t>(stage) < kRenderStageCount && InterlockedCompareExchange(&enabled,0,0) != 0;
    if (!active_) return;
    generation_ = static_cast<std::uint32_t>(InterlockedCompareExchange(&generation,0,0));
    QueryPerformanceCounter(&start_);
}
RenderProfileTimer::~RenderProfileTimer() {
    if (!active_) return;
    LARGE_INTEGER end{}; QueryPerformanceCounter(&end);
    if (end.QuadPart >= start_.QuadPart) Record(stage_,generation_,static_cast<std::uint64_t>(end.QuadPart-start_.QuadPart));
}
}
