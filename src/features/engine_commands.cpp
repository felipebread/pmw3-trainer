#include "engine_commands.hpp"
#include "profiles/pmw3_pal.hpp"

#include <Windows.h>
#include <intrin.h>

#include <cstring>
#include <limits>

namespace pmw3_trainer::features {
namespace {
using namespace protocol;
namespace profile = profiles::pmw3_pal;
static_assert(std::size(profile::kLevelRecords) == profile::kLevelRecordCount);

bool Read(std::uintptr_t address, void* output, std::size_t size) {
    SIZE_T read = 0;
    return address != 0 && size <= std::numeric_limits<std::uintptr_t>::max() - address &&
        ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address), output, size, &read) && read == size;
}

bool ReadField(std::uint32_t address, std::uint32_t offset, std::uint32_t& value) {
    return address != 0 && offset <= UINT32_MAX - address && Read(address + offset, &value, sizeof(value));
}

// These are ordinary __thiscall methods, not mid-instruction hooks. MSVC
// supplies ECX and the one callee-cleaned stack argument. Preserve the caller's
// entire x87/SSE context even if a native method faults after partial effects.
// A fault is reported once; invoking it again is never an automatic recovery.
bool Invoke(std::uint32_t entry, std::uint32_t object, std::uint32_t argument, bool preserve_control_word) noexcept {
    alignas(16) unsigned char saved[512];
    _fxsave(saved);
    bool succeeded = false;
    __try {
        __asm fninit
        // CT 100 runs activation with an empty x87 stack and the game's
        // precision/rounding/masks. CT 116 leaves FNINIT's default control word.
        if (preserve_control_word) {
            __asm fldcw word ptr [saved]
        }
        using Method = void(__thiscall*)(void*, std::uint32_t);
        reinterpret_cast<Method>(entry)(reinterpret_cast<void*>(object), argument);
        succeeded = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        succeeded = false;
    }
    _fxrstor(saved);
    return succeeded;
}
}  // namespace

#ifdef PMW3_TRAINER_TEST_SEAMS
bool InvokeNativeForTest(std::uint32_t entry, std::uint32_t object, std::uint32_t argument,
                         bool preserve_control_word) noexcept {
    return Invoke(entry, object, argument, preserve_control_word);
}
#endif

protocol::FeatureStatus EngineCommands::Idle(FeatureId feature) {
    FeatureStatus status{};
    status.feature = feature;
    status.requested_value = status.applied_value = status.observed_value = -1;
    return status;
}

void EngineCommands::Configure(std::uint32_t base, const EngineContextLayout& context, const EngineCommandLayout& layout) {
    base_ = base;
    context_ = context;
    layout_ = layout;
    statuses_ = {Idle(FeatureId::GivePowerUp), Idle(FeatureId::ChangeLevel)};
    transition_command_ = {};
    transition_active_ = seen_transition_ = completion_ready_ = transition_uncertain_ = false;
    power_up_faulted_ = false;
}

bool EngineCommands::ReadContext(Context& result, void* dispatched_game) const {
    return context_.game_singleton_rva != 0 && ReadField(base_, context_.game_singleton_rva, result.game) &&
        result.game != 0 && (dispatched_game == nullptr || reinterpret_cast<std::uintptr_t>(dispatched_game) == result.game) &&
        ReadField(result.game, context_.game_state_offset, result.state) &&
        ReadField(result.game, context_.level_index_offset, result.index) &&
        ReadField(result.game, context_.active_world_offset, result.world);
}

bool EngineCommands::ResolvePlayer(void* dispatched_player, std::uint32_t& player, bool require_ready) const {
    std::uint32_t root = 0, ready = 0;
    return context_.player_root_rva != 0 && ReadField(base_, context_.player_root_rva, root) && root != 0 &&
        ReadField(root, context_.player_pointer_offset, player) && player != 0 &&
        (dispatched_player == nullptr || reinterpret_cast<std::uintptr_t>(dispatched_player) == player) &&
        (!require_ready || (ReadField(player, layout_.player_ready_offset, ready) && ready != 0));
}

bool EngineCommands::MatchesPlayer(void* dispatched_player) const {
    std::uint32_t player = 0;
    return dispatched_player != nullptr && ResolvePlayer(dispatched_player, player, false);
}

