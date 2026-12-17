#pragma once

#include <Windows.h>
#include "features.hpp"
#include "rendering.hpp"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace pmw3_trainer::protocol {

static_assert(sizeof(void*) == 4, "The runtime ABI targets x86.");

// Protocol 16 adds client/layout telemetry; DPI is informational only.
// Protocol 15 adds device-release and opt-in rendering timing telemetry.
// Protocol 14 adds renderer font fallback telemetry.
// Protocol 11 adds bounded native engine commands and their status slots.
// Protocol 4 was the final pass-through ABI.
inline constexpr std::uint32_t kVersion = 16;
inline constexpr wchar_t kRuntimeFilename[] = L"pmw3-trainer.Runtime.dll";

#ifndef PMW3_TRAINER_RUNTIME_VERSION
#define PMW3_TRAINER_RUNTIME_VERSION 0x00000710u
#endif
inline constexpr std::uint32_t kRuntimeVersion = PMW3_TRAINER_RUNTIME_VERSION;

enum class Result : std::uint32_t {
    Ok = 0, InvalidArgument = 1, UnsupportedVersion = 2, AlreadyInitialized = 3,
    UnsupportedHost = 4, EndpointFailed = 5, ModeConflict = 6, InternalError = 7, HookFailed = 8,
};

enum class Mode : std::uint32_t { Local = 1, Game = 2 };
enum class Stage : std::uint32_t { Dormant = 0, LocalReady = 1, Initializing = 2, GameReady = 3, Faulted = 4 };
enum class LogState : std::uint32_t { NotAttempted = 0, Written = 1, Unavailable = 2 };

enum class Failure : std::uint32_t {
    None = 0, HostNameMismatch = 1, HostBaseMismatch = 2, HostHeaderMismatch = 3,
    HostHashMismatch = 4, HostHashUnavailable = 5, LiveBytesMismatch = 6,
    TokenUnavailable = 7, EndpointCreateFailed = 8, EndpointThreadFailed = 9,
    InternalError = 10, HookConflict = 11, HookInitializeFailed = 12,
    HookCreateFailed = 13, HookEnableFailed = 14,
};

inline constexpr std::uint32_t kVerifiedName = 1u << 0;
inline constexpr std::uint32_t kVerifiedBase = 1u << 1;
inline constexpr std::uint32_t kVerifiedHeaders = 1u << 2;
inline constexpr std::uint32_t kVerifiedHash = 1u << 3;
inline constexpr std::uint32_t kVerifiedLiveBytes = 1u << 4;
inline constexpr std::uint32_t kVerifiedEndpoint = 1u << 5;
inline constexpr std::uint32_t kVerifiedHooks = 1u << 6;

inline constexpr std::uint32_t kRequestFlagsNone = 0;

struct InitializeRequest {
    std::uint32_t size;
    std::uint32_t version;
    Mode mode;
    std::uint32_t launcher_pid;
    std::uint32_t flags;
    std::uint32_t reserved;
};

enum class CommandOutcome : std::uint32_t {
    None = 0, Accepted = 1, Applied = 2, Invalid = 3, Unsupported = 4,
    Duplicate = 5, StaleSession = 6, StaleWorld = 7, Expired = 8, Busy = 9,
    Unavailable = 10, Failed = 11, Unconfirmed = 12,
};

enum class FeatureAvailability : std::uint32_t { Unknown = 0, Available = 1, Unavailable = 2 };
enum class FeatureApplyState : std::uint32_t {
    Idle = 0, Pending = 1, Applied = 2, Rejected = 3, Error = 4,
};
enum class FeatureError : std::uint32_t {
    None = 0, InvalidValue = 1, ContextUnavailable = 2,
    MemoryReadFailed = 3, MemoryWriteFailed = 4, ReadbackMismatch = 5,
    NativeCallFailed = 6, LevelTableMismatch = 7, TransitionInterrupted = 8,
    TransitionUnconfirmed = 9,
};

struct FeatureStatus {
    FeatureId feature;
    FeatureAvailability availability;
    FeatureApplyState apply_state;
    FeatureError error;
    std::int32_t requested_value;
    std::int32_t applied_value;
    std::int32_t observed_value;
    std::uint32_t lock_requested;
    std::uint32_t lock_applied;
    std::uint32_t last_sequence;
    CommandOutcome last_outcome;
    std::uint32_t enabled_requested;
    std::uint32_t enabled_applied;
};

static_assert(kVersion != 16 || kFeatureStatusCount == 13, "Bump the wire version when feature slots change");
static_assert(std::is_trivially_copyable_v<FeatureStatus> &&
              std::is_standard_layout_v<FeatureStatus> && sizeof(FeatureStatus) == 52);

