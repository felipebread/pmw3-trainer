#pragma once

#include <cstdint>
#include <iterator>

namespace pmw3_trainer::protocol {
struct ShortcutChoice { const char* name; std::uint32_t key; };
// Windows virtual-key values. Keep this table shared by validation and UI.
inline constexpr ShortcutChoice kOverlayShortcuts[]{
    {"Insert", 0x2D}, {"Home", 0x24}, {"End", 0x23},
    {"Page Up", 0x21}, {"Page Down", 0x22},
    {"F1", 0x70}, {"F2", 0x71}, {"F3", 0x72}, {"F4", 0x73},
    {"F5", 0x74}, {"F6", 0x75}, {"F7", 0x76}, {"F8", 0x77},
    {"F9", 0x78}, {"F10", 0x79}, {"F11", 0x7A}, {"F12", 0x7B},
};
inline constexpr std::uint32_t kDefaultOverlayShortcut = 0x2D;
inline constexpr bool ValidOverlayShortcut(std::uint32_t key) {
    for (const auto& choice : kOverlayShortcuts) if (choice.key == key) return true;
    return false;
}
}
