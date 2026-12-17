#include "protocol/runtime.hpp"
#include "protocol/completion.hpp"
#include "protocol/multipliers.hpp"
#include "protocol/engine_commands.hpp"
#include "profiles/pmw3_pal.hpp"
#include "version.hpp"

#include "attach.hpp"
#include "logging.hpp"
#include "diagnostics.hpp"

#include <shellapi.h>

#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace pmw3_trainer::protocol;
using namespace pmw3_trainer::launcher;
namespace attach = pmw3_trainer::attach;

void Log(const std::string& message) { pmw3_trainer::WriteLog(pmw3_trainer::LogSource::Launcher, message); }

int Fail(const std::string& message) {
    std::cerr << message << '\n';
    Log(message);
    return kExitError;
}

std::filesystem::path RuntimePath() {
    std::wstring executable(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (length == 0 || length >= executable.size()) {
        throw std::runtime_error("Could not resolve the launcher path. Win32 error " +
                                 std::to_string(GetLastError()) + ".");
    }
    executable.resize(length);
    return std::filesystem::path(executable).parent_path() / kRuntimeFilename;
}

std::string Narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, result.data(), size, nullptr, nullptr);
    result.resize(static_cast<std::size_t>(size > 0 ? size - 1 : 0));
    return result;
}

bool Interactive() {
    DWORD mode = 0;
    return GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) != 0;
}

// ----- Local check ---------------------------------------------------------

int LocalCheck() {
    const auto path = RuntimePath();
    const HMODULE module =
        LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (module == nullptr) {
        return Fail("Could not load the sibling pmw3-trainer.Runtime.dll. Win32 error " +
                    std::to_string(GetLastError()) + ".");
    }
    const auto initialize = reinterpret_cast<decltype(&Initialize)>(GetProcAddress(module, kInitializeExport));
    const auto read_status = reinterpret_cast<decltype(&GetRuntimeStatus)>(GetProcAddress(module, kStatusExport));
    int result = kExitOk;
    if (initialize == nullptr || read_status == nullptr || GetProcAddress(module, kBeaconExport) == nullptr) {
        result = Fail("The runtime DLL is missing a required export.");
    } else {
        InitializeRequest request{sizeof(InitializeRequest), kVersion, Mode::Local, GetCurrentProcessId(), 0, 0};
        const auto code = static_cast<Result>(initialize(&request));
        RuntimeStatus status{};
        if (code != Result::Ok && code != Result::AlreadyInitialized) {
            result = Fail("Runtime initialization failed. Protocol result " +
                          std::to_string(static_cast<std::uint32_t>(code)) + ".");
        } else if (static_cast<Result>(read_status(kVersion, &status, sizeof(status))) != Result::Ok ||
                   status.size != sizeof(status) || status.version != kVersion || status.stage != Stage::LocalReady ||
                   status.session_id != 0) {
            result = Fail("The runtime returned an invalid local status.");
        } else {
            std::cout << "Runtime initialized locally (protocol " << status.version
                      << "). This is not a game session.\n";
            const bool logged = pmw3_trainer::WriteLog(pmw3_trainer::LogSource::Launcher, "Local runtime check passed.");
            if (!logged || status.initialization_log != LogState::Written) {
                std::cerr << "One or more diagnostic logs could not be written to %LOCALAPPDATA%\\pmw3-trainer\\logs.\n";
            }
        }
    }
    FreeLibrary(module);
    return result;
}

// ----- Attachment -----------------------------------------------------------

struct Arguments {
    DWORD pid = 0;
    bool status_only = false;
    bool wait = false;
    bool watch = false;
    bool list = false;
    bool list_levels = false;
    bool local_check = false;
    bool help = false;
    std::wstring diagnostics_path;
    ULONGLONG timeout_ms = 0;  // 0: no limit for --wait/--watch.
    bool has_command = false;
    FeatureId command_feature = FeatureId::RuntimeProbe;
    CommandAction command_action = CommandAction::Probe;
    std::int32_t command_value = 0;
};

