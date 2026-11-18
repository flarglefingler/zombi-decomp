#pragma once

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <cstddef>
#include <utility>
#include <span>
#include <string_view>

#include "Script/Evaluator.h"
#include "Script/Format.h"

// ScriptRuntime (header): the execution state of one SCR instance and the program it runs. In this order:
//   RuleStates   the per-rule records (flags, wait timer, resume word) a model's rules run with
//   TickResult   what one frame of the runtime reports back
//   Runtime      the five function tracks and the rules, ticked once per frame
//   Program      the immutable code and instance data the 0x6F0210 loader attaches to a model
// Was: ScriptRuntime.h, RuleStates.h, Program.h.
// Specified by docs/gameplay/flow/scripts.md (the SCR runtime: rules, tracks, the reinit) and docs/engine.md.

namespace LyN::Script {

struct Program;

}  // namespace LyN::Script

namespace LyN::BigFile {
class Library;
}

namespace LyN::Script {

// The 0x1C-byte records at SCR modifier +0x110, with host pointers replaced by Rule*.
// 0x6178A0 initializes them; 0x63A560 restarts one after its input or execution ends.
class RuleStates final : public RuleControl {
public:
    struct State {
        const Rule* rule = nullptr;
        u32 flags = 0;
        f32 wait = 0;
        size_t resumeWord = 0;
    };

    explicit RuleStates(const Program& program);
    void reset();
    void restart(size_t index);
    void setCurrent(const Rule* rule);
    std::vector<State>& entries() { return entries_; }
    const std::vector<State>& entries() const { return entries_; }

    void pause(std::string_view name) override;
    void unpause(std::string_view name) override;
    void pauseCurrent() override;

private:
    State* find(std::string_view name);
    std::vector<State> entries_;
    size_t current_ = 0;
};

// ZOMBI.exe 0x6178A0 / 0x638EC0 / 0x639690 / 0x639A40: per-instance SCR execution
// state. It is independent of a particular level or effect. Until the remaining shipped
// native handlers and world references are mirrored, callers receive an explicit failure
// for any instruction that cannot be executed faithfully.
struct TickResult {
    EvalResult evaluation;
    std::string context;

    // Aborted (status 3) ends the tick early (0x638EC0 returns), not the modifier.
    bool ok() const { return evaluation.status == EvalResult::kReturned || evaluation.status == EvalResult::kAborted; }
    bool aborted() const { return evaluation.status == EvalResult::kAborted; }
};

class Runtime final : public TrackControl {
public:
    // natives: the engine's (scr::natives()) without a check's own
    Runtime(const Program& program, Environment* environment, u32 baseObject = 0, const Registry* natives = nullptr);
    void reset();
    void reinitWorld();
    TickResult tick(f32 dt);
    const RuleStates& rules() const { return rules_; }
    const std::vector<u8>& globals() const { return globals_; }
    std::vector<u8>& globalsMutable() { return globals_; }

    // 0x639690 consults a section's runtime apply flag for the three shipped rules
    // with sectionApply != 0xFFFF. The caller supplies that world-state test.
    void setSectionInactive(std::function<bool(u16)> check) { sectionInactive_ = std::move(check); }

    void stopCurrentTrack() override;
    void changeCurrentTrack(u32 functionKey) override;

private:
    // The function tracks of one SCR instance: 0x6178A0 resets five.
    static constexpr size_t kTrackCount = 5;

    struct Track {
        u32 key = 0;
        size_t resumeWord = 0;
        f32 wait = 0;
        std::unique_ptr<Evaluator> evaluator;
    };

    const ScriptFunction* function(u32 key) const;
    std::unique_ptr<Evaluator> evaluator(const Variables& variables);
    TickResult runTrack(size_t slot, f32 dt);
    TickResult runRules(f32 dt);
    TickResult gate(size_t index, std::span<const u32> code, const char* phase, bool& value);
    static bool empty(std::span<const u32> code);

    const Program& program_;
    Environment* environment_;
    const Registry* natives_;
    u32 baseObject_;
    std::vector<u8> globals_;
    RuleStates rules_;
    std::vector<std::unique_ptr<Evaluator>> ruleEvaluators_;
    std::array<Track, kTrackCount> tracks_;
    size_t currentTrack_ = kTrackCount;
    std::function<bool(u16)> sectionInactive_;
};

// A model and every code resource the original 0x6F0210 loader attaches to it.
// This is immutable code and serialized instance data; execution state belongs to the modifier.
struct Program {
    u32 instanceKey = 0;
    Instance instance;
    Model model;
    Variables globals;  // 0x6ECEF0/0x6EF080: model initial buffer with .ins overrides
    std::vector<std::pair<u32, RuleList>> rules;
    std::vector<std::pair<u32, ProcedureList>> libraries;
    std::vector<std::pair<u32, ScriptFunction>> functions;
    size_t linkedCalls = 0;
    size_t linkedRules = 0;

    static Program load(const LyN::BigFile::Library& archive, u32 instanceKey);
    const Procedure* procedure(std::string_view name) const;
    const Rule* rule(std::string_view name) const;

private:
    void linkCalls(std::span<const u32> code);
    void linkRules(std::span<const u32> code);
};

}  // namespace LyN::Script
