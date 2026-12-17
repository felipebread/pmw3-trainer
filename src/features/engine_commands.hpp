#pragma once

#include "command_queue.hpp"
#include "protocol/engine_commands.hpp"

#include <array>
#include <cstdint>

namespace pmw3_trainer::features {

#ifdef PMW3_TRAINER_TEST_SEAMS
bool InvokeNativeForTest(std::uint32_t entry, std::uint32_t object, std::uint32_t argument,
                         bool preserve_control_word) noexcept;
#endif

struct EngineContextLayout {
    std::uint32_t game_singleton_rva = 0, player_root_rva = 0, player_pointer_offset = 0;
    std::uint32_t game_state_offset = 0, level_index_offset = 0, active_world_offset = 0, gameplay_state = 0;
};

struct EngineCommandLayout {
    std::uint32_t activate_power_up_rva = 0, set_level_index_rva = 0, level_table_rva = 0;
    std::uint32_t player_ready_offset = 0, power_up_id_offset = 0;
    std::uint32_t frontend_world_offset = 0, world_ready_offset = 0, frontend_state = 0;
};

// Only called by the shared dispatchers on the game thread. No native calls
// occur in Submit, the endpoint, status readers or remote bootstrap threads.
class EngineCommands {
public:
    void Configure(std::uint32_t base, const EngineContextLayout& context, const EngineCommandLayout& layout);
    protocol::CommandOutcome Execute(const runtime::QueuedCommand& command, void* game, void* player,
                                    std::uint64_t now);
    void Tick(void* game, std::uint64_t now);
    bool MatchesPlayer(void* dispatched_player) const;
    void Reset(std::uint32_t sequence);
    bool Completion(runtime::QueuedCommand& command, protocol::CommandOutcome& outcome) const;
    void AcknowledgeCompletion() { completion_ready_ = false; }
    const std::array<protocol::FeatureStatus, 2>& Statuses() const { return statuses_; }

private:
    struct Context { std::uint32_t game = 0, state = 0, index = 0, world = 0; };
    bool ReadContext(Context& context, void* dispatched_game = nullptr) const;
    bool ResolvePlayer(void* dispatched_player, std::uint32_t& player, bool require_ready = true) const;
    bool ResolveLevel(std::uint32_t id, std::uint32_t& index) const;
    void Finish(protocol::CommandOutcome outcome, protocol::FeatureError error);
    static protocol::FeatureStatus Idle(protocol::FeatureId feature);
    std::uint32_t base_ = 0;
    EngineContextLayout context_{};
    EngineCommandLayout layout_{};
    std::array<protocol::FeatureStatus, 2> statuses_{};
    runtime::QueuedCommand transition_command_{};
    std::uint32_t owner_ = 0, expected_index_ = 0;
    std::uint64_t deadline_ = 0;
    bool transition_active_ = false, seen_transition_ = false, completion_ready_ = false;
    // A timed-out or faulted request cannot be retried until native loading
    // reaches a known terminal state. Its effects may still be in progress.
    bool transition_uncertain_ = false;
    bool power_up_faulted_ = false;
    protocol::CommandOutcome completion_outcome_ = protocol::CommandOutcome::None;
};

}  // namespace pmw3_trainer::features