// Returns -1 when no elevated launcher ran. Otherwise waits for it and returns
// its exit code, so the caller never reports success for an unknown outcome.
int OfferElevation(int argc, wchar_t* argv[]) {
    if (!Interactive()) {
        std::cout << "Access was denied. Run pmw3-trainer.exe at the same elevation as the game.\n";
        return -1;
    }
    std::cout << "Access was denied. The game may be running elevated.\n"
              << "Relaunch pmw3-trainer.exe as administrator? [y/N] ";
    std::string answer;
    std::getline(std::cin, answer);
    if (answer != "y" && answer != "Y") return -1;
    std::wstring parameters;
    for (int i = 1; i < argc; ++i) parameters += std::wstring(L"\"") + argv[i] + L"\" ";
    std::wstring executable(32768, L'\0');
    executable.resize(GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size())));
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.lpVerb = L"runas";
    info.lpFile = executable.c_str();
    info.lpParameters = parameters.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info)) {
        std::cerr << "Elevated relaunch was not started (Win32 error " << GetLastError() << ").\n";
        return -1;
    }
    if (info.hProcess == nullptr) {
        std::cerr << "The elevated launcher started, but its result cannot be observed.\n";
        return kExitError;
    }
    std::cout << "Waiting for the elevated launcher to finish; its window shows the details.\n";
    WaitForSingleObject(info.hProcess, INFINITE);
    DWORD code = static_cast<DWORD>(kExitError);
    if (!GetExitCodeProcess(info.hProcess, &code)) code = static_cast<DWORD>(kExitError);
    CloseHandle(info.hProcess);
    std::cout << "The elevated launcher exited with code " << code;
    if (code == static_cast<DWORD>(kExitOk)) {
        std::cout << " (Ready)";
    } else if (code >= static_cast<DWORD>(kExitOutcomeBase) && code < static_cast<DWORD>(kExitOutcomeBase) + 64) {
        std::cout << " (" << attach::OutcomeName(static_cast<attach::Outcome>(code - kExitOutcomeBase)) << ")";
    }
    std::cout << ".\n";
    return static_cast<int>(code);
}

// Returns 0 and fills `pid`, or an exit code.
int ChooseProcess(const Arguments& arguments, const pmw3_trainer::GameProfile& profile, DWORD& pid, bool quiet,
                  std::ostream& out) {
    const auto candidates = attach::FindCandidates(profile.executable_name);
    attach::Candidate chosen;
    switch (attach::SelectCandidate(candidates, arguments.pid, chosen)) {
        case attach::Selection::One:
            pid = chosen.pid;
            return kExitOk;
        case attach::Selection::None:
            if (!quiet) out << "No " << Narrow(profile.executable_name) << " process is running.\n";
            return kExitNoProcess;
        case attach::Selection::NotFound:
            out << "PID " << arguments.pid << " is not a running " << Narrow(profile.executable_name) << ".\n";
            return kExitNoProcess;
        case attach::Selection::Multiple:
            break;
    }
    out << "Several game processes are running:\n";
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto& candidate = candidates[i];
        out << "  [" << i + 1 << "] PID " << candidate.pid << "  started "
            << FormatUtc(candidate.creation_time) << "  "
            << (candidate.path.empty() ? "(path unavailable)" : Narrow(candidate.path)) << "\n";
    }
    if (!Interactive() || !arguments.diagnostics_path.empty()) {
        out << "Choose one with --pid NUMBER.\n";
        return kExitSelectionRequired;
    }
    out << "Select a process number (Enter cancels): ";
    std::string answer;
    std::getline(std::cin, answer);
    const unsigned long index = std::strtoul(answer.c_str(), nullptr, 10);
    if (index == 0 || index > candidates.size()) return kExitSelectionRequired;
    pid = candidates[index - 1].pid;
    return kExitOk;
}

// ProcessExited is retryable because discovery may still list a process that
// is shutting down; the next pass waits for a fresh process instead.
bool Retryable(attach::Outcome outcome, const Arguments& arguments) {
    if (outcome == attach::Outcome::ProcessExited) return arguments.pid == 0;
    return outcome == attach::Outcome::NotReadyYet || outcome == attach::Outcome::BootstrapPending ||
           outcome == attach::Outcome::BootstrapBusy;
}

