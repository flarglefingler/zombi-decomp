#include "scr/evaluator.h"

#include <bit>
#include <cstring>
#include <stdexcept>

namespace scr {

Evaluator::Evaluator(const Variables& locals) : localDefs_(locals), localBytes_(locals.bufferSize, 0) {
    if (!locals.initial.empty()) {
        if (locals.initial.size() != localBytes_.size()) throw std::runtime_error("SCR initial variable size mismatch");
        localBytes_ = locals.initial;
    }
}

u32 Evaluator::load(Address a) const {
    u32 value;
    std::memcpy(&value, a.bytes, sizeof(value));
    return value;
}

void Evaluator::store(Address a, u32 value) { std::memcpy(a.bytes, &value, sizeof(value)); }

void Evaluator::pushValue(u32 value) {
    temporary_.push_back(value);
    stack_.push_back({reinterpret_cast<u8*>(&temporary_.back())});
}

void Evaluator::push(Address a) { stack_.push_back(a); }

Evaluator::Address Evaluator::pop() {
    if (stack_.empty()) throw std::runtime_error("SCR address stack underflow");
    const Address a = stack_.back();
    stack_.pop_back();
    return a;
}

Evaluator::Address Evaluator::variable(u32 index) {
    // 0x6F9BB0: localvar indexes the descriptor array, then adds its position to the current
    // frame's variable buffer. Structured values need their own verified handlers.
    if (index >= localDefs_.entries.size()) throw std::runtime_error("SCR local variable index out of range");
    const Variable& v = localDefs_.entries[index];
    if (v.size != 4 || v.position > localBytes_.size() || localBytes_.size() - v.position < 4)
        throw std::runtime_error("SCR local variable is not a four-byte value");
    return {localBytes_.data() + v.position};
}

EvalResult Evaluator::run(std::span<const u32> code, size_t firstWord) {
    // The EXE widens each compiled word at 0x6EDD90 before dispatch. For these handlers each
    // wide word is read only in its low 32 bits; indexes here count the original 32-bit words.
    auto require = [&](size_t i, size_t n) {
        if (i > code.size() || n > code.size() - i) throw std::runtime_error("SCR instruction crosses stream end");
    };
    try {
        for (size_t ip = firstWord, steps = 0; ip < code.size(); ++steps) {
            if (steps >= 100000) return {EvalResult::Invalid, ip, 0, code[ip], "SCR instruction limit"};
            const u32 op = code[ip];
            switch (op) {
                case 0: return {EvalResult::Returned, ip, 0, op, {}};
                case 0x00140000:  // 0x746EA0: four-byte scalar literal
                case 0x00150000:
                case 0x00190000:
                    require(ip, 2); pushValue(code[ip + 1]); ip += 2; break;
                case 0x0BBA0000:  // 0x6F9BB0: localvar
                    require(ip, 2); push(variable(code[ip + 1])); ip += 2; break;
                case 0x09F60000: {  // 0x6F4340 -> 0x63A5B0: affect4 resets the frame's stack
                    require(ip, 1);
                    const u32 value = load(pop());
                    if (stack_.empty()) throw std::runtime_error("SCR affect4 has no destination");
                    store(stack_.back(), value);
                    stack_.clear();
                    ++ip; break;
                }
                case 0x0A460000: {  // 0x6F8A40: integer equality
                    const u32 b = load(pop()), a = load(pop()); pushValue(a == b); ++ip; break;
                }
                case 0x0A470000: {  // 0x6F8820: integer inequality
                    const u32 b = load(pop()), a = load(pop()); pushValue(a != b); ++ip; break;
                }
                case 0x0A490000: {  // 0x6F8B20: signed integer greater-than
                    const i32 b = i32(load(pop())), a = i32(load(pop())); pushValue(a > b); ++ip; break;
                }
                case 0x0A4A0000: {  // 0x6F8E00: signed integer less-or-equal
                    const i32 b = i32(load(pop())), a = i32(load(pop())); pushValue(a <= b); ++ip; break;
                }
                case 0x0A4B0000: {  // 0x6F8D20: signed integer less-than
                    const i32 b = i32(load(pop())), a = i32(load(pop())); pushValue(a < b); ++ip; break;
                }
                case 0x0A280000: {  // 0x6F8EE0: integer subtraction, 32-bit wrap
                    const u32 b = load(pop()), a = load(pop()); pushValue(a - b); ++ip; break;
                }
                case 0x0A2C0000: {  // 0x6F93E0: integer logical not
                    pushValue(load(pop()) == 0); ++ip; break;
                }
                case 0x0A2D0000: {  // 0x6F9350: signed integer negation
                    pushValue(0u - load(pop())); ++ip; break;
                }
                case 0x0A2F0000: {  // 0x6F8CE0 -> 0x63A5B0: increment destination
                    if (stack_.empty()) throw std::runtime_error("SCR increment has no destination");
                    store(stack_.back(), load(stack_.back()) + 1);
                    stack_.clear(); ++ip; break;
                }
                case 0x0A8C0000: {  // 0x6F6DA0: float subtraction
                    const f32 b = std::bit_cast<f32>(load(pop()));
                    const f32 a = std::bit_cast<f32>(load(pop()));
                    pushValue(std::bit_cast<u32>(a - b)); ++ip; break;
                }
                case 0x0A8D0000: {  // 0x6F73B0: float addition
                    const f32 b = std::bit_cast<f32>(load(pop()));
                    const f32 a = std::bit_cast<f32>(load(pop()));
                    pushValue(std::bit_cast<u32>(a + b)); ++ip; break;
                }
                case 0x0A8E0000: {  // 0x6F7020: float multiplication
                    const f32 b = std::bit_cast<f32>(load(pop()));
                    const f32 a = std::bit_cast<f32>(load(pop()));
                    pushValue(std::bit_cast<u32>(a * b)); ++ip; break;
                }
                case 0x0A8F0000: {  // 0x6F66E0: float division
                    const f32 b = std::bit_cast<f32>(load(pop()));
                    const f32 a = std::bit_cast<f32>(load(pop()));
                    pushValue(std::bit_cast<u32>(a / b)); ++ip; break;
                }
                case 0x0A910000: {  // 0x6F72A0: sign-bit xor, including -0 and NaN payloads
                    pushValue(load(pop()) ^ 0x80000000u); ++ip; break;
                }
                case 0x0A920000:
                case 0x0A940000:
                case 0x0A960000: {  // 0x6F7560/0x6F6F50/0x6F71D0 -> 0x63A5B0
                    const f32 rhs = std::bit_cast<f32>(load(pop()));
                    if (stack_.empty()) throw std::runtime_error("SCR float assignment has no destination");
                    const f32 lhs = std::bit_cast<f32>(load(stack_.back()));
                    const f32 result = op == 0x0A920000 ? lhs + rhs :
                                       op == 0x0A940000 ? lhs - rhs : lhs * rhs;
                    store(stack_.back(), std::bit_cast<u32>(result));
                    stack_.clear(); ++ip; break;
                }
                case 0x0AAA0000:
                case 0x0AAC0000:
                case 0x0AAD0000:
                case 0x0AAF0000: {  // 0x6F6850/0x6F6A50/0x6F6950/0x6F6BA0
                    const f32 b = std::bit_cast<f32>(load(pop()));
                    const f32 a = std::bit_cast<f32>(load(pop()));
                    const bool result = op == 0x0AAA0000 ? a == b :
                                        op == 0x0AAC0000 ? a >= b :
                                        op == 0x0AAD0000 ? a > b : a < b;
                    pushValue(result); ++ip; break;
                }
                case 0x08350000: {  // 0x6F9750: signed relative jump from the next word
                    require(ip, 2);
                    const i64 to = i64(ip + 1) + i32(code[ip + 1]);
                    if (to < 0 || to >= i64(code.size())) throw std::runtime_error("SCR jump outside stream");
                    ip = size_t(to); break;
                }
                case 0x08340000:  // 0x6F9890: jump on false
                case 0x08390000: {  // 0x6F9B40: jump on true
                    require(ip, 2);
                    const bool condition = load(pop()) != 0;
                    if (condition == (op == 0x08390000)) {
                        const i64 to = i64(ip + 1) + i32(code[ip + 1]);
                        if (to < 0 || to >= i64(code.size())) throw std::runtime_error("SCR branch outside stream");
                        ip = size_t(to);
                    } else ip += 2;
                    break;
                }
                case 0x081C0000: {  // 0x6FCE50: wait; frame scheduler resumes after it
                    const f32 seconds = std::bit_cast<f32>(load(pop()));
                    return {EvalResult::Waiting, ip + 1, seconds, op, {}};
                }
                default:
                    return {EvalResult::Unsupported, ip, 0, op, "SCR opcode has no traced handler"};
            }
        }
        return {EvalResult::Returned, code.size(), 0, 0, {}};
    } catch (const std::exception& e) {
        return {EvalResult::Invalid, firstWord, 0, firstWord < code.size() ? code[firstWord] : 0, e.what()};
    }
}

}  // namespace scr
