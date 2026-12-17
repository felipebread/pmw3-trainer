#pragma once
#include "protocol/features.hpp"
#include "profiles/pmw3_pal.hpp"
#include <array>
namespace pmw3_trainer::ui {
struct LevelChoice { std::uint32_t id; const char* name; bool heading; };
constexpr bool IsLevelHeading(const profiles::pmw3_pal::LevelRecord& row) {
    return !row.label && row.world && row.world[0] == '#';
}
constexpr std::size_t LevelChoiceCount() {
    std::size_t count = 0;
    for (const auto& row : profiles::pmw3_pal::kLevelRecords)
        if (IsLevelHeading(row) || (row.label && protocol::ValidLevelId(row.id))) ++count;
    return count;
}
constexpr auto MakeLevelChoices() {
    std::array<LevelChoice,LevelChoiceCount()> choices{}; std::size_t i = 0;
    for (const auto& row : profiles::pmw3_pal::kLevelRecords) {
        if (IsLevelHeading(row)) choices[i++] = {row.id,row.world+1,true};
        else if (row.label && protocol::ValidLevelId(row.id)) choices[i++] = {row.id,row.label,false};
    }
    return choices;
}
inline constexpr auto kLevelChoices = MakeLevelChoices();
}
