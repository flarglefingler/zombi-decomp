#include "Script/ScriptRuntime.h"

#include <algorithm>
#include <stdexcept>

#include "Gear/Logging/Log.h"
#include "Script/Registry.h"
#include "Gear/Logging/Trace.h"

namespace LyN::Script {
namespace {

TickResult success() { return {{EvalResult::kReturned, 0, 0, 0, {}}, {}}; }

TickResult aborted() { return {{EvalResult::kAborted, 0, 0, 0, {}}, {}}; }

TickResult failure(std::string context, std::string reason) {
    return {{EvalResult::kUnsupported, 0, 0, 0, std::move(reason)}, std::move(context)};
}

void advanceWait(f32& wait, f32 dt) {
    // 0x638EC0's function tracks: a positive timer decreases, a negative one increases, then
    // either clamps at zero.
    if (wait > 0)
        wait = std::max(0.0f, wait - dt);
    else if (wait < 0)
        wait = std::min(0.0f, wait + dt);
}

void advanceRuleWait(f32& wait, f32 dt) {
    // 0x638EC0's rules: only a positive timer counts down, clamped at zero; a negative one stays.
    if (wait > 0) wait = std::max(0.0f, wait - dt);
}

}  // namespace

Runtime::Runtime(const Program& program, Environment* environment, u32 baseObject, const Registry* natives)
    : program_(program), environment_(environment), natives_(natives ? natives : &LyN::Script::natives()),
      baseObject_(baseObject), globals_(program.globals.initial), rules_(program) {
    if (globals_.size() != program.globals.bufferSize)
        throw std::invalid_argument("SCR initial model buffer has the wrong size");
    reset();
}

std::unique_ptr<Evaluator> Runtime::evaluator(const Variables& variables) {
    auto result = std::make_unique<Evaluator>(variables, &program_.globals, &program_, environment_, baseObject_,
                                              &rules_, &globals_, this);
    result->setNatives(*natives_);
    return result;
}

const ScriptFunction* Runtime::function(u32 key) const {
    for (const auto& [candidate, script] : program_.functions)
        if (candidate == key) return &script;
    return nullptr;
}

void Runtime::reset() {
    // 0x6178A0 resets all five tracks, model globals and rule records.
    globals_ = program_.globals.initial;
    rules_.reset();
    ruleEvaluators_.clear();
    for (const auto& state : rules_.entries()) ruleEvaluators_.push_back(evaluator(state.rule->variables));
    for (size_t i = 0; i < tracks_.size(); ++i) {
        Track& track = tracks_[i];
        track.key = i < program_.model.initFunctions.size() ? program_.model.initFunctions[i] : 0;
        track.resumeWord = 0;
        track.wait = 0;
        track.evaluator.reset();
        if (track.key) {
            const ScriptFunction* script = function(track.key);
            if (!script) throw std::invalid_argument("SCR init track has no linked EFC function");
            track.evaluator = evaluator(script->variables);
        }
    }

    currentTrack_ = tracks_.size();
}

void Runtime::reinitWorld() {
    // The whole-world reinit 0x601880 calls 0x618D10 before the modifiers'
    // vt+0x1C/+0xCC passes. 0x618D10 copies only variables marked 0x200
    // from their initial buffer to the live one. SCR's vtable at 0xC902D0
    // leaves both modifier reinit slots at the generic no-op. In particular,
    // rule flags, waits and the five active tracks survive a retained world.
    for (const Variable& variable : program_.globals.entries) {
        if (!(variable.flags & 0x200u)) continue;
        if (variable.position > globals_.size() || variable.size > globals_.size() - variable.position ||
            variable.position > program_.globals.initial.size() ||
            variable.size > program_.globals.initial.size() - variable.position)
            throw std::logic_error("SCR reinit variable exceeds global buffer");
        std::copy_n(program_.globals.initial.begin() + variable.position, variable.size,
                    globals_.begin() + variable.position);
    }
}

void Runtime::stopCurrentTrack() {
    // 0x672A10 clears current slot +0x34 and PC +0x5C. Defer evaluator destruction until
    // the instruction returns; it is currently using that evaluator's expression stack.
    if (currentTrack_ >= tracks_.size()) throw std::logic_error("SCR TrackCurStop without function slot");
    tracks_[currentTrack_].key = 0;
    tracks_[currentTrack_].resumeWord = 0;
}

void Runtime::changeCurrentTrack(u32 functionKey) {
    // 0x672840 resolves the EFC by key and puts it in the current function slot.
    if (currentTrack_ >= tracks_.size()) throw std::logic_error("SCR TrackCurChangeNow without function slot");
    if (!function(functionKey)) throw std::invalid_argument("SCR track change has no linked EFC function");
    tracks_[currentTrack_].key = functionKey;
    tracks_[currentTrack_].resumeWord = 0;
}

bool Runtime::empty(std::span<const u32> code) { return code.empty() || (code.size() == 1 && code[0] == 0); }

// [I] 0x638EC0 also finishes a track's replaced function (old slot +0x98, PC +0xC0, wait +0xD4,
// the frame's mode +0x2C 2 for it, 1 or 4 for the new one) when that function has flag bit 4
// (+0x4A). Every shipped .efc's flags are 0, so the exit phase isn't modelled.
TickResult Runtime::runTrack(size_t slot, f32 dt) {
    Track& track = tracks_[slot];
    if (!track.key) return success();
    advanceWait(track.wait, dt);
    if (track.wait > 0) return success();

    // 0x638EC0 retries slot switches in the same frame (status 5). A corrupt script cannot
    // spin the host forever: report the loop rather than changing the output silently [I, T143].
    for (unsigned changes = 0; changes < 16 && track.key; ++changes) {
        const u32 key = track.key;
        const ScriptFunction* script = function(key);
        if (!script) return failure("track", "SCR active function is not linked");
        if (!track.evaluator) track.evaluator = evaluator(script->variables);
        currentTrack_ = slot;
        track.evaluator->setFrameDt(dt);
        EvalResult result = track.evaluator->run(script->nodes, track.resumeWord);
        currentTrack_ = tracks_.size();
        if (result.status == EvalResult::kUnsupported || result.status == EvalResult::kInvalid)
            return {std::move(result), "function " + script->name};
        if (track.key != key) {
            track.wait = 0;
            track.resumeWord = 0;
            track.evaluator.reset();
            if (result.status == EvalResult::kAborted) return aborted();

            continue;
        }

        if (result.status == EvalResult::kWaiting) {
            track.wait = result.waitSeconds;
            track.resumeWord = result.nextWord;
        } else {
            track.resumeWord = 0;
            track.evaluator->clearExpressionStack();
        }

        // 0x638EC0 returns at status 3: the other tracks and the rules wait for the next frame.
        if (result.status == EvalResult::kAborted) return aborted();
        return success();
    }

    if (!track.key) {
        track.evaluator.reset();
        return success();
    }

    return failure("track", "SCR function switches exceeded one frame's execution limit");
}

TickResult Runtime::gate(size_t index, std::span<const u32> code, const char* phase, bool& value) {
    if (empty(code)) {
        value = true;
        return success();
    }

    Evaluator& evaluator = *ruleEvaluators_[index];
    evaluator.clearExpressionStack();
    EvalResult result = evaluator.run(code);

    // 0x639690 pops a gate's value whatever its status. Every shipped gate is empty, so a
    // status-3 gate stops the modifier explicitly rather than reading an unknown value.
    if (result.status == EvalResult::kAborted) {
        result.status = EvalResult::kUnsupported;
        result.reason = "SCR gate ended with status 3";
    }

    if (result.status != EvalResult::kReturned)
        return {std::move(result), std::string("rule ") + rules_.entries()[index].rule->name + " " + phase};
    const auto scalar = evaluator.stackScalar();
    if (!scalar)
        return failure(std::string("rule ") + rules_.entries()[index].rule->name + " " + phase,
                       "SCR nonempty gate returned no scalar");
    value = *scalar != 0;
    evaluator.clearExpressionStack();

    return success();
}

TickResult Runtime::runRules(f32 dt) {
    auto& states = rules_.entries();
    std::vector<size_t> candidates;

    // 0x639690 first tests each input and builds a head-inserted candidate chain.
    for (size_t i = 0; i < states.size(); ++i) {
        RuleStates::State& state = states[i];
        state.flags &= ~4u;
        const Rule& rule = *state.rule;
        if (state.flags & 2u) {
            rules_.restart(i);
            continue;
        }

        if (rule.sectionApply != 0xFFFFu) {
            if (!sectionInactive_) return failure("rule " + rule.name, "SCR section apply state is unavailable");
            if (sectionInactive_(rule.sectionApply)) {
                rules_.restart(i);
                continue;
            }
        }

        if (!(state.flags & 1u)) {
            bool input = false;
            TickResult result = gate(i, rule.inputs, "input", input);
            if (!result.ok()) return result;
            if (!input) continue;
            state.flags |= 4u;
            candidates.push_back(i);
        } else if (!empty(rule.inputs)) {
            bool input = false;
            TickResult result = gate(i, rule.inputs, "input", input);
            if (!result.ok()) return result;
            if (input) rules_.restart(i);
        }
    }

    for (auto it = candidates.rbegin(); it != candidates.rend(); ++it) {
        bool output = false;
        TickResult result = gate(*it, states[*it].rule->outputs, "output", output);
        if (!result.ok()) return result;
        if (output) states[*it].flags |= 1u;
    }

    // 0x639A40 places ungrouped active rules at the list head. Every rule in the
    // shipped 23 instance graphs has group 0xFFFF and every group list is empty.
    for (size_t n = states.size(); n > 0; --n) {
        const size_t i = n - 1;
        RuleStates::State& state = states[i];
        if (!(state.flags & 1u)) continue;
        if (state.rule->group != 0xFFFFu)
            return failure("rule " + state.rule->name, "SCR rule group scheduler is not mirrored");
        state.flags |= 8u;
        advanceRuleWait(state.wait, dt);
        if (state.wait > 0) continue;
        rules_.setCurrent(state.rule);
        Evaluator& evaluator = *ruleEvaluators_[i];
        evaluator.setFrameDt(dt);
        const char* traceRule = Gear::traceText(Gear::Channel::ScrRule);
        const bool traced = traceRule && state.rule->name.find(traceRule) != std::string::npos;
        if (traced)
            Gear::trace(Gear::Channel::ScrRule, "SCR run %s flags %X wait %.3f pc %zu\n", state.rule->name.c_str(),
                        state.flags, state.wait, state.resumeWord);
        EvalResult result = evaluator.run(state.rule->execution, state.resumeWord);
        if (traced)
            Gear::trace(Gear::Channel::ScrRule, "SCR result %s status %u next %zu wait %.3f opcode %08X flags %X\n",
                        state.rule->name.c_str(), unsigned(result.status), result.nextWord, result.waitSeconds,
                        result.opcode, state.flags);
        if (result.status == EvalResult::kUnsupported || result.status == EvalResult::kInvalid)
            return {std::move(result), "rule " + state.rule->name + " execution"};
        if (result.status == EvalResult::kWaiting) {
            state.wait = result.waitSeconds;
            state.resumeWord = result.nextWord;
        } else {
            state.resumeWord = 0;
            evaluator.clearExpressionStack();
        }

        // 0x638EC0 returns at status 3, before the remaining rules and 0x6784A0.
        if (result.status == EvalResult::kAborted) return aborted();
    }

    return success();
}

TickResult Runtime::tick(f32 dt) {
    if (dt < 0) return failure("frame", "SCR frame delta is negative");
    for (size_t i = 0; i < tracks_.size(); ++i) {
        TickResult result = runTrack(i, dt);
        if (!result.ok() || result.aborted()) return result;
    }

    return runRules(dt);
}

}  // namespace LyN::Script
