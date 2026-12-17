#include "feature_modules.hpp"
#include "runtime_spine.hpp"

namespace pmw3_trainer::runtime {
bool ValidModuleRegistration(const std::vector<FeatureModuleEntry>& modules) {
    std::array<unsigned,protocol::kFeatureStatusCount> counts{};
    for (std::size_t i=0;i<modules.size();++i) {
        const auto& module = modules[i];
        if (!module.instance || !module.configure || !module.tick || !module.execute || !module.reset || !module.statuses) return false;
        if ((module.completion == nullptr) != (module.acknowledge == nullptr)) return false;
        for (std::size_t j=0;j<i;++j) if (module.id == modules[j].id) return false;
        const auto rows = module.statuses(module.instance);
        for (std::size_t j=0;j<rows.size;++j) {
            const auto* feature = protocol::FindFeature(rows.data[j].feature);
            const auto index = protocol::StatusIndex(rows.data[j].feature);
            if (!feature || index >= counts.size() || feature->module != module.id) return false;
            ++counts[index];
        }
    }
    for (const auto count : counts) if (count != 1) return false;
    return true;
}
namespace {
using protocol::CommandOutcome;
template<class T> FeatureStatusView Statuses(const void* object) {
    const auto& rows = static_cast<const T*>(object)->Statuses(); return {rows.data(),rows.size()};
}
template<class T> CommandOutcome Execute(void* object,const QueuedCommand& command,const FeatureFrame& frame) {
    return static_cast<T*>(object)->Execute(command,frame.gameplay);
}
template<class T> void Tick(void* object,const FeatureFrame& frame) { static_cast<T*>(object)->Tick(frame.gameplay); }
template<class T> CommandOutcome Reset(void* object,std::uint32_t sequence,const FeatureFrame&) {
    static_cast<T*>(object)->Reset(sequence); return CommandOutcome::Applied;
}
}
std::vector<FeatureModuleEntry> MakeFeatureModules(features::PlayerValues& values,features::ConditionalBehaviors& behaviors,
    features::Multipliers& multipliers,features::Abilities& abilities,features::EngineCommands& engine) {
    using namespace features;
    using protocol::FeatureModule;
    return {
        {FeatureModule::Values,&values,
            [](void* p,std::uint32_t base,const GameLayout& layout) { static_cast<PlayerValues*>(p)->Configure(base,layout.player_values); },
            [](void* p,const FeatureFrame& frame) { if (frame.stage == CommandStage::AfterUpdate) static_cast<PlayerValues*>(p)->Tick(frame.gameplay); },
            Execute<PlayerValues>,
            [](void* p,std::uint32_t sequence,const FeatureFrame& frame) {
                QueuedCommand reset{}; reset.feature = protocol::FeatureId::RuntimeControl; reset.action = protocol::CommandAction::ResetAll; reset.sequence = sequence;
                return static_cast<PlayerValues*>(p)->Execute(reset,frame.gameplay);
            },Statuses<PlayerValues>},
        {FeatureModule::Behaviors,&behaviors,
            [](void* p,std::uint32_t,const GameLayout&) { static_cast<ConditionalBehaviors*>(p)->Configure(); },
            Tick<ConditionalBehaviors>,Execute<ConditionalBehaviors>,Reset<ConditionalBehaviors>,Statuses<ConditionalBehaviors>},
        {FeatureModule::Multipliers,&multipliers,
            [](void* p,std::uint32_t base,const GameLayout& layout) { static_cast<Multipliers*>(p)->Configure(
                layout.player_root_rva ? std::uintptr_t{base}+layout.player_root_rva : 0,layout.player_pointer_offset); },
            Tick<Multipliers>,Execute<Multipliers>,Reset<Multipliers>,Statuses<Multipliers>},
        {FeatureModule::Abilities,&abilities,
            [](void* p,std::uint32_t base,const GameLayout& layout) { static_cast<Abilities*>(p)->Configure(layout.bounce_flag_rva ? std::uintptr_t{base}+layout.bounce_flag_rva : 0); },
            Tick<Abilities>,Execute<Abilities>,
            [](void* p,std::uint32_t sequence,const FeatureFrame&) { return static_cast<Abilities*>(p)->Reset(sequence); },Statuses<Abilities>},
        {FeatureModule::Engine,&engine,
            [](void* p,std::uint32_t base,const GameLayout& layout) { static_cast<EngineCommands*>(p)->Configure(base,
                {layout.game_singleton_rva,layout.player_root_rva,layout.player_pointer_offset,layout.game_state_offset,
                 layout.level_index_offset,layout.active_world_offset,layout.gameplay_state},layout.engine_commands); },
            [](void* p,const FeatureFrame& frame) { static_cast<EngineCommands*>(p)->Tick(frame.game,frame.now); },
            [](void* p,const QueuedCommand& command,const FeatureFrame& frame) { return static_cast<EngineCommands*>(p)->Execute(command,frame.game,frame.player,frame.now); },
            Reset<EngineCommands>,Statuses<EngineCommands>,
            [](const void* p,QueuedCommand& command,CommandOutcome& outcome) { return static_cast<const EngineCommands*>(p)->Completion(command,outcome); },
            [](void* p) { static_cast<EngineCommands*>(p)->AcknowledgeCompletion(); }}
    };
}
}
