#pragma once

#include "command_queue.hpp"

#include <Windows.h>

#include <array>
#include <cstdint>

namespace pmw3_trainer::features {

struct PlayerValueLayout {
    std::uint32_t stats_root_rva = 0;
    std::uint32_t health_root_offset = 0;
    std::uint32_t health_container_offset = 0;
    std::uint32_t hp_offset = 0;
    std::uint32_t lives_offset = 0;
};

class PlayerValues {
public:
    using StatusArray = std::array<protocol::FeatureStatus, 2>;

    void Configure(std::uint32_t module_base, const PlayerValueLayout& layout);
    protocol::CommandOutcome Execute(const runtime::QueuedCommand& command, bool gameplay_active);
    void Tick(bool gameplay_active);
    void Reset();

    const StatusArray& Statuses() const { return statuses_; }

private:
    struct Resolved {
        std::uintptr_t hp = 0;
        std::uintptr_t lives = 0;
    };

    static std::size_t Index(protocol::FeatureId feature);
    static bool IsValueFeature(protocol::FeatureId feature);
    bool Resolve(Resolved& resolved) const;
    static bool ReadValue(std::uintptr_t address, std::int32_t& value);
    static bool WriteValue(std::uintptr_t address, std::int32_t value);
    protocol::CommandOutcome ApplyValue(protocol::FeatureStatus& status, std::uintptr_t address);
    void MarkUnavailable(protocol::FeatureStatus& status);

    std::uint32_t module_base_ = 0;
    PlayerValueLayout layout_{};
    StatusArray statuses_{};
    // A real write/readback failure is retried at most three times. Loading
    // suspension is separate and does not consume this budget.
    std::array<std::uint32_t, 2> failures_{};
};

}  // namespace pmw3_trainer::features
