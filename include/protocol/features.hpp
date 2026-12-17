#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string_view>

namespace pmw3_trainer::protocol {
// Stable wire IDs. Metadata, not enum position, determines status order.
enum class FeatureId : std::uint32_t {
    RuntimeProbe=1, RuntimeControl=2, Hp=3, Lives=4, DisableDamage=5, InfinitePowerUpDuration=6,
    SuperSpeed=7, SuperJump=8, SuperBounce=9, InfiniteBouncing=10, AlwaysStrongestBounce=11,
    InstantRevRollCharging=12, InfiniteRevRollTime=13, GivePowerUp=14, ChangeLevel=15
};
enum class CommandAction : std::uint32_t {
    Probe=1, SetValue=2, SetLock=3, ClearLock=4, ResetAll=5, SetEnabled=6,
    SetMultiplier=7, SetMultiplierDiagnostics=8, Invoke=9, SetRendererDiagnostics=10
};
enum class ValueKind { None, Boolean, Integer, Multiplier, PowerUp, Level };
enum class ControlKind { Value, Toggle, Lock, Multiplier, Selector, Reset, Diagnostics, Probe, RendererDiagnostics };
enum class PayloadKind { None, Integer, Boolean, Multiplier, PowerUp, Level };
enum class CommandStage { BeforeUpdate, AfterUpdate, PlayerUpdate };
enum class FeatureModule { Control, Values, Behaviors, Multipliers, Abilities, Engine };
struct ActionDef {
    CommandAction action;
    PayloadKind payload;
    CommandStage stage;
    ControlKind control;
    const char* cli;
    const char* argument;
    const char* help;
};
struct ActionView {
    const ActionDef* data; std::size_t size;
    constexpr const ActionDef* begin() const { return data; }
    constexpr const ActionDef* end() const { return data+size; }
};
template<std::size_t N> constexpr ActionView Actions(const ActionDef (&rows)[N]) { return {rows,N}; }
using A = CommandAction; using P = PayloadKind; using S = CommandStage; using C = ControlKind;
inline constexpr ActionDef kProbeActions[]{{A::Probe,P::None,S::AfterUpdate,C::Probe,nullptr,"","Probe runtime"}};
inline constexpr ActionDef kControlActions[]{
    {A::ResetAll,P::None,S::BeforeUpdate,C::Reset,"--reset-features","","Disable features/locks and reset saved multipliers to 1.5x; preserve HP/Lives and started transitions."},
    {A::SetMultiplierDiagnostics,P::Boolean,S::BeforeUpdate,C::Diagnostics,"--multiplier-diagnostics","0|1","Capture multiplier diagnostics; off by default."},
    {A::SetRendererDiagnostics,P::Boolean,S::BeforeUpdate,C::RendererDiagnostics,"--renderer-diagnostics","0|1","Start a fresh renderer timing capture / stop and retain results; off by default."}};
inline constexpr ActionDef kHpActions[]{
    {A::SetValue,P::Integer,S::AfterUpdate,C::Value,"--set-hp","N","Write HP once."},
    {A::SetLock,P::Integer,S::AfterUpdate,C::Lock,"--lock-hp","N","Maintain HP at the target."},
    {A::ClearLock,P::None,S::BeforeUpdate,C::Lock,"--unlock-hp","","Stop the HP lock."}};
inline constexpr ActionDef kLivesActions[]{
    {A::SetValue,P::Integer,S::AfterUpdate,C::Value,"--set-lives","N","Write Lives once."},
    {A::SetLock,P::Integer,S::AfterUpdate,C::Lock,"--lock-lives","N","Maintain Lives at the target."},
    {A::ClearLock,P::None,S::BeforeUpdate,C::Lock,"--unlock-lives","","Stop the Lives lock."}};
inline constexpr ActionDef kDamageActions[]{{A::SetEnabled,P::Boolean,S::BeforeUpdate,C::Toggle,"--disable-damage","0|1","Enable/disable damage protection."}};
inline constexpr ActionDef kDurationActions[]{{A::SetEnabled,P::Boolean,S::BeforeUpdate,C::Toggle,"--infinite-powerup-duration","0|1","Suspend/restore power-up timer writes."}};
inline constexpr ActionDef kSpeedActions[]{
    {A::SetEnabled,P::Boolean,S::BeforeUpdate,C::Toggle,"--super-speed","0|1","Enable/disable Super Speed."},
    {A::SetMultiplier,P::Multiplier,S::BeforeUpdate,C::Multiplier,"--speed-multiplier","N","Set 0.1-10x, default 1.5x; does not enable."}};
inline constexpr ActionDef kJumpActions[]{
    {A::SetEnabled,P::Boolean,S::BeforeUpdate,C::Toggle,"--super-jump","0|1","Enable/disable Super Jump."},
    {A::SetMultiplier,P::Multiplier,S::BeforeUpdate,C::Multiplier,"--jump-multiplier","N","Set 0.1-10x, default 1.5x; does not enable."}};
inline constexpr ActionDef kBounceActions[]{
    {A::SetEnabled,P::Boolean,S::BeforeUpdate,C::Toggle,"--super-bounce","0|1","Enable/disable Super Bounce."},
    {A::SetMultiplier,P::Multiplier,S::BeforeUpdate,C::Multiplier,"--bounce-multiplier","N","Set 0.1-10x, default 1.5x; does not enable."}};
inline constexpr ActionDef kInfiniteBounceActions[]{{A::SetEnabled,P::Boolean,S::BeforeUpdate,C::Toggle,"--infinite-bouncing","0|1","Remove/restore the native bounce limit."}};
inline constexpr ActionDef kStrongestActions[]{{A::SetEnabled,P::Boolean,S::BeforeUpdate,C::Toggle,"--strongest-bounce","0|1","Select the strongest normal bounce."}};
inline constexpr ActionDef kChargeActions[]{{A::SetEnabled,P::Boolean,S::BeforeUpdate,C::Toggle,"--instant-rev-roll-charge","0|1","Fully charge normal Rev Roll."}};
inline constexpr ActionDef kRollActions[]{{A::SetEnabled,P::Boolean,S::BeforeUpdate,C::Toggle,"--infinite-rev-roll-time","0|1","Skip normal Rev Roll timeout."}};
inline constexpr ActionDef kPowerActions[]{{A::Invoke,P::PowerUp,S::PlayerUpdate,C::Selector,"--give-powerup","ID","Give one power-up on current-player Update."}};
inline constexpr ActionDef kLevelActions[]{{A::Invoke,P::Level,S::BeforeUpdate,C::Selector,"--change-level","ID","Load a pinned destination and observe arrival; never retries."}};
struct FeatureDef {
    FeatureId id; const char* name; ValueKind value; FeatureModule module; bool status;
    ActionView actions;
};
inline constexpr FeatureDef kFeatures[]{
    {FeatureId::RuntimeProbe,"Runtime probe",ValueKind::None,FeatureModule::Control,false,Actions(kProbeActions)},
    {FeatureId::RuntimeControl,"Reset",ValueKind::None,FeatureModule::Control,false,Actions(kControlActions)},
    {FeatureId::Hp,"HP",ValueKind::Integer,FeatureModule::Values,true,Actions(kHpActions)},
    {FeatureId::Lives,"Lives",ValueKind::Integer,FeatureModule::Values,true,Actions(kLivesActions)},
    {FeatureId::DisableDamage,"Disable Damage",ValueKind::Boolean,FeatureModule::Behaviors,true,Actions(kDamageActions)},
    {FeatureId::InfinitePowerUpDuration,"Infinite Power-up Duration",ValueKind::Boolean,FeatureModule::Behaviors,true,Actions(kDurationActions)},
    {FeatureId::SuperSpeed,"Super Speed",ValueKind::Multiplier,FeatureModule::Multipliers,true,Actions(kSpeedActions)},
    {FeatureId::SuperJump,"Super Jump",ValueKind::Multiplier,FeatureModule::Multipliers,true,Actions(kJumpActions)},
    {FeatureId::SuperBounce,"Super Bounce",ValueKind::Multiplier,FeatureModule::Multipliers,true,Actions(kBounceActions)},
    {FeatureId::InfiniteBouncing,"Infinite Bouncing",ValueKind::Boolean,FeatureModule::Abilities,true,Actions(kInfiniteBounceActions)},
    {FeatureId::AlwaysStrongestBounce,"Always Strongest Bounce",ValueKind::Boolean,FeatureModule::Abilities,true,Actions(kStrongestActions)},
    {FeatureId::InstantRevRollCharging,"Instant Rev Roll Charging",ValueKind::Boolean,FeatureModule::Abilities,true,Actions(kChargeActions)},
    {FeatureId::InfiniteRevRollTime,"Infinite Rev Roll Time",ValueKind::Boolean,FeatureModule::Abilities,true,Actions(kRollActions)},
    {FeatureId::GivePowerUp,"Give Power-Up",ValueKind::PowerUp,FeatureModule::Engine,true,Actions(kPowerActions)},
    {FeatureId::ChangeLevel,"Change Level",ValueKind::Level,FeatureModule::Engine,true,Actions(kLevelActions)}};
constexpr const FeatureDef* FindFeature(FeatureId id) { for (const auto& row : kFeatures) if (row.id == id) return &row; return nullptr; }
constexpr const char* FeatureName(FeatureId id) { const auto* row = FindFeature(id); return row ? row->name : "Unknown"; }
constexpr const ActionDef* FindAction(FeatureId id,CommandAction action) {
    const auto* row = FindFeature(id); if (row) for (const auto& spec : row->actions) if (spec.action == action) return &spec; return nullptr;
}
constexpr const ActionDef* FindControl(FeatureId id,ControlKind control) {
    const auto* row = FindFeature(id); if (row) for (const auto& spec : row->actions) if (spec.control == control) return &spec; return nullptr;
}
constexpr ControlKind DefaultControl(FeatureId id) {
    const auto* row = FindFeature(id);
    if (row) for (const auto& spec : row->actions) if (spec.action == A::SetValue || spec.action == A::SetMultiplier || spec.action == A::Invoke) return spec.control;
    return row ? row->actions.data[0].control : C::Probe;
}
constexpr std::uint32_t StatusCount() { std::uint32_t count = 0; for (const auto& row : kFeatures) if (row.status) ++count; return count; }
inline constexpr std::uint32_t kFeatureStatusCount = StatusCount();
constexpr std::size_t StatusIndex(FeatureId id) {
    std::size_t index = 0; for (const auto& row : kFeatures) if (row.status) { if (row.id == id) return index; ++index; } return kFeatureStatusCount;
}
constexpr std::size_t ControlCount() {
    std::size_t count = 0;
    for (const auto& row : kFeatures) for (std::size_t i = 0; i < row.actions.size; ++i) {
        bool seen = false; for (std::size_t j = 0; j < i; ++j) if (row.actions.data[i].control == row.actions.data[j].control) seen = true;
        if (!seen) ++count;
    }
    return count;
}
inline constexpr std::size_t kFeatureControlCount = ControlCount();
inline constexpr std::uint32_t kMinimumMultiplierBits = 0x3DCCCCCDu, kMaximumMultiplierBits = 0x41200000u,
    kIdentityMultiplierBits = 0x3F800000u, kDefaultMultiplierBits = 0x3FC00000u;
constexpr bool ValidMultiplierBits(std::uint32_t bits) { return bits >= kMinimumMultiplierBits && bits <= kMaximumMultiplierBits; }
constexpr bool IsMultiplierFeature(FeatureId id) { const auto* row = FindFeature(id); return row && row->value == ValueKind::Multiplier; }
constexpr bool IsEngineCommand(FeatureId id) { const auto* row = FindFeature(id); return row && row->module == FeatureModule::Engine; }
struct Choice { std::uint32_t id; const char* name; };
inline constexpr Choice kPowerUps[]{{0,"Ghost Pellet"},{1,"Chrome"},{2,"Slowdown (beta)"},{3,"Loop"},{4,"Super Stomp"},{5,"Shock"}};
constexpr bool ValidPowerUpId(std::uint32_t id) { for (const auto& choice : kPowerUps) if (choice.id == id) return true; return false; }
constexpr bool ValidLevelId(std::uint32_t id) { return (id >= 2 && id <= 35) || id == 43 || id == 44; }
constexpr bool ValidScalar(PayloadKind kind,std::uint32_t value) {
    switch (kind) {
    case P::None: return value == 0;
    case P::Integer: return value <= INT32_MAX;
    case P::Boolean: return value <= 1;
    case P::Multiplier: return ValidMultiplierBits(value);
    case P::PowerUp: return ValidPowerUpId(value);
    case P::Level: return ValidLevelId(value);
    }
    return false;
}
inline bool ValidPayload(const ActionDef& action,const std::uint32_t* payload) {
    return ValidScalar(action.payload,payload[0]) && payload[1] == 0 && payload[2] == 0 && payload[3] == 0;
}
// Control clients only; runtime validation above remains integer-only.
inline bool ParsePayload(PayloadKind kind,std::string_view input,std::uint32_t& value) {
    while (!input.empty() && (input.front() == ' ' || input.front() == '\t')) input.remove_prefix(1);
    while (!input.empty() && (input.back() == ' ' || input.back() == '\t')) input.remove_suffix(1);
    if (kind == P::None) { value = 0; return input.empty(); }
    if (input.empty()) return false;
    if (kind == P::Multiplier) {
        float parsed = 0; const auto result = std::from_chars(input.data(),input.data()+input.size(),parsed);
        if (result.ec != std::errc{} || result.ptr != input.data()+input.size()) return false;
        std::memcpy(&value,&parsed,sizeof(value));
    } else {
        const auto result = std::from_chars(input.data(),input.data()+input.size(),value);
        if (result.ec != std::errc{} || result.ptr != input.data()+input.size()) return false;
    }
    return ValidScalar(kind,value);
}
constexpr bool ValidCatalog() {
    for (std::size_t i=0;i<std::size(kFeatures);++i) {
        const auto& feature = kFeatures[i];
        if (!feature.name || !feature.actions.size) return false;
        for (std::size_t j=0;j<i;++j) if (feature.id == kFeatures[j].id) return false;
        for (std::size_t a=0;a<feature.actions.size;++a) {
            for (std::size_t b=0;b<a;++b) if (feature.actions.data[a].action == feature.actions.data[b].action) return false;
            if (feature.actions.data[a].cli) for (std::size_t f=0;f<=i;++f)
                for (std::size_t b=0;b<kFeatures[f].actions.size;++b)
                    if ((f != i || b != a) && kFeatures[f].actions.data[b].cli &&
                        std::string_view(feature.actions.data[a].cli) == kFeatures[f].actions.data[b].cli) return false;
        }
    }
    return true;
}
static_assert(ValidCatalog(),"Feature IDs/actions/CLI flags must be unique");
}
