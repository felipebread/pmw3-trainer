#pragma once
#include "protocol/features.hpp"
#include "protocol/shortcut.hpp"
#include <array>
#include <filesystem>

namespace pmw3_trainer {
struct PersistentSettings {
    std::uint32_t light = 0;
    std::uint32_t accent = 5;
    std::uint32_t size_percent = 100;
    std::uint32_t hotkey = protocol::kDefaultOverlayShortcut;
    std::array<std::uint32_t, protocol::kFeatureStatusCount> multiplier_bits{};
    PersistentSettings();
};

enum class SettingsResult { Ok, Missing, Invalid, UnsupportedVersion, IoError };
std::filesystem::path SettingsPath() noexcept;
SettingsResult LoadSettings(const std::filesystem::path& path, PersistentSettings& result) noexcept;
SettingsResult SaveSettings(const std::filesystem::path& path, const PersistentSettings& value) noexcept;
// Preserve a malformed file beside the settings file before replacing it.
// Unknown versions are never replaced by this operation.
SettingsResult RecoverSettings(const std::filesystem::path& path, const PersistentSettings& value) noexcept;
}
