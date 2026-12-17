#include "logging.hpp"

#include <Windows.h>

#include <cstdio>
#include <filesystem>
#include <string>

namespace pmw3_trainer {
namespace {

constexpr LONGLONG kMaxLogBytes = 256 * 1024;

class FileHandle {
public:
    explicit FileHandle(HANDLE handle) noexcept : handle_(handle) {}
    ~FileHandle() { Close(); }
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;

    bool IsOpen() const noexcept { return handle_ != INVALID_HANDLE_VALUE; }
    HANDLE Get() const noexcept { return handle_; }

    void Close() noexcept {
        if (IsOpen()) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
    }

private:
    HANDLE handle_;
};

std::filesystem::path LogDirectory() {
    const DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (size == 0) {
        return {};
    }
    std::wstring buffer(size, L'\0');
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer.data(), size);
    if (length == 0 || length >= size) {
        return {};
    }
    buffer.resize(length);
    const std::filesystem::path base(buffer);
    return base.is_absolute() ? base / L"pmw3-trainer" / L"logs" : std::filesystem::path{};
}

HANDLE LockLog(const std::filesystem::path& path) {
    for (int attempt = 0; attempt < 10; ++attempt) {
        // The separate lock covers both the active file and its previous copy.
        const HANDLE lock = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
        if (lock != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION) {
            return lock;
        }
        Sleep(10);
    }
    return INVALID_HANDLE_VALUE;
}

HANDLE OpenLog(const std::filesystem::path& path) {
    return CreateFileW(path.c_str(), FILE_APPEND_DATA | FILE_READ_ATTRIBUTES, FILE_SHARE_READ,
                       nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

bool Append(HANDLE file, const std::string& line) {
    const DWORD size = static_cast<DWORD>(line.size());
    DWORD written = 0;
    return WriteFile(file, line.data(), size, &written, nullptr) && written == size;
}

}  // namespace

std::filesystem::path LogPath(LogSource source) {
    const auto directory = LogDirectory();
    if (directory.empty()) return {};
    return directory / (source == LogSource::Launcher ? L"launcher.log" : L"runtime.log");
}

bool WriteLog(LogSource source, std::string_view message) noexcept {
    try {
        const auto path = LogPath(source);
        if (path.empty() || message.size() > 4096) {
            return false;
        }
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            return false;
        }

        auto lock_path = path;
        const FileHandle lock(LockLog(lock_path.replace_extension(L".lock")));
        if (!lock.IsOpen()) {
            return false;
        }

        SYSTEMTIME now{};
        GetSystemTime(&now);
        char prefix[96]{};
        const int count = std::snprintf(
            prefix, sizeof(prefix), "%04u-%02u-%02uT%02u:%02u:%02uZ pid=%lu ",
            unsigned(now.wYear), unsigned(now.wMonth), unsigned(now.wDay),
            unsigned(now.wHour), unsigned(now.wMinute), unsigned(now.wSecond), GetCurrentProcessId());
        if (count < 0 || static_cast<std::size_t>(count) >= sizeof(prefix)) {
            return false;
        }
        std::string line(prefix, static_cast<std::size_t>(count));
        line.append(message);
        line.append("\r\n");

        FileHandle file(OpenLog(path));
        LARGE_INTEGER size{};
        if (!file.IsOpen() || !GetFileSizeEx(file.Get(), &size)) {
            return false;
        }
        if (size.QuadPart <= kMaxLogBytes - static_cast<LONGLONG>(line.size())) {
            return Append(file.Get(), line);
        }
        file.Close();
        auto previous = path;
        previous.replace_extension(L".previous.log");
        if (!MoveFileExW(path.c_str(), previous.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            return false;
        }
        const FileHandle next(OpenLog(path));
        return next.IsOpen() && Append(next.Get(), line);
    } catch (...) {
        return false;
    }
}

}  // namespace pmw3_trainer