bool EngineCommands::ResolveLevel(std::uint32_t id, std::uint32_t& index) const {
    if (layout_.level_table_rva == 0 || !ValidLevelId(id) ||
        layout_.level_table_rva > UINT32_MAX - base_) return false;
    const auto table = base_ + layout_.level_table_rva;
    bool found = false;
    // Verify all IDs, flags and scene names against the profile, including both headings
    // and the sentinel. The record index is obtained by scanning, never id-1.
    for (std::uint32_t row = 0; row < profile::kLevelRecordCount; ++row) {
        std::array<unsigned char, profile::kLevelRecordStride> bytes{};
        const auto offset = row * profile::kLevelRecordStride;
        if (offset > UINT32_MAX - table || !Read(table + offset, bytes.data(), bytes.size())) return false;
        std::uint32_t actual_id = 0;
        std::memcpy(&actual_id, bytes.data(), sizeof(actual_id));
        const auto& expected = profile::kLevelRecords[row];
        if (actual_id != expected.id || bytes[4] != expected.flag ||
            std::memchr(bytes.data() + 5, 0, bytes.size() - 5) == nullptr ||
            std::strcmp(reinterpret_cast<const char*>(bytes.data() + 5), expected.world) != 0) {
            return false;
        }
        if (actual_id == id) { index = row; found = true; }
    }
    return found;
}

protocol::CommandOutcome EngineCommands::Execute(const runtime::QueuedCommand& command, void* game, void* player,
                                                 std::uint64_t now) {
    const bool power = command.feature == FeatureId::GivePowerUp;
    if (!protocol::IsEngineCommand(command.feature) || command.action != CommandAction::Invoke ||
        (power ? !ValidPowerUpId(command.payload[0]) : !ValidLevelId(command.payload[0])) ||
        command.payload[1] != 0 || command.payload[2] != 0 || command.payload[3] != 0) return CommandOutcome::Invalid;
    auto& status = statuses_[power ? 0 : 1];
    // A later request cannot hide the active transition's identity/outcome.
    if (!power && (transition_active_ || completion_ready_ || transition_uncertain_)) return CommandOutcome::Busy;
    status.requested_value = static_cast<std::int32_t>(command.payload[0]);
    status.last_sequence = command.sequence;
    status.error = FeatureError::None;
    if (power && power_up_faulted_) {
        status.error = FeatureError::NativeCallFailed;
        status.availability = FeatureAvailability::Unavailable;
        status.apply_state = FeatureApplyState::Error;
        return status.last_outcome = CommandOutcome::Failed;
    }
    Context context{};
    std::uint32_t current_player = 0;
    CommandOutcome outcome = CommandOutcome::Unavailable;
    if (!ReadContext(context, game) || context.state != context_.gameplay_state || context.world == 0 ||
        (power && (player == nullptr || !ResolvePlayer(player, current_player)))) {
        status.error = FeatureError::ContextUnavailable;
    } else if ((power ? layout_.activate_power_up_rva : layout_.set_level_index_rva) == 0) {
        status.error = FeatureError::ContextUnavailable;
    } else if (power) {
        const auto entry = layout_.activate_power_up_rva;
        if (entry > UINT32_MAX - base_ || !Invoke(base_ + entry, current_player, command.payload[0], true)) {
            power_up_faulted_ = true;
            status.availability = FeatureAvailability::Unavailable;
            status.error = FeatureError::NativeCallFailed;
            outcome = CommandOutcome::Failed;
        } else {
            status.applied_value = status.requested_value;
            std::uint32_t observed = 0;
            if (!ReadField(current_player, layout_.power_up_id_offset, observed)) {
                status.error = FeatureError::MemoryReadFailed;
                outcome = CommandOutcome::Failed;
            } else {
                status.observed_value = static_cast<std::int32_t>(observed);
                outcome = observed == command.payload[0] ? CommandOutcome::Applied : CommandOutcome::Failed;
                if (outcome == CommandOutcome::Failed) status.error = FeatureError::ReadbackMismatch;
            }
        }
    } else {
        std::uint32_t index = 0;
        if (!ResolveLevel(command.payload[0], index)) {
            status.error = FeatureError::LevelTableMismatch;
            outcome = CommandOutcome::Failed;
        } else {
            owner_ = context.game;
            expected_index_ = index;
            transition_command_ = command;
            seen_transition_ = false;
            transition_active_ = true;
            deadline_ = now + kLevelTransitionTimeoutMs;
            status.apply_state = FeatureApplyState::Pending;
            status.last_outcome = CommandOutcome::Accepted;
            const auto entry = layout_.set_level_index_rva;
            if (entry > UINT32_MAX - base_ || !Invoke(base_ + entry, context.game, index, false)) {
                transition_uncertain_ = true;
                Finish(CommandOutcome::Failed, FeatureError::NativeCallFailed);
            } else {
                status.applied_value = status.requested_value;
                Tick(game, now);
            }
            // Completion, including synchronous failure, travels through the
            // command-specific transition receipt. It is never called twice.
            return CommandOutcome::Accepted;
        }
    }
    status.last_outcome = outcome;
    status.apply_state = outcome == CommandOutcome::Applied ? FeatureApplyState::Applied
        : outcome == CommandOutcome::Unavailable ? FeatureApplyState::Rejected : FeatureApplyState::Error;
    return outcome;
}