enum class MultiplierSite : std::uint32_t { Speed = 0, Jump = 1, BounceLaunch = 2, BounceUpdate = 3 };
inline constexpr std::uint32_t kMultiplierSiteCount = 4;
struct MultiplierSiteStatus {
    std::uint32_t nonidentity_calls;
    std::uint32_t player_matches;
    std::uint32_t read_attempts;
    std::uint32_t timed_calls;
    std::uint64_t filter_qpc_ticks;
};
struct MultiplierDiagnostics {
    std::uint32_t enabled;
    std::uint32_t reserved;
    std::uint64_t qpc_frequency;
    MultiplierSiteStatus sites[kMultiplierSiteCount];
};
static_assert(sizeof(MultiplierSiteStatus) == 24 && sizeof(MultiplierDiagnostics) == 112);

enum class RendererStage : std::uint32_t { Dormant, Watching, Ready, Suspended, Lost, Faulted, Unsupported };
enum FontFallback : std::uint32_t { FontRegularBuiltin = 1, FontBoldRegular = 2, FontHeadingRegular = 4 };
struct RendererStatus {
    RendererStage stage;
    std::uint32_t last_error, device, window, thread, frames, draws, presents;
    std::uint32_t resets, reset_ok, reset_failed, lost_frames, state_failed, device_changes, width, height;
    std::uint32_t font_fallbacks, reserved;
    std::uint32_t device_releases, release_teardowns, release_errors, release_reserved;
    std::uint32_t client_width, client_height, reported_dpi, ui_size_percent, ui_scale_eighths, layout_reserved;
};
static_assert(sizeof(RendererStatus) == 112);

struct InputStatus {
    std::uint32_t installed, visible, focused, blocking, waiting_release, last_error, window, thread;
    std::uint32_t messages, swallowed, polls, controls, filtered, captures, focus_losses, reserved;
};
static_assert(sizeof(InputStatus) == 64);

struct RuntimeStatus {
    std::uint32_t size;
    std::uint32_t version;
    Stage stage;
    LogState initialization_log;
    std::uint32_t runtime_version;
    Failure failure;
    std::uint32_t failure_rva;
    std::uint32_t verified_mask;
    std::uint32_t host_pid;
    std::uint32_t module_base;
    std::uint32_t live_spans_checked;
    std::uint32_t live_spans_mismatched;
    std::uint32_t first_mismatch_rva;
    std::uint32_t connections_served;
    std::uint32_t connections_rejected;
    std::uint32_t hooks_expected;
    std::uint32_t hooks_installed;
    std::uint32_t hooks_mismatched;
    std::uint32_t first_hook_mismatch_rva;
    std::uint32_t game_dispatch_calls;
    std::uint32_t player_dispatch_calls;
    std::uint32_t game_native_calls;
    std::uint32_t player_native_calls;
    std::uint32_t game_state;
    std::uint32_t current_level_index;
    std::uint32_t gameplay_active;
    std::uint32_t player_available;
    std::uint32_t command_queue_depth;
    std::uint32_t commands_accepted;
    std::uint32_t commands_rejected;
    std::uint32_t commands_processed;
    std::uint32_t last_command_sequence;
    CommandOutcome last_command_outcome;
    std::uint32_t reserved;
    std::uint64_t host_creation_time;
    std::uint64_t session_id;
    std::uint64_t world_epoch;
    std::uint64_t uptime_ms;
    std::uint32_t feature_count;
    std::uint32_t feature_capacity;
    FeatureStatus features[kFeatureStatusCount];
    std::uint32_t feature_reserved;
    MultiplierDiagnostics multiplier_diagnostics;
    RendererStatus renderer;
    InputStatus input;
    RenderDiagnostics render_diagnostics;
};

static_assert(std::is_trivially_copyable_v<InitializeRequest> &&
              std::is_standard_layout_v<InitializeRequest> && sizeof(InitializeRequest) == 24);
static_assert(std::is_trivially_copyable_v<RuntimeStatus> &&
              std::is_standard_layout_v<RuntimeStatus> && sizeof(RuntimeStatus) == offsetof(RuntimeStatus,render_diagnostics)+sizeof(RenderDiagnostics));
static_assert(offsetof(RuntimeStatus, host_creation_time) == 136 && offsetof(RuntimeStatus, uptime_ms) == 160 &&
              offsetof(RuntimeStatus, features) == 176 && offsetof(RuntimeStatus, feature_reserved) == 176+sizeof(FeatureStatus)*kFeatureStatusCount &&
              offsetof(RuntimeStatus, multiplier_diagnostics) == ((176+sizeof(FeatureStatus)*kFeatureStatusCount+4+7)&~std::size_t{7}) && offsetof(RuntimeStatus, renderer) == offsetof(RuntimeStatus,multiplier_diagnostics)+sizeof(MultiplierDiagnostics) &&
              offsetof(RuntimeStatus, input) == offsetof(RuntimeStatus,renderer)+sizeof(RendererStatus));

inline constexpr char kBeaconMagic[8] = {'P', 'M', 'W', '3', 'T', 'R', 'N', 'R'};
inline constexpr std::uint32_t kBeaconLayout = 2;

