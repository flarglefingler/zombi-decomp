// The SCR script evaluator: the bytecode interpreter of ZOMBI.exe's address stack (0x63A5F0). In this order:
//   constants       the opcode words the evaluator handles itself (a table with the exe's handler addresses),
//                   the sizes it works in and its host-side guards
//   Evaluator       the constructor and the address stack: scalars, vectors, strings (tokens for the PC's string
//                   pointers), local and model-global variables, the ultraobj / ultramdf selections
//   Evaluator::run  the dispatch loop: one switch arm per keyword or base type, one exe handler each; every other
//                   word goes to the registry's natives (Script/Registry.h); an unknown word stops the script
// Specified by docs/gameplay/flow/scripts.md and docs/formats/world.md (the SCR interpreter).

#include "Script/Evaluator.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <stdexcept>

#include "CRuntime/Msvcr110.h"
#include "Script/Registry.h"
#include "Script/ScriptRuntime.h"
#include "Strings/StringSystem.h"

namespace LyN::Script {

namespace {

// Sizes the stack works in.
constexpr size_t kWordBytes = 4;      // a scalar: one 32-bit word
constexpr size_t kVectorBytes = 12;   // a vector: three adjacent 32-bit floats (0x66E3E0)
constexpr size_t kWideCharBytes = 2;  // one UTF-16LE unit of a 0x5F literal
constexpr int kCharsPerWord = 4;      // a procedure's name is packed four characters to a word (0x08220000)
constexpr int kBitsPerByte = 8;  // the shift of one byte of a packed name word
constexpr size_t kRuleRefWords = 17;  // a rule reference's words after its opcode: 0x88 bytes widened (0x700060)
constexpr u32 kSwitchPairWords = 2;   // a case table entry: the value, then the jump from the table's start

// The host's guards (the exe has none: 0x63A5F0 and 0x6F5A90 run unchecked).
constexpr size_t kInstructionLimit = 100000;  // [I, T143] instructions of one run before the stream is called runaway
constexpr unsigned kMaxProcedureDepth = 64;  // [I, T143] nested procedure calls

constexpr u32 kSignBit = 0x80000000u;  // 0x6F72A0: float negation flips this bit

// The opcode words the evaluator runs itself; the registry's natives take every other word.
// Names are the exe's keyword names where the docs or the host's check streams give one (localvar, affect4,
// ultraobj, ...), otherwise the handler's job in words.
//   name, word, exe handler (and the host's keyword name or a note)
constexpr u32 kOpReturn = 0x08160000;  // 0x6FB360 end of a stream, status "returned"
constexpr u32 kOpScalarLiteral14 = 0x00140000;  // 0x746EA0 four-byte scalar literal, as the next four
constexpr u32 kOpScalarLiteral15 = 0x00150000;  // 0x746EA0 (a float in the host's check streams)
constexpr u32 kOpScalarLiteral18 = 0x00180000;  // 0x746EA0
constexpr u32 kOpScalarLiteral19 = 0x00190000;  // 0x746EA0 (an object handle in the host's check streams)
constexpr u32 kOpScalarLiteral1A = 0x001A0000;  // 0x746EA0
constexpr u32 kOpNarrowString = 0x00170000;  // 0x700120 string literal, narrow
constexpr u32 kOpWideString = 0x005F0000;  // 0x700120 string literal, UTF-16LE (0x6EDD90)
constexpr u32 kOpRuleRef = 0x00340000;  // 0x700060 rule reference, name in the first 0x40 bytes
constexpr u32 kOpCfloat = 0x081D0000;  // 0x6F4890 CVTSI2SS, signed integer to float
constexpr u32 kOpCvector = 0x08200000;  // 0x6F4C10 three scalars to one vector
constexpr u32 kOpLocalVar = 0x0BBA0000;  // 0x6F9BB0 localvar
constexpr u32 kOpInProcStack = 0x08230000;  // 0x6F8740 inprocstack
constexpr u32 kOpPopProc = 0x08210000;  // 0x6FB2A0 popproc
constexpr u32 kOpPopPProc = 0x082C0000;  // 0x6FB1F0 poppproc
constexpr u32 kOpOutProcStack = 0x08240000;  // 0x6FABD0 outprocstack
constexpr u32 kOpReturnPP = 0x0C300000;  // 0x6FB380 returnpp
constexpr u32 kOpCall = 0x08220000;  // 0x6F4680 call
constexpr u32 kOpFieldOffset = 0x08280000;  // 0x6F61D0 structure field by byte offset
constexpr u32 kOpGlobal = 0x0C1E0000;  // 0x6F7630 model-global scalar / structure
constexpr u32 kOpGlobalArrayItem = 0x0C1F0000;  // 0x6F7970 model-global array item
constexpr u32 kOpCint = 0x081E0000;  // 0x6F48E0 cint
constexpr u32 kOpUltraObj = 0x080C0000;  // 0x6FBD40 ultraobj
constexpr u32 kOpUltraMdf = 0x080D0000;  // 0x6FBA80 ultramdf
constexpr u32 kOpAffect4 = 0x09F60000;  // 0x6F4340 affect4
constexpr u32 kOpAffectBytes = 0x09F70000;  // 0x6F43B0 size-delimited copy
constexpr u32 kOpIntEqual = 0x0A460000;  // 0x6F8A40
constexpr u32 kOpIntNotEqual = 0x0A470000;  // 0x6F8820
constexpr u32 kOpIntGreater = 0x0A490000;  // 0x6F8B20
constexpr u32 kOpIntLessEqual = 0x0A4A0000;  // 0x6F8E00
constexpr u32 kOpIntLess = 0x0A4B0000;  // 0x6F8D20
constexpr u32 kOpIntSubtract = 0x0A280000;  // 0x6F8EE0
constexpr u32 kOpIntNot = 0x0A2C0000;  // 0x6F93E0
constexpr u32 kOpIntNegate = 0x0A2D0000;  // 0x6F9350
constexpr u32 kOpIntIncrement = 0x0A2F0000;  // 0x6F8CE0
constexpr u32 kOpBitAnd = 0x09D10000;  // 0x6F4450
constexpr u32 kOpFloatSubtract = 0x0A8C0000;  // 0x6F6DA0
constexpr u32 kOpFloatAdd = 0x0A8D0000;  // 0x6F73B0
constexpr u32 kOpFloatMultiply = 0x0A8E0000;  // 0x6F7020
constexpr u32 kOpFloatDivide = 0x0A8F0000;  // 0x6F66E0
constexpr u32 kOpFloatNegate = 0x0A910000;  // 0x6F72A0
constexpr u32 kOpFloatAddAssign = 0x0A920000;  // 0x6F7560
constexpr u32 kOpFloatSubtractAssign = 0x0A940000;  // 0x6F6F50
constexpr u32 kOpFloatMultiplyAssign = 0x0A960000;  // 0x6F71D0
constexpr u32 kOpFloatEqual = 0x0AAA0000;  // 0x6F6850
constexpr u32 kOpFloatGreaterEqual = 0x0AAC0000;  // 0x6F6A50
constexpr u32 kOpFloatGreater = 0x0AAD0000;  // 0x6F6950
constexpr u32 kOpFloatLess = 0x0AAF0000;  // 0x6F6BA0
constexpr u32 kOpVectorAssign = 0x0AF80000;  // 0x6FC300 vecaffect
constexpr u32 kOpVectorAddAssign = 0x0AF90000;  // 0x6FCDE0 vecplusaffect
constexpr u32 kOpVectorMultiplyAssign = 0x0AFB0000;  // 0x6FCB90 vecmulaffect
constexpr u32 kOpVectorSubtract = 0x0AF20000;  // 0x6FC7A0
constexpr u32 kOpVectorAdd = 0x0AF30000;  // 0x6FCD00
constexpr u32 kOpVectorTimesScalar = 0x0AF40000;  // 0x6FC8F0 vecmul1
constexpr u32 kOpScalarTimesVector = 0x0AF50000;  // 0x6FC9D0
constexpr u32 kOpJump = 0x08350000;  // 0x6F9750
constexpr u32 kOpMetaWait = 0x08190000;  // 0x6FA660
constexpr u32 kOpSwitch = 0x07D30000;  // 0x6FB8E0
constexpr u32 kOpJumpIfFalse = 0x08340000;  // 0x6F9890 jumpfalsesp
constexpr u32 kOpJumpIfTrue = 0x08390000;  // 0x6F9B40
constexpr u32 kOpNormalizeBool = 0x0C5D0000;  // 0x6F9A40
constexpr u32 kOpAnd = 0x0C5B0000;  // 0x6F9780 short-circuit AND
constexpr u32 kOpOr = 0x0C5C0000;  // 0x6F9980 short-circuit OR
constexpr u32 kOpWait = 0x081C0000;  // 0x6FCE50 SCR_eval_KEYWORD_wait

}  // namespace

Evaluator::Evaluator(const Variables& locals, const Variables* globals, const Program* program,
                     Environment* environment, u32 baseObject, RuleControl* ruleControl, std::vector<u8>* sharedGlobals,
                     TrackControl* trackControl)
    : localDefs_(&locals), program_(program), environment_(environment), natives_(&natives()),
      ruleControl_(ruleControl), trackControl_(trackControl), localBytes_(locals.bufferSize, 0),
      globalBytes_(globals ? globals->bufferSize : 0, 0), currentObject_(baseObject), baseObject_(baseObject) {
    if (!locals.initial.empty()) {
        if (locals.initial.size() != localBytes_.size()) throw std::runtime_error("SCR initial variable size mismatch");
        localBytes_ = locals.initial;
    }

    if (globals && !globals->initial.empty()) {
        if (globals->initial.size() != globalBytes_.size())
            throw std::runtime_error("SCR initial global size mismatch");
        globalBytes_ = globals->initial;
    }

    if (sharedGlobals) {
        if (!globals || sharedGlobals->size() != globals->bufferSize)
            throw std::runtime_error("SCR shared global buffer size mismatch");
        globalStorage_ = sharedGlobals;
        globalBytes_.clear();
    }
}

std::optional<u32> Evaluator::stackScalar() const {
    if (stack_.empty() || stack_.back().size < kWordBytes) return std::nullopt;
    return load(stack_.back());
}

void Evaluator::clearExpressionStack() {
    stack_.clear();
    temporary_.clear();
    bulkTemporary_.clear();
    suspendedProcedures_.clear();
    localAliases_.clear();
    frameBase_ = 0;
    pendingCallBase_.reset();
    metaResumeWord_.reset();
    currentObject_ = baseObject_;
    currentModifier_.reset();
}

u32 Evaluator::me() const {
    const auto handle = environment_ ? environment_->script() : std::nullopt;
    return handle.value_or(0);
}

u32 Evaluator::takeObject() {
    // The consuming natives read +0x24008 and set it back to the frame's object, +0x2400C
    // (0x6D1430, 0x6CDDC0, 0x6687B0...)
    const u32 selected = currentObject_;
    currentObject_ = baseObject_;

    return selected;
}

u32 Evaluator::takeModifier() {
    // The consuming natives read +0x24010 and set it back to +0x24014 (0x7527D0, 0x811C80,
    // 0x7DB0A0, 0x6F7630...)
    const u32 selected = currentModifier_ ? *currentModifier_ : me();
    currentModifier_.reset();

    return selected;
}

u32 Evaluator::load(Address address) const {
    if (address.size < kWordBytes) throw std::runtime_error("SCR scalar address is too small");
    u32 value;
    std::memcpy(&value, address.bytes, sizeof(value));
    return value;
}

void Evaluator::store(Address address, u32 value) {
    if (address.size < kWordBytes) throw std::runtime_error("SCR scalar destination is too small");
    if (!address.writable) throw std::runtime_error("SCR literal is not a writable destination");
    std::memcpy(address.bytes, &value, sizeof(value));
}

u32 Evaluator::popWord() { return load(pop()); }

f32 Evaluator::popFloat() { return std::bit_cast<f32>(load(pop())); }

std::array<f32, 3> Evaluator::popVector() { return vector(pop()); }

std::u16string Evaluator::popWideString() { return wideString(pop()); }

std::string_view Evaluator::popNarrowString() { return narrowString(pop()); }

void Evaluator::pushFloat(f32 value) { pushWord(std::bit_cast<u32>(value)); }

void Evaluator::pushWord(u32 value) {
    temporary_.push_back({value, 0, 0});
    stack_.push_back({reinterpret_cast<u8*>(temporary_.back().data()), kWordBytes});
}

void Evaluator::pushVector(std::array<f32, 3> value) {
    temporary_.push_back({std::bit_cast<u32>(value[0]), std::bit_cast<u32>(value[1]), std::bit_cast<u32>(value[2])});
    stack_.push_back({reinterpret_cast<u8*>(temporary_.back().data()), kVectorBytes});
}

void Evaluator::pushCopy(Address source, size_t size) {
    if (!source.bytes || source.size < size) throw std::runtime_error("SCR return value is out of range");
    bulkTemporary_.emplace_back(source.bytes, source.bytes + size);
    stack_.push_back({bulkTemporary_.back().data(), size});
}

std::array<f32, 3> Evaluator::vector(Address address) const {
    if (address.size < kVectorBytes) throw std::runtime_error("SCR vector address is too small");
    std::array<f32, 3> out;
    std::memcpy(out.data(), address.bytes, kVectorBytes);
    return out;
}

std::u16string Evaluator::wideString(Address address) const {
    if (address.size >= kWordBytes) {
        const auto ref = stringRefs_.find(load(address));
        if (ref != stringRefs_.end() && (ref->second.wide || ref->second.strIndex)) {
            if (ref->second.strIndex) {
                // STR_StringGet_W's pointer into the slot's text (0x517650)
                const auto text = LyN::Strings::system().string(*ref->second.strIndex);
                if (!text) throw std::runtime_error("SCR STR pointer refers to deleted text");
                return std::u16string(*text);
            }

            address = {const_cast<u8*>(ref->second.bytes), ref->second.size, false};
        }
    }

    if (!address.bytes || address.size < kWideCharBytes)
        throw std::runtime_error("SCR UTF-16 string address is invalid");
    std::u16string value;
    for (size_t offset = 0; offset + 1 < address.size; offset += kWideCharBytes) {
        char16_t unit;
        std::memcpy(&unit, address.bytes + offset, kWideCharBytes);
        if (!unit) return value;
        value.push_back(unit);
    }

    throw std::runtime_error("SCR UTF-16 string is unterminated");
}

std::string_view Evaluator::narrowString(Address address) const {
    // The address holds a string pointer (0x700120's temporary, or a copy of it): the
    // consumer reads through it (0x6687B0's **address)
    const auto ref = stringRefs_.find(load(address));
    if (ref == stringRefs_.end() || ref->second.wide || ref->second.strIndex)
        throw std::runtime_error("SCR narrow string pointer is invalid");
    const auto* end = static_cast<const u8*>(std::memchr(ref->second.bytes, 0, ref->second.size));
    if (!end) throw std::runtime_error("SCR narrow string is unterminated");

    return {reinterpret_cast<const char*>(ref->second.bytes), size_t(end - ref->second.bytes)};
}

u32 Evaluator::stringPointer(const u8* bytes, size_t size, bool wide, std::optional<i32> strIndex) {
    // 0x700120 places a pointer to the literal's inline bytes (widened to UTF-16 for 0x5F) into
    // a four-byte temporary. A 32-bit token carries that pointer through four-byte copies
    // (popproc, affect4) on this 64-bit host [I, T108]; the referent is not copied, and a
    // literal or STR slot keeps one token as it keeps its address.
    const auto key = std::make_pair(bytes, strIndex.value_or(-1));
    if (const auto found = stringTokens_.find(key); found != stringTokens_.end()) return found->second;
    if (nextStringRef_ >= kEndStringTokens) throw std::runtime_error("SCR string pointer space exhausted");
    const u32 token = nextStringRef_++;
    stringRefs_.emplace(token, StringRef{bytes, size, wide, strIndex});
    stringTokens_.emplace(key, token);

    return token;
}

void Evaluator::storeVector(Address address, std::array<f32, 3> value) {
    if (address.size < kVectorBytes) throw std::runtime_error("SCR vector destination is too small");
    if (!address.writable) throw std::runtime_error("SCR literal is not a writable destination");
    std::memcpy(address.bytes, value.data(), kVectorBytes);
}

void Evaluator::push(Address address) { stack_.push_back(address); }

Evaluator::Address Evaluator::pop() {
    if (stack_.empty()) throw std::runtime_error("SCR address stack underflow");
    const Address top = stack_.back();
    stack_.pop_back();
    return top;
}

Evaluator::Address Evaluator::variable(u32 index) {
    // 0x6F1AE0 reads each serialized descriptor into pt_Infos[u32_Index],
    // regardless of its file order. 0x6F9BB0 then indexes that array. The
    // LD_Exec_PlaySnd file orders its descriptors 0,3,2,1; index 3 is stock.
    const auto found = std::find_if(localDefs_->entries.begin(), localDefs_->entries.end(),
                                    [index](const Variable& entry) { return entry.index == index; });
    if (found == localDefs_->entries.end()) throw std::runtime_error("SCR local variable index out of range");
    const Variable& descriptor = *found;
    if (const auto alias = localAliases_.find(descriptor.position); alias != localAliases_.end()) {
        if (alias->second.size < descriptor.size)
            throw std::runtime_error("SCR by-reference argument is smaller than its variable");
        return {alias->second.bytes, descriptor.size, alias->second.writable};
    }

    if (descriptor.size < kWordBytes || descriptor.position > localBytes_.size() ||
        localBytes_.size() - descriptor.position < descriptor.size)
        throw std::runtime_error("SCR local variable address is out of range");
    return {localBytes_.data() + descriptor.position, descriptor.size};
}

Evaluator::Address Evaluator::global(u32 modifier, u32 position, u32 size) {
    // 0x6F7630 / 0x6F7970: the selected SCR modifier's live buffer (+0x104), the running one's
    // unless ultramdf named another. 0x617B70 copies each descriptor's initial bytes from
    // +0x100 to that buffer.
    std::vector<u8>* storage = globalStorage_;
    if (modifier != me()) {
        storage = environment_ ? environment_->scriptGlobals(modifier) : nullptr;
        if (!storage) throw std::runtime_error("SCR global's selected modifier has no SCR variables");
    }

    if (!size || position > storage->size() || storage->size() - position < size)
        throw std::runtime_error("SCR global variable address is out of range");
    return {storage->data() + position, size};
}

// The dispatch loop of 0x63A5F0: one word at a time, one switch arm per keyword or base type, each mirroring its exe
// handler (the address on the arm's first line). It stays whole on purpose: every arm is one short handler, 0x63A5F0 is
// one dispatcher over the handler table (no seam in the original), and cutting the largest arm (the procedure call)
// into a member function changed the unit's outlined functions and container code (checked with cleanup_tucheck.py).
EvalResult Evaluator::run(std::span<const u32> code, size_t firstWord) {
    // The EXE widens each compiled word at 0x6EDD90 before dispatch. For these handlers each
    // wide word is read only in its low 32 bits; indexes here count the original 32-bit words.
    // Every arm checks that its instruction fits: wordCount counts the opcode and its operands.
    auto require = [&](size_t firstWordOfRange, size_t wordCount) {
        if (firstWordOfRange > code.size() || wordCount > code.size() - firstWordOfRange)
            throw std::runtime_error("SCR instruction crosses stream end");
    };

    size_t ip = firstWord;
    try {
        for (size_t steps = 0; ip < code.size(); ++steps) {
            // [I, T143] The host's guard against a runaway stream; 0x63A5F0 has none.
            if (steps >= kInstructionLimit) return {EvalResult::kInvalid, ip, 0, code[ip], "SCR instruction limit"};
            const u32 op = code[ip];
            switch (op) {
                case 0:
                    return {EvalResult::kReturned, ip, 0, op, {}};
                case kOpReturn:
                    return {EvalResult::kReturned, ip + 1, 0, op, {}};  // 0x6FB360
                case kOpScalarLiteral14:  // 0x746EA0: four-byte scalar literal
                case kOpScalarLiteral15:
                case kOpScalarLiteral18:
                case kOpScalarLiteral19:
                case kOpScalarLiteral1A:
                    require(ip, 2);
                    pushWord(code[ip + 1]);
                    ip += 2;
                    break;
                case kOpNarrowString:
                case kOpWideString: {  // 0x700120: a temporary holding a pointer to the inline
                    // bytes, both literals; 0x5F's are UTF-16LE (0x6EDD90)
                    require(ip, 2);
                    const u32 count = code[ip + 1];
                    require(ip + 2, count);
                    const auto* bytes = reinterpret_cast<const u8*>(code.data() + ip + 2);
                    pushWord(stringPointer(bytes, size_t(count) * kWordBytes, op == kOpWideString));
                    ip += 2 + count;

                    break;
                }
                case kOpRuleRef: {  // 0x700060: 0x88-byte wide rule ref, name in first 0x40
                    // The PC widens all 18 source words to 0x90 bytes. Its lazy linker
                    // (0x6EF000) resolves the name to a rule index at ref+0x40. Retain the
                    // shipped name; RuleControl performs that same lookup on use.
                    require(ip + 1, kRuleRefWords);
                    push({reinterpret_cast<u8*>(const_cast<u32*>(code.data() + ip + 1)), kRuleRefWords * sizeof(u32),
                          false});
                    ip += 1 + kRuleRefWords;

                    break;
                }
                case kOpCfloat: {  // 0x6F4890: CVTSI2SS, signed integer to float
                    const f32 value = f32(i32(load(pop())));
                    pushWord(std::bit_cast<u32>(value));
                    ++ip;
                    break;
                }
                case kOpCvector: {  // 0x6F4C10: three scalar addresses to one vector temporary
                    const f32 z = std::bit_cast<f32>(load(pop()));
                    const f32 y = std::bit_cast<f32>(load(pop()));
                    const f32 x = std::bit_cast<f32>(load(pop()));

                    pushVector({x, y, z});
                    ++ip;
                    break;
                }
                case kOpLocalVar:  // 0x6F9BB0: localvar
                    require(ip, 2);
                    push(variable(code[ip + 1]));
                    ip += 2;
                    break;
                case kOpInProcStack: {  // 0x6F8740: save the caller's stack cursors for the next frame
                    pendingCallBase_ = stack_.size();
                    ++ip;
                    break;
                }
                case kOpPopProc: {  // 0x6FB2A0: copy one argument into this procedure's local buffer
                    require(ip, 3);
                    if (!procedureDepth_) throw std::runtime_error("SCR popproc outside procedure");
                    const u32 size = code[ip + 1];
                    const u32 offset = code[ip + 2];
                    const Address source = pop();

                    if (source.size < size || offset > localBytes_.size() || localBytes_.size() - offset < size)
                        throw std::runtime_error("SCR popproc argument exceeds local buffer");
                    std::memcpy(localBytes_.data() + offset, source.bytes, size);
                    ip += 3;

                    break;
                }
                case kOpPopPProc: {  // 0x6FB1F0: bind the caller's address to a by-reference parameter
                    require(ip, 3);
                    if (!procedureDepth_) throw std::runtime_error("SCR poppproc outside procedure");
                    const u32 size = code[ip + 1];
                    const u32 offset = code[ip + 2];
                    const Address source = pop();

                    if (source.size < size || offset > localBytes_.size() || localBytes_.size() - offset < size)
                        throw std::runtime_error("SCR poppproc argument exceeds local buffer");
                    localAliases_[offset] = {source.bytes, size, source.writable};
                    ip += 3;

                    break;
                }
                case kOpOutProcStack: {  // 0x6FABD0: restore this frame's saved expression cursors
                    if (!procedureDepth_) throw std::runtime_error("SCR outprocstack outside procedure");
                    if (stack_.size() < frameBase_) throw std::runtime_error("SCR procedure stack underflow");
                    stack_.resize(frameBase_);
                    ++ip;

                    break;
                }
                case kOpReturnPP: {  // 0x6FB380: copy a procedure result to a temporary and return
                    require(ip, 3);
                    if (!procedureDepth_) throw std::runtime_error("SCR returnpp outside procedure");
                    const u32 size = code[ip + 1];
                    const Address source = pop();
                    if (source.size < size) throw std::runtime_error("SCR returnpp source is too small");
                    if (size == kWordBytes)
                        pushWord(load(source));
                    else if (size == kVectorBytes)
                        pushVector(vector(source));
                    else
                        pushCopy(source, size);

                    return {EvalResult::kReturned, ip + 3, 0, op, {}};
                }
                case kOpCall: {  // 0x6F4680 -> 0x6F46C0 -> 0x6F5A90: call a linked procedure
                    require(ip, 3);
                    const u32 count = code[ip + 2];
                    require(ip + 3, count);
                    const bool resuming = !suspendedProcedures_.empty() && suspendedProcedures_.back().callWord == ip &&
                                          suspendedProcedures_.back().depth == procedureDepth_ + 1;
                    if (!program_ || (!pendingCallBase_ && !resuming))
                        throw std::runtime_error("SCR procedure call has no program or inprocstack");

                    // [I, T143] The host's depth guard; 0x6F5A90 nests in its scratch buffer unchecked.
                    if (procedureDepth_ >= kMaxProcedureDepth)
                        throw std::runtime_error("SCR procedure depth exceeds 64");
                    std::string name;
                    for (u32 word = 0; word < count; ++word) {
                        const u32 packed = code[ip + 3 + word];
                        for (int byte = 0; byte < kCharsPerWord; ++byte) {
                            const char character = char(packed >> (byte * kBitsPerByte));
                            if (!character) break;
                            name.push_back(character);
                        }
                    }

                    const Procedure* procedure = program_->procedure(name);
                    if (!procedure) throw std::runtime_error("SCR procedure is not linked: " + name);
                    const Variables* parentDefs = localDefs_;
                    std::vector<u8> parentBytes = std::move(localBytes_);
                    auto parentAliases = std::move(localAliases_);
                    const size_t parentBase = frameBase_;
                    size_t childWord = 0;

                    if (resuming) {
                        // 0x6F46C0 forwards a nested wait's status; its caller's PC
                        // remains at this call while the child resumes at its saved PC.
                        SuspendedProcedure child = std::move(suspendedProcedures_.back());
                        suspendedProcedures_.pop_back();
                        if (child.definitions != &procedure->variables)
                            throw std::runtime_error("SCR resumed procedure changed");
                        localDefs_ = child.definitions;
                        localBytes_ = std::move(child.locals);
                        localAliases_ = std::move(child.aliases);
                        frameBase_ = child.frameBase;
                        childWord = child.resumeWord;
                    } else {
                        if (!procedure->variables.initial.empty() &&
                            procedure->variables.initial.size() != procedure->variables.bufferSize)
                            throw std::runtime_error("SCR procedure initial variable size mismatch");
                        localDefs_ = &procedure->variables;
                        localBytes_.assign(procedure->variables.bufferSize, 0);
                        localAliases_.clear();
                        if (!procedure->variables.initial.empty()) localBytes_ = procedure->variables.initial;
                        frameBase_ = *pendingCallBase_;
                    }

                    pendingCallBase_.reset();
                    ++procedureDepth_;
                    const EvalResult nested = run(procedure->nodes, childWord);
                    --procedureDepth_;
                    if (nested.status == EvalResult::kWaiting) {
                        // [I, T108] The PC's common scratch buffer retains this
                        // frame; the host retains its separate storage and aliases.
                        suspendedProcedures_.push_back({localDefs_, std::move(localBytes_), std::move(localAliases_),
                                                        frameBase_, ip, nested.nextWord, procedureDepth_ + 1});
                    }

                    localBytes_ = std::move(parentBytes);
                    localAliases_ = std::move(parentAliases);
                    localDefs_ = parentDefs;
                    frameBase_ = parentBase;
                    pendingCallBase_.reset();
                    if (nested.status == EvalResult::kWaiting)
                        return {EvalResult::kWaiting, ip, nested.waitSeconds, op, {}};

                    // 0x6F46C0 returns statuses 3, 4 and 5 to its caller unchanged.
                    if (nested.status != EvalResult::kReturned) return nested;
                    ip += 3 + count;
                    break;
                }
                case kOpFieldOffset: {  // 0x6F61D0 -> PC EVE_Skip 0x829D80 (empty): field byte offset
                    require(ip, 2);
                    if (stack_.empty()) throw std::runtime_error("SCR field has no base address");
                    Address& base = stack_.back();
                    if (code[ip + 1] > base.size) throw std::runtime_error("SCR field exceeds base value");
                    base.bytes += code[ip + 1];
                    base.size -= code[ip + 1];
                    ip += 2;

                    break;
                }
                case kOpGlobal: {  // 0x6F7630: model-global scalar/structure by byte offset
                    require(ip, 3);
                    push(global(takeModifier(), code[ip + 1], code[ip + 2]));
                    ip += 3;
                    break;
                }
                case kOpGlobalArrayItem: {  // 0x6F7970: model-global array item
                    require(ip, 4);
                    const u32 modifier = takeModifier();
                    const u32 item = load(pop());
                    const u32 bytes = code[ip + 2];
                    const u32 count = code[ip + 3];

                    // [I, T143] 0x6F7970 doesn't check the index or the shape.
                    if (!count || bytes % count || item >= count)
                        throw std::runtime_error("SCR global array index or shape invalid");
                    const u32 stride = bytes / count;
                    if (item > (std::numeric_limits<u32>::max() - code[ip + 1]) / stride)
                        throw std::runtime_error("SCR global array position overflow");
                    push(global(modifier, code[ip + 1] + item * stride, stride));
                    ip += 4;

                    break;
                }
                case kOpCint: {  // 0x6F48E0: SCR cint, _ftol2 (0xAA23D6)'s EAX
                    const f32 value = std::bit_cast<f32>(load(pop()));
                    pushWord(u32(u64(LyN::CRuntime::ftol2(value))));
                    ++ip;
                    break;
                }
                case kOpUltraObj: {  // 0x6FBD40: select ultraobj for subsequent native operations
                    currentObject_ = load(pop());
                    ++ip;
                    break;
                }
                case kOpUltraMdf: {  // 0x6FBA80 -> 0x66E140: select ultramdf
                    const u32 reference = load(pop());
                    if (reference & 1u) {
                        if (!environment_)
                            return {EvalResult::kUnsupported, ip, 0, op, "SCR packed modifier has no world host"};
                        const auto resolved = environment_->modifierRef(reference, currentObject_);
                        if (!resolved)
                            return {EvalResult::kUnsupported, ip, 0, op, "SCR packed modifier reference is unresolved"};
                        currentModifier_ = *resolved;
                    } else {
                        currentModifier_ = reference;
                    }

                    ++ip;
                    break;
                }
                case kOpAffect4: {  // 0x6F4340 -> 0x63A5B0: affect4 resets the frame's stack
                    require(ip, 1);
                    const u32 value = load(pop());
                    if (stack_.empty()) throw std::runtime_error("SCR affect4 has no destination");
                    store(stack_.back(), value);
                    stack_.resize(frameBase_);
                    ++ip;

                    break;
                }
                case kOpAffectBytes: {  // 0x6F43B0 -> 0x63A5B0: size-delimited copy
                    require(ip, 2);
                    const Address source = pop();
                    if (stack_.empty()) throw std::runtime_error("SCR assignment has no destination");
                    const Address destination = stack_.back();
                    const u32 size = code[ip + 1];
                    if (source.size < size || destination.size < size)
                        throw std::runtime_error("SCR assignment exceeds value bounds");
                    if (!destination.writable) throw std::runtime_error("SCR literal is not a writable destination");
                    std::memcpy(destination.bytes, source.bytes, size);
                    stack_.resize(frameBase_);
                    ip += 2;

                    break;
                }
                case kOpIntEqual: {  // 0x6F8A40: integer equality
                    const u32 rhs = load(pop());
                    const u32 lhs = load(pop());
                    pushWord(lhs == rhs);
                    ++ip;

                    break;
                }
                case kOpIntNotEqual: {  // 0x6F8820: integer inequality
                    const u32 rhs = load(pop());
                    const u32 lhs = load(pop());
                    pushWord(lhs != rhs);
                    ++ip;

                    break;
                }
                case kOpIntGreater: {  // 0x6F8B20: signed integer greater-than
                    const i32 rhs = i32(load(pop()));
                    const i32 lhs = i32(load(pop()));

                    pushWord(lhs > rhs);
                    ++ip;
                    break;
                }
                case kOpIntLessEqual: {  // 0x6F8E00: signed integer less-or-equal
                    const i32 rhs = i32(load(pop()));
                    const i32 lhs = i32(load(pop()));
                    pushWord(lhs <= rhs);
                    ++ip;

                    break;
                }
                case kOpIntLess: {  // 0x6F8D20: signed integer less-than
                    const i32 rhs = i32(load(pop()));
                    const i32 lhs = i32(load(pop()));

                    pushWord(lhs < rhs);
                    ++ip;
                    break;
                }
                case kOpIntSubtract: {  // 0x6F8EE0: integer subtraction, 32-bit wrap
                    const u32 rhs = load(pop());
                    const u32 lhs = load(pop());
                    pushWord(lhs - rhs);
                    ++ip;

                    break;
                }
                case kOpIntNot: {  // 0x6F93E0: integer logical not
                    pushWord(load(pop()) == 0);
                    ++ip;
                    break;
                }
                case kOpIntNegate: {  // 0x6F9350: signed integer negation
                    pushWord(0u - load(pop()));
                    ++ip;
                    break;
                }
                case kOpIntIncrement: {  // 0x6F8CE0 -> 0x63A5B0: increment destination
                    if (stack_.empty()) throw std::runtime_error("SCR increment has no destination");
                    store(stack_.back(), load(stack_.back()) + 1);
                    stack_.resize(frameBase_);
                    ++ip;

                    break;
                }
                case kOpBitAnd: {  // 0x6F4450: bitwise and
                    const u32 rhs = load(pop());
                    const u32 lhs = load(pop());
                    pushWord(lhs & rhs);
                    ++ip;

                    break;
                }
                case kOpFloatSubtract: {  // 0x6F6DA0: float subtraction
                    const f32 rhs = std::bit_cast<f32>(load(pop()));
                    const f32 lhs = std::bit_cast<f32>(load(pop()));
                    pushWord(std::bit_cast<u32>(lhs - rhs));
                    ++ip;

                    break;
                }
                case kOpFloatAdd: {  // 0x6F73B0: float addition
                    const f32 rhs = std::bit_cast<f32>(load(pop()));
                    const f32 lhs = std::bit_cast<f32>(load(pop()));
                    pushWord(std::bit_cast<u32>(lhs + rhs));
                    ++ip;

                    break;
                }
                case kOpFloatMultiply: {  // 0x6F7020: float multiplication
                    const f32 rhs = std::bit_cast<f32>(load(pop()));
                    const f32 lhs = std::bit_cast<f32>(load(pop()));
                    pushWord(std::bit_cast<u32>(lhs * rhs));
                    ++ip;

                    break;
                }
                case kOpFloatDivide: {  // 0x6F66E0: float division
                    const f32 rhs = std::bit_cast<f32>(load(pop()));
                    const f32 lhs = std::bit_cast<f32>(load(pop()));
                    pushWord(std::bit_cast<u32>(lhs / rhs));
                    ++ip;

                    break;
                }
                case kOpFloatNegate: {  // 0x6F72A0: sign-bit xor, including -0 and NaN payloads
                    pushWord(load(pop()) ^ kSignBit);
                    ++ip;
                    break;
                }
                case kOpFloatAddAssign:
                case kOpFloatSubtractAssign:
                case kOpFloatMultiplyAssign: {  // 0x6F7560/0x6F6F50/0x6F71D0 -> 0x63A5B0
                    const f32 rhs = std::bit_cast<f32>(load(pop()));
                    if (stack_.empty()) throw std::runtime_error("SCR float assignment has no destination");
                    const f32 lhs = std::bit_cast<f32>(load(stack_.back()));
                    f32 result;
                    if (op == kOpFloatAddAssign)
                        result = lhs + rhs;
                    else if (op == kOpFloatSubtractAssign)
                        result = lhs - rhs;
                    else
                        result = lhs * rhs;
                    store(stack_.back(), std::bit_cast<u32>(result));
                    stack_.resize(frameBase_);
                    ++ip;

                    break;
                }
                case kOpFloatEqual:
                case kOpFloatGreaterEqual:
                case kOpFloatGreater:
                case kOpFloatLess: {  // 0x6F6850/0x6F6A50/0x6F6950/0x6F6BA0
                    const f32 rhs = std::bit_cast<f32>(load(pop()));
                    const f32 lhs = std::bit_cast<f32>(load(pop()));
                    bool result;

                    if (op == kOpFloatEqual)
                        result = lhs == rhs;
                    else if (op == kOpFloatGreaterEqual)
                        result = lhs >= rhs;
                    else if (op == kOpFloatGreater)
                        result = lhs > rhs;
                    else
                        result = lhs < rhs;

                    pushWord(result);
                    ++ip;
                    break;
                }
                case kOpVectorAssign: {  // 0x6FC300 -> 0x63A5B0: three-component assignment
                    const auto value = vector(pop());
                    if (stack_.empty()) throw std::runtime_error("SCR vector assignment has no destination");
                    storeVector(stack_.back(), value);
                    stack_.resize(frameBase_);
                    ++ip;

                    break;
                }
                case kOpVectorAddAssign: {  // 0x6FCDE0 -> 0x498AD0 -> 0x63A5B0
                    const auto rhs = vector(pop());
                    if (stack_.empty()) throw std::runtime_error("SCR vector addition has no destination");
                    auto lhs = vector(stack_.back());
                    for (size_t i = 0; i < lhs.size(); ++i) lhs[i] += rhs[i];
                    storeVector(stack_.back(), lhs);
                    stack_.resize(frameBase_);
                    ++ip;

                    break;
                }
                case kOpVectorMultiplyAssign: {  // 0x6FCB90: multiply a vector destination in place
                    const f32 scalar = std::bit_cast<f32>(load(pop()));
                    const Address destination = pop();
                    auto value = vector(destination);

                    for (f32& component : value) component *= scalar;
                    storeVector(destination, value);
                    ++ip;
                    break;
                }
                case kOpVectorSubtract:
                case kOpVectorAdd: {  // 0x6FC7A0 / 0x6FCD00: vector difference / sum
                    const auto rhs = vector(pop());
                    const auto lhs = vector(pop());
                    std::array<f32, 3> result;

                    for (size_t i = 0; i < result.size(); ++i)
                        result[i] = op == kOpVectorSubtract ? lhs[i] - rhs[i] : lhs[i] + rhs[i];
                    pushVector(result);
                    ++ip;

                    break;
                }
                case kOpVectorTimesScalar:
                case kOpScalarTimesVector: {  // 0x6FC8F0 / 0x6FC9D0: vector * scalar, scalar * vector
                    const Address rhs = pop();
                    const Address lhs = pop();
                    const f32 scalar = std::bit_cast<f32>(load(op == kOpVectorTimesScalar ? rhs : lhs));
                    auto value = vector(op == kOpVectorTimesScalar ? lhs : rhs);

                    for (f32& component : value) component *= scalar;
                    pushVector(value);
                    ++ip;
                    break;
                }
                case kOpJump: {  // 0x6F9750: signed relative jump from the next word
                    require(ip, 2);
                    const i64 jumpWord = i64(ip + 1) + i32(code[ip + 1]);
                    if (jumpWord < 0 || jumpWord >= i64(code.size()))
                        throw std::runtime_error("SCR jump outside stream");
                    ip = size_t(jumpWord);

                    break;
                }
                case kOpMetaWait: {  // 0x6FA660: save resume PC and yield status 1 this frame
                    require(ip, 2);
                    const i64 resumeWord = i64(ip) + i32(code[ip + 1]);
                    if (resumeWord < 0 || resumeWord >= i64(code.size()))
                        throw std::runtime_error("SCR meta resume address outside stream");
                    metaResumeWord_ = size_t(resumeWord);

                    return {EvalResult::kWaiting, size_t(resumeWord), 0, op, {}};
                }
                case kOpSwitch: {  // 0x6FB8E0: reverse-search case table; pair zero is default
                    require(ip, 2);
                    const u32 count = code[ip + 1];
                    if (count > (code.size() - ip - 2) / kSwitchPairWords)
                        throw std::runtime_error("SCR switch table crosses stream end");
                    const u32 value = load(pop());
                    const size_t table = ip + 2;
                    size_t target = table + count * kSwitchPairWords;
                    bool matched = false;

                    for (u32 entry = count; entry > 1; --entry) {
                        const size_t pair = table + (entry - 1) * kSwitchPairWords;
                        if (code[pair] != value) continue;
                        const i64 caseWord = i64(table) + i32(code[pair + 1]);
                        if (caseWord < 0 || caseWord > i64(code.size()))
                            throw std::runtime_error("SCR switch case outside stream");
                        target = size_t(caseWord);
                        matched = true;

                        break;
                    }

                    if (!matched && count && code[table + 1]) {
                        const i64 defaultWord = i64(table) + i32(code[table + 1]);
                        if (defaultWord < 0 || defaultWord > i64(code.size()))
                            throw std::runtime_error("SCR switch default outside stream");
                        target = size_t(defaultWord);
                    }

                    ip = target;
                    break;
                }
                case kOpJumpIfFalse:  // 0x6F9890: jump on false
                case kOpJumpIfTrue: {  // 0x6F9B40: jump on true
                    require(ip, 2);
                    const bool condition = load(pop()) != 0;
                    if (condition == (op == kOpJumpIfTrue)) {
                        const i64 jumpWord = i64(ip + 1) + i32(code[ip + 1]);
                        if (jumpWord < 0 || jumpWord >= i64(code.size()))
                            throw std::runtime_error("SCR branch outside stream");
                        ip = size_t(jumpWord);
                    } else
                        ip += 2;

                    break;
                }
                case kOpNormalizeBool: {  // 0x6F9A40: normalize int to 0/1
                    pushWord(load(pop()) != 0);
                    ++ip;
                    break;
                }
                case kOpAnd:
                case kOpOr: {  // 0x6F9780/0x6F9980: short-circuit AND/OR
                    require(ip, 2);
                    const bool value = load(pop()) != 0;
                    const bool shortCircuit = value == (op == kOpOr);
                    if (shortCircuit) {
                        pushWord(value);
                        const i64 jumpWord = i64(ip + 1) + i32(code[ip + 1]);
                        if (jumpWord < 0 || jumpWord >= i64(code.size()))
                            throw std::runtime_error("SCR short-circuit jump outside stream");
                        ip = size_t(jumpWord);
                    } else
                        ip += 2;

                    break;
                }
                case kOpWait: {  // 0x6FCE50: wait; frame scheduler resumes after it
                    const f32 seconds = std::bit_cast<f32>(load(pop()));
                    return {EvalResult::kWaiting, ip + 1, seconds, op, {}};
                }
                default: {
                    // The registry's natives (Script/Registry.h): every module's
                    const Native* native = natives_->find(op);
                    if (!native) return {EvalResult::kUnsupported, ip, 0, op, "SCR opcode has no traced handler"};
                    const NativeResult result = (*native)(*this);
                    if (result.status == NativeResult::kUnsupported)
                        return {EvalResult::kUnsupported, ip, 0, op, result.reason};
                    if (result.status == NativeResult::kAborted) return {EvalResult::kAborted, ip + 1, 0, op, {}};
                    ++ip;

                    break;
                }
            }
        }

        return {EvalResult::kReturned, code.size(), 0, 0, {}};
    } catch (const std::exception& error) {
        return {EvalResult::kInvalid, ip, 0, ip < code.size() ? code[ip] : 0, error.what()};
    }
}

}  // namespace LyN::Script
