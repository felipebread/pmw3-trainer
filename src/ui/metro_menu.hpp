#pragma once
#include "imgui.h"
#include "protocol/runtime.hpp"
#include <cstddef>
#include <iterator>
#include <string_view>

namespace pmw3_trainer::ui {
template<class T> struct MenuView {
    const T* data = nullptr;
    std::size_t size = 0;
    constexpr const T* begin() const { return data; }
    constexpr const T* end() const { return size ? data+size : data; }
    constexpr const T& operator[](std::size_t index) const { return data[index]; }
};
template<class T, std::size_t N> constexpr MenuView<T> MenuItems(const T (&items)[N]) { return {items,N}; }

using RowKind = protocol::ControlKind;
struct FeatureRow {
    RowKind kind;
    const char* label;
    protocol::FeatureId feature;
    const char* action = nullptr;
};
constexpr const char* FeatureLabel(const FeatureRow& row) { return row.label ? row.label : protocol::FeatureName(row.feature); }
struct CategoryDef {
    const char* name;
    MenuView<FeatureRow> rows;
    float minimum_tab_width;
    bool bottom_align = false;
};
using CategoryMenu = MenuView<CategoryDef>;
using protocol::FeatureId;
inline constexpr FeatureRow kPacManRows[]{
    {RowKind::Value,nullptr,FeatureId::Hp}, {RowKind::Value,nullptr,FeatureId::Lives},
    {RowKind::Lock,"Lock HP",FeatureId::Hp}, {RowKind::Lock,"Lock lives",FeatureId::Lives},
    {RowKind::Toggle,nullptr,FeatureId::DisableDamage}};
inline constexpr FeatureRow kPowerRows[]{
    {RowKind::Toggle,nullptr,FeatureId::InfinitePowerUpDuration},
    {RowKind::Selector,nullptr,FeatureId::GivePowerUp,"Give"}};
inline constexpr FeatureRow kPhysicsRows[]{
    {RowKind::Toggle,nullptr,FeatureId::SuperSpeed}, {RowKind::Multiplier,"Speed multiplier",FeatureId::SuperSpeed},
    {RowKind::Toggle,nullptr,FeatureId::SuperJump}, {RowKind::Multiplier,"Jump multiplier",FeatureId::SuperJump}};
inline constexpr FeatureRow kAbilityRows[]{
    {RowKind::Toggle,nullptr,FeatureId::InfiniteBouncing},
    {RowKind::Toggle,nullptr,FeatureId::SuperBounce}, {RowKind::Multiplier,"Bounce height multiplier",FeatureId::SuperBounce},
    {RowKind::Toggle,nullptr,FeatureId::AlwaysStrongestBounce},
    {RowKind::Toggle,nullptr,FeatureId::InstantRevRollCharging},
    {RowKind::Toggle,nullptr,FeatureId::InfiniteRevRollTime}};
inline constexpr FeatureRow kGameRows[]{{RowKind::Selector,nullptr,FeatureId::ChangeLevel,"Load level"}};
inline constexpr CategoryDef kMetroCategories[]{
    {"Pac-Man",MenuItems(kPacManRows),104}, {"Power-ups",MenuItems(kPowerRows),116},
    {"Physics",MenuItems(kPhysicsRows),116}, {"Abilities",MenuItems(kAbilityRows),108},
    {"Game",MenuItems(kGameRows),90,true}};

enum class AccentMode { Fixed, Rainbow };
struct AccentDef { const char* name; ImVec4 color; AccentMode mode = AccentMode::Fixed; };
inline constexpr AccentDef kMetroAccents[]{
    {"Purple",{116/255.0f,77/255.0f,169/255.0f,1}}, {"Blue",{0,103/255.0f,192/255.0f,1}},
    {"Teal",{0,128/255.0f,110/255.0f,1}}, {"Brown",{151/255.0f,91/255.0f,64/255.0f,1}},
    {"Pink",{225/255.0f,76/255.0f,150/255.0f,1}}, {"Yellow",{246/255.0f,211/255.0f,45/255.0f,1}},
    {"Red",{210/255.0f,55/255.0f,55/255.0f,1}}, {"Rainbow RGB",{},AccentMode::Rainbow}};
constexpr int MetroAccentIndex(std::string_view name) {
    for (std::size_t i = 0; i < std::size(kMetroAccents); ++i) if (name == kMetroAccents[i].name) return static_cast<int>(i);
    return -1;
}
inline constexpr int kDefaultMetroAccent = MetroAccentIndex("Yellow");
inline constexpr int kRainbowMetroAccent = MetroAccentIndex("Rainbow RGB");
static_assert(kDefaultMetroAccent >= 0 && kRainbowMetroAccent >= 0);
}
