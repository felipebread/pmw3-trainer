#pragma once

#include "protocol/runtime.hpp"

#include <Windows.h>

#include <array>
#include <cstdint>

namespace pmw3_trainer::runtime {

struct QueuedCommand {
    std::uint32_t sequence = 0;
    protocol::FeatureId feature = protocol::FeatureId::RuntimeProbe;
    protocol::CommandAction action = protocol::CommandAction::Probe;
    std::uint32_t reserved = 0;
    std::uint64_t expected_session_id = 0;
    std::uint64_t expected_world_epoch = 0;
    std::uint64_t expires_at_tick = 0;
    std::array<std::uint32_t, 4> payload{};
};

using CommandStage = protocol::CommandStage;
CommandStage StageFor(const QueuedCommand& command);

struct CommandReceipt {
    std::uint32_t sequence = 0;
    protocol::CommandReceiptState state = protocol::CommandReceiptState::Unknown;
    protocol::CommandOutcome outcome = protocol::CommandOutcome::None;
};

struct CommandQueueSnapshot {
    std::uint32_t depth = 0;
    std::uint32_t accepted = 0;
    std::uint32_t rejected = 0;
    std::uint32_t processed = 0;
    std::uint32_t last_sequence = 0;
    protocol::CommandOutcome last_outcome = protocol::CommandOutcome::None;
};

class CommandQueue {
public:
    static constexpr std::size_t kCapacity = 16;

    // Render-side callers pass nonblocking=true; contention returns Busy without
    // waiting or changing queue counters. Endpoint admission keeps the default.
    protocol::CommandOutcome Submit(const QueuedCommand& command, std::uint64_t session_id,
                                    std::uint64_t world_epoch, std::uint64_t now, bool nonblocking = false);
    // Called by the game thread. Both operations are non-blocking and return
    // false when the control thread momentarily owns the queue lock.
    bool TryPop(QueuedCommand& command, CommandStage stage = CommandStage::AfterUpdate);
    bool TryComplete(const QueuedCommand& command, protocol::CommandOutcome outcome);
    // Status readers must not wait behind a game thread that a debugger has
    // frozen while it owns the queue. The caller retains its last coherent
    // snapshot when this bounded read reports contention.
    bool TrySnapshot(CommandQueueSnapshot& snapshot) const;
    CommandReceipt Result(std::uint32_t sequence) const;
#ifdef PMW3_TRAINER_TEST_SEAMS
    void BeginSyntheticWriteForTest();
    void EndSyntheticWriteForTest();
#endif

private:
    bool Seen(std::uint32_t sequence) const;

    mutable SRWLOCK lock_ = SRWLOCK_INIT;
    std::array<QueuedCommand, kCapacity> entries_{};
    std::array<CommandReceipt, 32> recent_{};
    std::size_t head_ = 0;
    std::size_t size_ = 0;
    std::size_t recent_next_ = 0;
    CommandQueueSnapshot counters_{};
};

}  // namespace pmw3_trainer::runtime
