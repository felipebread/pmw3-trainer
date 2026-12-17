#pragma once
#include "settings.hpp"

namespace pmw3_trainer::runtime {
// Called only by the settings worker. A failed initial read suspends saving
// until a new session can load the real file before accepting preferences.
class SettingsWorker {
public:
    SettingsWorker(std::filesystem::path path, const PersistentSettings& initial, SettingsResult loaded);
    SettingsResult Poll(const PersistentSettings& current);
private:
    std::filesystem::path path_;
    PersistentSettings saved_;
    SettingsResult loaded_;
};
}
