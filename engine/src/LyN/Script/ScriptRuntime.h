#pragma once

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Script/Evaluator.h"
#include "Script/Program.h"
#include "Script/RuleStates.h"

// ZOMBI.exe 0x6178A0 / 0x638EC0 / 0x639690 / 0x639A40: per-instance SCR execution
// state. It is independent of a particular level or effect. Until the remaining shipped
// native handlers and world references are mirrored, callers receive an explicit failure
// for any instruction that cannot be executed faithfully.
namespace LyN::Script {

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
    std::array<Track, 5> tracks_;
    size_t currentTrack_ = 5;
    std::function<bool(u16)> sectionInactive_;
};

}  // namespace LyN::Script
