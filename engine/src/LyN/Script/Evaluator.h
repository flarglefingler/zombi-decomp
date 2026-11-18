#pragma once

#include <array>
#include <deque>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Script/Format.h"

// The SCR bytecode's address stack (0x63A5F0): its keywords and base types here, every other word
// a native of the registry (Script/Registry.h), each module's. An opcode with no traced handler stops
// the affected script explicitly; a script never continues with a guessed value or a dropped
// action.
namespace LyN::Script {

class Environment;
class Registry;
struct Program;

// 0x6EF000 resolves a rule literal's name against the current model on first use, ignoring
// case. 0x66E900/0x66EAF0/0x66E860 then change that model's rule-state flags.
class RuleControl {
public:
    virtual ~RuleControl() = default;
    virtual void pause(std::string_view name) = 0;
    virtual void unpause(std::string_view name) = 0;
    virtual void pauseCurrent() = 0;
};

// 0x672A10/0x672840 change the current one of the five SCR function tracks.
class TrackControl {
public:
    virtual ~TrackControl() = default;
    virtual void stopCurrentTrack() = 0;
    virtual void changeCurrentTrack(u32 functionKey) = 0;
};

// The handlers' statuses that end a stream (0x63A5F0 runs handlers until one returns a value
// 0..6): Returned is 2 (0x6FB360, 0x6FB380), Waiting 1 (0x6FCE50, 0x6FA660) and Aborted 3, the
// executing object destroyed (0x6CDDC0), on which 0x6F46C0 returns from every procedure and
// 0x638EC0 ends the frame's tick. Unsupported and Invalid are the host's explicit stops.
struct EvalResult {
    enum Status { kReturned, kWaiting, kUnsupported, kInvalid, kAborted } status = kReturned;
    size_t nextWord = 0;
    f32 waitSeconds = 0;
    u32 opcode = 0;
    std::string reason;
};

class Evaluator {
public:
    // environment: the world the natives act on and the frame's "me" (none: the natives that need
    // it stop the script); baseObject: the frame's own object (+0x2400C)
    explicit Evaluator(const Variables& locals, const Variables* globals = nullptr, const Program* program = nullptr,
                       Environment* environment = nullptr, u32 baseObject = 0, RuleControl* ruleControl = nullptr,
                       std::vector<u8>* sharedGlobals = nullptr, TrackControl* trackControl = nullptr);
    EvalResult run(std::span<const u32> code, size_t firstWord = 0);
    const std::vector<u8>& locals() const { return localBytes_; }
    const std::vector<u8>& globals() const { return *globalStorage_; }
    std::optional<size_t> metaResumeWord() const { return metaResumeWord_; }
    std::optional<u32> stackScalar() const;
    void clearExpressionStack();
    void setFrameDt(f32 dt) { frameDt_ = dt; }

    // The natives the words reach: the engine's (scr::natives()), or a check's own
    void setNatives(const Registry& natives) { natives_ = &natives; }

    // The natives' side (Script/Registry.h): the address stack's entries, popped as the handlers
    // read them, and their results pushed as temporaries
    struct Address {
        u8* bytes = nullptr;
        size_t size = 0;
        bool writable = true;
    };

    Address popAddress() { return pop(); }
    u32 popWord();
    f32 popFloat();
    std::array<f32, 3> popVector();

    // A string pointer's text: UTF-16 (a 0x5F literal or an STR slot's), or narrow (0x17)
    std::u16string popWideString();
    std::string_view popNarrowString();
    void pushWord(u32 value);
    void pushFloat(f32 value);
    void pushVector(std::array<f32, 3> value);

    // STR_StringGet_W's pointer into an STR slot's text
    u32 textPointer(i32 strIndex) { return stringPointer(nullptr, 0, true, strIndex); }

    // ultraobj's selection (+0x24008), which the consuming natives set back to the frame's
    // object (+0x2400C); ultramdf's (+0x24010), set back to "me" (+0x24014)
    u32 selectedObject() const { return currentObject_; }
    u32 takeObject();
    u32 takeModifier();