struct RuntimeBeacon {
    char magic[8];
    std::uint32_t size;
    std::uint32_t layout;
    std::uint32_t protocol_version;
    std::uint32_t runtime_version;
    volatile LONG sequence;
    Stage stage;
    Failure failure;
    std::uint32_t host_pid;
    std::uint32_t hooks_installed;
    std::uint32_t game_update_detour;
    std::uint32_t player_update_detour;
    std::uint64_t host_creation_time;
    std::uint64_t session_id;
    std::uint8_t token[16];
};

static_assert(std::is_standard_layout_v<RuntimeBeacon> && sizeof(RuntimeBeacon) == 88 &&
              offsetof(RuntimeBeacon, sequence) == 24 && offsetof(RuntimeBeacon, host_creation_time) == 56 &&
              offsetof(RuntimeBeacon, token) == 72);

inline constexpr wchar_t kPipePrefix[] = L"\\\\.\\pipe\\pmw3-trainer.";
inline constexpr DWORD kPipeIoTimeoutMs = 2000;

enum class MessageType : std::uint32_t {
    Hello = 1, HelloReply = 2, StatusRequest = 3, StatusReply = 4,
    ErrorReply = 5, CommandRequest = 6, CommandReply = 7,
    CommandResultRequest = 8, CommandResultReply = 9,
};

enum class EndpointResult : std::uint32_t {
    Ok = 0, Malformed = 1, UnsupportedVersion = 2, AuthenticationFailed = 3,
    PeerMismatch = 4, NotAuthenticated = 5, UnknownRequest = 6,
};

struct MessageHeader { std::uint32_t size; std::uint32_t version; MessageType type; std::uint32_t sequence; };
struct HelloMessage { MessageHeader header; std::uint32_t client_pid; std::uint32_t reserved; std::uint8_t token[16]; };
struct HelloReplyMessage { MessageHeader header; EndpointResult result; std::uint32_t server_pid; std::uint64_t session_id; };
struct StatusRequestMessage { MessageHeader header; };
struct StatusReplyMessage { MessageHeader header; RuntimeStatus status; };
struct ErrorReplyMessage { MessageHeader header; EndpointResult result; std::uint32_t reserved; };

struct CommandRequestMessage {
    MessageHeader header;
    std::uint32_t command_sequence;
    FeatureId feature;
    CommandAction action;
    std::uint32_t reserved;
    std::uint64_t expected_session_id;
    std::uint64_t expected_world_epoch;
    std::uint64_t expires_at_tick;
    std::uint32_t payload[4];
};

// The catalog owns whether a command carries a value. Keep CLI and UI wire
// construction in one place so a new action cannot silently send zero.
inline void SetCommandPayload(CommandRequestMessage& request,std::uint32_t value) {
    for (auto& word : request.payload) word = 0;
    const auto* action = FindAction(request.feature,request.action);
    if (action && action->payload != PayloadKind::None) request.payload[0] = value;
}

struct CommandReplyMessage {
    MessageHeader header;
    CommandOutcome outcome;
    std::uint32_t queue_depth;
    std::uint64_t world_epoch;
};

enum class CommandReceiptState : std::uint32_t { Unknown = 0, Pending = 1, Complete = 2, Contended = 3 };
struct CommandResultRequestMessage { MessageHeader header; std::uint32_t command_sequence; std::uint32_t reserved; };
struct CommandResultReplyMessage {
    MessageHeader header;
    std::uint32_t command_sequence;
    CommandReceiptState state;
    CommandOutcome outcome;
    std::uint32_t reserved;
};

// The command's application window ends before the CLI stops observing it.
inline constexpr ULONGLONG kCliCommandLifetimeMs = 2000;
inline constexpr ULONGLONG kCliCommandReceiptGraceMs = 500;
// A level request must start within the normal window. Once issued, loading
// has a separate bounded observation window; timeout never retries the call.
inline constexpr ULONGLONG kLevelTransitionTimeoutMs = 30000;

inline constexpr std::uint32_t kMaxMessageSize = 2048;
static_assert(sizeof(HelloMessage) == 40 && sizeof(HelloReplyMessage) == 32 &&
              sizeof(StatusReplyMessage) == sizeof(MessageHeader)+sizeof(RuntimeStatus) && sizeof(ErrorReplyMessage) == 24 &&
              sizeof(CommandRequestMessage) == 72 && sizeof(CommandReplyMessage) == 32 &&
              sizeof(CommandResultRequestMessage) == 24 && sizeof(CommandResultReplyMessage) == 32 &&
              sizeof(StatusReplyMessage) <= kMaxMessageSize);

inline constexpr char kInitializeExport[] = "Initialize";
inline constexpr char kStatusExport[] = "GetRuntimeStatus";
inline constexpr char kBeaconExport[] = "RuntimeBeacon";

}  // namespace pmw3_trainer::protocol

extern "C" DWORD WINAPI Initialize(void* parameters) noexcept;
extern "C" DWORD WINAPI GetRuntimeStatus(DWORD version, pmw3_trainer::protocol::RuntimeStatus* output,
                                         DWORD output_size) noexcept;
