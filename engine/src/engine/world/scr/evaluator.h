#pragma once

#include <array>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "scr/format.h"

// The SCR bytecode's address stack. This is deliberately not connected to world modifiers until
// every opcode and native reached by shipped scripts has a verified handler. Unsupported opcodes
// stop with an error: no script is permitted to continue with guessed values or a dropped action.
namespace scr {

struct Program;

struct EvalResult {
    enum Status { Returned, Waiting, Unsupported, Invalid } status = Returned;
    size_t nextWord = 0;
    f32 waitSeconds = 0;
    u32 opcode = 0;
    std::string reason;
};

class Evaluator {
public:
    explicit Evaluator(const Variables& locals, const Variables* globals = nullptr,
                       const Program* program = nullptr);
    EvalResult run(std::span<const u32> code, size_t firstWord = 0);
    const std::vector<u8>& locals() const { return localBytes_; }
    const std::vector<u8>& globals() const { return globalBytes_; }

private:
    struct Address { u8* bytes = nullptr; size_t size = 0; };
    u32 load(Address a) const;
    void store(Address a, u32 value);
    void pushValue(u32 value);
    void pushVector(std::array<f32, 3> value);
    std::array<f32, 3> vector(Address a) const;
    void storeVector(Address a, std::array<f32, 3> value);
    void push(Address a);
    Address pop();
    Address variable(u32 index);
    Address global(u32 position, u32 size);

    const Variables* localDefs_;
    const Program* program_;
    std::vector<u8> localBytes_;
    std::vector<u8> globalBytes_;
    // 0x66E3E0 stores a vector as three adjacent 32-bit values on the temporary stack.
    // deque keeps previously pushed addresses stable while later expressions run.
    std::deque<std::array<u32, 3>> temporary_;
    std::vector<Address> stack_;
    size_t frameBase_ = 0;
    std::optional<size_t> pendingCallBase_;
    unsigned procedureDepth_ = 0;
};

}  // namespace scr
