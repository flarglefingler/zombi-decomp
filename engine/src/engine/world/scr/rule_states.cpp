#include "scr/rule_states.h"

#include <cstdlib>
#include <stdexcept>

#include "core/log.h"
#include "scr/program.h"

namespace scr {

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
        if (entries_[i].rule == rule) { current_ = i; return; }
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
    if (std::getenv("ZD_SCR_TRACE")) LOG_INFO("SCR rule %s pause %.*s found %d flags %X",
                                               current_ < entries_.size() ? entries_[current_].rule->name.c_str() : "<track>",
                                               int(name.size()), name.data(), state != nullptr,
                                               state ? state->flags : 0);
    if (state && !(state->flags & 2u))
        state->flags = (state->flags | 2u) & ~1u;
}

void RuleStates::unpause(std::string_view name) {
    // 0x66EAF0 clears paused but leaves the other runtime bits intact.
    State* state = find(name);
    if (std::getenv("ZD_SCR_TRACE")) LOG_INFO("SCR rule %s unpause %.*s found %d flags %X",
                                               current_ < entries_.size() ? entries_[current_].rule->name.c_str() : "<track>",
                                               int(name.size()), name.data(), state != nullptr,
                                               state ? state->flags : 0);
    if (state && (state->flags & 2u)) state->flags &= ~2u;
}

void RuleStates::pauseCurrent() {
    // 0x66E860 uses the executing rule index from the SCR frame.
    if (current_ >= entries_.size()) throw std::logic_error("SCR PauseMe without current rule");
    State& state = entries_[current_];
    if (!(state.flags & 2u)) state.flags = (state.flags | 2u) & ~1u;
}

}  // namespace scr
