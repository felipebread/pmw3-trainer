#include "settings.hpp"
#include "metro.hpp"
#include <Windows.h>
#include <charconv>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace pmw3_trainer {
namespace {
bool Valid(const PersistentSettings& value) {
    if (value.light > 1 || value.accent >= std::size(ui::kMetroAccents) ||
        !protocol::ValidOverlayShortcut(value.hotkey)) return false;
    bool known_size = false;
    for (const auto& choice : ui::kMetroSizes) known_size |= value.size_percent == static_cast<std::uint32_t>(choice.percent);
    if (!known_size) return false;
    for (const auto& feature : protocol::kFeatures) {
        if (feature.value == protocol::ValueKind::Multiplier &&
            !protocol::ValidMultiplierBits(value.multiplier_bits[protocol::StatusIndex(feature.id)])) return false;
    }
    return true;
}
bool ParseNumber(std::string_view text, std::uint32_t& value) {
    const auto result = std::from_chars(text.data(), text.data()+text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data()+text.size();
}
}
PersistentSettings::PersistentSettings() {
    accent = static_cast<std::uint32_t>(ui::kDefaultMetroAccent);
    for (const auto& feature : protocol::kFeatures)
        if (feature.value == protocol::ValueKind::Multiplier)
            multiplier_bits[protocol::StatusIndex(feature.id)] = protocol::kDefaultMultiplierBits;
}
std::filesystem::path SettingsPath() noexcept {
    try {
        const DWORD needed = GetEnvironmentVariableW(L"LOCALAPPDATA",nullptr,0);
        if (!needed) return {};
        std::wstring base(needed,L'\0');
        const DWORD count = GetEnvironmentVariableW(L"LOCALAPPDATA",base.data(),needed);
        if (!count || count >= needed) return {};
        base.resize(count);
        std::filesystem::path directory(base);
        if (!directory.is_absolute()) return {};
        return directory / L"pmw3-trainer" / L"settings.v1";
    } catch (...) { return {}; }
}
SettingsResult LoadSettings(const std::filesystem::path& path, PersistentSettings& result) noexcept {
    result = PersistentSettings{};
    try {
        if (path.empty()) return SettingsResult::IoError;
        std::error_code error;
        if (!std::filesystem::exists(path,error)) return error ? SettingsResult::IoError : SettingsResult::Missing;
        const auto size = std::filesystem::file_size(path,error);
        if (error) return SettingsResult::IoError;
        if (size > 4096) return SettingsResult::Invalid;
        std::ifstream file(path, std::ios::binary);
        if (!file) return SettingsResult::IoError;
        std::string contents(static_cast<std::size_t>(size),'\0');
        if (size && !file.read(contents.data(),static_cast<std::streamsize>(size))) return SettingsResult::IoError;
        // Check a recognizable future version before parsing its other fields.
        // A newer format may use keys or values this parser cannot understand.
        std::istringstream header_scan(contents);
        std::string header_line;
        while (std::getline(header_scan,header_line)) {
            if (!header_line.empty() && header_line.back() == '\r') header_line.pop_back();
            if (header_line.rfind("version=",0) == 0) {
                std::uint32_t version_number = 0;
                if (ParseNumber(std::string_view(header_line).substr(8),version_number) && version_number != 1)
                    return SettingsResult::UnsupportedVersion;
            }
        }
        PersistentSettings candidate;
        bool version=false,light=false,accent=false,scale=false,hotkey=false;
        std::array<bool,protocol::kFeatureStatusCount> multipliers{};
        std::istringstream lines(contents);
        std::string line;
        while (std::getline(lines,line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.find_first_not_of(" \t") == std::string::npos) continue;
            const auto equals = line.find('=');
            if (equals == std::string::npos) return SettingsResult::Invalid;
            const std::string key = line.substr(0,equals);
            std::uint32_t number = 0;
            if (!ParseNumber(std::string_view(line).substr(equals+1),number)) return SettingsResult::Invalid;
            auto assign = [number](bool& seen, std::uint32_t& target) {
                if (seen) return false;
                seen = true; target = number; return true;
            };
            if (key == "version") {
                if (version) return SettingsResult::Invalid;
                if (number != 1) return SettingsResult::UnsupportedVersion;
                version=true;
            }
            else if (key == "light") { if (!assign(light,candidate.light)) return SettingsResult::Invalid; }
            else if (key == "accent") { if (!assign(accent,candidate.accent)) return SettingsResult::Invalid; }
            else if (key == "size_percent") { if (!assign(scale,candidate.size_percent)) return SettingsResult::Invalid; }
            else if (key == "hotkey") { if (!assign(hotkey,candidate.hotkey)) return SettingsResult::Invalid; }
            else if (key.rfind("multiplier.",0) == 0) {
                std::uint32_t id = 0;
                if (!ParseNumber(std::string_view(key).substr(11),id)) return SettingsResult::Invalid;
                const auto feature = static_cast<protocol::FeatureId>(id);
                if (!protocol::IsMultiplierFeature(feature)) return SettingsResult::Invalid;
                const auto index = protocol::StatusIndex(feature);
                if (!assign(multipliers[index],candidate.multiplier_bits[index])) return SettingsResult::Invalid;
            } else return SettingsResult::Invalid;
        }
        if (!version || !light || !accent || !scale || !hotkey || !Valid(candidate)) return SettingsResult::Invalid;
        for (const auto& feature : protocol::kFeatures)
            if (feature.value == protocol::ValueKind::Multiplier && !multipliers[protocol::StatusIndex(feature.id)])
                return SettingsResult::Invalid;
        result = candidate;
        return SettingsResult::Ok;
    } catch (...) { return SettingsResult::IoError; }
}
SettingsResult SaveSettings(const std::filesystem::path& path, const PersistentSettings& value) noexcept {
    try {
        if (path.empty()) return SettingsResult::IoError;
        if (!Valid(value)) return SettingsResult::Invalid;
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(),error);
        if (error) return SettingsResult::IoError;
        std::ostringstream output;
        output << "version=1\nlight=" << value.light << "\naccent=" << value.accent
               << "\nsize_percent=" << value.size_percent << "\nhotkey=" << value.hotkey << '\n';
        for (const auto& feature : protocol::kFeatures)
            if (feature.value == protocol::ValueKind::Multiplier)
                output << "multiplier." << static_cast<std::uint32_t>(feature.id) << '='
                       << value.multiplier_bits[protocol::StatusIndex(feature.id)] << '\n';
        const auto data = output.str();
        const auto temporary = path.wstring()+L"." + std::to_wstring(GetCurrentProcessId()) + L"." +
            std::to_wstring(GetCurrentThreadId()) + L".tmp";
        HANDLE file = CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (file == INVALID_HANDLE_VALUE) return SettingsResult::IoError;
        DWORD written = 0;
        const bool complete = WriteFile(file,data.data(),static_cast<DWORD>(data.size()),&written,nullptr) &&
            written == data.size() && FlushFileBuffers(file);
        CloseHandle(file);
        const bool moved = complete && MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        if (!moved) { DeleteFileW(temporary.c_str()); return SettingsResult::IoError; }
        return SettingsResult::Ok;
    } catch (...) { return SettingsResult::IoError; }
}
SettingsResult RecoverSettings(const std::filesystem::path& path, const PersistentSettings& value) noexcept {
    try {
        PersistentSettings current;
        const auto status = LoadSettings(path,current);
        if (status == SettingsResult::UnsupportedVersion || status == SettingsResult::IoError) return status;
        if (status == SettingsResult::Invalid) {
            // CREATE_NEW semantics ensure prior backups are never overwritten.
            bool copied = false;
            for (unsigned attempt = 0; attempt < 100; ++attempt) {
                const auto backup = path.wstring()+L".invalid."+std::to_wstring(GetCurrentProcessId())+
                    L"."+std::to_wstring(attempt);
                if (CopyFileW(path.c_str(),backup.c_str(),TRUE)) { copied = true; break; }
                if (GetLastError() != ERROR_FILE_EXISTS) return SettingsResult::IoError;
            }
            if (!copied) return SettingsResult::IoError;
        }
        return SaveSettings(path,value);
    } catch (...) { return SettingsResult::IoError; }
}
}