int Run(const Arguments& arguments, int argc, wchar_t* argv[], std::ostream& status_out) {
    if (arguments.list_levels) {
        for (const auto& level : pmw3_trainer::profiles::pmw3_pal::kLevelRecords) {
            if (level.label != nullptr) std::cout << level.id << "  " << level.label << '\n';
        }
        return kExitOk;
    }
    const auto& profile = pmw3_trainer::SupportedProfile();
    attach::Options options;
    options.profile = &profile;
    options.runtime_path = RuntimePath().wstring();
    options.allow_injection = !arguments.status_only;

    if (arguments.list) {
        const auto candidates = attach::FindCandidates(profile.executable_name);
        if (candidates.empty()) std::cout << "No " << Narrow(profile.executable_name) << " process is running.\n";
        for (const auto& candidate : candidates) {
            std::cout << "PID " << candidate.pid << "  started " << FormatUtc(candidate.creation_time) << "  "
                      << (candidate.path.empty() ? "(access denied)" : Narrow(candidate.path)) << "\n";
        }
        return kExitOk;
    }

    const ULONGLONG start = GetTickCount64();
    auto expired = [&] { return arguments.timeout_ms != 0 && GetTickCount64() - start >= arguments.timeout_ms; };
    bool announced_wait = false;
    for (;;) {
        DWORD pid = 0;
        const int choice = ChooseProcess(arguments, profile, pid, announced_wait, status_out);
        if (choice != kExitOk) {
            if (choice == kExitNoProcess && (arguments.wait || arguments.watch) && !expired() && arguments.pid == 0) {
                if (!announced_wait) std::cout << "Waiting for the game to start...\n";
                announced_wait = true;
                Sleep(1000);
                continue;
            }
            return choice;
        }
        announced_wait = false;
        attach::Report report = attach::Attach(pid, options);
        if (Retryable(report.outcome, arguments) && (arguments.wait || arguments.watch) && !expired()) {
            std::cout << "Attachment: " << attach::OutcomeName(report.outcome) << "; retrying.\n";
            Sleep(1000);
            continue;
        }
        PrintReport(status_out, report);
        if (report.outcome == attach::Outcome::AccessDenied && arguments.diagnostics_path.empty()) {
            const int elevated = OfferElevation(argc, argv);
            if (elevated >= 0) return elevated;
        }
        if (report.outcome != attach::Outcome::Ready) return ExitCode(report.outcome);
        if (arguments.has_command) {
            const auto fail_with_status = [&](const std::string& message) {
                RuntimeStatus current{};
                std::string status_detail;
                if (attach::RefreshStatus(report.session, current, status_detail) == attach::Refresh::Ready) {
                    PrintStatus(std::cout, current);
                } else {
                    std::cerr << "Current request state is unconfirmed; check --status before retrying.\n";
                }
                return Fail(message);
            };
            LARGE_INTEGER counter{};
            QueryPerformanceCounter(&counter);
            std::uint32_t command_sequence = static_cast<std::uint32_t>(counter.QuadPart) ^
                                             static_cast<std::uint32_t>(counter.QuadPart >> 32) ^
                                             GetCurrentProcessId();
            if (command_sequence == 0) command_sequence = 1;
            CommandRequestMessage request{{sizeof(CommandRequestMessage), kVersion,
                                           MessageType::CommandRequest, command_sequence}};
            request.command_sequence = command_sequence;
            request.feature = arguments.command_feature;
            request.action = arguments.command_action;
            request.expected_session_id = report.session.session_id;
            request.expected_world_epoch = report.status.world_epoch;
            request.expires_at_tick = GetTickCount64() + kCliCommandLifetimeMs;
            SetCommandPayload(request,static_cast<std::uint32_t>(arguments.command_value));
            CommandReplyMessage reply{};
            std::string detail;
            if (!attach::SendCommand(report.session, request, reply, detail)) {
                return Fail(detail + ". Submission is unconfirmed; it may already have applied. "
                            "An unstarted command expires after its 2-second application window.");
            }
            if (reply.outcome != CommandOutcome::Accepted) {
                return fail_with_status("Feature command was rejected with outcome " +
                            std::to_string(static_cast<std::uint32_t>(reply.outcome)) + ".");
            }
            CommandResultReplyMessage receipt{};
            bool observed = false;
            const bool change_level = arguments.command_feature == FeatureId::ChangeLevel;
            const ULONGLONG deadline = request.expires_at_tick + kCliCommandReceiptGraceMs +
                (change_level ? kLevelTransitionTimeoutMs : 0);
            if (change_level) std::cout << "Level request accepted; observing native loading for up to 30 seconds.\n";
            while (GetTickCount64() < deadline) {
                Sleep(10);
                if (!attach::QueryCommandResult(report.session, command_sequence, receipt, detail)) {
                    return Fail(detail + ". The command result is unconfirmed; it may already have applied. "
                                "An unstarted command expires after its 2-second application window.");
                }
                if (receipt.state == CommandReceiptState::Complete) {
                    observed = true;
                    break;
                }
                if (receipt.state == CommandReceiptState::Unknown) {
                    return Fail("The command receipt is no longer retained. The result is unconfirmed; "
                                "the command may already have applied.");
                }
            }
            if (!observed) {
                return Fail("The command application window has expired, but completion is unconfirmed. "
                            "An unstarted command will not apply later; a command already in progress "
                            "may have applied. Check --status before retrying.");
            }
            if (receipt.outcome != CommandOutcome::Applied) {
                if (receipt.outcome == CommandOutcome::Unconfirmed) {
                    return fail_with_status("The native level request was issued, but loading completion is unconfirmed. "
                                            "It may still finish; check the game and --status before another request.");
                }
                return fail_with_status("Feature command completed with outcome " +
                            std::to_string(static_cast<std::uint32_t>(receipt.outcome)) + ".");
            }
            std::cout << "Feature command " << command_sequence << " applied.\n";
            RuntimeStatus completed{};
            const auto status_deadline = GetTickCount64()+kCliCommandReceiptGraceMs;
            bool reflected = false;
            do {
                if (attach::RefreshStatus(report.session,completed,detail) != attach::Refresh::Ready) break;
                if (StatusReflectsCommand(completed,request)) { reflected = true; break; }
                Sleep(5);
            } while (GetTickCount64() < status_deadline);
            if (reflected) PrintStatus(std::cout, completed);
            else std::cerr << "Applied receipt confirmed, but current status is unconfirmed or superseded; query --status. Do not retry automatically.\n";
        }
        if (!arguments.watch) return kExitOk;

        // Watch: poll the session; on exit, return to discovery. A new game
        // process is a new session; nothing from the old one is replayed.
        std::cout << "Watching session (Ctrl+C to stop).\n";
        for (;;) {
            Sleep(2000);
            if (expired()) {
                std::cout << "Watch time limit reached; the runtime stays loaded in the game.\n";
                return kExitOk;
            }
            RuntimeStatus status{};
            std::string detail;
            const auto refresh = attach::RefreshStatus(report.session, status, detail);
            if (refresh == attach::Refresh::Ready) {
                if (status.live_spans_mismatched != 0 || status.hooks_mismatched != 0) {
                    std::cout << "WARNING: " << status.live_spans_mismatched << " stock span(s) and "
                              << status.hooks_mismatched << " dispatcher hook(s) no longer match ownership.\n";
                }
                continue;
            }
            std::cout << (refresh == attach::Refresh::Exited ? "Session ended: " : "Session lost: ") << detail
                      << "\n";
            Log("Watched session ended: " + detail);
            break;
        }
        if (arguments.pid != 0 || expired()) return kExitOk;
    }
}

