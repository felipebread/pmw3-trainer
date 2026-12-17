#include "settings_worker.hpp"
#include <utility>

namespace pmw3_trainer::runtime {
SettingsWorker::SettingsWorker(std::filesystem::path path, const PersistentSettings& initial, SettingsResult loaded)
    : path_(std::move(path)), saved_(initial), loaded_(loaded) {}

SettingsResult SettingsWorker::Poll(const PersistentSettings& current) {
    if (loaded_ == SettingsResult::IoError || loaded_ == SettingsResult::UnsupportedVersion) return loaded_;
    const bool changed = current.light != saved_.light || current.accent != saved_.accent ||
        current.size_percent != saved_.size_percent || current.hotkey != saved_.hotkey ||
        current.multiplier_bits != saved_.multiplier_bits;
    if (!changed) return SettingsResult::Ok;
    const auto result = loaded_ == SettingsResult::Invalid ? RecoverSettings(path_,current) : SaveSettings(path_,current);
    if (result == SettingsResult::Ok) {
        saved_ = current;
        loaded_ = SettingsResult::Ok;
    } else if (result == SettingsResult::UnsupportedVersion) {
        loaded_ = result;
    }
    return result;
}
}
