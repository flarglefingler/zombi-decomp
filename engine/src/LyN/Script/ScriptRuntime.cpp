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

// ScriptRuntime (source): the rule records, the per-frame runtime of an SCR instance and the loader of its program.
// In the order of the header:
//   RuleStates   reset, restart and pause of the rule records (0x6178A0, 0x63A560, 0x66E860/0x66E900/0x66EAF0)
//   Runtime      the five function tracks (0x638EC0) and the rules' input, output and execution phases
//                (0x639690, 0x639A40), the reset (0x6178A0) and the world reinit (0x618D10)
//   Program      the loader (0x6F0210) and the call and rule links of the compiled streams (0x6F46C0, 0x6EF000)
// Was: ScriptRuntime.cpp, RuleStates.cpp, Program.cpp.
// Specified by docs/gameplay/flow/scripts.md (the SCR runtime) and docs/deviations.md T108, T134, T143.

namespace LyN::Script {

namespace {

// The bits of a rule record's runtime flags (RuleStates::State::flags, 0x6178A0 / 0x639690 / 0x639A40).
constexpr u32 kRuleActive = 1;     // the rule's output gate has passed: its execution runs every frame
constexpr u32 kRulePaused = 2;     // paused (0x66E900 sets it, 0x66EAF0 clears it); a file flag starts a rule paused
constexpr u32 kRuleCandidate = 4;  // this frame's input gate passed (0x639690's candidate chain)
constexpr u32 kRuleScheduled = 8;  // [I] set when 0x639A40's pass reaches an active rule, before its execution runs

// A rule's own file flag (Rule::flags) that makes it start paused (0x6178A0) and pause again on restart (0x63A560).
constexpr u16 kRuleFileStartsPaused = 1;

// A variable's flag (Variable::flags) that makes 0x618D10 copy it from the initial buffer on a world reinit.
constexpr u32 kVariableCopiedOnReinit = 0x200;

// The most function switches one track may make in a frame; a host guard, T143 [I]: the PC has no such limit.
constexpr unsigned kMaxTrackSwitchesPerFrame = 16;

// The opcodes of the compiled streams that embed names, which Program::load resolves: a rule reference (0x700060
// widens it to 0x88 bytes: a 0x40-byte name, then the index word 0x6EF000 fills in) and a procedure call (0x6F46C0).
constexpr u32 kOpcodeRuleReference = 0x00340000;
constexpr u32 kOpcodeProcedureCall = 0x08220000;

// A rule reference in the 32-bit stream: the opcode word, 16 name words (0x40 bytes) and the index word.
constexpr size_t kRuleReferenceNameWords = 16;
constexpr size_t kRuleReferenceWords = 18;
constexpr size_t kRuleReferenceNameBytes = 0x40;

// A procedure call in the 32-bit stream: the opcode, one more header word, the name's word count, then the name.
constexpr size_t kProcedureCallCountWord = 2;
constexpr size_t kProcedureCallHeaderWords = 3;

// The packing of a name into the stream's words: four little-endian characters per 32-bit word.
constexpr int kCharactersPerWord = 4;
constexpr int kBitsPerCharacter = 8;

}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// RuleStates

RuleStates::RuleStates(const Program& program) {
    for (const auto& [_, list] : program.rules)
        for (const Rule& rule : list.rules) entries_.push_back({&rule});
    reset();
}

void RuleStates::reset() {
    // 0x6178A0: file flag 1 starts paused; every rule starts at execution+0x3C.
    for (State& state : entries_) {
        state.flags = (state.rule->flags & kRuleFileStartsPaused) ? kRulePaused : 0u;
        state.wait = 0;
        state.resumeWord = 0;
    }

    current_ = entries_.size();
}

void RuleStates::restart(size_t index) {
    if (index >= entries_.size()) throw std::out_of_range("SCR rule index out of range");

    // 0x63A560 clears active, resets the PC, and re-pauses rules with file flag 1.
    State& state = entries_[index];
    state.flags &= ~kRuleActive;
    state.resumeWord = 0;
    if (state.rule->flags & kRuleFileStartsPaused) state.flags |= kRulePaused;
}

void RuleStates::setCurrent(const Rule* rule) {
    current_ = entries_.size();
    for (size_t index = 0; index < entries_.size(); ++index)
        if (entries_[index].rule == rule) {
            current_ = index;
            return;
        }

    throw std::invalid_argument("SCR current rule is not in this model");
}

RuleStates::State* RuleStates::find(std::string_view name) {
    // 0x6EF000 caches a 1-based rule index after a case-insensitive name lookup. The
    // immutable host stream keeps the name and resolves it here on each use.
    auto fold = [](unsigned char character) {
        return character >= 'A' && character <= 'Z' ? character + ('a' - 'A') : character;
    };

    for (State& state : entries_) {
        const std::string_view candidate = state.rule->name;
        if (candidate.size() != name.size()) continue;

        size_t matched = 0;
        while (matched < name.size() && fold(candidate[matched]) == fold(name[matched])) ++matched;
        if (matched == name.size()) return &state;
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

    if (state && !(state->flags & kRulePaused)) state->flags = (state->flags | kRulePaused) & ~kRuleActive;
}

void RuleStates::unpause(std::string_view name) {
    // 0x66EAF0 clears paused but leaves the other runtime bits intact.
    State* state = find(name);
    if (Gear::traceOn(Gear::Channel::Scr))
        Gear::trace(Gear::Channel::Scr, "SCR rule %s unpause %.*s found %d flags %X\n",
                    current_ < entries_.size() ? entries_[current_].rule->name.c_str() : "<track>", int(name.size()),
                    name.data(), state != nullptr, state ? state->flags : 0);

    if (state && (state->flags & kRulePaused)) state->flags &= ~kRulePaused;
}

void RuleStates::pauseCurrent() {
    // 0x66E860 uses the executing rule index from the SCR frame.
    if (current_ >= entries_.size()) throw std::logic_error("SCR PauseMe without current rule");

    State& state = entries_[current_];
    if (!(state.flags & kRulePaused)) state.flags = (state.flags | kRulePaused) & ~kRuleActive;
}

// ---------------------------------------------------------------------------------------------------------------
// Runtime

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

    for (size_t slot = 0; slot < tracks_.size(); ++slot) {
        Track& track = tracks_[slot];
        track.key = slot < program_.model.initFunctions.size() ? program_.model.initFunctions[slot] : 0;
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
        if (!(variable.flags & kVariableCopiedOnReinit)) continue;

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
    for (unsigned changes = 0; changes < kMaxTrackSwitchesPerFrame && track.key; ++changes) {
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

    Evaluator& ruleEvaluator = *ruleEvaluators_[index];
    ruleEvaluator.clearExpressionStack();
    EvalResult result = ruleEvaluator.run(code);

    // 0x639690 pops a gate's value whatever its status. Every shipped gate is empty, so a
    // status-3 gate stops the modifier explicitly rather than reading an unknown value.
    if (result.status == EvalResult::kAborted) {
        result.status = EvalResult::kUnsupported;
        result.reason = "SCR gate ended with status 3";
    }

    if (result.status != EvalResult::kReturned)
        return {std::move(result), std::string("rule ") + rules_.entries()[index].rule->name + " " + phase};

    const auto scalar = ruleEvaluator.stackScalar();
    if (!scalar)
        return failure(std::string("rule ") + rules_.entries()[index].rule->name + " " + phase,
                       "SCR nonempty gate returned no scalar");

    value = *scalar != 0;
    ruleEvaluator.clearExpressionStack();

    return success();
}

TickResult Runtime::runRules(f32 dt) {
    auto& states = rules_.entries();
    std::vector<size_t> candidates;

    // 0x639690 first tests each input and builds a head-inserted candidate chain.
    for (size_t ruleIndex = 0; ruleIndex < states.size(); ++ruleIndex) {
        RuleStates::State& state = states[ruleIndex];
        state.flags &= ~kRuleCandidate;
        const Rule& rule = *state.rule;

        if (state.flags & kRulePaused) {
            rules_.restart(ruleIndex);
            continue;
        }

        if (rule.sectionApply != kSectionApplyNone) {
            if (!sectionInactive_) return failure("rule " + rule.name, "SCR section apply state is unavailable");

            if (sectionInactive_(rule.sectionApply)) {
                rules_.restart(ruleIndex);
                continue;
            }
        }

        if (!(state.flags & kRuleActive)) {
            bool input = false;
            TickResult result = gate(ruleIndex, rule.inputs, "input", input);
            if (!result.ok()) return result;
            if (!input) continue;

            state.flags |= kRuleCandidate;
            candidates.push_back(ruleIndex);
        } else if (!empty(rule.inputs)) {
            bool input = false;
            TickResult result = gate(ruleIndex, rule.inputs, "input", input);
            if (!result.ok()) return result;
            if (input) rules_.restart(ruleIndex);
        }
    }

    for (auto candidate = candidates.rbegin(); candidate != candidates.rend(); ++candidate) {
        bool output = false;
        TickResult result = gate(*candidate, states[*candidate].rule->outputs, "output", output);
        if (!result.ok()) return result;
        if (output) states[*candidate].flags |= kRuleActive;
    }

    // 0x639A40 places ungrouped active rules at the list head. Every rule in the
    // shipped 23 instance graphs has group 0xFFFF and every group list is empty.
    for (size_t remaining = states.size(); remaining > 0; --remaining) {
        const size_t ruleIndex = remaining - 1;
        RuleStates::State& state = states[ruleIndex];
        if (!(state.flags & kRuleActive)) continue;

        if (state.rule->group != kRuleGroupNone)
            return failure("rule " + state.rule->name, "SCR rule group scheduler is not mirrored");

        state.flags |= kRuleScheduled;
        advanceRuleWait(state.wait, dt);
        if (state.wait > 0) continue;

        rules_.setCurrent(state.rule);
        Evaluator& ruleEvaluator = *ruleEvaluators_[ruleIndex];
        ruleEvaluator.setFrameDt(dt);

        const char* traceRule = Gear::traceText(Gear::Channel::ScrRule);
        const bool traced = traceRule && state.rule->name.find(traceRule) != std::string::npos;
        if (traced)
            Gear::trace(Gear::Channel::ScrRule, "SCR run %s flags %X wait %.3f pc %zu\n", state.rule->name.c_str(),
                        state.flags, state.wait, state.resumeWord);

        EvalResult result = ruleEvaluator.run(state.rule->execution, state.resumeWord);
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
            ruleEvaluator.clearExpressionStack();
        }

        // 0x638EC0 returns at status 3, before the remaining rules and 0x6784A0.
        if (result.status == EvalResult::kAborted) return aborted();
    }

    return success();
}

TickResult Runtime::tick(f32 dt) {
    if (dt < 0) return failure("frame", "SCR frame delta is negative");

    for (size_t slot = 0; slot < tracks_.size(); ++slot) {
        TickResult result = runTrack(slot, dt);
        if (!result.ok() || result.aborted()) return result;
    }

    return runRules(dt);
}

// ---------------------------------------------------------------------------------------------------------------
// Program

namespace {

bool sameRuleName(std::string_view left, std::string_view right) {
    // 0x6EF000 uses _stricmp on the name in a rule literal and the loaded rule name.
    if (left.size() != right.size()) return false;

    for (size_t index = 0; index < left.size(); ++index)
        if (std::tolower(static_cast<unsigned char>(left[index])) !=
            std::tolower(static_cast<unsigned char>(right[index])))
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
    Program program;
    program.instanceKey = key;
    program.instance = readInstance(resource(library, key));
    program.model = readModel(resource(library, program.instance.modelKey));
    program.globals = program.model.variables;

    // 0x6ECEF0 builds the model's initial buffer, then 0x6EF080 resolves every instance
    // descriptor against model descriptors with 0x6EE340 (_stricmp) and copies its bytes.
    // All shipped instance fields have the same size and flat shape as their matched model
    // fields. Retain resource keys in those bytes until the world object resolver uses them.
    if (program.globals.initial.empty()) program.globals.initial.resize(program.globals.bufferSize, 0);

    for (const Variable& source : program.instance.variables.entries) {
        const auto target =
            std::find_if(program.globals.entries.begin(), program.globals.entries.end(),
                         [&](const Variable& candidate) { return sameRuleName(candidate.name, source.name); });

        if (target == program.globals.entries.end()) continue;  // 0x6EE340 leaves link null

        if (!source.fields.empty() || !target->fields.empty())
            throw Gear::LoadError("SCR structured instance override needs 0x6EF680 conversion");

        const size_t bytes = std::min(source.size, target->size);
        if (source.position > program.instance.variables.initial.size() ||
            bytes > program.instance.variables.initial.size() - source.position ||
            target->position > program.globals.initial.size() ||
            bytes > program.globals.initial.size() - target->position)
            throw Gear::LoadError("SCR instance override exceeds a variable buffer");

        std::memcpy(program.globals.initial.data() + target->position,
                    program.instance.variables.initial.data() + source.position, bytes);
    }

    for (u32 ruleKey : program.model.ruleLists)
        program.rules.emplace_back(ruleKey, readRuleList(resource(library, ruleKey)));

    for (u32 libraryKey : program.model.libraries)
        program.libraries.emplace_back(libraryKey, readProcedureList(resource(library, libraryKey)));

    std::vector<u32> functionKeys = program.model.functions;
    for (u32 functionKey : program.model.initFunctions)
        if (functionKey && std::find(functionKeys.begin(), functionKeys.end(), functionKey) == functionKeys.end())
            functionKeys.push_back(functionKey);

    for (u32 functionKey : functionKeys)
        program.functions.emplace_back(functionKey, readScriptFunction(resource(library, functionKey)));

    // 0x6F4020 / 0x6F46C0 / 0x6F3630: the loader resolves each compiled call site to a
    // procedure in this model. Keep the code immutable and reject an unresolved target.
    for (const auto& [_, list] : program.rules)
        for (const Rule& rule : list.rules) {
            program.linkCalls(rule.inputs);
            program.linkCalls(rule.outputs);
            program.linkCalls(rule.execution);
            program.linkRules(rule.inputs);
            program.linkRules(rule.outputs);
            program.linkRules(rule.execution);
        }

    for (const auto& [_, list] : program.libraries)
        for (const Procedure& libraryProcedure : list.procedures) {
            program.linkCalls(libraryProcedure.nodes);
            program.linkRules(libraryProcedure.nodes);
        }

    for (const auto& [_, function] : program.functions) {
        program.linkCalls(function.nodes);
        program.linkRules(function.nodes);
    }

    return program;
}

const Procedure* Program::procedure(std::string_view name) const {
    for (const auto& [_, list] : libraries)
        for (const Procedure& candidate : list.procedures)
            if (candidate.name == name) return &candidate;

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
        if (code[ip] != kOpcodeRuleReference) continue;
        if (code.size() - ip < kRuleReferenceWords) throw Gear::LoadError("SCR rule literal exceeds stream");

        std::string name;
        for (size_t wordIndex = ip + 1;
             wordIndex < ip + 1 + kRuleReferenceNameWords && name.size() < kRuleReferenceNameBytes; ++wordIndex) {
            const u32 packedWord = code[wordIndex];
            for (int byteIndex = 0; byteIndex < kCharactersPerWord && name.size() < kRuleReferenceNameBytes;
                 ++byteIndex) {
                const char character = char(packedWord >> (byteIndex * kBitsPerCharacter));
                if (!character) break;

                name.push_back(character);
            }

            if (name.size() < (wordIndex - ip) * kCharactersPerWord) break;
        }

        if (name.empty() || !rule(name)) throw Gear::LoadError("SCR rule has no target: " + name);

        ++linkedRules;
        ip += kRuleReferenceWords - 1;  // the loop's own increment steps over the index word
    }
}

void Program::linkCalls(std::span<const u32> code) {
    // A 0x08220000 call embeds two header words, then N four-byte little-endian string words.
    // 0x6F46C0 advances the widened PC by 0x18+8*N after the nested frame returns.
    for (size_t ip = 0; ip < code.size(); ++ip) {
        if (code[ip] != kOpcodeProcedureCall) continue;

        if (code.size() - ip < kProcedureCallHeaderWords ||
            code[ip + kProcedureCallCountWord] > code.size() - ip - kProcedureCallHeaderWords)
            throw Gear::LoadError("SCR call name exceeds stream");

        const u32 count = code[ip + kProcedureCallCountWord];
        std::string name;
        for (u32 wordIndex = 0; wordIndex < count; ++wordIndex) {
            const u32 packedWord = code[ip + kProcedureCallHeaderWords + wordIndex];
            for (int byteIndex = 0; byteIndex < kCharactersPerWord; ++byteIndex) {
                const char character = char(packedWord >> (byteIndex * kBitsPerCharacter));
                if (character == '\0') break;

                name.push_back(character);
            }
        }

        if (!procedure(name)) throw Gear::LoadError("SCR call has no procedure: " + name);

        ++linkedCalls;
        ip += count + u32(kProcedureCallCountWord);
    }
}

}  // namespace LyN::Script
