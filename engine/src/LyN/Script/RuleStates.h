#pragma once

#include <cstddef>
#include <vector>

#include "Script/Evaluator.h"

namespace LyN::Script {

struct Program;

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

}  // namespace LyN::Script
