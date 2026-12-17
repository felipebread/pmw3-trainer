#pragma once
#include "command_queue.hpp"
#include <vector>

namespace pmw3_trainer::features { class PlayerValues; class ConditionalBehaviors; class Multipliers; class Abilities; class EngineCommands; }
namespace pmw3_trainer::runtime {
struct GameLayout;
struct FeatureFrame {
    CommandStage stage; bool gameplay; void* game; void* player; std::uint64_t now;
};
struct FeatureStatusView { const protocol::FeatureStatus* data; std::size_t size; };
// Uniform module interface. Registration is control-thread work; callbacks and
// iteration are allocation-free and execute only at the established boundaries.
struct FeatureModuleEntry {
    protocol::FeatureModule id;
    void* instance;
    void (*configure)(void*,std::uint32_t,const GameLayout&);
    void (*tick)(void*,const FeatureFrame&);
    protocol::CommandOutcome (*execute)(void*,const QueuedCommand&,const FeatureFrame&);
    protocol::CommandOutcome (*reset)(void*,std::uint32_t,const FeatureFrame&);
    FeatureStatusView (*statuses)(const void*);
    bool (*completion)(const void*,QueuedCommand&,protocol::CommandOutcome&) = nullptr;
    void (*acknowledge)(void*) = nullptr;
};
std::vector<FeatureModuleEntry> MakeFeatureModules(features::PlayerValues&,features::ConditionalBehaviors&,
    features::Multipliers&,features::Abilities&,features::EngineCommands&);
bool ValidModuleRegistration(const std::vector<FeatureModuleEntry>& modules);
}
