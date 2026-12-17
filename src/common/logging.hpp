#pragma once

#include <filesystem>
#include <string_view>

namespace pmw3_trainer {

enum class LogSource { Launcher, Runtime };

// Empty if LOCALAPPDATA is missing or relative. Resolving the path creates no files.
std::filesystem::path LogPath(LogSource source);
bool WriteLog(LogSource source, std::string_view message) noexcept;

}  // namespace pmw3_trainer
