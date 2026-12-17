#include "metro.hpp"
#include "version.hpp"
#include "protocol/multipliers.hpp"
#include "protocol/engine_commands.hpp"
#include "level_choices.hpp"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <cstring>
#include <climits>
#include <stdexcept>
#include "imgui_internal.h"

namespace pmw3_trainer::ui {
using namespace protocol;
namespace {
constexpr const char* project_name = "pmw3-trainer";
constexpr const char* repository = "https://github.com/felipebread/pmw3-trainer";
constexpr const char* appearance_help = "Appearance settings apply immediately.\nShortcut: show or hide the overlay. The chosen key does not reach the game, even when the overlay is hidden.\nEscape: close this popup or the active menu.";
constexpr auto& sizes = kMetroSizes;
constexpr int minimum_size = sizes[0].percent, maximum_size = sizes[std::size(sizes)-1].percent;
constexpr float scale_step = 0.125f, minimum_scale = 0.5f, maximum_scale = 4;
int SizeIndex(int percent) {
    int default_index = 0;
    for (std::size_t i = 0; i < std::size(sizes); ++i) {
        if (sizes[i].percent == 100) default_index = static_cast<int>(i);
        if (sizes[i].percent == percent) return static_cast<int>(i);
    }
    return default_index;
}
static_assert([] { for (const auto& size : sizes) if (size.percent == 100) return true; return false; }(),
    "UI sizes must include the default 100% preference");
// 36% of the measured fit preserves the current menu size at 1080p.
constexpr float default_coverage = 0.36f;
float Clamp(float value, float lo, float hi) { return std::max(lo, std::min(hi, value)); }
ImVec4 Grey(float value) { return {value, value, value, 1}; }
ImVec4 Blend(ImVec4 a, ImVec4 b, float t) { return {a.x+(b.x-a.x)*t, a.y+(b.y-a.y)*t, a.z+(b.z-a.z)*t, 1}; }
float Luminance(ImVec4 color) {
    auto channel = [](float c) { return c <= 0.04045f ? c/12.92f : std::pow((c+0.055f)/1.055f, 2.4f); };
    return 0.2126f*channel(color.x)+0.7152f*channel(color.y)+0.0722f*channel(color.z);
}
void Tooltip(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", text);
}
ImVec2 TextSize(ImFont* font, const char* text, float size, float wrap = 0) {
    if (font) return font->CalcTextSizeA(size,FLT_MAX,wrap,text);
    // Pure geometry callers may omit fonts. Live rendering always measures
    // the actual loaded regular/bold font, including fallback fonts.
    const float width = static_cast<float>(std::strlen(text))*size*0.56f;
    return {wrap > 0 ? std::min(width,wrap) : width,
        size*(wrap > 0 ? std::max(1.0f,std::ceil(width/wrap)) : 1.0f)};
}
float RowHeight(const FeatureRow& row, float width, float s, ImFont* font) {
    const float frame = 12*s+2*std::round(4*s), gap = std::round(7*s);
    if (row.kind == RowKind::Toggle || row.kind == RowKind::Lock) {
        const float label = TextSize(font,FeatureLabel(row),12*s,std::max(1.0f,width-70*s)).y;
        return std::max(label+gap,31*s);
    }
    const bool compact = width < 340*s, stacked = width < 220*s;
    const float label = TextSize(font,FeatureLabel(row),12*s,
        std::max(1.0f,compact || row.kind == RowKind::Selector ? width : width-178*s)).y;
    if (row.kind == RowKind::Selector) return label+frame+28*s+3*gap;
    if (stacked) return label+2*frame+3*gap;
    return compact ? label+frame+2*gap : std::max(label,frame)+gap;
}
float RowsHeight(MenuView<FeatureRow> rows, float width, float s, ImFont* font) {
    float height = 0;
    for (const auto& row : rows) height += RowHeight(row,width,s,font);
    return height;
}
std::string FontPath(const wchar_t* name) {
    wchar_t directory[MAX_PATH]{};
    const auto count = GetWindowsDirectoryW(directory, MAX_PATH);
    if (!count || count >= MAX_PATH) return {};
    const std::wstring path = std::wstring(directory)+L"\\Fonts\\"+name;
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string utf8(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, utf8.data(), size, nullptr, nullptr);
    utf8.pop_back(); return utf8;
}
ImFont* LoadFont(ImFontAtlas* atlas, const std::string& path, float size) {
    if (path.empty()) return nullptr;
    size_t bytes = 0;
    void* data = ImFileLoadToMemory(path.c_str(),"rb",&bytes,0);
    if (!data) return nullptr;
    if (!bytes || bytes > INT_MAX) { IM_FREE(data); return nullptr; }
    // Unlike AddFontFromFileTTF, a missing/unreadable file need not trigger
    // ImGui's debug assertion. The atlas takes ownership of a successful load.
    return atlas->AddFontFromMemoryTTF(data,static_cast<int>(bytes),size);
}
}
bool MetroRect::Contains(ImVec2 p) const { return p.x >= x && p.y >= y && p.x < x+width && p.y < y+height; }
MetroMetrics MeasureMetro(ImFont* regular, ImFont* bold, ImFont* heading, CategoryMenu menu) {
    if (!menu.size) menu = MenuItems(kMetroCategories);
    MetroMetrics result;
    float tabs = 0, panel = 160;
    for (const auto& category : menu) {
        tabs += std::max(category.minimum_tab_width,
            std::max(TextSize(regular,category.name,12).x,TextSize(bold,category.name,12).x)+36);
        panel = std::max(panel,Clamp(RowsHeight(category.rows,366,1,regular)+30,160,320));
    }
    const auto version = TextSize(regular,build::kDisplayVersion,12);
    const float header = TextSize(regular,project_name,24).x+8+version.x;
    const auto repository_size = TextSize(bold,repository,28.0f/3);
    const float tab_y = std::max(80.0f,std::max(55.0f,26+version.y+4)+repository_size.y+10);
    const float footer = TextSize(regular,"Use launcher controls",12).x+164+16;
    result.natural_size = {std::ceil(std::max({tabs,header,repository_size.x+2,394.0f,footer})+64),
        std::ceil(tab_y+32+panel+16+8+28+18)};
    for (const auto label : {"Theme","Accent","UI size","Shortcut"})
        result.appearance_label_width = std::max(result.appearance_label_width,TextSize(regular,label,12).x);
    for (const auto& accent : kMetroAccents)
        result.appearance_field_width = std::max(result.appearance_field_width,TextSize(regular,accent.name,12).x+34);
    for (const auto& size : sizes)
        result.appearance_field_width = std::max(result.appearance_field_width,TextSize(regular,size.name,12).x+34);
    for (const auto& shortcut : protocol::kOverlayShortcuts)
        result.appearance_field_width = std::max(result.appearance_field_width,TextSize(regular,shortcut.name,12).x+34);
    const float inner = std::max({TextSize(heading,"Appearance",24).x+40,
        result.appearance_label_width+16+result.appearance_field_width,
        TextSize(regular,"Appearance settings apply immediately.",12).x});
    // Four selector rows, style lines, heading, help and padding.
    // Leave four logical pixels for rounded item spacing/font metrics so the
    // smallest explicit sizes do not create a one-pixel scrollbar in a roomy window.
    result.appearance_size = {std::ceil(inner+32),std::ceil(28+36+14+4*(20+7)+
        2*(12+7)+7+TextSize(regular,appearance_help,12,inner).y+107)};
    return result;
}
float MetroScale(ImVec2 viewport, int size_percent, const MetroMetrics& metrics, float previous) {
    const float fit = std::min(std::max(1.0f,viewport.x)/metrics.natural_size.x,
        std::max(1.0f,viewport.y)/metrics.natural_size.y);
    const float limit = std::max(minimum_scale,std::min(maximum_scale,std::floor(fit/scale_step)*scale_step));
    const float base = std::max(fit*default_coverage,1.0f);
    const float wanted = Clamp(base*Clamp(static_cast<float>(size_percent),minimum_size,maximum_size)/100,minimum_scale,limit);
    float scale = std::round(wanted/scale_step)*scale_step;
    // A small dead band prevents alternating font sizes at a rounding boundary.
    if (previous >= minimum_scale && previous <= limit && std::abs(wanted-previous) <= scale_step*0.625f) scale = previous;
    // Below the minimum fit, retain 0.5x and use the constrained layout/scrolling.
    return Clamp(scale,minimum_scale,limit);
}
MetroLayout LayoutMetro(ImVec2 viewport, const MetroSettings& settings, ImFont* regular, ImFont* bold, CategoryMenu menu,
    const MetroMetrics* metrics, float previous_scale) {
    if (!menu.size) menu = MenuItems(kMetroCategories);
    MetroLayout result;
    result.tabs.resize(menu.size);
    const float width = std::max(1.0f, viewport.x), height = std::max(1.0f, viewport.y);
    const auto measured = metrics ? *metrics : MeasureMetro(regular,bold,nullptr,menu);
    result.scale = MetroScale(viewport,settings.size_percent,measured,previous_scale);
    const float s = result.scale;
    result.margin = std::min((width < 800*s ? 16 : 32)*s, width*0.05f);
    result.stacked_footer = width < 560*s;
    const float footer_height = std::min((result.stacked_footer ? 60 : 28)*s, height*0.4f);
    const float bottom = std::min(18*s, height*0.04f);
    result.footer = {result.margin, height-bottom-footer_height, width-2*result.margin, footer_height};
    result.scroll_height = std::max(1.0f, result.footer.y-8*s);
    auto arrange = [&](float reserve) {
        const float usable = std::max(1.0f, width-2*result.margin-reserve);
        result.title_size = 24*s; // Wrap at the floor; never create continuous font sizes while resizing.
        const auto title = TextSize(regular,project_name,result.title_size,usable);
        const bool below = title.x+8*s+TextSize(regular,build::kDisplayVersion,12*s).x > usable;
        const float version_x = below ? result.margin : result.margin+title.x+8*s;
        const auto version = TextSize(regular,build::kDisplayVersion,12*s,below ? usable : usable-title.x-8*s);
        result.title = {result.margin,15*s,title.x,title.y};
        result.version = {version_x,below ? result.title.y+title.y : 26*s,version.x,version.y};
        const auto subtitle = TextSize(bold,repository,(28.0f/3)*s,usable);
        result.repository = {result.margin+2*s,std::max(55*s,result.version.y+version.y+4*s),subtitle.x,subtitle.y};
        float x = result.margin, y = std::max(80*s,result.repository.y+subtitle.y+10*s);
        for (std::size_t i = 0; i < menu.size; ++i) {
            const float measured = std::max(TextSize(regular,menu[i].name,12*s).x,TextSize(bold,menu[i].name,12*s).x)+36*s;
            const float w = std::min(std::max(menu[i].minimum_tab_width*s,measured),usable);
            if (x > result.margin && x+w > result.margin+usable+0.5f) { x = result.margin; y += 32*s; }
            result.tabs[i] = {x, y, w, 32*s}; x += w;
        }
        const int category = std::max(0, std::min(static_cast<int>(menu.size)-1, settings.category));
        const float panel_width = std::min(394*s, usable);
        const float panel_x = Clamp(result.tabs[category].x, result.margin, width-result.margin-reserve-panel_width);
        // Allow for rounded padding, borders and row spacing at fractional scales.
        const float height_needed = RowsHeight(menu[category].rows,std::max(1.0f,panel_width-28*s),s,regular)+30*s;
        result.panel = {panel_x, y+32*s, panel_width, Clamp(height_needed,160*s,320*s)};
        result.content_height = result.panel.y+(settings.panel_open ? result.panel.height : 0)+16*s;
    };
    arrange(0);
    result.scrolls = result.content_height > result.scroll_height;
    if (result.scrolls) arrange(12*s);
    const float popup_margin = std::min(8*s, std::min(width, height)*0.04f);
    const float popup_width = std::min(measured.appearance_size.x*s, width-2*popup_margin);
    const float popup_height = std::min(measured.appearance_size.y*s, height-2*popup_margin);
    result.appearance = {Clamp(settings.appearance_position.x*s, popup_margin, width-popup_margin-popup_width),
        Clamp(settings.appearance_position.y*s, popup_margin, height-popup_margin-popup_height), popup_width, popup_height};
    auto snap = [](MetroRect& box) {
        const float right = std::round(box.x+box.width), bottom_edge = std::round(box.y+box.height);
        box.x = std::round(box.x); box.y = std::round(box.y);
        box.width = std::max(1.0f,right-box.x); box.height = std::max(1.0f,bottom_edge-box.y);
    };
    for (auto& tab : result.tabs) snap(tab);
    snap(result.panel); snap(result.footer); snap(result.appearance);
    snap(result.title); snap(result.version); snap(result.repository);
    result.scroll_height = std::round(result.scroll_height); result.content_height = std::ceil(result.content_height);
    return result;
}
ImVec4 MetroAccent(int choice, double seconds) {
    if (choice < 0 || choice >= static_cast<int>(std::size(kMetroAccents))) choice = kDefaultMetroAccent;
    if (kMetroAccents[choice].mode == AccentMode::Fixed) return kMetroAccents[choice].color;
    if (!std::isfinite(seconds)) seconds = 0;
    constexpr ImVec4 rainbow[]{{1,0,0,1},{1,1,0,1},{0,1,0,1},{0,1,1,1},{0,0,1,1},{1,0,1,1}};
    const double phase = std::fmod(std::max(0.0, seconds)/1.4, static_cast<double>(std::size(rainbow)));
    const auto segment = static_cast<unsigned>(phase);
    return Blend(rainbow[segment], rainbow[(segment+1)%std::size(rainbow)], static_cast<float>(phase-segment));
}
float MetroContrast(ImVec4 a, ImVec4 b) {
    const float x = Luminance(a), y = Luminance(b);
    return (std::max(x,y)+0.05f)/(std::min(x,y)+0.05f);
}
ImVec4 MetroAccentInk(ImVec4 fill) { return MetroContrast(fill, Grey(0)) >= MetroContrast(fill, Grey(1)) ? Grey(0) : Grey(1); }
float WindowDpi(void* hwnd) {
    using Query = UINT(WINAPI*)(HWND);
    static const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    const UINT dpi = query ? query(static_cast<HWND>(hwnd)) : 96;
    return static_cast<float>(dpi ? dpi : 96);
}
bool MetroUi::Initialize(ImGuiContext* context) {
    if (!context || ImGui::GetCurrentContext() != context) return false;
    context_ = context;
    // This context reserves Ctrl+Tab for category navigation, not ImGui's
    // separate window-switcher overlay. Internal fields belong to our pinned version.
    context_->ConfigNavWindowingKeyNext = context_->ConfigNavWindowingKeyPrev = ImGuiKey_None;
    auto regular = FontPath(L"segoeui.ttf"), bold = FontPath(L"segoeuib.ttf"), heading = FontPath(L"segoeuisl.ttf");
#ifdef PMW3_RENDERER_TEST_SEAMS
    if (missing_fonts_for_test & protocol::FontRegularBuiltin) regular.clear();
    if (missing_fonts_for_test & protocol::FontBoldRegular) bold.clear();
    if (missing_fonts_for_test & protocol::FontHeadingRegular) heading.clear();
#endif
    auto& io = ImGui::GetIO();
    font_fallbacks_ = 0;
    regular_ = LoadFont(io.Fonts,regular,12);
    if (!regular_) {
        ImFontConfig config; config.SizePixels = 12;
        regular_ = io.Fonts->AddFontDefault(&config); font_fallbacks_ |= protocol::FontRegularBuiltin;
    }
    bold_ = LoadFont(io.Fonts,bold,12);
    if (!bold_) { bold_ = regular_; font_fallbacks_ |= protocol::FontBoldRegular; }
    heading_ = LoadFont(io.Fonts,heading,24);
    if (!heading_) { heading_ = regular_; font_fallbacks_ |= protocol::FontHeadingRegular; }
    if (!regular_ || !bold_ || !heading_) return false;
    io.FontDefault = regular_;
    metrics_ = MeasureMetro(regular_,bold_,heading_,menu_);
    layout_valid_ = false;
#ifdef PMW3_RENDERER_TEST_SEAMS
    ++natural_measurements;
    fonts_from_windows = font_fallbacks_ == 0;
#endif
    return true;
}
void MetroUi::Shutdown() { context_ = nullptr; regular_ = bold_ = heading_ = nullptr; layout_valid_ = false; }
bool MetroUi::Escape() {
    if (!context_ || ImGui::GetCurrentContext() != context_) return false;
    if (settings_.appearance_open) { settings_.appearance_open = false; return true; }
    if (settings_.panel_open) { settings_.panel_open = false; return true; }
    return false;
}
void MetroUi::Track() {
#ifdef PMW3_RENDERER_TEST_SEAMS
    if (ImGui::GetCurrentContext()->CurrentWindow->SkipItems) return;
    if (item_count >= std::min(capture_limit_for_test,items.size()))
        throw std::length_error("Metro control capture capacity exceeded");
    {
        const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
        items[item_count++] = {ImGui::GetItemID(), {lo.x,lo.y,hi.x-lo.x,hi.y-lo.y},
            (ImGui::GetCurrentContext()->LastItemData.ItemFlags & ImGuiItemFlags_Disabled) == 0};
    }
#endif
}
void MetroUi::FeatureTooltip() {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) return;
    const auto* status = controls_.Status(row_->feature);
    if (!status) { ImGui::SetTooltip("Waiting for runtime state"); return; }
    const auto& control = controls_.Control(row_->feature,row_->kind);
    ImGui::BeginTooltip();
    ImGui::TextUnformatted(FeatureLabel(*row_));
    ImGui::Text("Availability: %s",status->availability == FeatureAvailability::Available ? "Available" : status->availability == FeatureAvailability::Unknown ? "Unknown" : "Unavailable");
    if (row_->kind == RowKind::Lock) ImGui::Text("Requested: %s / Applied: %s",status->lock_requested ? "Locked" : "Unlocked",status->lock_applied ? "Locked" : "Unlocked");
    else if (row_->kind == RowKind::Toggle) ImGui::Text("Requested: %s / Applied: %s",status->enabled_requested ? "On" : "Off",status->enabled_applied ? "On" : "Off");
    else if (row_->kind == RowKind::Multiplier) ImGui::Text("Requested: %.6gx / Applied: %.6gx",MultiplierFloat(static_cast<std::uint32_t>(status->requested_value)),MultiplierFloat(static_cast<std::uint32_t>(status->applied_value)));
    else ImGui::Text("Requested: %d / Applied: %d / Observed: %d",status->requested_value,status->applied_value,status->observed_value);
    ImGui::Text("Command: %s",OutcomeText(control.result));
    ImGui::Text("Runtime: %s",OutcomeText(status->last_outcome));
    ImGui::Text("Error: %s",FeatureErrorText(status->error));
    if (row_->kind == RowKind::Multiplier) ImGui::TextUnformatted("Range 0.1-10x. Editing does not enable the effect.");
    ImGui::EndTooltip();
}
void MetroUi::FeatureToggle(const char* label) {
    ImGui::PushID(label);
    const float available = ImGui::GetContentRegionAvail().x;
    const float control_width = std::min(62*scale_, available);
    const auto start = ImGui::GetCursorPos();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+std::max(1.0f, available-control_width-8*scale_));
    ImGui::TextUnformatted(label); ImGui::PopTextWrapPos();
    const float next = ImGui::GetCursorPosY();
    ImGui::SetCursorPos(ImVec2(start.x+available-control_width, start.y));
    const auto* status = controls_.Status(row_->feature);
    const bool lock = row_->kind == RowKind::Lock;
    const bool requested = status && (lock ? status->lock_requested : status->enabled_requested);
    const bool applied = status && (lock ? status->lock_applied : status->enabled_applied);
    const auto action = lock ? (requested ? CommandAction::ClearLock : CommandAction::SetLock) : CommandAction::SetEnabled;
    auto& control = controls_.Control(row_->feature,row_->kind);
    ImGui::BeginDisabled(!controls_.Allowed(row_->feature,action));
    if (ImGui::InvisibleButton("##state", ImVec2(control_width, 23*scale_))) {
        if (lock && !requested) controls_.Apply(row_->feature,RowKind::Lock,now_);
        else controls_.Send(row_->feature,action,lock ? 0u : requested ? 0u : 1u,now_);
    }
    Track(); ImGui::EndDisabled();
    const auto lo = ImGui::GetItemRectMin(); auto* draw = ImGui::GetWindowDrawList();
    const auto muted = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const bool failed = FailureMarker(control.result);
    draw->AddText(lo, muted, !status ? "--" : control.pending ? "..." : failed ? "!" : requested && !applied ? "Arm" : requested ? "On" : "Off");
    const auto fill = requested ? ImGui::GetColorU32(ImGuiCol_Header) : muted;
    draw->AddRectFilled(ImVec2(lo.x+27*scale_,lo.y+3*scale_),ImVec2(lo.x+control_width,lo.y+20*scale_),fill,8*scale_);
    draw->AddCircleFilled(ImVec2(lo.x+(requested ? control_width-9*scale_ : 36*scale_),lo.y+11.5f*scale_),4.5f*scale_,
        requested ? ImGui::ColorConvertFloat4ToU32(MetroAccentInk(ImGui::GetStyleColorVec4(ImGuiCol_Header))) : ImGui::GetColorU32(ImGuiCol_WindowBg));
    FeatureTooltip();
    ImGui::SetCursorPosY(std::max(next, start.y+31*scale_)-ImGui::GetStyle().ItemSpacing.y);
    ImGui::Dummy(ImVec2(0,0));
    ImGui::PopID();
}
void MetroUi::FeatureField(const char* label) {
    ImGui::PushID(label);
    const auto start = ImGui::GetCursorPos();
    const float available = ImGui::GetContentRegionAvail().x;
    const bool compact = available < 340*scale_;
    const float input_x = start.x+available-170*scale_;
    ImGui::PushTextWrapPos(start.x+std::max(1.0f,compact ? available : available-178*scale_));
    ImGui::TextWrapped("%s",label); ImGui::PopTextWrapPos();
    const float label_bottom = ImGui::GetCursorPosY();
#ifdef PMW3_RENDERER_TEST_SEAMS
    const auto label_lo = ImGui::GetItemRectMin(), label_hi = ImGui::GetItemRectMax();
    field_label = {label_lo.x,label_lo.y,label_hi.x-label_lo.x,label_hi.y-label_lo.y};
#endif
    if (!compact) ImGui::SetCursorPos(ImVec2(input_x,start.y));
    const bool stacked = available < 220*scale_;
    const float field_width = stacked ? available : std::max(1.0f, (compact ? available : 170*scale_)-88*scale_);
    const bool multiplier = row_->kind == RowKind::Multiplier;
    auto& control = controls_.Control(row_->feature,row_->kind);
    ImGui::BeginDisabled(!controls_.Allowed(row_->feature,multiplier ? CommandAction::SetMultiplier : CommandAction::SetValue));
    ImGui::SetNextItemWidth(field_width);
    if (ImGui::InputTextWithHint("##value","--",control.edit,sizeof(control.edit))) control.dirty = true;
    Track(); FeatureTooltip();
#ifdef PMW3_RENDERER_TEST_SEAMS
    const auto value_lo = ImGui::GetItemRectMin(), value_hi = ImGui::GetItemRectMax();
    field_value = {value_lo.x,value_lo.y,value_hi.x-value_lo.x,value_hi.y-value_lo.y};
#endif
    if (!stacked) ImGui::SameLine();
    if (ImGui::Button(control.pending ? "Pending" : "Apply", ImVec2(stacked ? available : 80*scale_, 0))) controls_.Apply(row_->feature,row_->kind,now_);
    Track(); ImGui::EndDisabled(); FeatureTooltip();
    if (!compact) {
        ImGui::SetCursorPosY(std::max(label_bottom,ImGui::GetCursorPosY())-ImGui::GetStyle().ItemSpacing.y);
        ImGui::Dummy(ImVec2(0,0));
    }
    ImGui::PopID();
}
void MetroUi::FeatureSelector(const char* label, const char* button) {
    ImGui::TextWrapped("%s",label);
    auto& control = controls_.Control(row_->feature,row_->kind);
    const auto& powerups = kPowerUps;
    const bool power = row_->feature == FeatureId::GivePowerUp;
    const auto* status = controls_.Status(row_->feature);
    const bool pending = control.pending || (status && status->apply_state == FeatureApplyState::Pending);
    const char* preview = "Select a level";
    if (power) for (const auto& choice : powerups) if (choice.id == control.selection) preview = choice.name;
    if (!power) for (const auto& level : kLevelChoices)
        if (!level.heading && level.id == control.selection) preview = level.name;
    ImGui::BeginDisabled(!controls_.Connected() || pending); ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##selection",preview)) {
        if (power) for (const auto& choice : powerups) {
            if (ImGui::Selectable(choice.name,control.selection == choice.id)) control.selection = choice.id;
        } else for (const auto& level : kLevelChoices) {
            if (level.heading) ImGui::TextDisabled("%s",level.name);
            else if (ImGui::Selectable(level.name,control.selection == level.id)) control.selection = level.id;
        }
        ImGui::EndCombo();
    }
    Track(); ImGui::EndDisabled();
    ImGui::BeginDisabled(!controls_.Allowed(row_->feature,CommandAction::Invoke));
    if (ImGui::Button(pending ? "Pending" : button, ImVec2(-1, 28*scale_))) controls_.Send(row_->feature,CommandAction::Invoke,control.selection,now_);
    Track(); ImGui::EndDisabled(); FeatureTooltip();
}
void MetroUi::Panel() {
    const auto& category = menu_[settings_.category];
    if (category.bottom_align) {
        const float height = std::ceil(RowsHeight(category.rows,ImGui::GetContentRegionAvail().x,scale_,regular_)-ImGui::GetStyle().ItemSpacing.y)+1;
        ImGui::SetCursorPosY(ImGui::GetCursorPosY()+std::max(0.0f,ImGui::GetContentRegionAvail().y-height));
    }
    for (const auto& row : category.rows) {
        row_ = &row;
        ImGui::PushID(static_cast<int>(row.feature)); ImGui::PushID(static_cast<int>(row.kind));
        switch (row.kind) {
        case RowKind::Value: case RowKind::Multiplier: FeatureField(FeatureLabel(row)); break;
        case RowKind::Toggle: case RowKind::Lock: FeatureToggle(FeatureLabel(row)); break;
        case RowKind::Selector: FeatureSelector(FeatureLabel(row),row.action); break;
        default: break;
        }
        ImGui::PopID(); ImGui::PopID();
    }
    row_ = nullptr;
}
void MetroUi::Appearance() {
    const auto& box = layout_.appearance;
    ImGui::SetNextWindowPos(ImVec2(box.x, box.y)); ImGui::SetNextWindowSize(ImVec2(box.width, box.height));
    ImGui::Begin("Appearance", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
    ImGui::PushFont(heading_, 24*scale_);
    const auto title = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##drag", ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x-32*scale_), 36*scale_)); Track();
    ImGui::GetWindowDrawList()->AddText(title, ImGui::GetColorU32(ImGuiCol_Text), "Appearance");
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        settings_.appearance_position.x = (box.x+ImGui::GetIO().MouseDelta.x)/scale_;
        settings_.appearance_position.y = (box.y+ImGui::GetIO().MouseDelta.y)/scale_;
    }
    ImGui::PopFont(); ImGui::SameLine();
    if (ImGui::Button("x##close", ImVec2(26*scale_, 26*scale_))) settings_.appearance_open = false; Track();
    ImGui::Spacing();
    auto combo = [&](const char* label, auto name, int count, int& selected) {
        ImGui::PushID(label); ImGui::TextUnformatted(label);
        if (ImGui::GetContentRegionAvail().x >= (metrics_.appearance_label_width+16+metrics_.appearance_field_width)*scale_) {
            ImGui::SameLine(); ImGui::SetCursorPosX(std::round((14+metrics_.appearance_label_width+16)*scale_));
        }
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##choice", name(selected))) {
            for (int i = 0; i < count; ++i) {
                const auto lo = ImGui::GetCursorScreenPos();
                const bool hover = ImGui::IsMouseHoveringRect(lo, ImVec2(lo.x+ImGui::GetContentRegionAvail().x,lo.y+ImGui::GetTextLineHeightWithSpacing()));
                const auto fill = ImGui::GetStyleColorVec4(hover ? (ImGui::GetIO().MouseDown[0] ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered) : ImGuiCol_Header);
                const bool colored = selected == i || hover;
                if (colored) ImGui::PushStyleColor(ImGuiCol_Text, MetroAccentInk(fill));
                if (ImGui::Selectable(name(i), selected == i)) selected = i;
                if (colored) ImGui::PopStyleColor();
            }
            ImGui::EndCombo();
        }
        Track(); ImGui::PopID();
    };
    constexpr const char* themes[]{"Dark", "Light"}; int theme = settings_.light ? 1 : 0;
    combo("Theme", [&](int i) { return themes[i]; }, static_cast<int>(std::size(themes)), theme); settings_.light = theme != 0;
    combo("Accent", [](int i) { return kMetroAccents[i].name; }, static_cast<int>(std::size(kMetroAccents)), settings_.accent);
    int size_choice = SizeIndex(settings_.size_percent);
    combo("UI size", [](int i) { return sizes[i].name; }, static_cast<int>(std::size(sizes)), size_choice);
    settings_.size_percent = sizes[size_choice].percent;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Body text: %.1f px at the current scale.",12*scale_);
    int shortcut_choice = 0;
    for (std::size_t i = 0; i < std::size(protocol::kOverlayShortcuts); ++i)
        if (settings_.shortcut == protocol::kOverlayShortcuts[i].key) shortcut_choice = static_cast<int>(i);
    combo("Shortcut", [](int i) { return protocol::kOverlayShortcuts[i].name; },
        static_cast<int>(std::size(protocol::kOverlayShortcuts)), shortcut_choice);
    settings_.shortcut = protocol::kOverlayShortcuts[shortcut_choice].key;
    ImGui::TextUnformatted("Style"); ImGui::TextWrapped("Metro / Windows 8-10");
    ImGui::Spacing(); ImGui::PushStyleColor(ImGuiCol_Text,Grey(settings_.light ? 100/255.0f : 170/255.0f));
    ImGui::TextWrapped("%s",appearance_help); ImGui::PopStyleColor();
    ImGui::End();
}
void MetroUi::UpdateLayout(ImVec2 viewport) {
    if (!context_ || viewport.x <= 0 || viewport.y <= 0) return;
    settings_.size_percent = std::max(minimum_size,std::min(maximum_size,settings_.size_percent));
    const bool resized = viewport.x != layout_viewport_.x || viewport.y != layout_viewport_.y;
    const bool same_settings = settings_.category == layout_settings_.category &&
        settings_.panel_open == layout_settings_.panel_open && settings_.size_percent == layout_settings_.size_percent &&
        settings_.appearance_position.x == layout_settings_.appearance_position.x &&
        settings_.appearance_position.y == layout_settings_.appearance_position.y &&
        settings_.light == layout_settings_.light && settings_.accent == layout_settings_.accent &&
        settings_.appearance_open == layout_settings_.appearance_open;
    if (!layout_valid_ || resized || !same_settings) {
        // Hysteresis belongs only to a pure resize, never an explicit preference change.
        const float previous = layout_valid_ && resized && same_settings ? layout_.scale : 0;
        layout_ = LayoutMetro(viewport,settings_,regular_,bold_,menu_,&metrics_,previous);
        layout_viewport_ = viewport; layout_settings_ = settings_; layout_valid_ = true;
#ifdef PMW3_RENDERER_TEST_SEAMS
        ++layout_updates;
#endif
    }
}
void MetroUi::Draw(bool visible, ImVec2 viewport, double seconds) {
    now_ = GetTickCount64(); controls_.Refresh(now_);
#ifdef PMW3_RENDERER_TEST_SEAMS
    item_count = 0;
#endif
    if (!visible || !context_ || viewport.x <= 0 || viewport.y <= 0) return;
    const int category_count = static_cast<int>(menu_.size);
    settings_.category = std::max(0, std::min(category_count-1, settings_.category));
    settings_.accent = std::max(0, std::min(static_cast<int>(std::size(kMetroAccents))-1, settings_.accent));
    if (kMetroAccents[settings_.accent].mode == AccentMode::Rainbow && previous_accent_ != settings_.accent) rainbow_start_ = seconds;
    previous_accent_ = settings_.accent;
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Tab)) {
        settings_.category = (settings_.category+(ImGui::GetIO().KeyShift ? category_count-1 : 1))%category_count; settings_.panel_open = true;
    }
    UpdateLayout(viewport);
    scale_ = layout_.scale;
    const float s = scale_;
    const auto saved_style = ImGui::GetStyle();
    auto& style = ImGui::GetStyle();
    if (settings_.light) ImGui::StyleColorsLight(); else ImGui::StyleColorsDark();
    style.WindowPadding = ImVec2(std::round(14*s),std::round(12*s)); style.FramePadding = ImVec2(std::round(7*s),std::round(4*s));
    style.ItemSpacing = ImVec2(std::round(8*s),std::round(7*s)); style.WindowRounding = style.ChildRounding = style.FrameRounding = style.PopupRounding = 0;
    style.WindowBorderSize = style.ChildBorderSize = style.PopupBorderSize = std::max(1.0f,std::round(s)); style.ScrollbarSize = std::round(12*s);
    style.FontScaleMain = style.FontScaleDpi = 1;
    const auto accent = MetroAccent(settings_.accent, seconds-rainbow_start_), ink = MetroAccentInk(accent);
    style.Colors[ImGuiCol_WindowBg] = style.Colors[ImGuiCol_ChildBg] = Grey(settings_.light ? 250/255.0f : 32/255.0f);
    style.Colors[ImGuiCol_Text] = Grey(settings_.light ? 30/255.0f : 242/255.0f);
    style.Colors[ImGuiCol_Border] = Grey(settings_.light ? 205/255.0f : 74/255.0f);
    style.Colors[ImGuiCol_FrameBg] = Grey(settings_.light ? 1 : 47/255.0f);
    style.Colors[ImGuiCol_Button] = Grey(settings_.light ? 228/255.0f : 63/255.0f);
    style.Colors[ImGuiCol_ButtonHovered] = Grey(settings_.light ? 215/255.0f : 82/255.0f);
    style.Colors[ImGuiCol_ButtonActive] = Grey(settings_.light ? 185/255.0f : 110/255.0f);
    style.Colors[ImGuiCol_Header] = accent; style.Colors[ImGuiCol_HeaderHovered] = Blend(accent, ink, 0.18f);
    style.Colors[ImGuiCol_HeaderActive] = Blend(accent, ink, 0.36f);
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0,0), viewport, IM_COL32(0,0,0,204));
    ImGui::PushFont(regular_, 12*s);
    ImGui::SetNextWindowPos(ImVec2(0,0)); ImGui::SetNextWindowSize(viewport);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0,0));
    ImGui::Begin("##Metro", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::SetNextWindowContentSize(ImVec2(0,layout_.content_height));
    ImGui::BeginChild("##canvas", ImVec2(viewport.x,layout_.scroll_height), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    const auto color = ImGui::ColorConvertFloat4ToU32(accent);
#ifdef PMW3_RENDERER_TEST_SEAMS
    const int header_start = draw->VtxBuffer.Size;
#endif
    const float header_width = std::max(1.0f,viewport.x-2*layout_.margin-(layout_.scrolls ? 12*s : 0));
    draw->AddText(regular_,layout_.title_size,ImVec2(origin.x+layout_.title.x,origin.y+layout_.title.y),color,project_name,nullptr,header_width);
    draw->AddText(regular_,12*s,ImVec2(origin.x+layout_.version.x,origin.y+layout_.version.y),color,build::kDisplayVersion,nullptr,
        std::max(1.0f,viewport.x-layout_.margin-layout_.version.x));
    draw->AddText(bold_,(28.0f/3)*s,ImVec2(origin.x+layout_.repository.x,origin.y+layout_.repository.y),color,repository,nullptr,header_width);
#ifdef PMW3_RENDERER_TEST_SEAMS
    ImVec2 ink_min(FLT_MAX,FLT_MAX), ink_max(-FLT_MAX,-FLT_MAX);
    for (int i = header_start; i < draw->VtxBuffer.Size; ++i) {
        const auto p = draw->VtxBuffer[i].pos;
        ink_min.x = std::min(ink_min.x,p.x-origin.x); ink_min.y = std::min(ink_min.y,p.y-origin.y);
        ink_max.x = std::max(ink_max.x,p.x-origin.x); ink_max.y = std::max(ink_max.y,p.y-origin.y);
    }
    header_ink = {ink_min.x,ink_min.y,ink_max.x-ink_min.x,ink_max.y-ink_min.y};
#endif
    for (std::size_t i = 0; i < menu_.size; ++i) {
        const auto& tab = layout_.tabs[i]; ImGui::SetCursorScreenPos(ImVec2(origin.x+tab.x,origin.y+tab.y));
        const bool selected = settings_.panel_open && settings_.category == static_cast<int>(i);
        if (selected) ImGui::PushFont(bold_,12*s);
        if (ImGui::Button(menu_[i].name, ImVec2(tab.width,tab.height))) {
            if (selected) settings_.panel_open = false; else { settings_.category = static_cast<int>(i); settings_.panel_open = true; }
        }
        Track();
        const auto tab_lo = ImGui::GetItemRectMin(), tab_hi = ImGui::GetItemRectMax();
        const auto tab_ink = ImGui::GetColorU32(ImGuiCol_Text);
        const ImVec2 arrow(tab_hi.x-15*s,(tab_lo.y+tab_hi.y)/2);
        draw->AddLine(ImVec2(arrow.x-4*s,arrow.y-2*s),ImVec2(arrow.x,arrow.y+2*s),tab_ink,1.3f*s);
        draw->AddLine(ImVec2(arrow.x,arrow.y+2*s),ImVec2(arrow.x+4*s,arrow.y-2*s),tab_ink,1.3f*s);
        if (selected) {
            const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
            draw->AddRectFilled(ImVec2(lo.x+5*s,hi.y-3*s),ImVec2(hi.x-5*s,hi.y),color); ImGui::PopFont();
        }
    }
    if (settings_.panel_open) {
        const auto& panel = layout_.panel; ImGui::SetCursorScreenPos(ImVec2(origin.x+panel.x,origin.y+panel.y));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::round(14*s),std::round(12*s)));
        ImGui::BeginChild("##panel", ImVec2(panel.width,panel.height), ImGuiChildFlags_Borders, ImGuiWindowFlags_None);
        Panel(); ImGui::EndChild(); ImGui::PopStyleVar();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    const auto& footer = layout_.footer;
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(footer.x,footer.y),ImVec2(footer.x+footer.width,footer.y+footer.height),
        ImGui::GetColorU32(ImGuiCol_WindowBg));
    ImGui::SetCursorScreenPos(ImVec2(footer.x,footer.y));
    const float buttons = std::min(164*s,footer.width);
    const float gap = std::min(8*s,buttons*0.08f);
    const float reset_width = (buttons-gap)*100/156, appearance_width = buttons-gap-reset_width;
    const float button_y = layout_.stacked_footer ? std::min(22*s,footer.height*0.45f) : 0;
    const float button_height = std::max(1.0f,std::min(28*s,footer.height-button_y));
    if (!layout_.stacked_footer) ImGui::PushTextWrapPos(footer.x+std::max(1.0f,footer.width-buttons-16*s));
    ImGui::PushClipRect(ImVec2(footer.x,footer.y),ImVec2(footer.x+std::max(1.0f,footer.width-(layout_.stacked_footer ? 0 : buttons+16*s)),footer.y+std::min(22*s,footer.height)),true);
    ImGui::TextUnformatted(controls_.Message()); ImGui::PopClipRect(); Tooltip(controls_.Message());
    if (!layout_.stacked_footer) ImGui::PopTextWrapPos();
    ImGui::SetCursorScreenPos(ImVec2(std::max(footer.x,footer.x+footer.width-buttons),footer.y+button_y));
    ImGui::BeginDisabled(!controls_.Allowed(FeatureId::RuntimeControl,CommandAction::ResetAll));
    if (ImGui::Button("Reset",ImVec2(reset_width,button_height))) controls_.Send(FeatureId::RuntimeControl,CommandAction::ResetAll,0,now_);
    Track(); ImGui::EndDisabled(); Tooltip("Disable features and restore multiplier values to 1.5x, including saved preferences. HP/Lives and a started level transition are not undone.");
    ImGui::SameLine(0,gap);
    if (ImGui::Button("##Appearance",ImVec2(appearance_width,button_height))) settings_.appearance_open = !settings_.appearance_open;
    Track(); Tooltip("Appearance");
    const auto gear_lo = ImGui::GetItemRectMin(), gear_hi = ImGui::GetItemRectMax();
    const ImVec2 center((gear_lo.x+gear_hi.x)/2,(gear_lo.y+gear_hi.y)/2);
    draw = ImGui::GetWindowDrawList(); const auto gear_ink = ImGui::GetColorU32(ImGuiCol_Text);
    draw->AddCircle(center,5*s,gear_ink,16,1.5f*s); draw->AddCircle(center,2*s,gear_ink,12,1.2f*s);
    for (unsigned i = 0; i < 8; ++i) {
        const float angle = i*0.785398163f, x = std::cos(angle), y = std::sin(angle);
        draw->AddLine(ImVec2(center.x+x*5*s,center.y+y*5*s),ImVec2(center.x+x*8*s,center.y+y*8*s),gear_ink,2*s);
    }
    ImGui::End();
    if (settings_.appearance_open) Appearance();
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered() &&
        !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        const auto mouse = ImGui::GetIO().MousePos;
        const ImVec2 canvas_mouse(mouse.x-origin.x,mouse.y-origin.y);
        bool on_tab = false;
        for (const auto& tab : layout_.tabs) on_tab = on_tab || tab.Contains(canvas_mouse);
        if (!on_tab && !layout_.panel.Contains(canvas_mouse) && !layout_.footer.Contains(mouse) &&
            !(settings_.appearance_open && layout_.appearance.Contains(mouse))) settings_.panel_open = false;
    }
    ImGui::PopFont(); ImGui::GetStyle() = saved_style;
}
}
