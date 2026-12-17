#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include "profiles/pmw3_pal.hpp"

namespace pmw3_trainer::feature_sites {

// Behavior additions to the generated profile. Evidence: the pinned CT entries
// 4/7 and the matching executable/disassembly.
inline constexpr std::uint32_t kDamageGuardRva = 0x000D066B;
inline constexpr std::uint32_t kPowerUpTimerRva = 0x0018586B;
// The damage hook replaces only the first five bytes of the seven-byte TEST.
// Also assert the unchanged branches and the complete return epilogue.
inline constexpr std::array<std::uint8_t, 27> kDamageGuardBytes{
    0xF6, 0x80, 0x4C, 0x0A, 0x00, 0x00, 0x02, 0x75, 0x09,
    0x83, 0x3D, 0x44, 0xDE, 0x7C, 0x00, 0x01, 0x75, 0x09,
    0x33, 0xC0, 0x5E, 0x83, 0xC4, 0x20, 0xC2, 0x04, 0x00};
inline constexpr std::array<std::uint8_t, 6> kPowerUpTimerBytes{0xD9, 0x9D, 0xDC, 0x07, 0x00, 0x00};

inline constexpr std::size_t kDamageTestSize = 7;
static_assert(kDamageGuardBytes[kDamageTestSize] == 0x75 &&
              kDamageGuardBytes[kDamageTestSize + 1] < 0x80,
              "Recheck the damage continuation when the forward JNE changes.");
// Follow the pinned JNE's own displacement to its native zero-return path.
inline constexpr std::size_t kDamageReturnOffset =
    kDamageTestSize + 2 + kDamageGuardBytes[kDamageTestSize + 1];
static_assert(kDamageReturnOffset + 2 <= kDamageGuardBytes.size() &&
              kDamageGuardBytes[kDamageReturnOffset] == 0x33 &&
              kDamageGuardBytes[kDamageReturnOffset + 1] == 0xC0,
              "The damage branch must still land on XOR EAX,EAX.");
inline constexpr std::size_t kTimerContinueOffset = kPowerUpTimerBytes.size();
static_assert(kTimerContinueOffset == 6 && kPowerUpTimerBytes[0] == 0xD9 && kPowerUpTimerBytes[1] == 0x9D,
              "Recheck the timer continuation when FSTP [EBP+disp32] changes.");

// Multipliers: all four sites and the three consumer CALL assertions already occur
// in the generated profile spans. Only the hook allowlist grows; the profile remains pinned.
inline constexpr std::uint32_t kSpeedRva = 0x0018429A;
inline constexpr std::uint32_t kSpeedOperandRva = 0x00331B3C;
inline constexpr std::uint32_t kJumpRva = 0x000CE6CE;
inline constexpr std::uint32_t kBounceLaunchRva = 0x0015BA1F;
inline constexpr std::uint32_t kBounceUpdateRva = 0x0015B6E3;
constexpr std::array<std::uint8_t, 6> SpeedBytes(std::uint32_t operand) {
    return {0xD8, 0x0D, static_cast<std::uint8_t>(operand), static_cast<std::uint8_t>(operand >> 8),
            static_cast<std::uint8_t>(operand >> 16), static_cast<std::uint8_t>(operand >> 24)};
}
inline constexpr std::array<std::uint8_t, 6> kJumpBytes{0x8B, 0x8E, 0x78, 0x04, 0x00, 0x00};
inline constexpr std::array<std::uint8_t, 12> kBounceLaunchBytes{
    0xD9, 0x86, 0x78, 0x04, 0x00, 0x00, 0x8B, 0x96, 0x9C, 0x01, 0x00, 0x00};
inline constexpr std::array<std::uint8_t, 12> kBounceUpdateBytes{
    0x8B, 0x96, 0x78, 0x04, 0x00, 0x00, 0xD9, 0x87, 0xDC, 0x00, 0x00, 0x00};
inline constexpr std::size_t kMultiplierInstructionSize = kJumpBytes.size();
static_assert(kMultiplierInstructionSize == 6 && kBounceLaunchBytes.size() == 12 && kBounceUpdateBytes.size() == 12,
              "Recheck multiplier continuations when displaced instructions change.");

// Abilities: choose complete instruction entries before the CT's byte edits.
inline constexpr std::uint32_t kInfiniteBounceRva = 0x0012ECE3;
inline constexpr std::uint32_t kStrongestBounceRva = 0x00083383;
inline constexpr std::uint32_t kInstantChargeRva = 0x0015C229;
inline constexpr std::uint32_t kRollGroundRva = 0x0015C8B4;
inline constexpr std::uint32_t kRollAirRva = 0x0015CF9F;
inline constexpr std::uint32_t kInfiniteBounceFlagRva = 0x003CDD9C;
inline constexpr std::uint32_t kFullChargeRva = 0x0039967C;
inline constexpr std::uint32_t kChargeInputRva = 0x00399CF0;
inline constexpr std::uint32_t kRevVtableRva = 0x0033D54C;
inline constexpr std::uint32_t kRollAirGateRva = 0x003CDDB0;
inline constexpr std::uint32_t kRollGroundStopRva = 0x0015CC66;
inline constexpr std::uint32_t kRollAirInputRva = 0x0015CFC0;
inline constexpr std::array<std::uint8_t, 6> kBounceEntryBytes{0x39, 0xAE, 0xE0, 0x07, 0, 0};
inline constexpr std::array<std::uint8_t, 6> kStrongestBounceBytes{0x8B, 0x87, 0xD0, 0, 0, 0};
constexpr std::array<std::uint8_t, 6> AbsoluteEdxLoadBytes(std::uint32_t operand) {
    return {0x8B, 0x15, static_cast<std::uint8_t>(operand), static_cast<std::uint8_t>(operand >> 8),
            static_cast<std::uint8_t>(operand >> 16), static_cast<std::uint8_t>(operand >> 24)};
}
constexpr std::array<std::uint8_t, 5> AbsoluteEaxLoadBytes(std::uint32_t operand) {
    return {0xA1, static_cast<std::uint8_t>(operand), static_cast<std::uint8_t>(operand >> 8),
            static_cast<std::uint8_t>(operand >> 16), static_cast<std::uint8_t>(operand >> 24)};
}
constexpr std::array<std::uint8_t, 6> GroundExpiryBytes(std::uint32_t site, std::uint32_t stop) {
    const auto relative = stop - (site + 6);
    return {0x0F, 0x8B, static_cast<std::uint8_t>(relative), static_cast<std::uint8_t>(relative >> 8),
            static_cast<std::uint8_t>(relative >> 16), static_cast<std::uint8_t>(relative >> 24)};
}
inline constexpr std::size_t kBounceEntryContinueOffset = kBounceEntryBytes.size() + 6;
inline constexpr std::size_t kRollGroundContinueOffset = 6;
static_assert(kBounceEntryContinueOffset == 12 && kRollAirInputRva - kRollAirRva == 0x21 &&
              kRollGroundStopRva - (kRollGroundRva + kRollGroundContinueOffset) == 0x3AC,
              "Recheck ability continuations against the complete CT assertions.");

struct HookSiteDef { const char* name; std::uint32_t rva; const char* test_export; };
namespace profile = profiles::pmw3_pal;
inline constexpr HookSiteDef kHookSites[]{
    {"game-update",profile::kGameUpdateRva,"Pmw3TestGameUpdate"},
    {"player-update",profile::kPlayerUpdateRva,"Pmw3TestPlayerUpdate"},
    {"damage",kDamageGuardRva,"Pmw3TestDamageSite"}, {"power-up-timer",kPowerUpTimerRva,"Pmw3TestDurationSite"},
    {"speed",kSpeedRva,"Pmw3TestSpeedSite"}, {"jump",kJumpRva,"Pmw3TestJumpSite"},
    {"bounce-launch",kBounceLaunchRva,"Pmw3TestBounceLaunchSite"}, {"bounce-update",kBounceUpdateRva,"Pmw3TestBounceUpdateSite"},
    {"infinite-bounce",kInfiniteBounceRva,"Pmw3TestBounceEntrySite"}, {"strongest-bounce",kStrongestBounceRva,"Pmw3TestStrongestBounceSite"},
    {"instant-charge",kInstantChargeRva,"Pmw3TestChargeSite"}, {"roll-ground",kRollGroundRva,"Pmw3TestRollGroundSite"},
    {"roll-air",kRollAirRva,"Pmw3TestRollAirSite"},
    {"device-release",profile::kDeviceReleaseHookRva,nullptr},
    {"device-release-create-a",profile::kDeviceReleaseFailureAHookRva,nullptr},
    {"device-release-create-b",profile::kDeviceReleaseFailureBHookRva,nullptr},
    {"present",profile::kPresentHookRva,nullptr}, {"reset",profile::kResetHookRva,nullptr},
    {"input-poll",profile::kInputPollSiteRva,nullptr}, {"input-control",profile::kInputControlSiteRva,nullptr}};
constexpr std::uint32_t CoreHookCount() { std::uint32_t count = 0; for (const auto& site : kHookSites) if (site.test_export) ++count; return count; }
inline constexpr std::uint32_t kHookCount = CoreHookCount();
inline constexpr std::size_t kShippingHookCount = std::size(kHookSites);
constexpr bool UniqueHookSites() {
    for (std::size_t i=0;i<std::size(kHookSites);++i) for (std::size_t j=0;j<i;++j)
        if (std::string_view(kHookSites[i].name) == kHookSites[j].name || kHookSites[i].rva == kHookSites[j].rva) return false;
    return true;
}
static_assert(UniqueHookSites(),"Hook site names and RVAs must be unique");
}  // namespace pmw3_trainer::feature_sites
