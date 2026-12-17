#pragma once

// Attachment: discovery, identity checks, runtime bootstrap and reconnection.
// Read-only toward game code. The only remote threads created are the bounded
// LoadLibraryW and Initialize bootstrap calls into our own runtime.

#include "protocol/runtime.hpp"

#include "identity.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pmw3_trainer::attach {

struct Candidate {
    DWORD pid = 0;
    std::wstring path;            // Empty when the process could not be queried.
    std::uint64_t creation_time = 0;
    DWORD error = ERROR_SUCCESS;  // Query failure, typically ERROR_ACCESS_DENIED.
};

// Processes whose executable name matches, in snapshot order.
std::vector<Candidate> FindCandidates(const std::wstring& executable_name);

enum class Selection { None, One, Multiple, NotFound };

// With requested_pid == 0, selects only when exactly one candidate exists.
// Never picks an arbitrary process from several.
Selection SelectCandidate(const std::vector<Candidate>& candidates, DWORD requested_pid, Candidate& chosen);

enum class Outcome : std::uint32_t {
    Ready = 0,                    // Verified session; runtime GameReady; endpoint answered.
    NotAttached = 1,              // Status-only request and no runtime is present.
    ProcessExited = 2,
    AccessDenied = 3,
    WrongExecutable = 4,
    WrongArchitecture = 5,
    WrongHash = 6,
    WrongImage = 7,
    NotReadyYet = 8,              // Process too young or still initializing modules.
    ConflictingModification = 9,  // An owned span differs from stock.
    ConflictingModule = 10,       // A module that owns overlapping hooks is loaded.
    IncompatibleRuntime = 11,     // A runtime of another build/version/mode is loaded.
    RuntimeFaulted = 12,
    BootstrapPending = 13,        // An earlier bootstrap call has not finished.
    BootstrapBusy = 14,           // Another launcher is bootstrapping this process.
    BootstrapFailed = 15,
    EndpointFailed = 16,
    RuntimeFileInvalid = 17,
    Failed = 18,
    RestartRequired = 19,         // A bootstrap thread's state is unknowable; nothing was changed.
};

const char* OutcomeName(Outcome outcome);

struct Options {
    const GameProfile* profile = nullptr;
    std::wstring runtime_path;          // Absolute path to the verified runtime DLL.
    bool allow_injection = true;        // false: status-only, never creates remote threads.
    DWORD load_timeout_ms = 10000;
    DWORD init_timeout_ms = 10000;
    DWORD busy_wait_ms = 0;             // Wait for another launcher's bootstrap lock.
    ULONGLONG min_process_age_ms = 2000;
};

struct Session {
    DWORD pid = 0;
    std::uint64_t creation_time = 0;
    std::wstring image_path;
    std::uint32_t module_base = 0;
    std::uint32_t runtime_base = 0;
    std::uint64_t session_id = 0;
    std::uint8_t token[16]{};
    // Held for exit detection. Attach returns it reduced to SYNCHRONIZE and
    // PROCESS_QUERY_LIMITED_INFORMATION, whatever rights the attempt used.
    std::shared_ptr<void> process;
};

struct Report {
    Outcome outcome = Outcome::Failed;
    DWORD win32_error = ERROR_SUCCESS;
    std::vector<std::string> notes;
    std::vector<std::string> conflicts;  // Owned spans or modules that block attachment.
    std::vector<std::string> foreign;    // Reported, non-blocking observations.
    bool injected = false;               // This call loaded the runtime.
    bool initialized = false;            // This call ran Initialize successfully.
    bool reconnected = false;            // An existing initialized runtime answered.
    bool bootstrap_access = false;       // This call opened the game with write and thread rights.
    bool has_status = false;
    Session session;
    protocol::RuntimeStatus status{};
};

Report Attach(DWORD pid, const Options& options);

enum class Refresh { Ready, Exited, EndpointFailed };

// Re-queries a Ready session. Never re-injects or replays anything.
Refresh RefreshStatus(const Session& session, protocol::RuntimeStatus& status, std::string& detail);

std::wstring PipeName(DWORD pid, std::uint64_t session_id);

// Minimal bounded message-pipe client, used by attachment and by tests.
class EndpointClient {
public:
    EndpointClient() = default;
    ~EndpointClient();
    EndpointClient(const EndpointClient&) = delete;
    EndpointClient& operator=(const EndpointClient&) = delete;

    bool Open(const std::wstring& name, DWORD timeout_ms, DWORD& error);
    ULONG ServerPid() const;
    bool Send(const void* message, DWORD size, DWORD timeout_ms = protocol::kPipeIoTimeoutMs);
    bool Receive(void* buffer, DWORD capacity, DWORD& bytes, DWORD timeout_ms = protocol::kPipeIoTimeoutMs);
    void Close();

private:
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    HANDLE event_ = nullptr;
};

// Hello + StatusRequest with full validation of the replies.
bool QueryEndpoint(const Session& session, protocol::RuntimeStatus& status, std::string& error);
// Authenticates and submits one already-formed bounded command. The immediate
// reply reports queue admission; callers observe final application in status.
bool SendCommand(const Session& session, const protocol::CommandRequestMessage& request,
                 protocol::CommandReplyMessage& reply, std::string& error);
// Bounded, authenticated lookup of this command's receipt. The last 32
// completions remain queryable independently of the global status counters.
bool QueryCommandResult(const Session& session, std::uint32_t sequence,
                        protocol::CommandResultReplyMessage& reply, std::string& error);

namespace detail {

// Bootstrap ledger: a named 4 KiB section per game session (PID + creation
// time). Each remote bootstrap thread is recorded before it is resumed, and
// the *_resumed flag is set only after ResumeThread succeeds. Exposed so
// tests can reproduce an interrupted launcher's exact record.
enum class LedgerState : LONG {
    Idle = 0,
    LoadRequested = 1,
    LoadFinished = 2,
    LoadFailed = 3,
    InitRequested = 4,
    InitFinished = 5,
};

inline constexpr char kLedgerMagic[8] = {'P', 'M', 'W', '3', 'B', 'O', 'O', 'T'};
inline constexpr std::uint32_t kLedgerLayout = 2;

struct Ledger {
    char magic[8];
    std::uint32_t layout;
    LONG state;
    std::uint32_t pinned_in_target;
    std::uint32_t load_attempts;
    std::uint32_t load_thread_id;
    std::uint32_t load_argument;
    std::uint64_t load_thread_creation;
    std::uint32_t init_thread_id;
    std::uint32_t init_argument;
    std::uint64_t init_thread_creation;
    std::uint32_t load_resumed;
    std::uint32_t init_resumed;
};
static_assert(sizeof(Ledger) == 64);

// kind is L"bootstrap" (section) or L"bootstrap-lock" (mutex).
std::wstring LedgerName(const wchar_t* kind, DWORD pid, std::uint64_t creation);

}  // namespace detail

}  // namespace pmw3_trainer::attach
