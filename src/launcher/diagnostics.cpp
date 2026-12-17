#include "diagnostics.hpp"
#include "logging.hpp"
#include "profiles/pmw3_pal.hpp"
#include "version.hpp"

#include <array>
#include <limits>
#include <sstream>

namespace pmw3_trainer::launcher {
namespace {
const char* StatusName(int result) {
    switch (result) {
        case kExitOk: return attach::OutcomeName(attach::Outcome::Ready);
        case kExitError: return "Error";
        case kExitUsage: return "Usage";
        case kExitNoProcess: return "NoProcess";
        case kExitSelectionRequired: return "SelectionRequired";
        default: return attach::OutcomeName(static_cast<attach::Outcome>(result - kExitOutcomeBase));
    }
}

void AppendLogTail(std::ostream& report, LogSource source) {
    constexpr DWORD max_bytes = 8192;
    const auto path = LogPath(source);
    report << "\n--- " << (source == LogSource::Launcher ? "launcher.log" : "runtime.log")
           << " (recent entries, all sessions) ---\n";
    if (path.empty()) {
        report << "[Log directory unavailable]\n";
        return;
    }
    // Do not take the writer's lock or block an append or rotation.
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        report << "[Log unavailable, Win32 error " << error << "]\n";
        return;
    }
    // One look-behind byte distinguishes a complete first line from a partial one.
    std::array<char, max_bytes + 1> bytes{};
    LARGE_INTEGER size{}, offset{};
    DWORD read = 0;
    bool ok = GetFileSizeEx(file, &size) != FALSE;
    if (ok && size.QuadPart > max_bytes) {
        offset.QuadPart = size.QuadPart - max_bytes - 1;
        ok = SetFilePointerEx(file, offset, nullptr, FILE_BEGIN) != FALSE;
    }
    if (ok) ok = ReadFile(file, bytes.data(), static_cast<DWORD>(size.QuadPart - offset.QuadPart),
                          &read, nullptr) != FALSE;
    const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!ok) {
        report << "[Log read failed, Win32 error " << error << "]\n";
        return;
    }
    if (read == 0) {
        report << "[Empty log]\n";
        return;
    }
    std::string_view tail(bytes.data(), read);
    if (read > max_bytes) {
        report << "[Earlier entries omitted]\n";
        const auto newline = tail.find('\n');
        tail.remove_prefix(newline < tail.size() - 1 ? newline + 1 : 1);
        // A file with no line breaks may start partway through a UTF-8 character.
        while (!tail.empty() && (tail.front() & 0xc0) == 0x80) tail.remove_prefix(1);
    }
    // A truncated or damaged historical log must not invalidate the UTF-8 report.
    if (!tail.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, tail.data(),
                                              static_cast<int>(tail.size()), nullptr, 0)) {
        report << "[Invalid UTF-8 in log, non-ASCII bytes replaced]\n";
        for (const auto ch : tail) report << (static_cast<unsigned char>(ch) < 128 ? ch : '?');
    } else {
        report << tail;
    }
    if (!tail.empty() && tail.back() != '\n') report << '\n';
}

bool WriteDiagnosticReport(const std::wstring& path, const std::string& contents, DWORD& error) noexcept {
    error = ERROR_SUCCESS;
    if (path.empty() || contents.size() > std::numeric_limits<DWORD>::max()) {
        error = ERROR_INVALID_PARAMETER;
        return false;
    }
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        return false;
    }
    DWORD written = 0;
    const DWORD size = static_cast<DWORD>(contents.size());
    const bool wrote = WriteFile(file, contents.data(), size, &written, nullptr) != FALSE;
    bool success = wrote && written == size;
    if (!success) error = wrote ? ERROR_WRITE_FAULT : GetLastError();
    if (success && !FlushFileBuffers(file)) { error = GetLastError(); success = false; }
    if (!CloseHandle(file) && success) { error = GetLastError(); success = false; }
    if (!success) DeleteFileW(path.c_str());
    return success;
}
}  // namespace

int ExportDiagnostics(const std::wstring& path, int result, std::string_view details,
                      std::ostream& out, std::ostream& err) {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    const auto timestamp = (std::uint64_t{now.dwHighDateTime} << 32) | now.dwLowDateTime;
    const auto status = std::string("Status: ") + StatusName(result) + " (code " + std::to_string(result) + ")\n";
    std::ostringstream report;
    report << "pmw3-trainer diagnostics\n"
           << "Report time (UTC): " << FormatUtc(timestamp) << "\n"
           << "Trainer: " << build::kDisplayVersion << ", protocol " << protocol::kVersion
           << ", this launcher expects runtime 0x" << std::hex << protocol::kRuntimeVersion << std::dec << "\n"
           << "Supported game SHA-256: " << profiles::pmw3_pal::kSha256 << "\n"
           << status << "\n" << details;
    AppendLogTail(report, LogSource::Launcher);
    AppendLogTail(report, LogSource::Runtime);

    DWORD error = ERROR_SUCCESS;
    const bool saved = WriteDiagnosticReport(path, report.str(), error);
    if (saved) {
        out << "Diagnostic report created. Review paths and logs before sharing.\n";
    } else {
        err << "Cannot create diagnostic report (Win32 error " << error
            << "). Choose a writable path that does not already exist.\n";
    }
    if (result == kExitOk) {
        out << status;
    } else {
        err << status << details;
        if (result == ExitCode(attach::Outcome::AccessDenied))
            err << "Run the launcher at the same elevation as the game.\n";
    }
    return saved ? result : kExitError;
}
}  // namespace pmw3_trainer::launcher
