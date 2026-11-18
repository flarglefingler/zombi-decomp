#pragma once

#include <memory>

#include "Objects/ObjectModifier.h"
#include "Script/Registry.h"
#include "Script/ScriptRuntime.h"

// ScriptModifier (header): the SCR modifier a world's .mdf holds, and the script module's part of a world reinit.
//   Modifier      the SCR instance as a world modifier: owns the Program, the Environment and the Runtime,
//                 ticks the runtime each frame and stops itself on a script error
//   worldReinit   the SCR step of the whole-world reinit (0x618D10)
// Was: modifier.h, world_reinit.h (the old `lyn/scr` sources).
// Specified by docs/gameplay/flow/scripts.md (the SCR modifier; State across a world reinit).

namespace LyN::Script {

class Modifier;

}  // namespace LyN::Script

namespace LyN::BigFile {
class Library;
}
namespace LyN::World {
class Objects;
}

namespace LyN::Script {

// The SCR instance in a world's .mdf (0x6178A0/0x638EC0). Its immutable
// program is shared by all of that instance's rules and five function tracks.
class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(const LyN::BigFile::Library& library, LyN::World::Objects& world, u32 instanceKey, u32 worldKey);
    void init() override;
    void apply(f32 dt) override;
    void reinit() override;
    void reinitInit() override;

    const Program& program() const { return program_; }
    const Runtime* runtime() const { return runtime_.get(); }

    // Its live variables (+0x104), null before init
    std::vector<u8>* globals() { return runtime_ ? &runtime_->globalsMutable() : nullptr; }
    bool started() const { return started_; }
    const TickResult& lastResult() const { return lastResult_; }

private:
    Program program_;
    Environment env_;
    std::unique_ptr<Runtime> runtime_;
    TickResult lastResult_;
    bool started_ = false;
    bool stopped_ = false;
};

// The script module's part of the world's reinit (docs/gameplay/flow/scripts.md, State across a
// world reinit).
// 0x618D10, which WOR_Reinit's 0x601880(0) calls before the objects' reinit (0x601CF0): the STR
// store reset (0x518BA0 on 0xD94DA8) and the four SCR_MainActor slots zeroed; its flagged-variable
// copy runs per SCR instance in the modifiers' reinit (scr::Runtime::reinitWorld). [I, T134] Not
// mirrored, as nothing shipped reads them: the call-link counter (0xD32738), the SF flag buffer
// (0x66EB90), the PHOTO table's reallocation (0x4D9920 on 0xD945A8) and the SCR_Universe
// model's reset (0x617B70(1) on 0xDA7350), whose model the shipped default.cfg doesn't load.
void worldReinit();

}  // namespace LyN::Script
