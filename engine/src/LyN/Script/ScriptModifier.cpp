#include "Script/ScriptModifier.h"

#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"
#include "Script/Registry.h"
#include "Strings/StringSystem.h"

// ScriptModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   modifier.cpp                      (no class of its own)
//   world_reinit.cpp                  (no class of its own)

namespace LyN::Script {

Modifier::Modifier(const LyN::BigFile::Library& library, LyN::World::Objects& world, u32 instanceKey, u32 worldKey)
    : LyN::Objects::Modifier(0, instanceKey, worldKey), program_(Program::load(library, instanceKey)),
      env_(world, this) {}

void Modifier::init() {
    if (!runtime_)
        runtime_ = std::make_unique<Runtime>(program_, &env_);
    else
        runtime_->reset();
    runtime_->setSectionInactive([this](u16 sector) { return env_.sectionInactive(sector); });
    started_ = false;
    stopped_ = false;
    lastResult_ = {};
}

void Modifier::apply(f32 dt) {
    if (!applied() || !runtime_ || stopped_) return;
    started_ = true;
    std::vector<u32> previous;
    if (Gear::traceOn(Gear::Channel::Scr))
        for (const auto& state : runtime_->rules().entries()) previous.push_back(state.flags);
    lastResult_ = runtime_->tick(dt);
    if (!previous.empty()) {
        const auto& states = runtime_->rules().entries();
        for (size_t index = 0; index < states.size(); ++index)
            if ((previous[index] ^ states[index].flags) & 3u)
                Gear::trace(Gear::Channel::Scr, "SCR %08X rule %s flags %X -> %X\n", fileKey(),
                            states[index].rule->name.c_str(), previous[index], states[index].flags);
    }

    if (!lastResult_.ok()) {
        stopped_ = true;
        Gear::logCoded("Script", Gear::Severity::Error, 9001, "$k%08X (%s) stopped at word %zu, opcode %08X: %s",
                       fileKey(), lastResult_.context.c_str(), lastResult_.evaluation.nextWord,
                       lastResult_.evaluation.opcode, lastResult_.evaluation.reason.c_str());
    }
}

void Modifier::reinit() {
    if (runtime_) runtime_->reinitWorld();
}

void Modifier::reinitInit() {}  // 0xC902D0 +0xCC: generic no-op, not 0x6178A0.

void worldReinit() {
    // 0x618D10
    LyN::Strings::system().reset();  // 0x518BA0(&0xD94DA8)
    mainActorsClear();      // DAT_00DA7338..0xDA7344 = 0
}

}  // namespace LyN::Script
