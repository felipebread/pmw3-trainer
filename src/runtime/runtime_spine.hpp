#pragma once

#include "command_queue.hpp"
#include "player_values.hpp"
#include "conditional_behaviors.hpp"
#include "multipliers.hpp"
#include "abilities.hpp"
#include "engine_commands.hpp"
#include "feature_modules.hpp"

#include <Windows.h>

#include <cstdint>
#include <array>

namespace pmw3_trainer::runtime {

struct GameLayout {
    std::uint32_t game_singleton_rva = 0;
    std::uint32_t player_root_rva = 0;
    std::uint32_t player_pointer_offset = 0;
    std::uint32_t game_state_offset = 0;
    std::uint32_t level_index_offset = 0;
    std::uint32_t active_world_offset = 0;
    std::uint32_t gameplay_state = 0;
    features::PlayerValueLayout player_values{};
    std::uint32_t bounce_flag_rva = 0;
    features::EngineCommandLayout engine_commands{};
};

struct SpineSnapshot {
    std::uint32_t game_dispatch_calls = 0;
    std::uint32_t player_dispatch_calls = 0;
    std::uint32_t game_native_calls = 0;
    std::uint32_t player_native_calls = 0;
    std::uint32_t game_state = 0;
    std::uint32_t current_level_index = 0;
    std::uint32_t gameplay_active = 0;
    std::uint32_t player_available = 0;
    std::uint64_t session_id = 0;
    std::uint64_t world_epoch = 0;
    CommandQueueSnapshot commands{};
    std::array<protocol::FeatureStatus, protocol::kFeatureStatusCount> features{};
};

class RuntimeSpine {
public:
    void Configure(std::uint32_t module_base, std::uint64_t session_id, const GameLayout& layout,
        const std::array<std::uint32_t, protocol::kFeatureStatusCount>* multiplier_settings = nullptr);
    protocol::CommandOutcome Submit(const protocol::CommandRequestMessage& request, std::uint64_t now,bool nonblocking = false);
    CommandReceipt CommandResult(std::uint32_t sequence) const { return commands_.Result(sequence); }

    void BeforeGameUpdate(void* game);
    void AfterGameUpdate(void* game);
    void BeforePlayerUpdate(void* player);
    void AfterPlayerUpdate();

    SpineSnapshot Snapshot() const;

    // Pure state transition seam used by synthetic tests. The live path
    // reaches the same routine through safe in-process reads.
    void ObserveSynthetic(bool gameplay, std::uint32_t game_state,
                          std::uint32_t level_index, std::uint32_t world);

#ifdef PMW3_TRAINER_TEST_SEAMS
    void BeginSyntheticWriteForTest();
    void EndSyntheticWriteForTest();
    void BeginSyntheticQueueWriteForTest();
    void EndSyntheticQueueWriteForTest();
    void SetBeforeReceiptsForTest(void (*callback)(RuntimeSpine&)) { before_receipts_for_test_ = callback; }
    void SetBeforeCacheForTest(void (*callback)()) { before_cache_for_test_ = callback; }
#endif

private:
    struct StableState {
        std::uint32_t game_state = 0;
        std::uint32_t current_level_index = 0;
        std::uint32_t gameplay_active = 0;
        std::uint64_t session_id = 0;
        std::uint64_t world_epoch = 0;
        std::array<protocol::FeatureStatus, protocol::kFeatureStatusCount> features{};
    };

    void ObserveGame(void* game, bool publish = true);
    void Observe(bool gameplay, std::uint32_t game_state,
                 std::uint32_t level_index, std::uint32_t world, bool publish = true);
    void ProcessCommands(CommandStage stage, void* game = nullptr, void* player = nullptr);
    std::array<protocol::FeatureStatus, protocol::kFeatureStatusCount> FeatureStatuses() const;
    static bool Read32(const void* address, std::uint32_t& value);
    bool OnGameThread(bool bind);
    void PublishCompletions();

    // The bound game thread is the only writer (Game/Player Update). Endpoint readers use this sequence as a
    // seqlock, so the game thread never waits on a control-thread lock.
    volatile LONG state_sequence_ = 0;
    volatile LONG game_thread_id_ = 0;
    // Only control-side readers touch this cache. Try-locking it gives a
    // bounded fallback when a debugger freezes Game Update mid-publication.
    mutable SRWLOCK snapshot_cache_lock_ = SRWLOCK_INIT;
    mutable StableState snapshot_cache_{};
    mutable std::uint32_t snapshot_cache_sequence_ = 0;
    mutable CommandQueueSnapshot command_snapshot_cache_{};
    std::uint32_t module_base_ = 0;
    GameLayout layout_{};
    std::uint64_t session_id_ = 0;
    std::uint64_t world_epoch_ = 0;
    bool observed_ = false;
    bool gameplay_ = false;
    std::uint32_t game_state_ = 0;
    std::uint32_t level_index_ = 0;
    std::uint32_t active_world_ = 0;
    volatile LONG player_available_ = 0;
    volatile LONG game_dispatch_calls_ = 0;
    volatile LONG player_dispatch_calls_ = 0;
    volatile LONG game_native_calls_ = 0;
    volatile LONG player_native_calls_ = 0;
    CommandQueue commands_{};
    features::PlayerValues player_values_{};
    features::ConditionalBehaviors conditional_behaviors_{};
    features::Multipliers multipliers_{};
    features::Abilities abilities_{};
    features::EngineCommands engine_commands_{};
    std::vector<FeatureModuleEntry> modules_;
    bool command_dispatch_active_ = false;
    struct PendingCompletion { QueuedCommand command; protocol::CommandOutcome outcome; };
    std::array<PendingCompletion,CommandQueue::kCapacity+1> completions_{};
    std::size_t completion_count_ = 0;
#ifdef PMW3_TRAINER_TEST_SEAMS
    void (*before_receipts_for_test_)(RuntimeSpine&) = nullptr;
    void (*before_cache_for_test_)() = nullptr;
#endif
};

}  // namespace pmw3_trainer::runtime