bool ParseArguments(int argc, wchar_t* argv[], Arguments& arguments) {
    auto set_command = [&](FeatureId feature, CommandAction action, std::int32_t value) {
        if (arguments.has_command) return false;
        arguments.has_command = true;
        arguments.command_feature = feature;
        arguments.command_action = action;
        arguments.command_value = value;
        return true;
    };
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view argument(argv[i]);
        if (argument == L"--help") {
            arguments.help = true;
        } else if (argument == L"--status") {
            arguments.status_only = true;
        } else if (argument == L"--wait") {
            arguments.wait = true;
        } else if (argument == L"--watch") {
            arguments.watch = true;
        } else if (argument == L"--list") {
            arguments.list = true;
        } else if (argument == L"--list-levels") {
            arguments.list_levels = true;
        } else if (argument == L"--local-check") {
            arguments.local_check = true;
        } else if (argument == L"--diagnostics" && i + 1 < argc) {
            if (!arguments.diagnostics_path.empty()) return false;
            arguments.diagnostics_path = argv[++i];
            if (arguments.diagnostics_path.empty() || arguments.diagnostics_path.rfind(L"--",0) == 0) return false;
            arguments.status_only = true;
        } else if ((argument == L"--pid" || argument == L"--timeout-sec") && i + 1 < argc) {
            wchar_t* end = nullptr;
            const unsigned long value = std::wcstoul(argv[++i], &end, 10);
            if (end == nullptr || *end != L'\0' || value == 0) return false;
            if (argument == L"--pid") {
                arguments.pid = value;
            } else {
                arguments.timeout_ms = static_cast<ULONGLONG>(value) * 1000;
            }
        } else {
            const auto flag = Narrow(argv[i]); bool matched = false;
            for (const auto& feature : kFeatures) for (const auto& action : feature.actions) {
                if (!action.cli || flag != action.cli) continue;
                std::uint32_t value = 0;
                if (action.payload != PayloadKind::None) {
                    if (i+1 >= argc || !ParsePayload(action.payload,Narrow(argv[++i]),value)) return false;
                }
                if (!set_command(feature.id,action.action,static_cast<std::int32_t>(value))) return false;
                matched = true;
            }
            if (!matched) return false;
        }
    }
    // --watch reconnects across process restarts. A feature command must stay
    // a one-shot request for one session, never replay automatically on a new PID.
    if ((arguments.status_only || arguments.watch) && arguments.has_command) return false;
    if (!arguments.diagnostics_path.empty() && (arguments.help || arguments.list || arguments.list_levels ||
        arguments.local_check || arguments.wait || arguments.watch || arguments.timeout_ms)) return false;
    if (arguments.list_levels && (arguments.has_command || arguments.local_check || arguments.list ||
                                 arguments.watch || arguments.wait || arguments.status_only || arguments.pid)) return false;
    return !(arguments.local_check && (arguments.status_only || arguments.wait || arguments.watch ||
                                       arguments.pid || arguments.has_command));
}

