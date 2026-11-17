#pragma once

#include <memory>

#include "Objects/ObjectModifier.h"
#include "Script/Environment.h"
#include "Script/Program.h"
#include "Script/ScriptRuntime.h"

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

}  // namespace LyN::Script