    // ultramdf's selection set before the words run: an event's script cue with the modifier
    // header selects its track's linked modifier (0x839450: +0x24010 from the track state's +0xC)
    void selectModifier(u32 handle) { currentModifier_ = handle; }
    u32 baseObject() const { return baseObject_; }

    // TIME_GetDT's: the frame's dt (DAT_00D93A64) the runtime hands the evaluator
    f32 frameDt() const { return frameDt_; }
    Environment* environment() const { return environment_; }
    RuleControl* ruleControl() const { return ruleControl_; }
    TrackControl* trackControl() const { return trackControl_; }

private:
    u32 load(Address address) const;
    void store(Address address, u32 value);
    void pushCopy(Address source, size_t size);
    std::array<f32, 3> vector(Address address) const;
    std::u16string wideString(Address address) const;
    std::string_view narrowString(Address address) const;
    u32 stringPointer(const u8* bytes, size_t size, bool wide, std::optional<i32> strIndex = {});
    void storeVector(Address address, std::array<f32, 3> value);
    void push(Address address);
    Address pop();
    Address variable(u32 index);
    Address global(u32 modifier, u32 position, u32 size);

    // The SCR frame's "me" modifier (+0x24014): the running SCR modifier (0x639550), none for an
    // event's script (0x839450). The ultramdf selection (+0x24010) starts there and returns there
    // after each native that consumes it.
    u32 me() const;

    const Variables* localDefs_;
    const Program* program_;
    Environment* environment_;
    const Registry* natives_;
    RuleControl* ruleControl_;
    TrackControl* trackControl_;
    std::vector<u8> localBytes_;
    std::unordered_map<u32, Address> localAliases_;
    std::vector<u8> globalBytes_;
    std::vector<u8>* globalStorage_ = &globalBytes_;

    // 0x66E3E0 stores a vector as three adjacent 32-bit values on the temporary stack.
    // deque keeps previously pushed addresses stable while later expressions run.
    std::deque<std::array<u32, 3>> temporary_;
    std::deque<std::vector<u8>> bulkTemporary_;

    // [I, T108] The 32-bit tokens standing for the PC's string pointers: a literal's inline
    // bytes (one token per literal, as its pointer is) or an STR slot's text. The tokens
    // count up from kFirstStringToken and stop before kEndStringTokens.
    static constexpr u32 kFirstStringToken = 0xE0000000u;
    static constexpr u32 kEndStringTokens = 0xF0000000u;

    struct StringRef {
        const u8* bytes = nullptr;
        size_t size = 0;
        bool wide = false;
        std::optional<i32> strIndex;
    };

    std::unordered_map<u32, StringRef> stringRefs_;
    std::map<std::pair<const u8*, i32>, u32> stringTokens_;
    u32 nextStringRef_ = kFirstStringToken;
    std::vector<Address> stack_;

    // [I, T108] The PC keeps procedure locals in one scratch buffer (0x6F5A90).
    // Preserve each host child frame when a nested call yields to the scheduler.
    struct SuspendedProcedure {
        const Variables* definitions = nullptr;
        std::vector<u8> locals;
        std::unordered_map<u32, Address> aliases;
        size_t frameBase = 0;
        size_t callWord = 0;
        size_t resumeWord = 0;
        unsigned depth = 0;
    };

    std::vector<SuspendedProcedure> suspendedProcedures_;
    size_t frameBase_ = 0;
    std::optional<size_t> pendingCallBase_;
    unsigned procedureDepth_ = 0;
    u32 currentObject_ = 0;
    u32 baseObject_ = 0;
    std::optional<u32> currentModifier_;  // ultramdf's selection; none is me()
    std::optional<size_t> metaResumeWord_;
    f32 frameDt_ = 0;
};

}  // namespace LyN::Script
