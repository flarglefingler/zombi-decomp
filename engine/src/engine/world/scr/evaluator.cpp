#include "scr/evaluator.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>

#include "crt/libm.h"
#include "mth/random_seed.h"
#include "mth/float_math.h"
#include "mth/vec_math.h"
#include "mth/vec_angle.h"
#include "scr/program.h"
#include "time/time.h"

namespace scr {

Evaluator::Evaluator(const Variables& locals, const Variables* globals, const Program* program,
                     NativeHost* nativeHost, u32 baseObject, RuleControl* ruleControl,
                     std::vector<u8>* sharedGlobals, TrackControl* trackControl)
    : localDefs_(&locals), program_(program), nativeHost_(nativeHost), ruleControl_(ruleControl),
      trackControl_(trackControl),
      localBytes_(locals.bufferSize, 0), globalBytes_(globals ? globals->bufferSize : 0, 0),
      currentObject_(baseObject), baseObject_(baseObject) {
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
    if (stack_.empty() || stack_.back().size < 4) return std::nullopt;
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
    const auto handle = nativeHost_ ? nativeHost_->scriptModifierMe() : std::nullopt;
    return handle.value_or(0);
}

u32 Evaluator::takeModifier() {
    // The consuming natives read +0x24010 and set it back to +0x24014 (0x7527D0, 0x811C80,
    // 0x7DB0A0, 0x6F7630...)
    const u32 selected = currentModifier_ ? *currentModifier_ : me();
    currentModifier_.reset();
    return selected;
}

u32 Evaluator::load(Address a) const {
    if (a.size < 4) throw std::runtime_error("SCR scalar address is too small");
    u32 value;
    std::memcpy(&value, a.bytes, sizeof(value));
    return value;
}

void Evaluator::store(Address a, u32 value) {
    if (a.size < 4) throw std::runtime_error("SCR scalar destination is too small");
    if (!a.writable) throw std::runtime_error("SCR literal is not a writable destination");
    std::memcpy(a.bytes, &value, sizeof(value));
}

void Evaluator::pushValue(u32 value) {
    temporary_.push_back({value, 0, 0});
    stack_.push_back({reinterpret_cast<u8*>(temporary_.back().data()), 4});
}

void Evaluator::pushVector(std::array<f32, 3> value) {
    temporary_.push_back({std::bit_cast<u32>(value[0]), std::bit_cast<u32>(value[1]),
                          std::bit_cast<u32>(value[2])});
    stack_.push_back({reinterpret_cast<u8*>(temporary_.back().data()), 12});
}

void Evaluator::pushCopy(Address source, size_t size) {
    if (!source.bytes || source.size < size) throw std::runtime_error("SCR return value is out of range");
    bulkTemporary_.emplace_back(source.bytes, source.bytes + size);
    stack_.push_back({bulkTemporary_.back().data(), size});
}

std::array<f32, 3> Evaluator::vector(Address a) const {
    if (a.size < 12) throw std::runtime_error("SCR vector address is too small");
    std::array<f32, 3> out;
    std::memcpy(out.data(), a.bytes, 12);
    return out;
}

std::u16string Evaluator::wideString(Address a) const {
    if (a.size >= 4) {
        const auto ref = stringRefs_.find(load(a));
        if (ref != stringRefs_.end() && (ref->second.wide || ref->second.strIndex)) {
            if (ref->second.strIndex) {
                if (!nativeHost_) throw std::runtime_error("SCR STR pointer has no world host");
                const auto text = nativeHost_->textString(*ref->second.strIndex);
                if (!text) throw std::runtime_error("SCR STR pointer refers to deleted text");
                return std::u16string(*text);
            }
            a = {const_cast<u8*>(ref->second.bytes), ref->second.size, false};
        }
    }
    if (!a.bytes || a.size < 2) throw std::runtime_error("SCR UTF-16 string address is invalid");
    std::u16string value;
    for (size_t i = 0; i + 1 < a.size; i += 2) {
        char16_t c;
        std::memcpy(&c, a.bytes + i, 2);
        if (!c) return value;
        value.push_back(c);
    }
    throw std::runtime_error("SCR UTF-16 string is unterminated");
}

std::string_view Evaluator::narrowString(Address a) const {
    // The address holds a string pointer (0x700120's temporary, or a copy of it): the
    // consumer reads through it (0x6687B0's **address)
    const auto ref = stringRefs_.find(load(a));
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
    if (nextStringRef_ >= 0xF0000000u) throw std::runtime_error("SCR string pointer space exhausted");
    const u32 token = nextStringRef_++;
    stringRefs_.emplace(token, StringRef{bytes, size, wide, strIndex});
    stringTokens_.emplace(key, token);
    return token;
}

void Evaluator::storeVector(Address a, std::array<f32, 3> value) {
    if (a.size < 12) throw std::runtime_error("SCR vector destination is too small");
    if (!a.writable) throw std::runtime_error("SCR literal is not a writable destination");
    std::memcpy(a.bytes, value.data(), 12);
}

void Evaluator::push(Address a) { stack_.push_back(a); }

Evaluator::Address Evaluator::pop() {
    if (stack_.empty()) throw std::runtime_error("SCR address stack underflow");
    const Address a = stack_.back();
    stack_.pop_back();
    return a;
}

Evaluator::Address Evaluator::variable(u32 index) {
    // 0x6F1AE0 reads each serialized descriptor into pt_Infos[u32_Index],
    // regardless of its file order. 0x6F9BB0 then indexes that array. The
    // LD_Exec_PlaySnd file orders its descriptors 0,3,2,1; index 3 is stock.
    const auto found = std::find_if(localDefs_->entries.begin(), localDefs_->entries.end(),
                                    [index](const Variable& entry) { return entry.index == index; });
    if (found == localDefs_->entries.end())
        throw std::runtime_error("SCR local variable index out of range");
    const Variable& v = *found;
    if (const auto alias = localAliases_.find(v.position); alias != localAliases_.end()) {
        if (alias->second.size < v.size)
            throw std::runtime_error("SCR by-reference argument is smaller than its variable");
        return {alias->second.bytes, v.size, alias->second.writable};
    }
    if (v.size < 4 || v.position > localBytes_.size() || localBytes_.size() - v.position < v.size)
        throw std::runtime_error("SCR local variable address is out of range");
    return {localBytes_.data() + v.position, v.size};
}

Evaluator::Address Evaluator::global(u32 modifier, u32 position, u32 size) {
    // 0x6F7630 / 0x6F7970: the selected SCR modifier's live buffer (+0x104), the running one's
    // unless ultramdf named another. 0x617B70 copies each descriptor's initial bytes from
    // +0x100 to that buffer.
    std::vector<u8>* storage = globalStorage_;
    if (modifier != me()) {
        storage = nativeHost_ ? nativeHost_->scriptGlobals(modifier) : nullptr;
        if (!storage) throw std::runtime_error("SCR global's selected modifier has no SCR variables");
    }
    if (!size || position > storage->size() || storage->size() - position < size)
        throw std::runtime_error("SCR global variable address is out of range");
    return {storage->data() + position, size};
}

EvalResult Evaluator::run(std::span<const u32> code, size_t firstWord) {
    // The EXE widens each compiled word at 0x6EDD90 before dispatch. For these handlers each
    // wide word is read only in its low 32 bits; indexes here count the original 32-bit words.
    auto require = [&](size_t i, size_t n) {
        if (i > code.size() || n > code.size() - i) throw std::runtime_error("SCR instruction crosses stream end");
    };
    size_t ip = firstWord;
    try {
        for (size_t steps = 0; ip < code.size(); ++steps) {
            // [I, T143] The host's guard against a runaway stream; 0x63A5F0 has none.
            if (steps >= 100000) return {EvalResult::Invalid, ip, 0, code[ip], "SCR instruction limit"};
            const u32 op = code[ip];
            switch (op) {
                case 0: return {EvalResult::Returned, ip, 0, op, {}};
                case 0x08160000: return {EvalResult::Returned, ip + 1, 0, op, {}}; // 0x6FB360
                case 0x00140000:  // 0x746EA0: four-byte scalar literal
                case 0x00150000:
                case 0x00180000:
                case 0x00190000:
                case 0x001A0000:
                    require(ip, 2); pushValue(code[ip + 1]); ip += 2; break;
                case 0x00170000:
                case 0x005F0000: {  // 0x700120: a temporary holding a pointer to the inline
                    // bytes, both literals; 0x5F's are UTF-16LE (0x6EDD90)
                    require(ip, 2);
                    const u32 count = code[ip + 1];
                    require(ip + 2, count);
                    const auto* bytes = reinterpret_cast<const u8*>(code.data() + ip + 2);
                    pushValue(stringPointer(bytes, size_t(count) * 4, op == 0x005F0000));
                    ip += 2 + count; break;
                }
                case 0x00340000: {  // 0x700060: 0x88-byte wide rule ref, name in first 0x40
                    // The PC widens all 18 source words to 0x90 bytes. Its lazy linker
                    // (0x6EF000) resolves the name to a rule index at ref+0x40. Retain the
                    // shipped name; RuleControl performs that same lookup on use.
                    require(ip + 1, 17);
                    push({reinterpret_cast<u8*>(const_cast<u32*>(code.data() + ip + 1)),
                          17 * sizeof(u32), false});
                    ip += 18; break;
                }
                case 0x081D0000: {  // 0x6F4890: CVTSI2SS, signed integer to float
                    const f32 value = f32(i32(load(pop())));
                    pushValue(std::bit_cast<u32>(value)); ++ip; break;
                }
                case 0x08200000: {  // 0x6F4C10: three scalar addresses to one vector temporary
                    const f32 z = std::bit_cast<f32>(load(pop()));
                    const f32 y = std::bit_cast<f32>(load(pop()));
                    const f32 x = std::bit_cast<f32>(load(pop()));
                    pushVector({x, y, z}); ++ip; break;
                }
                case 0x0BBA0000:  // 0x6F9BB0: localvar
                    require(ip, 2); push(variable(code[ip + 1])); ip += 2; break;
                case 0x08230000: {  // 0x6F8740: save the caller's stack cursors for the next frame
                    pendingCallBase_ = stack_.size();
                    ++ip; break;
                }
                case 0x08210000: {  // 0x6FB2A0: copy one argument into this procedure's local buffer
                    require(ip, 3);
                    if (!procedureDepth_) throw std::runtime_error("SCR popproc outside procedure");
                    const u32 size = code[ip + 1], offset = code[ip + 2];
                    const Address source = pop();
                    if (source.size < size || offset > localBytes_.size() ||
                        localBytes_.size() - offset < size)
                        throw std::runtime_error("SCR popproc argument exceeds local buffer");
                    std::memcpy(localBytes_.data() + offset, source.bytes, size);
                    ip += 3; break;
                }
                case 0x082C0000: {  // 0x6FB1F0: bind the caller's address to a by-reference parameter
                    require(ip, 3);
                    if (!procedureDepth_) throw std::runtime_error("SCR poppproc outside procedure");
                    const u32 size = code[ip + 1], offset = code[ip + 2];
                    const Address source = pop();
                    if (source.size < size || offset > localBytes_.size() ||
                        localBytes_.size() - offset < size)
                        throw std::runtime_error("SCR poppproc argument exceeds local buffer");
                    localAliases_[offset] = {source.bytes, size, source.writable};
                    ip += 3; break;
                }
                case 0x08240000: {  // 0x6FABD0: restore this frame's saved expression cursors
                    if (!procedureDepth_) throw std::runtime_error("SCR outprocstack outside procedure");
                    if (stack_.size() < frameBase_) throw std::runtime_error("SCR procedure stack underflow");
                    stack_.resize(frameBase_);
                    ++ip; break;
                }
                case 0x0C300000: {  // 0x6FB380: copy a procedure result to a temporary and return
                    require(ip, 3);
                    if (!procedureDepth_) throw std::runtime_error("SCR returnpp outside procedure");
                    const u32 size = code[ip + 1];
                    const Address source = pop();
                    if (source.size < size) throw std::runtime_error("SCR returnpp source is too small");
                    if (size == 4) pushValue(load(source));
                    else if (size == 12) pushVector(vector(source));
                    else pushCopy(source, size);
                    return {EvalResult::Returned, ip + 3, 0, op, {}};
                }
                case 0x08220000: {  // 0x6F4680 -> 0x6F46C0 -> 0x6F5A90: call a linked procedure
                    require(ip, 3);
                    const u32 count = code[ip + 2];
                    require(ip + 3, count);
                    const bool resuming = !suspendedProcedures_.empty() &&
                        suspendedProcedures_.back().callWord == ip &&
                        suspendedProcedures_.back().depth == procedureDepth_ + 1;
                    if (!program_ || (!pendingCallBase_ && !resuming))
                        throw std::runtime_error("SCR procedure call has no program or inprocstack");
                    // [I, T143] The host's depth guard; 0x6F5A90 nests in its scratch buffer unchecked.
                    if (procedureDepth_ >= 64) throw std::runtime_error("SCR procedure depth exceeds 64");
                    std::string name;
                    for (u32 word = 0; word < count; ++word) {
                        const u32 packed = code[ip + 3 + word];
                        for (int byte = 0; byte < 4; ++byte) {
                            const char c = char(packed >> (byte * 8));
                            if (!c) break;
                            name.push_back(c);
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
                    if (nested.status == EvalResult::Waiting) {
                        // [I, T108] The PC's common scratch buffer retains this
                        // frame; the host retains its separate storage and aliases.
                        suspendedProcedures_.push_back({localDefs_, std::move(localBytes_),
                                                        std::move(localAliases_), frameBase_, ip,
                                                        nested.nextWord, procedureDepth_ + 1});
                    }
                    localBytes_ = std::move(parentBytes);
                    localAliases_ = std::move(parentAliases);
                    localDefs_ = parentDefs;
                    frameBase_ = parentBase;
                    pendingCallBase_.reset();
                    if (nested.status == EvalResult::Waiting)
                        return {EvalResult::Waiting, ip, nested.waitSeconds, op, {}};
                    // 0x6F46C0 returns statuses 3, 4 and 5 to its caller unchanged.
                    if (nested.status != EvalResult::Returned) return nested;
                    ip += 3 + count; break;
                }
                case 0x08280000: {  // 0x6F61D0 -> PC EVE_Skip 0x829D80 (empty): field byte offset
                    require(ip, 2);
                    if (stack_.empty()) throw std::runtime_error("SCR field has no base address");
                    Address& a = stack_.back();
                    if (code[ip + 1] > a.size) throw std::runtime_error("SCR field exceeds base value");
                    a.bytes += code[ip + 1];
                    a.size -= code[ip + 1];
                    ip += 2; break;
                }
                case 0x0C1E0000: {  // 0x6F7630: model-global scalar/structure by byte offset
                    require(ip, 3);
                    push(global(takeModifier(), code[ip + 1], code[ip + 2])); ip += 3; break;
                }
                case 0x0C1F0000: {  // 0x6F7970: model-global array item
                    require(ip, 4);
                    const u32 modifier = takeModifier();
                    const u32 item = load(pop());
                    const u32 bytes = code[ip + 2], count = code[ip + 3];
                    // [I, T143] 0x6F7970 doesn't check the index or the shape.
                    if (!count || bytes % count || item >= count)
                        throw std::runtime_error("SCR global array index or shape invalid");
                    const u32 stride = bytes / count;
                    if (item > (std::numeric_limits<u32>::max() - code[ip + 1]) / stride)
                        throw std::runtime_error("SCR global array position overflow");
                    push(global(modifier, code[ip + 1] + item * stride, stride)); ip += 4; break;
                }
                case 0x1BE80000: {  // 0x66E5A0 -> 0x66E5F0 -> 0x618010: SCR_ResetStock
                    const Address stock = pop();
                    if (stock.size < 0x8c) throw std::runtime_error("SCR stock is smaller than 140 bytes");
                    if (!stock.writable) throw std::runtime_error("SCR stock is not writable");
                    std::memset(stock.bytes, 0, 0x8c);
                    ++ip; break;
                }
                case 0x1BDA0000:
                case 0x1BDB0000: {  // 0x6EF000 -> 0x66EAF0 / 0x66E900
                    if (!ruleControl_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR rule control has no model host"};
                    const Address ref = pop();
                    if (ref.size < 64) throw std::runtime_error("SCR rule reference is too small");
                    const auto end = static_cast<const u8*>(std::memchr(ref.bytes, 0, 64));
                    if (!end) throw std::runtime_error("SCR rule name is unterminated");
                    const std::string_view name(reinterpret_cast<const char*>(ref.bytes),
                                                size_t(end - ref.bytes));
                    if (op == 0x1BDA0000) ruleControl_->unpause(name);
                    else ruleControl_->pause(name);
                    ++ip; break;
                }
                case 0x1BE10000: {  // 0x66E860: pause the currently executing rule
                    if (!ruleControl_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR rule control has no model host"};
                    ruleControl_->pauseCurrent();
                    ++ip; break;
                }
                case 0x1BEF0000: {  // 0x6773F0: TIME_GetDT returns DAT_00D93A64
                    pushValue(std::bit_cast<u32>(frameDt_));
                    ++ip; break;
                }
                case 0x17CE0000:
                case 0x17CC0000: {  // 0x6758F0/0x675A40 -> 0x517C30: STR_Display[Viewport]_W
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR STR has no world host"};
                    // 0x6759B0 has three inputs (text, vector, option); 0x675880
                    // adds a fourth viewport byte. Both pass option as 0x517C30's
                    // param_5, and only the latter supplies param_8.
                    const u32 viewport = op == 0x17CE0000 ? load(pop()) : 0;
                    const u32 option = load(pop());
                    const auto position = vector(pop());
                    const auto value = wideString(pop());
                    pushValue(u32(nativeHost_->textDisplay(value, position, viewport, option)));
                    ++ip; break;
                }
                case 0x17780000:  // DBG_Error is registered to 0x829D80, an empty body.
                    ++ip; break;
                case 0x17C30000: {  // 0x675110 -> 0x517540: STR_Del
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR STR has no world host"};
                    nativeHost_->textErase(i32(load(pop())));
                    ++ip; break;
                }
                case 0x17CF0000:  // 0x6764D0 -> 0x517690: STR_InsText_W
                case 0x17BA0000:  // 0x6761F0: STR_InsInt
                case 0x17BB0000:  // 0x6760F0: STR_InsHexa
                case 0x17BC0000: {  // 0x675D70: STR_InsFloat
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR STR has no world host"};
                    std::u16string value;
                    if (op == 0x17CF0000) value = wideString(pop());
                    else {
                        const i32 number = i32(load(pop()));
                        char buffer[256] = {};
                        if (op == 0x17BA0000) std::snprintf(buffer, sizeof(buffer), "%d", number);
                        else if (op == 0x17BB0000) std::snprintf(buffer, sizeof(buffer), "%X", u32(number));
                        else {
                            // 0x675D70: "%f" for precision -1 (0x675C60 sign-extends it to 64
                            // bits), else "%.<precision>f" (0x45DC80's L"%%.%df"), formatted
                            // into 64 wide characters by vswprintf_s. [I] A text that doesn't
                            // fit, or a precision below -1, fails vswprintf_s; its handler's
                            // result isn't traced and the engine inserts nothing then.
                            const i32 precision = number;
                            const f32 scalar = std::bit_cast<f32>(load(pop()));
                            int written = -1;
                            if (precision == -1)
                                written = std::snprintf(buffer, sizeof(buffer), "%f", double(scalar));
                            else if (precision >= 0)
                                written = std::snprintf(buffer, sizeof(buffer), "%.*f", precision, double(scalar));
                            if (written < 0 || written >= 64) buffer[0] = 0;
                        }
                        for (const char* c = buffer; *c; ++c) value.push_back(char16_t(u8(*c)));
                    }
                    const i32 position = i32(load(pop()));
                    const i32 index = i32(load(pop()));
                    nativeHost_->textInsert(index, position, value);
                    ++ip; break;
                }
                case 0x17D00000: {  // 0x676C40 -> 0x517650: STR_StringGet_W
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR STR has no world host"};
                    const i32 index = i32(load(pop()));
                    const auto value = nativeHost_->textString(index);
                    if (!value)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR STR string handle is invalid"};
                    pushValue(stringPointer(nullptr, 0, true, index));
                    ++ip; break;
                }
                case 0x17C00000: {  // 0x6767A0: STR_Set3D
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR STR has no world host"};
                    const u8 option = u8(load(pop()));
                    const u32 object = load(pop());
                    const i32 index = i32(load(pop()));
                    nativeHost_->textSet3D(index, object, option);
                    ++ip; break;
                }
                case 0x17C50000: {  // 0x676930: STR_SetOrder
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR STR has no world host"};
                    const u8 order = u8(load(pop()));
                    nativeHost_->textSetOrder(i32(load(pop())), order);
                    ++ip; break;
                }
                case 0x000D0003: {  // 0x7DB960: VIS_MaterialGet
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR visual has no world host"};
                    const u32 selected = takeModifier();
                    const auto material = nativeHost_->visualMaterialGet(selected);
                    if (!material)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR visual material is unresolved"};
                    pushValue(*material);
                    ++ip; break;
                }
                case 0x00290003: {  // 0x7DB0A0 -> 0x7DB1E0: VIS_InstanceColorSet
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR visual has no world host"};
                    const u32 rgba = load(pop());
                    const u32 selected = takeModifier();
                    if (!nativeHost_->visualInstanceColorSet(selected, rgba))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR visual modifier is unresolved"};
                    ++ip; break;
                }
                case 0x17AC0000: {  // 0x6766C0 -> 0x517890: STR_MaterialSet
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR STR material has no world host"};
                    const auto count = nativeHost_->textMaterialSet(load(pop()));
                    if (!count)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR STR material is unresolved"};
                    pushValue(u32(*count));
                    ++ip; break;
                }
                case 0x1C850000: {  // 0x64A190: CAM_ViewFocalSet, 0.05..2.8 rad
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR camera has no world host"};
                    const f32 focal = std::bit_cast<f32>(load(pop()));
                    const i32 view = i32(load(pop()));
                    if (!nativeHost_->cameraFocalSet(view, focal))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR camera view is unresolved"};
                    ++ip; break;
                }
                case 0x1C9A0000: {  // 0x64A940 -> 0x64A9A0: CAM_ViewSet
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR camera has no world host"};
                    const u32 reference = load(pop());  // 0x66E140 pops the camera MDF first
                    const i32 view = i32(load(pop()));
                    const auto selected = nativeHost_->resolveModifierRef(reference, currentObject_);
                    if (!selected || !nativeHost_->cameraViewSet(view, *selected))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR camera modifier is unresolved"};
                    ++ip; break;
                }
                case 0x1C8D0000:  // 0x64A280: CAM_ViewHorizonGet
                case 0x1C8E0000:  // 0x64AA40: CAM_ViewSightGet
                case 0x1C920000: {  // 0x64A5A0: CAM_ViewPosGet
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR camera has no world host"};
                    const i32 view = i32(load(pop()));
                    const auto value = nativeHost_->cameraVectorGet(view, op);
                    if (!value)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR camera view is unresolved"};
                    pushVector(*value);
                    ++ip; break;
                }
                case 0x1C910000: {  // 0x649DF0: CAM_View3Dto2D
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR camera projection has no host"};
                    const auto position = vector(pop());
                    const i32 view = i32(load(pop()));
                    const auto value = nativeHost_->cameraProject(view, position);
                    if (!value)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR camera view is unresolved"};
                    pushVector(*value);
                    ++ip; break;
                }
                case 0x1BEE0000: {  // 0x677430: TIME_Get returns DAT_00D93A58
                    pushValue(std::bit_cast<u32>(time_::TIME_Get()));
                    ++ip; break;
                }
                case 0x1BC20000: {  // 0x66DBB0: SCR_MdfMe, current modifier at SCR frame +0x24014
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR current modifier has no world host"};
                    const auto modifier = nativeHost_->scriptModifierMe();
                    if (!modifier)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR current modifier is unresolved"};
                    pushValue(*modifier);
                    ++ip; break;
                }
                case 0x3AB7FFFF: {  // 0x7555B0 -> 0x755780 -> 0x6A2980
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR world modifier has no host"};
                    const i32 index = i32(load(pop()));
                    const u32 type = load(pop()) & 0xFFFFu;
                    const u32 script = takeModifier();
                    const auto found = nativeHost_->worldScriptModifierGet(script, type, index);
                    if (!found)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR world modifier source is unresolved"};
                    pushValue(*found);
                    ++ip; break;
                }
                case 0x20420000: {  // 0x651750 -> seeded generator vt+0x2C (0xB92B70)
                    const i32 max = i32(load(pop()));
                    const i32 min = i32(load(pop()));
                    pushValue(u32(mth::randomSeed().range(min, max)));
                    ++ip; break;
                }
                case 0x20320000: {  // 0x6507C0 -> seeded generator vt+0x30 (0xB92B30)
                    const f32 max = std::bit_cast<f32>(load(pop()));
                    const f32 min = std::bit_cast<f32>(load(pop()));
                    pushValue(std::bit_cast<u32>(mth::randomSeed().floatRange(min, max)));
                    ++ip; break;
                }
                case 0x081E0000: {  // 0x6F48E0: SCR cint, _ftol2 (0xAA23D6)'s EAX
                    const f32 value = std::bit_cast<f32>(load(pop()));
                    pushValue(u32(u64(crt::ftol2(value))));
                    ++ip; break;
                }
                case 0x20080000:  // 0x650BD0: MTH_FloatSin
                case 0x200A0000:  // 0x64F3E0: MTH_FloatAbs
                case 0x200B0000: {  // 0x650B30: MTH_FloatSign
                    const f32 input = std::bit_cast<f32>(load(pop()));
                    const f32 result = op == 0x20080000 ? std::sin(input) :
                                       op == 0x200A0000 ? std::fabs(input) :
                                       input < 0.0f ? -1.0f : 1.0f;
                    pushValue(std::bit_cast<u32>(result));
                    ++ip; break;
                }
                case 0x202B0000: {  // 0x6503D0 -> 0xC94B14: |float| <= 0.0001
                    const f32 value = std::bit_cast<f32>(load(pop()));
                    pushValue(std::fabs(value) <= 0.0001f);
                    ++ip; break;
                }
                case 0x1FEC0000: {  // 0x653870 -> 0x498CB0: every vector component within epsilon
                    const auto value = vector(pop());
                    pushValue(std::fabs(value[0]) <= 0.0001f &&
                              std::fabs(value[1]) <= 0.0001f &&
                              std::fabs(value[2]) <= 0.0001f);
                    ++ip; break;
                }
                case 0x1FDF0000: {  // 0x652E10 -> 0x4A0830: clamped linear vector blend
                    const f32 ratio = std::bit_cast<f32>(load(pop()));
                    const auto to = vector(pop()), from = vector(pop());
                    const f32 t = ratio < 0.0f ? 0.0f : 1.0f - ratio < 0.0f ? 1.0f : ratio;
                    std::array<f32, 3> result{};
                    for (size_t i = 0; i < 3; ++i) result[i] = (to[i] - from[i]) * t + from[i];
                    pushVector(result);
                    ++ip; break;
                }
                case 0x1FE00000: {  // 0x652DE0 -> 0xB6C220: clamped angular vector blend
                    const f32 ratio = std::bit_cast<f32>(load(pop()));
                    const auto to = vector(pop()), from = vector(pop());
                    const core::Vec3 result = mth::vecBlendRotate(
                        {from[0], from[1], from[2]}, {to[0], to[1], to[2]}, ratio, true);
                    pushVector({result.x, result.y, result.z});
                    ++ip; break;
                }
                case 0x1FE40000: {  // 0x652C00 -> 0xB6BCD0: signed angle about axis
                    const auto axis = vector(pop()), to = vector(pop()), from = vector(pop());
                    const f32 result = mth::vecSignedAngle(
                        {from[0], from[1], from[2]}, {to[0], to[1], to[2]},
                        {axis[0], axis[1], axis[2]});
                    pushValue(std::bit_cast<u32>(result));
                    ++ip; break;
                }
                case 0x1FEA0000:
                case 0x1FEB0000: {  // 0x653A80/0x653B40 -> 0xB6C7B0/0xB6C8D0
                    const auto axis = vector(pop()), source = vector(pop());
                    const f32 length = std::sqrt((axis[0] * axis[0] + axis[1] * axis[1]) +
                                                 axis[2] * axis[2]);
                    std::array<f32, 3> unit{};
                    if (length != 0.0f) {
                        const f32 inverse = 1.0f / length;
                        for (size_t i = 0; i < 3; ++i) unit[i] = axis[i] * inverse;
                    }
                    const f32 projection = (source[0] * unit[0] + source[1] * unit[1]) +
                                           source[2] * unit[2];
                    std::array<f32, 3> result{};
                    for (size_t i = 0; i < 3; ++i)
                        result[i] = op == 0x1FEA0000 ? source[i] - unit[i] * projection
                                                      : unit[i] * projection;
                    pushVector(result);
                    ++ip; break;
                }
                case 0x1FE60000: {  // 0x653CA0 -> 0xB6C9A0: rotate vector about an axis
                    const auto axis = vector(pop());
                    const f32 angle = std::bit_cast<f32>(load(pop()));
                    const auto source = vector(pop());
                    std::array<f32, 3> result{};
                    if (std::fabs(source[0]) > 1.0e-7f || std::fabs(source[1]) > 1.0e-7f ||
                        std::fabs(source[2]) > 1.0e-7f) {
                        const f32 length = std::sqrt((axis[0] * axis[0] + axis[1] * axis[1]) +
                                                     axis[2] * axis[2]);
                        std::array<f32, 3> unit{};
                        if (length != 0.0f) {
                            const f32 inverse = 1.0f / length;
                            for (size_t i = 0; i < 3; ++i) unit[i] = axis[i] * inverse;
                        }
                        const f32 dot = (source[0] * unit[0] + source[1] * unit[1]) +
                                        source[2] * unit[2];
                        const std::array<f32, 3> cross = {
                            source[1] * unit[2] - source[2] * unit[1],
                            source[2] * unit[0] - source[0] * unit[2],
                            source[0] * unit[1] - source[1] * unit[0]};
                        const f32 cosine = std::cos(angle), sine = std::sin(angle);
                        for (size_t i = 0; i < 3; ++i)
                            result[i] = unit[i] * dot +
                                        (source[i] - unit[i] * dot) * cosine + cross[i] * sine;
                    }
                    pushVector(result);
                    ++ip; break;
                }
                case 0x200E0000: {  // 0x650800: MTH_FloatRand, 2048-entry engine table
                    const f32 max = std::bit_cast<f32>(load(pop()));
                    const f32 min = std::bit_cast<f32>(load(pop()));
                    pushValue(std::bit_cast<u32>(mth::MTH_FloatRand(min, max)));
                    ++ip; break;
                }
                case 0x200D0000:  // 0x64F540: MTH_FloatBlend
                case 0x201B0000: {  // 0x64FDE0: MTH_FloatLimit
                    const f32 last = std::bit_cast<f32>(load(pop()));
                    const f32 middle = std::bit_cast<f32>(load(pop()));
                    const f32 first = std::bit_cast<f32>(load(pop()));
                    // Keep the exe's comparison order, including min > max and NaNs.
                    f32 result;
                    if (op == 0x200D0000) {
                        const f32 t = last < 0.0f ? 0.0f : last;
                        result = (middle - first) * (1.0f < last ? 1.0f : t) + first;
                    } else {
                        const f32 lower = first < middle ? middle : first;
                        result = last < first ? last : lower;
                    }
                    pushValue(std::bit_cast<u32>(result));
                    ++ip; break;
                }
                case 0x1BC7FFFF: {  // 0x6D1430 -> 0x6D14C0: OBJ_RotateGlobal(0, 0, z), 0x6D1500
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object rotation has no world host"};
                    const f32 angle = std::bit_cast<f32>(load(pop()));
                    const u32 object = currentObject_;
                    currentObject_ = baseObject_;
                    if (!nativeHost_->objectRotateGlobal(object, {0.0f, 0.0f, angle}))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR rotated object is unresolved"};
                    ++ip; break;
                }
                case 0x1BC2FFFF:
                case 0x1BC4FFFF: {  // 0x6D1790/0x6D1930 -> 0x6D1820/0x6D19C0 -> 0x6D1A00: local X/Z
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object rotation has no world host"};
                    const f32 angle = std::bit_cast<f32>(load(pop()));
                    const u32 selected = currentObject_;
                    currentObject_ = baseObject_;
                    const std::array<f32, 3> angles = op == 0x1BC2FFFF
                        ? std::array<f32, 3>{angle, 0.0f, 0.0f} : std::array<f32, 3>{0.0f, 0.0f, angle};
                    if (!nativeHost_->objectRotateLocal(selected, angles))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR rotated object is unresolved"};
                    ++ip; break;
                }
                case 0x1BC0FFFF:
                case 0x1BC1FFFF: {  // 0x6D0B20/0x6D0BA0 -> OBJ_Rejoin[/AndOrient]
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object rejoin has no world host"};
                    const u32 target = load(pop());
                    const u32 selected = currentObject_;
                    currentObject_ = baseObject_;
                    if (!nativeHost_->objectRejoin(selected, target, op == 0x1BC1FFFF))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object rejoin target is unresolved"};
                    ++ip; break;
                }
                case 0x18CEFFFF: {  // 0x6CDF10 -> 0x6CDFD0: OBJ_Dist
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object distance has no world host"};
                    const u32 target = load(pop());
                    const u32 selected = currentObject_;
                    currentObject_ = baseObject_;
                    const auto distance = nativeHost_->objectDistance(selected, target);
                    if (!distance)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object distance target is unresolved"};
                    pushValue(std::bit_cast<u32>(*distance));
                    ++ip; break;
                }
                case 0x19C8FFFF:
                case 0x1C23FFFF: {  // 0x6CE090/0x6CE260: OBJ_Duplicate[/PosSet]
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object duplication has no world host"};
                    std::optional<std::array<f32, 3>> position;
                    if (op == 0x1C23FFFF) position = vector(pop());
                    const u32 selected = currentObject_;
                    currentObject_ = baseObject_;
                    const auto copy = nativeHost_->objectDuplicate(selected, position);
                    if (!copy)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR duplicate source is unresolved"};
                    pushValue(*copy);
                    ++ip; break;
                }
                case 0x19D2FFFF: {  // 0x6CDDC0 -> 0x6CDCF0: OBJ_DestroyRequest
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object destroy has no world host"};
                    const u32 selected = currentObject_;
                    currentObject_ = baseObject_;
                    // 0x6CDCF0 does nothing for a null object.
                    if (selected && !nativeHost_->objectDestroyRequest(selected))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR destroyed object is unresolved"};
                    // 0x6CDDC0 returns status 3 when it destroyed the frame's own object
                    // (+0x2400C): every procedure returns it (0x6F46C0) and the tick ends.
                    if (selected == baseObject_) return {EvalResult::Aborted, ip + 1, 0, op, {}};
                    ++ip; break;
                }
                case 0x1BEFFFFF: {  // 0x6D0EF0 -> 0x6D0F30: OBJ_Resurrect
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object resurrect has no world host"};
                    const u32 selected = currentObject_;
                    currentObject_ = baseObject_;
                    if (!nativeHost_->objectResurrect(selected))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR resurrect object is unresolved"};
                    ++ip; break;
                }
                case 0x1BBCFFFF:
                case 0x1BC3FFFF: {  // 0x6D1670 / 0x6D1860 -> 0x6D18F0 -> 0x6D1A00: local rotation
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object rotation has no world host"};
                    // The event cue's scale (DAT_00DAD3BC) is the native's (obj::OBJ_RotateLocal).
                    const f32 z = op == 0x1BBCFFFF ? std::bit_cast<f32>(load(pop())) : 0.0f;
                    const f32 y = std::bit_cast<f32>(load(pop()));
                    const f32 x = op == 0x1BBCFFFF ? std::bit_cast<f32>(load(pop())) : 0.0f;
                    const u32 selected = currentObject_;
                    currentObject_ = baseObject_;
                    if (!nativeHost_->objectRotateLocal(selected, {x, y, z}))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR local rotation object is unresolved"};
                    ++ip; break;
                }
                case 0x189CFFFF:  // 0x6D04B0: OBJ_PosGet
                case 0x189DFFFF:  // 0x6D0560: OBJ_PosInitGet
                case 0x18A2FFFF:  // 0x6CEAF0: OBJ_HorizonGet
                case 0x18A3FFFF:  // 0x6D3070: OBJ_SightGet
                case 0x18A4FFFF: {  // 0x6CD010: OBJ_BankingGet
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object vector has no world host"};
                    const u32 object = currentObject_;
                    currentObject_ = baseObject_;
                    const auto result = nativeHost_->objectVectorGet(object, op);
                    if (!result)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object vector source is unresolved"};
                    pushVector(*result);
                    ++ip; break;
                }
                case 0x18A0FFFF:
                case 0x18A1FFFF: {  // 0x6D05F0/0x6D06A0: OBJ_PosSet[/Cut]
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object position has no world host"};
                    const auto position = vector(pop());
                    const u32 object = currentObject_;
                    currentObject_ = baseObject_;
                    const bool handled = op == 0x18A0FFFF
                                             ? nativeHost_->objectPosSet(object, position)
                                             : nativeHost_->objectPosSetCut(object, position);
                    if (!handled)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR positioned object is unresolved"};
                    ++ip; break;
                }
                case 0x18A8FFFF:
                case 0x18AAFFFF: {  // 0x6CEBD0/0x6CD150: OBJ_HorizonSet/BankingSet
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object axes have no world host"};
                    const auto second = vector(pop()), first = vector(pop());
                    const u32 object = currentObject_;
                    currentObject_ = baseObject_;
                    if (!nativeHost_->objectAxesSet(object, op, first, second))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object axes target is unresolved"};
                    ++ip; break;
                }
                case 0x18A9FFFF: {  // 0x6D31B0 -> 0x6D3270: OBJ_SightSet
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object sight has no world host"};
                    const auto banking = vector(pop());
                    const auto sight = vector(pop());
                    const u32 object = currentObject_;
                    currentObject_ = baseObject_;
                    if (!nativeHost_->objectSightSet(object, sight, banking))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR sight object is unresolved"};
                    ++ip; break;
                }
                case 0x1FD80000:  // 0x653680 -> 0x478EA0: MTH_VecNorm
                case 0x1FD90000: {  // 0x653710 -> 0x498B70: MTH_VecNormalize
                    const auto values = vector(pop());
                    core::Vec3 v{values[0], values[1], values[2]};
                    const f32 length = mth::MTH_VecNorm(&v);
                    if (op == 0x1FD80000) pushValue(std::bit_cast<u32>(length));
                    else if (length != 0.0f) {
                        const f32 scale = 1.0f / length;
                        pushVector({v.x * scale, scale * v.y, v.z * scale});
                    } else pushVector({0.0f, 0.0f, 0.0f});
                    ++ip; break;
                }
                case 0x1FD60000: {  // 0x6530C0: MTH_VecDotProduct
                    const auto b = vector(pop()), a = vector(pop());
                    pushValue(std::bit_cast<u32>((a[0] * b[0] + a[1] * b[1]) + a[2] * b[2]));
                    ++ip; break;
                }
                case 0x20240000: {  // 0x64FB60: MTH_FloatCurve(curve, x) -> 0xB61450
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR curve has no world host"};
                    const f32 x = std::bit_cast<f32>(load(pop()));
                    const u32 curve = load(pop());
                    const auto value = nativeHost_->floatCurve(curve, x);
                    if (!value)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR curve reference is unresolved"};
                    pushValue(std::bit_cast<u32>(*value));
                    ++ip; break;
                }
                case 0x202F0000: {  // 0x64F030 -> 0x64F080 -> 0xB61C40: MTH_ColorCurve
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR curve has no world host"};
                    const f32 x = std::bit_cast<f32>(load(pop()));
                    const auto color = nativeHost_->colorCurve(load(pop()), x);
                    if (!color)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR color curve is unresolved"};
                    pushValue(*color);
                    ++ip; break;
                }
                case 0x202E0000: {  // 0x64F710 -> 0x64F790: MTH_FloatCurveMarkerSet
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR curve has no world host"};
                    const f32 marker = std::bit_cast<f32>(load(pop()));
                    if (!nativeHost_->floatCurveMarkerSet(load(pop()), marker))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR marker curve is unresolved"};
                    ++ip; break;
                }
                case 0x20270000:
                case 0x20280000:
                case 0x20290000:
                case 0x202A0000: {  // 0x64F920/0x64F9A0/0x64F820/0x64F8A0
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR curve has no world host"};
                    const auto value = nativeHost_->floatCurveBound(load(pop()), op);
                    if (!value)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR curve reference is unresolved"};
                    pushValue(std::bit_cast<u32>(*value));
                    ++ip; break;
                }
                case 0x1C210000:
                case 0x1C220000:
                case 0x1C230000: {  // 0x64B110/0x64B050/0x64AF90: packed RGB byte channels
                    const u32 color = load(pop());
                    const u32 shift = op == 0x1C210000 ? 0u : op == 0x1C220000 ? 8u : 16u;
                    pushValue((color >> shift) & 0xFFu);
                    ++ip; break;
                }
                case 0x1BC00000: {  // 0x672A10: clear current function slot and its PC
                    if (!trackControl_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR track control has no model host"};
                    trackControl_->stopCurrentTrack();
                    ++ip; break;
                }
                case 0x1BBE0000: {  // 0x672840: resolve EFC key and replace current function slot
                    if (!trackControl_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR track control has no model host"};
                    trackControl_->changeCurrentTrack(load(pop()));
                    ++ip; break;
                }
                case 0x080C0000: {  // 0x6FBD40: select ultraobj for subsequent native operations
                    currentObject_ = load(pop());
                    ++ip; break;
                }
                case 0x222E0000: {  // 0x66E120 -> 0x606D50: SCR_ObjRefResolve
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object reference has no world host"};
                    const auto object = nativeHost_->resolveObjectRef(load(pop()));
                    if (!object)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object reference is unresolved"};
                    pushValue(*object);
                    ++ip; break;
                }
                case 0x080D0000: {  // 0x6FBA80 -> 0x66E140: select ultramdf
                    const u32 reference = load(pop());
                    if (reference & 1u) {
                        if (!nativeHost_)
                            return {EvalResult::Unsupported, ip, 0, op, "SCR packed modifier has no world host"};
                        const auto resolved = nativeHost_->resolveModifierRef(reference, currentObject_);
                        if (!resolved)
                            return {EvalResult::Unsupported, ip, 0, op, "SCR packed modifier reference is unresolved"};
                        currentModifier_ = *resolved;
                    } else {
                        currentModifier_ = reference;
                    }
                    ++ip; break;
                }
                case 0x00010016: {  // 0x80CDC0: sound component 22's SND_Play -> 0x811C80
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR sound has no world host"};
                    const u32 flags = load(pop());
                    const u32 owner = load(pop());
                    const u32 item = load(pop());
                    const u32 selected = takeModifier();  // 0x811C80 consumes +0x24010 and restores +0x24014
                    const auto instance = nativeHost_->soundPlay(selected, item, owner, flags);
                    if (!instance)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR sound modifier or owner is unresolved"};
                    pushValue(*instance);
                    ++ip; break;
                }
                case 0x3AADFFFF: {  // 0x754610 -> 0x754850: OBJ_MDFGet(object,type,index)
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR OBJ_MDFGet has no world host"};
                    const i32 index = i32(load(pop()));
                    const u32 type = load(pop());
                    const u32 object = currentObject_;
                    currentObject_ = baseObject_;
                    const auto modifier = nativeHost_->objectModifierGet(object, type, index);
                    if (!modifier)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR OBJ_MDFGet host cannot resolve object"};
                    pushValue(*modifier);
                    ++ip; break;
                }
                case 0x3AABFFFF: {  // 0x755890 -> 0x6CC350: WOR_MDFGetByID(type,id)
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR WOR_MDFGetByID has no world host"};
                    const i32 id = i32(load(pop()));
                    const u32 type = load(pop()) & 0xFFFFu;
                    const auto modifier = nativeHost_->worldModifierGetById(type, id);
                    if (!modifier)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR world modifier lookup is unavailable"};
                    pushValue(*modifier);
                    ++ip; break;
                }
                case 0x1901FFFF:
                case 0x1B59FFFF: {  // 0x6CD4B0 / 0x6CD9A0: object control or custom bits
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object getter has no world host"};
                    const u32 object = currentObject_;
                    currentObject_ = baseObject_;
                    const auto value = op == 0x1901FFFF ? nativeHost_->objectControlGet(object)
                                                        : nativeHost_->objectCustomBitsGet(object);
                    if (!value)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object getter is unresolved"};
                    pushValue(*value);
                    ++ip; break;
                }
                case 0x1902FFFF:
                case 0x1903FFFF: {  // 0x6CD3D0 / 0x6CD620: OBJ apply/render control
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object control has no world host"};
                    const bool on = load(pop()) != 0;
                    const u32 object = currentObject_;
                    currentObject_ = baseObject_;
                    const bool handled = op == 0x1902FFFF ? nativeHost_->objectControlApplySet(object, on)
                                                          : nativeHost_->objectControlRenderSet(object, on);
                    if (!handled)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR object control is unresolved"};
                    ++ip; break;
                }
                case 0x1B58FFFF: {  // 0x6CDAE0 -> 0x6CDBA0: set/clear custom-bit masks
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR custom bits have no world host"};
                    const u32 clear = load(pop()), set = load(pop());
                    const u32 object = currentObject_;
                    currentObject_ = baseObject_;
                    if (!nativeHost_->objectCustomBitsSet(object, set, clear))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR custom-bit setter is unresolved"};
                    ++ip; break;
                }
                case 0x1B5AFFFF: {  // 0x6CDBE0 -> 0x6CDCB0: any requested custom bit
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR custom bits have no world host"};
                    const u32 mask = load(pop());
                    const u32 object = currentObject_;
                    currentObject_ = baseObject_;
                    const auto bits = nativeHost_->objectCustomBitsGet(object);
                    if (!bits)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR custom-bit test is unresolved"};
                    pushValue((*bits & mask) != 0);
                    ++ip; break;
                }
                case 0x2777FFFF: {  // 0x6B30C0 -> 0x6B3160: world pause level 0 or 1
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR world pause has no host"};
                    const i32 level = i32(load(pop()));
                    const auto active = nativeHost_->worldPauseIsActive(level);
                    if (!active)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR world pause state is unavailable"};
                    pushValue(*active);
                    ++ip; break;
                }
                case 0x3A9AFFFF:
                case 0x3A9BFFFF: {  // 0x7527D0 / 0x752AE0: MDF apply/render controls
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR MDF control has no world host"};
                    const bool on = load(pop()) != 0;
                    const u32 modifier = takeModifier();
                    const bool handled = op == 0x3A9AFFFF ? nativeHost_->modifierApplySet(modifier, on)
                                                          : nativeHost_->modifierRenderSet(modifier, on);
                    if (!handled)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR MDF control handle is unresolved"};
                    ++ip; break;
                }
                case 0x3A9EFFFF: {  // 0x753F70 -> 0x7540F0: MDF_Setf(param,index,float)
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR MDF_Setf has no world host"};
                    const f32 value = std::bit_cast<f32>(load(pop()));
                    const i32 index = i32(load(pop()));
                    const i32 param = i32(load(pop()));
                    const u32 modifier = takeModifier();
                    if (!nativeHost_->modifierFloatSet(modifier, param, index, value))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR MDF_Setf handle is unresolved"};
                    ++ip; break;
                }
                case 0x3A9DFFFF: {  // 0x753050 -> 0x7531D0: MDF_Geti(param,index)
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR MDF_Geti has no world host"};
                    const i32 index = i32(load(pop()));
                    const i32 param = i32(load(pop()));
                    const u32 modifier = takeModifier();
                    const auto value = nativeHost_->modifierIntGet(modifier, param, index);
                    if (!value)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR MDF_Geti handle is unresolved"};
                    pushValue(*value);
                    ++ip; break;
                }
                case 0x3AA0FFFF: {  // 0x754470 -> 0x7545E0: MDF_Setv(param,index,vector)
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR MDF_Setv has no world host"};
                    const auto value = vector(pop());
                    const i32 index = i32(load(pop()));
                    const i32 param = i32(load(pop()));
                    const u32 modifier = takeModifier();
                    if (!nativeHost_->modifierVectorSet(modifier, param, index, value))
                        return {EvalResult::Unsupported, ip, 0, op,
                                "SCR MDF_Setv modifier has no mirrored vector setter"};
                    ++ip; break;
                }
                case 0x3A9CFFFF: {  // 0x754130 -> 0x7542A0: MDF_Seti(param,index,value)
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR MDF_Seti has no world host"};
                    const i32 value = i32(load(pop()));
                    const i32 index = i32(load(pop()));
                    const i32 param = i32(load(pop()));
                    const u32 modifier = takeModifier();
                    if (!nativeHost_->modifierIntSet(modifier, param, index, value))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR MDF_Seti handle is unresolved"};
                    ++ip; break;
                }
                case 0x0064000A: {  // 0x7EEA90: PAR_SubFX_Seti, PAR interface 10
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR PAR_SubFX_Seti has no world host"};
                    const i32 value = i32(load(pop()));
                    const i32 index = i32(load(pop()));
                    const i32 param = i32(load(pop()));
                    const u32 subFx = load(pop());
                    if (!nativeHost_->particleSubFxIntSet(subFx, param, index, value))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR PAR sub-FX handle is unresolved"};
                    ++ip; break;
                }
                case 0x0010000A: {  // 0x7EEA90: PAR_ResetOldMatrix, PAR interface 10
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR PAR_ResetOldMatrix has no world host"};
                    const u32 modifier = takeModifier();  // 0x7EDD30 consumes selected ultramdf
                    if (!nativeHost_->particleResetOldMatrix(modifier))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR PAR modifier is unresolved"};
                    ++ip; break;
                }
                case 0x1BC50000:  // 0x66DB00: SCR_MainActorSet(slot,actor)
                case 0x1BC60000:  // 0x66D990: SCR_MainActorClear(slot)
                case 0x1BC70000: {  // 0x66DA00: SCR_MainActorGet(slot)
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR main actor has no world host"};
                    const u32 actor = op == 0x1BC50000 ? load(pop()) : 0;
                    const i32 slot = i32(load(pop()));
                    if (op == 0x1BC70000) {
                        const auto value = nativeHost_->mainActorGet(slot);
                        if (!value)
                            return {EvalResult::Unsupported, ip, 0, op, "SCR main actor slot is invalid"};
                        pushValue(*value);
                    } else if (!nativeHost_->mainActorSet(slot, actor)) {
                        return {EvalResult::Unsupported, ip, 0, op, "SCR main actor slot is invalid"};
                    }
                    ++ip; break;
                }
                case 0x00AB0003: {  // 0x7D7630 registration: MATANIM_CreateInstanceAnim, interface 3
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR material animation has no world host"};
                    const i32 sub = i32(load(pop()));
                    const u32 modifier = takeModifier();  // 0x7D50C0 consumes the selected ultramdf
                    const auto instance = nativeHost_->materialAnimCreate(modifier, sub);
                    if (!instance)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR material animation modifier is unresolved"};
                    pushValue(*instance);
                    ++ip; break;
                }
                case 0x00AE0003: {  // 0x7D7630 registration: MATANIM_SetFloat, interface 3
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR material animation has no world host"};
                    const f32 value = std::bit_cast<f32>(load(pop()));
                    const i32 param = i32(load(pop()));
                    const i32 level = i32(load(pop()));
                    const u32 instance = load(pop());
                    if (!nativeHost_->materialAnimFloatSet(instance, level, param, value))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR material animation handle is unresolved"};
                    ++ip; break;
                }
                case 0x00B00003: {  // 0x7D6A10: MATANIM_SetFloat4, seven address arguments
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR material animation has no world host"};
                    std::array<f32, 4> value{};
                    for (int i = 3; i >= 0; --i) value[size_t(i)] = std::bit_cast<f32>(load(pop()));
                    const i32 param = i32(load(pop()));
                    const i32 level = i32(load(pop()));
                    const u32 instance = load(pop());
                    if (!nativeHost_->materialAnimFloat4Set(instance, level, param, value))
                        return {EvalResult::Unsupported, ip, 0, op, "SCR material animation handle is unresolved"};
                    ++ip; break;
                }
                case 0x1C050000: {  // 0x6687B0 -> 0x6688B0: general AI native call
                    if (!nativeHost_)
                        return {EvalResult::Unsupported, ip, 0, op, "SCR AI native has no world host"};
                    const Address stock = pop();
                    if (stock.size < 0x8c) throw std::runtime_error("SCR AI native stock is invalid");
                    const std::string_view method = narrowString(pop());  // 0x6687B0: **name
                    const u32 selected = currentObject_;
                    currentObject_ = baseObject_;  // 0x6687B0 copies the saved context into the current slot
                    pushValue(u32(nativeHost_->callAINative(selected, method,
                                                               {stock.bytes, 0x8c})));
                    ++ip; break;
                }
                case 0x09F60000: {  // 0x6F4340 -> 0x63A5B0: affect4 resets the frame's stack
                    require(ip, 1);
                    const u32 value = load(pop());
                    if (stack_.empty()) throw std::runtime_error("SCR affect4 has no destination");
                    store(stack_.back(), value);
                    stack_.resize(frameBase_);
                    ++ip; break;
                }
                case 0x09F70000: {  // 0x6F43B0 -> 0x63A5B0: size-delimited copy
                    require(ip, 2);
                    const Address src = pop();
                    if (stack_.empty()) throw std::runtime_error("SCR assignment has no destination");
                    const Address dst = stack_.back();
                    const u32 size = code[ip + 1];
                    if (src.size < size || dst.size < size)
                        throw std::runtime_error("SCR assignment exceeds value bounds");
                    if (!dst.writable) throw std::runtime_error("SCR literal is not a writable destination");
                    std::memcpy(dst.bytes, src.bytes, size);
                    stack_.resize(frameBase_); ip += 2; break;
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
                    stack_.resize(frameBase_); ++ip; break;
                }
                case 0x09D10000: {  // 0x6F4450: bitwise and
                    const u32 b = load(pop()), a = load(pop()); pushValue(a & b); ++ip; break;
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
                    stack_.resize(frameBase_); ++ip; break;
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
                case 0x0AF80000: {  // 0x6FC300 -> 0x63A5B0: three-component assignment
                    const auto value = vector(pop());
                    if (stack_.empty()) throw std::runtime_error("SCR vector assignment has no destination");
                    storeVector(stack_.back(), value);
                    stack_.resize(frameBase_); ++ip; break;
                }
                case 0x0AF90000: {  // 0x6FCDE0 -> 0x498AD0 -> 0x63A5B0
                    const auto rhs = vector(pop());
                    if (stack_.empty()) throw std::runtime_error("SCR vector addition has no destination");
                    auto lhs = vector(stack_.back());
                    for (size_t i = 0; i < 3; ++i) lhs[i] += rhs[i];
                    storeVector(stack_.back(), lhs);
                    stack_.resize(frameBase_); ++ip; break;
                }
                case 0x0AFB0000: {  // 0x6FCB90: multiply a vector destination in place
                    const f32 scalar = std::bit_cast<f32>(load(pop()));
                    const Address destination = pop();
                    auto value = vector(destination);
                    for (f32& component : value) component *= scalar;
                    storeVector(destination, value);
                    ++ip; break;
                }
                case 0x0AF20000:
                case 0x0AF30000: {  // 0x6FC7A0 / 0x6FCD00: vector difference / sum
                    const auto rhs = vector(pop()), lhs = vector(pop());
                    std::array<f32, 3> result;
                    for (size_t i = 0; i < 3; ++i)
                        result[i] = op == 0x0AF20000 ? lhs[i] - rhs[i] : lhs[i] + rhs[i];
                    pushVector(result); ++ip; break;
                }
                case 0x0AF40000:
                case 0x0AF50000: {  // 0x6FC8F0 / 0x6FC9D0: vector * scalar, scalar * vector
                    const Address rhs = pop(), lhs = pop();
                    const f32 scalar = std::bit_cast<f32>(load(op == 0x0AF40000 ? rhs : lhs));
                    auto value = vector(op == 0x0AF40000 ? lhs : rhs);
                    for (f32& component : value) component *= scalar;
                    pushVector(value); ++ip; break;
                }
                case 0x08350000: {  // 0x6F9750: signed relative jump from the next word
                    require(ip, 2);
                    const i64 to = i64(ip + 1) + i32(code[ip + 1]);
                    if (to < 0 || to >= i64(code.size())) throw std::runtime_error("SCR jump outside stream");
                    ip = size_t(to); break;
                }
                case 0x08190000: {  // 0x6FA660: save resume PC and yield status 1 this frame
                    require(ip, 2);
                    const i64 to = i64(ip) + i32(code[ip + 1]);
                    if (to < 0 || to >= i64(code.size()))
                        throw std::runtime_error("SCR meta resume address outside stream");
                    metaResumeWord_ = size_t(to);
                    return {EvalResult::Waiting, size_t(to), 0, op, {}};
                }
                case 0x07D30000: {  // 0x6FB8E0: reverse-search case table; pair zero is default
                    require(ip, 2);
                    const u32 count = code[ip + 1];
                    if (count > (code.size() - ip - 2) / 2)
                        throw std::runtime_error("SCR switch table crosses stream end");
                    const u32 value = load(pop());
                    const size_t table = ip + 2;
                    size_t target = table + count * 2;
                    bool matched = false;
                    for (u32 entry = count; entry > 1; --entry) {
                        const size_t pair = table + (entry - 1) * 2;
                        if (code[pair] != value) continue;
                        const i64 to = i64(table) + i32(code[pair + 1]);
                        if (to < 0 || to > i64(code.size()))
                            throw std::runtime_error("SCR switch case outside stream");
                        target = size_t(to);
                        matched = true;
                        break;
                    }
                    if (!matched && count && code[table + 1]) {
                        const i64 to = i64(table) + i32(code[table + 1]);
                        if (to < 0 || to > i64(code.size()))
                            throw std::runtime_error("SCR switch default outside stream");
                        target = size_t(to);
                    }
                    ip = target; break;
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
                case 0x0C5D0000: {  // 0x6F9A40: normalize int to 0/1
                    pushValue(load(pop()) != 0); ++ip; break;
                }
                case 0x0C5B0000:
                case 0x0C5C0000: {  // 0x6F9780/0x6F9980: short-circuit AND/OR
                    require(ip, 2);
                    const bool value = load(pop()) != 0;
                    const bool shortCircuit = value == (op == 0x0C5C0000);
                    if (shortCircuit) {
                        pushValue(value);
                        const i64 to = i64(ip + 1) + i32(code[ip + 1]);
                        if (to < 0 || to >= i64(code.size()))
                            throw std::runtime_error("SCR short-circuit jump outside stream");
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
        return {EvalResult::Invalid, ip, 0, ip < code.size() ? code[ip] : 0, e.what()};
    }
}

}  // namespace scr
