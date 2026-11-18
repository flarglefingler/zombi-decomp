#include "Script/ScriptModifier.h"

#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"
#include "Script/Registry.h"
#include "Strings/StringSystem.h"

// ScriptModifier (source): the SCR modifier and the script module's world reinit step. In the order of the header:
//   Modifier      init (build or reset the runtime), apply (one tick per frame, with the SCR trace of rule flag
//                 changes and the stop on a script error), reinit (0x618D10's flagged-variable copy)
//   worldReinit   0x618D10's own part: the STR store reset and the SCR_MainActor slots
// Was: modifier.cpp, world_reinit.cpp (the old `lyn/scr` sources).
// Specified by docs/gameplay/flow/scripts.md (the SCR modifier; State across a world reinit).

namespace LyN::Script {

namespace {

// The two low bits of a rule record's flags that the SCR trace reports changes of: active (1) and paused (2).
constexpr u32 kTracedRuleFlagBits = 3;

}  // namespace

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

    std::vector<u32> previousFlags;
    if (Gear::traceOn(Gear::Channel::Scr))
        for (const auto& state : runtime_->rules().entries()) previousFlags.push_back(state.flags);

    lastResult_ = runtime_->tick(dt);

    if (!previousFlags.empty()) {
        const auto& states = runtime_->rules().entries();
        for (size_t index = 0; index < states.size(); ++index)
            if ((previousFlags[index] ^ states[index].flags) & kTracedRuleFlagBits)
                Gear::trace(Gear::Channel::Scr, "SCR %08X rule %s flags %X -> %X\n", fileKey(),
                            states[index].rule->name.c_str(), previousFlags[index], states[index].flags);
    }

    if (!lastResult_.ok()) {
        stopped_ = true;

        // 9001: this line's code in the [Script] log tag (docs/after-finishing/lyn-log-codes.md).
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
    mainActorsClear();               // DAT_00DA7338..0xDA7344 = 0
}

}  // namespace LyN::Script
