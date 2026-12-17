#pragma once
#include "imgui.h"
#include "metro_menu.hpp"
#include "feature_controls.hpp"
#include "protocol/shortcut.hpp"
#include <array>
#include <cstdint>
#include <vector>

namespace pmw3_trainer::ui {
struct MetroSizeChoice { const char* name; int percent; };
inline constexpr MetroSizeChoice kMetroSizes[]{{"Extra small (50%)",50},{"Small (75%)",75},
    {"Medium (100%)",100},{"Large (125%)",125},{"Extra large (150%)",150}};
struct MetroRect {
    float x = 0, y = 0, width = 0, height = 0;
    bool Contains(ImVec2 point) const;
};
struct MetroLayout {
    float scale = 1, margin = 32, content_height = 0, scroll_height = 0;
    bool scrolls = false, stacked_footer = false;
    std::vector<MetroRect> tabs;
    MetroRect panel, footer, appearance;
    MetroRect title, version, repository;
    float title_size = 24;
};
struct MetroSettings {
    bool light = false, panel_open = true, appearance_open = false;
    int category = 0, accent = kDefaultMetroAccent;
    int size_percent = 100;
    std::uint32_t shortcut = protocol::kDefaultOverlayShortcut;
    ImVec2 appearance_position{680, 112}; // Unscaled client pixels.
};
struct MetroMetrics {
    ImVec2 natural_size, appearance_size;
    float appearance_label_width = 0, appearance_field_width = 0;
};
MetroMetrics MeasureMetro(ImFont* regular = nullptr, ImFont* bold = nullptr, ImFont* heading = nullptr,
    CategoryMenu menu = MenuItems(kMetroCategories));
float MetroScale(ImVec2 viewport, int size_percent, const MetroMetrics& metrics, float previous = 0);
MetroLayout LayoutMetro(ImVec2 viewport, const MetroSettings& settings,
    ImFont* regular = nullptr, ImFont* bold = nullptr, CategoryMenu menu = MenuItems(kMetroCategories),
    const MetroMetrics* metrics = nullptr, float previous_scale = 0);
ImVec4 MetroAccent(int choice, double seconds);
ImVec4 MetroAccentInk(ImVec4 fill);
float MetroContrast(ImVec4 first, ImVec4 second);
float WindowDpi(void* hwnd);

class MetroUi {
public:
    explicit MetroUi(CategoryMenu menu = MenuItems(kMetroCategories)) : menu_(menu.size ? menu : MenuItems(kMetroCategories)) {}
    bool Initialize(ImGuiContext* context);
    void Shutdown();
    void UpdateLayout(ImVec2 viewport);
    void Draw(bool visible, ImVec2 viewport, double seconds);
    bool Escape();
    MetroSettings& Settings() { return settings_; }
    const MetroLayout& Layout() const { return layout_; }
    FeatureControls& Controls() { return controls_; }
    std::uint32_t FontFallbacks() const { return font_fallbacks_; }
#ifdef PMW3_RENDERER_TEST_SEAMS
    struct Item { ImGuiID id; MetroRect rectangle; bool enabled; };
    std::array<Item, 80> items{};
    unsigned item_count = 0;
    bool fonts_from_windows = false;
    MetroRect header_ink;
    unsigned missing_fonts_for_test = 0;
    std::size_t capture_limit_for_test = items.size();
    MetroRect field_label, field_value;
    unsigned natural_measurements = 0, layout_updates = 0;
#endif
private:
    MetroSettings settings_;
    FeatureControls controls_;
    const FeatureRow* row_ = nullptr;
    std::uint64_t now_ = 0;
    CategoryMenu menu_;
    MetroLayout layout_;
    MetroMetrics metrics_;
    MetroSettings layout_settings_;
    ImVec2 layout_viewport_{};
    bool layout_valid_ = false;
    ImGuiContext* context_ = nullptr;
    ImFont* regular_ = nullptr;
    ImFont* bold_ = nullptr;
    ImFont* heading_ = nullptr;
    float scale_ = 1;
    int previous_accent_ = -1;
    double rainbow_start_ = 0;
    std::uint32_t font_fallbacks_ = 0;
    void Track();
    void FeatureTooltip();
    void FeatureToggle(const char* label);
    void FeatureField(const char* label);
    void FeatureSelector(const char* label, const char* button);
    void Panel();
    void Appearance();
};
}
