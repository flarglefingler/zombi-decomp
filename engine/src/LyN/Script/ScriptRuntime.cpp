#include "Script/ScriptRuntime.h"

#include <algorithm>
#include <stdexcept>
#include <cctype>
#include <cstring>
#include <string>

#include "Gear/Logging/Log.h"
#include "Script/Registry.h"
#include "Gear/Logging/Trace.h"
#include "BigFile/Archive.h"
#include "Gear/Bytes.h"

// ScriptRuntime (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ScriptRuntime.cpp                 (no class of its own)
//   RuleStates.cpp                    (no class of its own)
//   Program.cpp                       (no class of its own)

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

RuleStates::RuleStates(const Program& program) {
    for (const auto& [_, list] : program.rules)
        for (const Rule& rule : list.rules) entries_.push_back({&rule});
    reset();
}

void RuleStates::reset() {
    // 0x6178A0: file flag 1 starts paused; every rule starts at execution+0x3C.
    for (State& state : entries_) {
        state.flags = (state.rule->flags & 1) ? 2u : 0u;
        state.wait = 0;
        state.resumeWord = 0;
    }

    current_ = entries_.size();
}

void RuleStates::restart(size_t index) {
    if (index >= entries_.size()) throw std::out_of_range("SCR rule index out of range");

    // 0x63A560 clears active, resets the PC, and re-pauses rules with file flag 1.
    State& state = entries_[index];
    state.flags &= ~1u;
    state.resumeWord = 0;
    if (state.rule->flags & 1) state.flags |= 2u;
}

void RuleStates::setCurrent(const Rule* rule) {
    current_ = entries_.size();
    for (size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].rule == rule) {
            current_ = i;
            return;
        }

    throw std::invalid_argument("SCR current rule is not in this model");
}

RuleStates::State* RuleStates::find(std::string_view name) {
    // 0x6EF000 caches a 1-based rule index after a case-insensitive name lookup. The
    // immutable host stream keeps the name and resolves it here on each use.
    auto fold = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
    for (State& state : entries_) {
        const std::string_view candidate = state.rule->name;
        if (candidate.size() != name.size()) continue;
        size_t i = 0;
        while (i < name.size() && fold(candidate[i]) == fold(name[i])) ++i;
        if (i == name.size()) return &state;
    }

    return nullptr;
}

void RuleStates::pause(std::string_view name) {
    // 0x66E900 sets paused and clears active only on the first pause transition.
    State* state = find(name);
    if (Gear::traceOn(Gear::Channel::Scr))
        Gear::trace(Gear::Channel::Scr, "SCR rule %s pause %.*s found %d flags %X\n",
                    current_ < entries_.size() ? entries_[current_].rule->name.c_str() : "<track>", int(name.size()),
                    name.data(), state != nullptr, state ? state->flags : 0);
    if (state && !(state->flags & 2u)) state->flags = (state->flags | 2u) & ~1u;
}

void RuleStates::unpause(std::string_view name) {
    // 0x66EAF0 clears paused but leaves the other runtime bits intact.
    State* state = find(name);
    if (Gear::traceOn(Gear::Channel::Scr))
        Gear::trace(Gear::Channel::Scr, "SCR rule %s unpause %.*s found %d flags %X\n",
                    current_ < entries_.size() ? entries_[current_].rule->name.c_str() : "<track>", int(name.size()),
                    name.data(), state != nullptr, state ? state->flags : 0);
    if (state && (state->flags & 2u)) state->flags &= ~2u;
}

void RuleStates::pauseCurrent() {
    // 0x66E860 uses the executing rule index from the SCR frame.
    if (current_ >= entries_.size()) throw std::logic_error("SCR PauseMe without current rule");
    State& state = entries_[current_];
    if (!(state.flags & 2u)) state.flags = (state.flags | 2u) & ~1u;
}

namespace {

bool sameRuleName(std::string_view a, std::string_view b) {
    // 0x6EF000 uses _stricmp on the name in a rule literal and the loaded rule name.
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;

    return true;
}

LyN::Resource::Resource resource(const LyN::BigFile::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError("SCR resource is absent from the archives");
    return LyN::Resource::Resource(std::move(*bytes));
}

}  // namespace

