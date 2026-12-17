#include "runtime_spine.hpp"
#include "multiplier_hooks.hpp"
#include "../ui/render_profile.hpp"

#include <cstring>
#include <stdexcept>

namespace pmw3_trainer::runtime {

void RuntimeSpine::Configure(std::uint32_t module_base, std::uint64_t session_id, const GameLayout& layout,
    const std::array<std::uint32_t, protocol::kFeatureStatusCount>* multiplier_settings) {
    InterlockedIncrement(&state_sequence_);
    MemoryBarrier();
    module_base_ = module_base;
    layout_ = layout;
    session_id_ = session_id;
    world_epoch_ = 0;
    observed_ = false;
    gameplay_ = false;
    game_state_ = 0;
    level_index_ = 0;
    active_world_ = 0;
    modules_ = MakeFeatureModules(player_values_,conditional_behaviors_,multipliers_,abilities_,engine_commands_);
    for (const auto& module : modules_) module.configure(module.instance,module_base,layout);
    if (multiplier_settings) multipliers_.RestoreSettings(*multiplier_settings);
    if (!ValidModuleRegistration(modules_)) throw std::logic_error("Feature module registration must cover each status exactly once");
    command_dispatch_active_ = false;
    InterlockedExchange(&game_thread_id_, 0);
    snapshot_cache_ = StableState{0, 0, 0, session_id, 0, FeatureStatuses()};
    snapshot_cache_sequence_ = static_cast<std::uint32_t>(InterlockedCompareExchange(&state_sequence_,0,0))+1;
    command_snapshot_cache_ = {};
    InterlockedExchange(&player_available_, 0);
    completion_count_ = 0;
    MemoryBarrier();
    InterlockedIncrement(&state_sequence_);
}

protocol::CommandOutcome RuntimeSpine::Submit(const protocol::CommandRequestMessage& request, std::uint64_t now,bool nonblocking) {
    const SpineSnapshot snapshot = Snapshot();
    QueuedCommand command{};
    command.sequence = request.command_sequence;
    command.feature = request.feature;
    command.action = request.action;
    command.reserved = request.reserved;
    command.expected_session_id = request.expected_session_id;
    command.expected_world_epoch = request.expected_world_epoch;
    command.expires_at_tick = request.expires_at_tick;
    std::memcpy(command.payload.data(), request.payload, sizeof(request.payload));
    return commands_.Submit(command, snapshot.session_id, snapshot.world_epoch, now,nonblocking);
}

bool RuntimeSpine::Read32(const void* address, std::uint32_t& value) {
    SIZE_T read = 0;
    return address != nullptr && ReadProcessMemory(GetCurrentProcess(), address, &value, sizeof(value), &read) &&
           read == sizeof(value);
}

void RuntimeSpine::Observe(bool gameplay, std::uint32_t game_state,
                           std::uint32_t level_index, std::uint32_t world, bool publish) {
    if (publish) InterlockedIncrement(&state_sequence_);
    MemoryBarrier();
    // Epochs name gameplay-world residencies. Menu-to-menu changes and leaving
    // gameplay do not create a new residency; entering/re-entering does, as
    // does changing the live level/world while remaining in gameplay.
    if (gameplay && (!observed_ || !gameplay_ || level_index_ != level_index || active_world_ != world)) {
        ++world_epoch_;
    }
    observed_ = true;
    gameplay_ = gameplay;
    game_state_ = game_state;
    level_index_ = level_index;
    active_world_ = world;
    if (!gameplay) InterlockedExchange(&player_available_, 0);
    MemoryBarrier();
    if (publish) InterlockedIncrement(&state_sequence_);
}

void RuntimeSpine::ObserveSynthetic(bool gameplay, std::uint32_t game_state,
                                    std::uint32_t level_index, std::uint32_t world) {
    Observe(gameplay, game_state, level_index, world);
}

#ifdef PMW3_TRAINER_TEST_SEAMS
void RuntimeSpine::BeginSyntheticWriteForTest() {
    const LONG sequence = InterlockedCompareExchange(&state_sequence_, 0, 0);
    if ((sequence & 1) == 0) InterlockedIncrement(&state_sequence_);
}

void RuntimeSpine::EndSyntheticWriteForTest() {
    const LONG sequence = InterlockedCompareExchange(&state_sequence_, 0, 0);
    if ((sequence & 1) != 0) InterlockedIncrement(&state_sequence_);
}

void RuntimeSpine::BeginSyntheticQueueWriteForTest() { commands_.BeginSyntheticWriteForTest(); }
void RuntimeSpine::EndSyntheticQueueWriteForTest() { commands_.EndSyntheticWriteForTest(); }
#endif

void RuntimeSpine::ObserveGame(void* game, bool publish) {
    if (game == nullptr) return;
    const GameLayout layout = layout_;
    std::uint32_t state = 0, level = 0, world = 0;
    const auto address = reinterpret_cast<std::uintptr_t>(game);
    if (!Read32(reinterpret_cast<const void*>(address + layout.game_state_offset), state) ||
        !Read32(reinterpret_cast<const void*>(address + layout.level_index_offset), level) ||
        !Read32(reinterpret_cast<const void*>(address + layout.active_world_offset), world)) {
        return;
    }
    Observe(state == layout.gameplay_state && world != 0, state, level, world, publish);
}

void RuntimeSpine::ProcessCommands(CommandStage stage, void* game, void* player) {
    if (command_dispatch_active_) return;
    command_dispatch_active_ = true;
    struct DispatchExit { bool& active; ~DispatchExit() { active = false; } } dispatch_exit{command_dispatch_active_};
    InterlockedIncrement(&state_sequence_);
    MemoryBarrier();
    FeatureFrame frame{stage,gameplay_,game,player,GetTickCount64()};
    // Values are maintained after execution, matching the original write/lock order.
    for (const auto& module : modules_) if (module.id != protocol::FeatureModule::Values) module.tick(module.instance,frame);
    for (const auto& module : modules_) {
        QueuedCommand transition{}; protocol::CommandOutcome outcome{};
        if (module.completion && completion_count_ < completions_.size() && module.completion(module.instance,transition,outcome)) {
            completions_[completion_count_++] = {transition,outcome}; module.acknowledge(module.instance);
        }
    }
    QueuedCommand command{};
    // Leave room for an asynchronous completion. Undelivered receipts stay in
    // this bounded array, rather than being published while the state is odd.
    while (completion_count_ < completions_.size() && commands_.TryPop(command,stage)) {
        auto outcome = protocol::CommandOutcome::Applied;
        if (command.expected_session_id != session_id_) outcome = protocol::CommandOutcome::StaleSession;
        else if (command.expected_world_epoch != world_epoch_) outcome = protocol::CommandOutcome::StaleWorld;
        else if (command.expires_at_tick <= GetTickCount64()) outcome = protocol::CommandOutcome::Expired;
        else if (command.feature == protocol::FeatureId::RuntimeProbe) {}
        else if (command.feature == protocol::FeatureId::RuntimeControl) {
            if (command.action == protocol::CommandAction::SetMultiplierDiagnostics) hooks::SetMultiplierDiagnostics(command.payload[0] != 0);
            else if (command.action == protocol::CommandAction::SetRendererDiagnostics) {
                if (command.payload[0] && !ui::ResetRenderProfile()) outcome = protocol::CommandOutcome::Busy;
                else ui::EnableRenderProfiling(command.payload[0] != 0);
            } else {
                ui::EnableRenderProfiling(false);
                for (const auto& module : modules_) {
                    const auto result = module.reset(module.instance,command.sequence,frame);
                    module.tick(module.instance,frame);
                    if (result != protocol::CommandOutcome::Applied) outcome = result;
                }
            }
        } else {
            const auto* feature = protocol::FindFeature(command.feature);
            outcome = protocol::CommandOutcome::Unsupported;
            if (feature) for (const auto& module : modules_) if (module.id == feature->module) {
                outcome = module.execute(module.instance,command,frame); break;
            }
            if (outcome == protocol::CommandOutcome::Accepted) {
                if (feature && feature->value == protocol::ValueKind::Level) {
                    ObserveGame(game,false); frame.gameplay = gameplay_;
                    for (const auto& module : modules_) if (module.id != feature->module && module.id != protocol::FeatureModule::Values)
                        module.tick(module.instance,frame);
                }
                continue; // The module owns asynchronous completion until arrival.
            }
        }
        completions_[completion_count_++] = {command,outcome};
    }
    for (const auto& module : modules_) if (module.id == protocol::FeatureModule::Values) module.tick(module.instance,frame);
    MemoryBarrier(); InterlockedIncrement(&state_sequence_);
#ifdef PMW3_TRAINER_TEST_SEAMS
    if (before_receipts_for_test_) before_receipts_for_test_(*this);
#endif
    PublishCompletions();
}

void RuntimeSpine::PublishCompletions() {
    if (!completion_count_) return;
    // A reader may hit a later open seqlock after seeing a receipt. Publish the
    // completed state to the bounded fallback cache BEFORE any receipt too.
    if (!TryAcquireSRWLockExclusive(&snapshot_cache_lock_)) return;
    snapshot_cache_ = {game_state_,level_index_,gameplay_ ? 1u : 0u,session_id_,world_epoch_,FeatureStatuses()};
    snapshot_cache_sequence_ = static_cast<std::uint32_t>(InterlockedCompareExchange(&state_sequence_,0,0));
    commands_.TrySnapshot(command_snapshot_cache_);
    ReleaseSRWLockExclusive(&snapshot_cache_lock_);
    std::size_t remaining = 0;
    for (std::size_t i=0;i<completion_count_;++i) {
        const auto& completion = completions_[i];
        if (!commands_.TryComplete(completion.command,completion.outcome)) completions_[remaining++] = completion;
    }
    completion_count_ = remaining;
}

std::array<protocol::FeatureStatus,protocol::kFeatureStatusCount> RuntimeSpine::FeatureStatuses() const {
    std::array<protocol::FeatureStatus,protocol::kFeatureStatusCount> result{};
    for (const auto& module : modules_) {
        const auto rows = module.statuses(module.instance);
        for (std::size_t i=0;i<rows.size;++i) {
            const auto index = protocol::StatusIndex(rows.data[i].feature);
            if (index < result.size()) result[index] = rows.data[i];
        }
    }
    return result;
}

void RuntimeSpine::BeforeGameUpdate(void* game) {
    InterlockedIncrement(&game_dispatch_calls_);
    if (!OnGameThread(true)) return;
    if (command_dispatch_active_) return;
    ObserveGame(game);
    ProcessCommands(CommandStage::BeforeUpdate, game);
}

void RuntimeSpine::AfterGameUpdate(void* game) {
    InterlockedIncrement(&game_native_calls_);
    if (!OnGameThread(true)) return;
    if (command_dispatch_active_) return;
    ObserveGame(game);
    ProcessCommands(CommandStage::AfterUpdate, game);
}

void RuntimeSpine::BeforePlayerUpdate(void* player) {
    InterlockedIncrement(&player_dispatch_calls_);
    if (!OnGameThread(false)) return;
    if (command_dispatch_active_) return;
    // A world/level can change inside native Game Update, before its player
    // callbacks. Refresh residency here so an old-world command cannot run on
    // a newly created player before AfterGameUpdate observes that transition.
    std::uint32_t game = 0;
    if (layout_.game_singleton_rva != 0 && layout_.game_singleton_rva <= UINT32_MAX - module_base_ &&
        Read32(reinterpret_cast<void*>(module_base_ + layout_.game_singleton_rva), game) && game != 0) {
        ObserveGame(reinterpret_cast<void*>(game));
    }
    const bool current_player = engine_commands_.MatchesPlayer(player);
    InterlockedExchange(&player_available_, current_player ? 1 : 0);
    // An unrelated object must not consume the current player's FIFO request.
    // Expired heads can still be retired at either Game Update boundary.
    if (current_player) ProcessCommands(CommandStage::PlayerUpdate, nullptr, player);
}

void RuntimeSpine::AfterPlayerUpdate() { InterlockedIncrement(&player_native_calls_); }

bool RuntimeSpine::OnGameThread(bool bind) {
    const auto current = static_cast<LONG>(GetCurrentThreadId());
    if (bind) InterlockedCompareExchange(&game_thread_id_, current, 0);
    return InterlockedCompareExchange(&game_thread_id_, 0, 0) == current;
}

SpineSnapshot RuntimeSpine::Snapshot() const {
    constexpr std::uint32_t kSnapshotAttempts = 64;
    SpineSnapshot snapshot{};
    snapshot.game_dispatch_calls = static_cast<std::uint32_t>(InterlockedCompareExchange(
        const_cast<volatile LONG*>(&game_dispatch_calls_), 0, 0));
    snapshot.player_dispatch_calls = static_cast<std::uint32_t>(InterlockedCompareExchange(
        const_cast<volatile LONG*>(&player_dispatch_calls_), 0, 0));
    snapshot.game_native_calls = static_cast<std::uint32_t>(InterlockedCompareExchange(
        const_cast<volatile LONG*>(&game_native_calls_), 0, 0));
    snapshot.player_native_calls = static_cast<std::uint32_t>(InterlockedCompareExchange(
        const_cast<volatile LONG*>(&player_native_calls_), 0, 0));
    StableState state{};
    bool coherent = false;
    std::uint32_t captured_sequence = 0;
    for (std::uint32_t attempt = 0; attempt < kSnapshotAttempts; ++attempt) {
        const LONG before = InterlockedCompareExchange(const_cast<volatile LONG*>(&state_sequence_), 0, 0);
        if ((before & 1) != 0) {
            YieldProcessor();
            continue;
        }
        MemoryBarrier();
        state.game_state = game_state_;
        state.current_level_index = level_index_;
        state.gameplay_active = gameplay_ ? 1u : 0u;
        state.session_id = session_id_;
        state.world_epoch = world_epoch_;
        state.features = FeatureStatuses();
        MemoryBarrier();
        if (before == InterlockedCompareExchange(const_cast<volatile LONG*>(&state_sequence_), 0, 0)) {
            coherent = true;
            captured_sequence = static_cast<std::uint32_t>(before);
            break;
        }
        YieldProcessor();
    }
    CommandQueueSnapshot command_state{};
    const bool command_coherent = commands_.TrySnapshot(command_state);
    if (coherent && command_coherent) {
#ifdef PMW3_TRAINER_TEST_SEAMS
        if (before_cache_for_test_) before_cache_for_test_();
#endif
        if (TryAcquireSRWLockExclusive(&snapshot_cache_lock_)) {
            // A delayed reader must never replace a receipt's published state
            // with an earlier generation. Unsigned distance handles wraparound.
            if (captured_sequence-snapshot_cache_sequence_ < 0x80000000u) {
                snapshot_cache_ = state;
                snapshot_cache_sequence_ = captured_sequence;
                command_snapshot_cache_ = command_state;
            }
            ReleaseSRWLockExclusive(&snapshot_cache_lock_);
        }
    } else if (TryAcquireSRWLockShared(&snapshot_cache_lock_)) {
        if (!coherent) state = snapshot_cache_;
        if (!command_coherent) command_state = command_snapshot_cache_;
        ReleaseSRWLockShared(&snapshot_cache_lock_);
    } else {
        // Configuration completes before hooks become visible, so this field
        // is immutable while readers exist and is safe as a minimal fallback.
        state = {}; state.session_id = session_id_;
    }
    snapshot.game_state = state.game_state;
    snapshot.current_level_index = state.current_level_index;
    snapshot.gameplay_active = state.gameplay_active;
    snapshot.session_id = state.session_id;
    snapshot.world_epoch = state.world_epoch;
    snapshot.player_available = static_cast<std::uint32_t>(InterlockedCompareExchange(
        const_cast<volatile LONG*>(&player_available_), 0, 0));
    snapshot.commands = command_state;
    snapshot.features = state.features;
    return snapshot;
}

}  // namespace pmw3_trainer::runtime