constexpr char kUsage[] =
    "Usage: pmw3-trainer.exe [--pid N] [--status] [--wait] [--watch] [--timeout-sec N]\n"
    "       pmw3-trainer.exe [--pid N] FEATURE_COMMAND [VALUE]\n"
    "       pmw3-trainer.exe [--pid N] --diagnostics PATH\n"
    "       pmw3-trainer.exe --list-levels | --list | --local-check | --help\n"
    "Use --help for the supported feature commands.\n";

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
    std::cout.setf(std::ios::unitbuf);  // Keep redirected --watch output current.
    Arguments arguments;
    if (!ParseArguments(argc, argv, arguments)) {
        std::cerr << kUsage;
        return kExitUsage;
    }
    if (arguments.help) {
        std::cout << "pmw3-trainer " << pmw3_trainer::build::kDisplayVersion << " (expects runtime 0x" << std::hex << kRuntimeVersion << std::dec << ")\n" << kUsage
                  << "\nAttaches to the supported PMA_W32_M.exe, verifies its identity and live code, loads the\n"
                     "sibling runtime DLL if it is not already present, and reports the verified session.\n\n"
                     "  --pid N         Attach to this process (required when several are running).\n"
                     "  --status        Report an existing session only; never loads the runtime.\n"
                     "  --diagnostics PATH  Save status and recent logs to a new file without loading the runtime.\n"
                     "                      Returns the status code on save. Review paths and logs before sharing.\n"
                     "  --wait          Wait for the game to start or settle before attaching.\n"
                     "  --watch         Stay attached, report session exit, and attach to the next process.\n"
                     "  --timeout-sec   Bound --wait/--watch.\n"
                     "  --list          List running game processes.\n"
                     "  --list-levels  List pinned release destinations.\n"
                     "  --local-check  Initialize the runtime in this process only.\n";
        for (const auto& feature : kFeatures) for (const auto& action : feature.actions) if (action.cli)
            std::cout << "  " << action.cli << " " << action.argument << "  " << action.help << "\n";
        std::cout << "  Power-up IDs:";
        for (const auto& choice : kPowerUps) std::cout << " " << choice.id << " " << choice.name << ";";
        std::cout << "\n";
        std::cout << "Insert opens or hides the overlay by default. Change the shortcut in Appearance.\n"
                     "Escape closes a popup, Appearance, the category panel, then the overlay.\n"
                     "The overlay shortcut is reserved from the game even while the overlay is hidden.\n"
                     "Reset disables features and saves multiplier values as 1.5x.\n";
        return kExitOk;
    }
    try {
        if (!arguments.diagnostics_path.empty()) {
            // Capture the same read-only status path used by --status. The report
            // remains useful when there is no game or no compatible session.
            std::ostringstream captured;
            int status_result = kExitError;
            try {
                status_result = Run(arguments, argc, argv, captured);
            } catch (const std::exception& error) {
                captured << error.what() << '\n';
            }
            return ExportDiagnostics(arguments.diagnostics_path, status_result, captured.str(), std::cout, std::cerr);
        }
        return arguments.local_check ? LocalCheck() : Run(arguments, argc, argv, std::cout);
    } catch (const std::exception& error) {
        return Fail(error.what());
    }
}