void EngineCommands::Finish(CommandOutcome outcome, FeatureError error) {
    transition_active_ = false;
    completion_ready_ = true;
    completion_outcome_ = outcome;
    statuses_[1].last_outcome = outcome;
    statuses_[1].error = error;
    statuses_[1].apply_state = outcome == CommandOutcome::Applied ? FeatureApplyState::Applied : FeatureApplyState::Error;
}

void EngineCommands::Tick(void* game, std::uint64_t now) {
    Context context{};
    const bool readable = ReadContext(context, game);
    const bool gameplay = readable && context.state == context_.gameplay_state && context.world != 0;
    std::uint32_t player = 0, observed = 0;
    statuses_[0].availability = !power_up_faulted_ && gameplay && layout_.activate_power_up_rva != 0 && ResolvePlayer(nullptr, player)
        ? FeatureAvailability::Available : FeatureAvailability::Unavailable;
    statuses_[0].observed_value = player != 0 && ReadField(player, layout_.power_up_id_offset, observed)
        ? static_cast<std::int32_t>(observed) : -1;
    statuses_[1].observed_value = readable && context.index < profile::kLevelRecordCount
        ? static_cast<std::int32_t>(profile::kLevelRecords[context.index].id) : -1;
    // The frontend uses its separate world pointer; normal/test/cutscene
    // destinations require the known gameplay terminal. Unknown terminals
    // remain unconfirmed rather than being inferred from a changed index.
    std::uint32_t world = context.world, ready = 0;
    const bool frontend = readable && transition_command_.payload[0] == 44 &&
        context.state == layout_.frontend_state && layout_.frontend_world_offset != 0 &&
        ReadField(context.game, layout_.frontend_world_offset, world);
    const bool terminal = readable && (gameplay || frontend) && world != 0 &&
        layout_.world_ready_offset != 0 && ReadField(world, layout_.world_ready_offset, ready) && ready == 1;
    if (readable && (context.state != context_.gameplay_state || context.world == 0)) seen_transition_ = true;
    if (transition_uncertain_ && seen_transition_ && terminal) transition_uncertain_ = false;
    statuses_[1].availability = gameplay && layout_.set_level_index_rva != 0 &&
        !transition_active_ && !transition_uncertain_ && !completion_ready_
        ? FeatureAvailability::Available : FeatureAvailability::Unavailable;
    if (!transition_active_) return;
    if (!readable || context.game != owner_) {
        transition_uncertain_ = true;
        Finish(CommandOutcome::Failed, FeatureError::TransitionInterrupted);
        return;
    }
    if (context.state != context_.gameplay_state || context.world == 0) seen_transition_ = true;
    // An arrival observed on the first resumed update is stronger evidence
    // than elapsed wall time. Already-final Unconfirmed receipts stay final.
    if (seen_transition_ && terminal) {
        Finish(context.index == expected_index_ ? CommandOutcome::Applied : CommandOutcome::Failed,
               context.index == expected_index_ ? FeatureError::None : FeatureError::TransitionInterrupted);
    } else if (now >= deadline_) {
        transition_uncertain_ = true;
        Finish(CommandOutcome::Unconfirmed, FeatureError::TransitionUnconfirmed);
    }
}

bool EngineCommands::Completion(runtime::QueuedCommand& command, CommandOutcome& outcome) const {
    if (!completion_ready_) return false;
    command = transition_command_;
    outcome = completion_outcome_;
    return true;
}

void EngineCommands::Reset(std::uint32_t sequence) {
    // A caught native exception may have skipped game cleanup. No command,
    // reset or world transition may clear this session-lifetime quarantine.
    if (!power_up_faulted_) {
        statuses_[0] = Idle(FeatureId::GivePowerUp);
        statuses_[0].last_sequence = sequence;
        statuses_[0].last_outcome = CommandOutcome::Applied;
    }
    // Reset cannot undo a call already issued to the game's loader.
    if (!transition_active_ && !completion_ready_ && !transition_uncertain_) {
        statuses_[1] = Idle(FeatureId::ChangeLevel);
        statuses_[1].last_sequence = sequence;
        statuses_[1].last_outcome = CommandOutcome::Applied;
    }
}

}  // namespace pmw3_trainer::features