Program Program::load(const LyN::BigFile::Library& library, u32 key) {
    // 0x6F0210: the model follows the SCR instance's reference; role -3 is a rule list,
    // role -2 a procedure library and role -1 a function. The model also has five init slots.
    Program out;
    out.instanceKey = key;
    out.instance = readInstance(resource(library, key));
    out.model = readModel(resource(library, out.instance.modelKey));
    out.globals = out.model.variables;

    // 0x6ECEF0 builds the model's initial buffer, then 0x6EF080 resolves every instance
    // descriptor against model descriptors with 0x6EE340 (_stricmp) and copies its bytes.
    // All shipped instance fields have the same size and flat shape as their matched model
    // fields. Retain resource keys in those bytes until the world object resolver uses them.
    if (out.globals.initial.empty()) out.globals.initial.resize(out.globals.bufferSize, 0);
    for (const Variable& source : out.instance.variables.entries) {
        const auto target = std::find_if(out.globals.entries.begin(), out.globals.entries.end(),
                                         [&](const Variable& v) { return sameRuleName(v.name, source.name); });
        if (target == out.globals.entries.end()) continue;  // 0x6EE340 leaves link null
        if (!source.fields.empty() || !target->fields.empty())
            throw Gear::LoadError("SCR structured instance override needs 0x6EF680 conversion");
        const size_t bytes = std::min(source.size, target->size);
        if (source.position > out.instance.variables.initial.size() ||
            bytes > out.instance.variables.initial.size() - source.position ||
            target->position > out.globals.initial.size() || bytes > out.globals.initial.size() - target->position)
            throw Gear::LoadError("SCR instance override exceeds a variable buffer");
        std::memcpy(out.globals.initial.data() + target->position,
                    out.instance.variables.initial.data() + source.position, bytes);
    }

    for (u32 ruleKey : out.model.ruleLists) out.rules.emplace_back(ruleKey, readRuleList(resource(library, ruleKey)));
    for (u32 libraryKey : out.model.libraries)
        out.libraries.emplace_back(libraryKey, readProcedureList(resource(library, libraryKey)));
    std::vector<u32> functionKeys = out.model.functions;
    for (u32 functionKey : out.model.initFunctions)
        if (functionKey && std::find(functionKeys.begin(), functionKeys.end(), functionKey) == functionKeys.end())
            functionKeys.push_back(functionKey);
    for (u32 functionKey : functionKeys)
        out.functions.emplace_back(functionKey, readScriptFunction(resource(library, functionKey)));

    // 0x6F4020 / 0x6F46C0 / 0x6F3630: the loader resolves each compiled call site to a
    // procedure in this model. Keep the code immutable and reject an unresolved target.
    for (const auto& [_, list] : out.rules)
        for (const Rule& rule : list.rules) {
            out.linkCalls(rule.inputs);
            out.linkCalls(rule.outputs);
            out.linkCalls(rule.execution);
            out.linkRules(rule.inputs);
            out.linkRules(rule.outputs);
            out.linkRules(rule.execution);
        }
    for (const auto& [_, list] : out.libraries)
        for (const Procedure& proc : list.procedures) {
            out.linkCalls(proc.nodes);
            out.linkRules(proc.nodes);
        }
    for (const auto& [_, function] : out.functions) {
        out.linkCalls(function.nodes);
        out.linkRules(function.nodes);
    }

    return out;
}

const Procedure* Program::procedure(std::string_view name) const {
    for (const auto& [_, list] : libraries)
        for (const Procedure& proc : list.procedures)
            if (proc.name == name) return &proc;
    return nullptr;
}

const Rule* Program::rule(std::string_view name) const {
    for (const auto& [_, list] : rules)
        for (const Rule& candidate : list.rules)
            if (sameRuleName(candidate.name, name)) return &candidate;
    return nullptr;
}

void Program::linkRules(std::span<const u32> code) {
    // 0x700060 leaves a 0x88-byte rule reference in the widened stream. The first 0x40
    // bytes are its name; 0x6EF000 lazily replaces its +0x40 word with a 1-based index.
    for (size_t ip = 0; ip < code.size(); ++ip) {
        if (code[ip] != 0x00340000) continue;
        if (code.size() - ip < 18) throw Gear::LoadError("SCR rule literal exceeds stream");
        std::string name;
        for (size_t word = ip + 1; word < ip + 17 && name.size() < 64; ++word) {
            const u32 packed = code[word];
            for (int byte = 0; byte < 4 && name.size() < 64; ++byte) {
                const char c = char(packed >> (byte * 8));
                if (!c) break;
                name.push_back(c);
            }

            if (name.size() < (word - ip) * 4) break;
        }

        if (name.empty() || !rule(name)) throw Gear::LoadError("SCR rule has no target: " + name);
        ++linkedRules;
        ip += 17;
    }
}

void Program::linkCalls(std::span<const u32> code) {
    // A 0x08220000 call embeds two header words, then N four-byte little-endian string words.
    // 0x6F46C0 advances the widened PC by 0x18+8*N after the nested frame returns.
    for (size_t ip = 0; ip < code.size(); ++ip) {
        if (code[ip] != 0x08220000) continue;
        if (code.size() - ip < 3 || code[ip + 2] > code.size() - ip - 3)
            throw Gear::LoadError("SCR call name exceeds stream");
        const u32 count = code[ip + 2];
        std::string name;
        for (u32 word = 0; word < count; ++word) {
            const u32 packed = code[ip + 3 + word];
            for (int byte = 0; byte < 4; ++byte) {
                const char c = char(packed >> (byte * 8));
                if (c == '\0') break;
                name.push_back(c);
            }
        }

        if (!procedure(name)) throw Gear::LoadError("SCR call has no procedure: " + name);
        ++linkedCalls;
        ip += count + 2;
    }
}

}  // namespace LyN::Script
