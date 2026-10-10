#pragma once

#include <deque>
#include <span>
#include <string>
#include <vector>

#include "scr/format.h"

// The SCR bytecode's address stack. This is deliberately not connected to world modifiers until
// every opcode and native reached by shipped scripts has a verified handler. Unsupported opcodes
// stop with an error: no script is permitted to continue with guessed values or a dropped action.
namespace scr {

struct EvalResult {
    enum Status { Returned, Waiting, Unsupported, Invalid } status = Returned;
    size_t nextWord = 0;
    f32 waitSeconds = 0;
    u32 opcode = 0;
    std::string reason;
};

class Evaluator {
public:
    explicit Evaluator(const Variables& locals);
    EvalResult run(std::span<const u32> code, size_t firstWord = 0);
    const std::vector<u8>& locals() const { return localBytes_; }

private:
    struct Address { u8* bytes = nullptr; };
    u32 load(Address a) const;
    void store(Address a, u32 value);
    void pushValue(u32 value);
    void push(Address a);
    Address pop();
    Address variable(u32 index);

    const Variables& localDefs_;
    std::vector<u8> localBytes_;
    std::deque<u32> temporary_;
    std::vector<Address> stack_;
};

}  // namespace scr
