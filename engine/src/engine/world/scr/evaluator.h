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

#include "scr/format.h"

// The SCR bytecode's address stack. The world host supplies verified engine natives. Unsupported
// opcodes stop the affected script explicitly; a script never continues with a guessed value or
// a dropped action.
namespace scr {

struct Program;

// 0x6688B0's general gamecode bridge. The VM passes the object selected by ultraobj, the
// method name and the exact 0x8C-byte stock; the world host resolves loaded AI modifiers.
class NativeHost {
public:
    virtual ~NativeHost() = default;
    virtual i32 callAINative(u32 object, std::string_view name, std::span<u8> stock) = 0;
    virtual std::optional<f32> floatCurve(u32 curve, f32 x) {
        (void)curve; (void)x; return std::nullopt;
    }
    virtual std::optional<u32> colorCurve(u32 curve, f32 x) {
        (void)curve; (void)x; return std::nullopt;
    }
    virtual bool floatCurveMarkerSet(u32 curve, f32 marker) {
        (void)curve; (void)marker; return false;
    }
    virtual std::optional<f32> floatCurveBound(u32 curve, u32 opcode) {
        (void)curve; (void)opcode; return std::nullopt;
    }
    virtual std::optional<std::array<f32, 3>> cameraVectorGet(i32 view, u32 opcode) {
        (void)view; (void)opcode; return std::nullopt;
    }
    virtual std::optional<std::array<f32, 3>> cameraProject(i32 view,
                                                               std::array<f32, 3> position) {
        (void)view; (void)position; return std::nullopt;
    }
    virtual i32 textDisplay(std::u16string_view value, std::array<f32, 3> position,
                            u32 viewport, u32 option) {
        (void)value; (void)position; (void)viewport; (void)option; return -1;
    }
    virtual void textErase(i32 index) { (void)index; }
    virtual void textInsert(i32 index, i32 position, std::u16string_view value) {
        (void)index; (void)position; (void)value;
    }
    virtual std::optional<std::u16string_view> textString(i32 index) const {
        (void)index; return std::nullopt;
    }
    virtual void textSet3D(i32 index, u32 object, u8 option) {
        (void)index; (void)object; (void)option;
    }
    virtual void textSetOrder(i32 index, u8 order) { (void)index; (void)order; }
    virtual std::optional<u32> visualMaterialGet(u32 modifier) {
        (void)modifier; return std::nullopt;
    }
    virtual bool visualInstanceColorSet(u32 modifier, u32 rgba) {
        (void)modifier; (void)rgba; return false;
    }
    virtual std::optional<i32> textMaterialSet(u32 material) {
        (void)material; return std::nullopt;
    }
    // The direct engine-native half of the same SCR registry. Zero is a null modifier;
    // nonzero even values are host handles for PC modifier pointers. An unknown handle or
    // unresolved packed reference returns nullopt, so the interpreter can stop explicitly.
    virtual std::optional<u32> objectModifierGet(u32 object, u32 type, i32 index) {
        (void)object; (void)type; (void)index; return std::nullopt;
    }
    virtual std::optional<u32> resolveObjectRef(u32 reference) {
        (void)reference; return std::nullopt;
    }
    virtual std::optional<u32> worldModifierGetById(u32 type, i32 id) {
        (void)type; (void)id; return std::nullopt;
    }
    virtual std::optional<u32> scriptModifierMe() { return std::nullopt; }
    // 0x6F7630/0x6F7970 address the live variables (+0x104) of the selected SCR modifier,
    // normally the running one; another's for a handle that names one
    virtual std::vector<u8>* scriptGlobals(u32 modifier) {
        (void)modifier; return nullptr;
    }
    virtual std::optional<u32> worldScriptModifierGet(u32 script, u32 type, i32 index) {
        (void)script; (void)type; (void)index; return std::nullopt;
    }
    virtual std::optional<u32> objectControlGet(u32 object) {
        (void)object; return std::nullopt;
    }
    virtual bool objectControlApplySet(u32 object, bool on) {
        (void)object; (void)on; return false;
    }
    virtual bool objectControlRenderSet(u32 object, bool on) {
        (void)object; (void)on; return false;
    }
    // OBJ_RotateGlobal (0x6D1500) and OBJ_RotateLocal (0x6D1A00): X, Y, Z in radians
    virtual bool objectRotateGlobal(u32 object, std::array<f32, 3> angles) {
        (void)object; (void)angles; return false;
    }
    virtual bool objectRotateLocal(u32 object, std::array<f32, 3> angles) {
        (void)object; (void)angles; return false;
    }
    virtual bool objectRejoin(u32 object, u32 target, bool orient) {
        (void)object; (void)target; (void)orient; return false;
    }
    virtual std::optional<f32> objectDistance(u32 object, u32 target) {
        (void)object; (void)target; return std::nullopt;
    }
    virtual std::optional<u32> objectDuplicate(u32 object,
                                               std::optional<std::array<f32, 3>> position) {
        (void)object; (void)position; return std::nullopt;
    }
    virtual bool objectDestroyRequest(u32 object) {
        (void)object; return false;
    }
    virtual bool objectResurrect(u32 object) {
        (void)object; return false;
    }
    virtual bool cameraFocalSet(i32 view, f32 focal) {
        (void)view; (void)focal; return false;
    }
    virtual bool cameraViewSet(i32 view, u32 modifier) {
        (void)view; (void)modifier; return false;
    }
    virtual std::optional<std::array<f32, 3>> objectVectorGet(u32 object, u32 opcode) {
        (void)object; (void)opcode; return std::nullopt;
    }
    virtual bool objectPosSet(u32 object, std::array<f32, 3> position) {
        (void)object; (void)position; return false;
    }
    virtual bool objectPosSetCut(u32 object, std::array<f32, 3> position) {
        (void)object; (void)position; return false;
    }
    virtual bool objectSightSet(u32 object, std::array<f32, 3> sight,
                                std::array<f32, 3> banking) {
        (void)object; (void)sight; (void)banking; return false;
    }
    virtual bool objectAxesSet(u32 object, u32 opcode, std::array<f32, 3> first,
                               std::array<f32, 3> second) {
        (void)object; (void)opcode; (void)first; (void)second; return false;
    }
    virtual std::optional<u32> objectCustomBitsGet(u32 object) {
        (void)object; return std::nullopt;
    }
    virtual bool objectCustomBitsSet(u32 object, u32 set, u32 clear) {
        (void)object; (void)set; (void)clear; return false;
    }
    virtual std::optional<u32> worldPauseIsActive(i32 level) {
        (void)level; return std::nullopt;
    }
    virtual std::optional<u32> resolveModifierRef(u32 reference, u32 selectedObject) {
        (void)reference; (void)selectedObject; return std::nullopt;
    }
    virtual std::optional<u32> soundPlay(u32 modifier, u32 item, u32 owner, u32 flags) {
        (void)modifier; (void)item; (void)owner; (void)flags; return std::nullopt;
    }
    virtual bool modifierApplySet(u32 modifier, bool on) {
        (void)modifier; (void)on; return false;
    }
    virtual bool modifierRenderSet(u32 modifier, bool on) {
        (void)modifier; (void)on; return false;
    }
    virtual bool modifierFloatSet(u32 modifier, i32 param, i32 index, f32 value) {
        (void)modifier; (void)param; (void)index; (void)value; return false;
    }
    virtual bool modifierVectorSet(u32 modifier, i32 param, i32 index,
                                   std::array<f32, 3> value) {
        (void)modifier; (void)param; (void)index; (void)value; return false;
    }
    virtual std::optional<u32> modifierIntGet(u32 modifier, i32 param, i32 index) {
        (void)modifier; (void)param; (void)index; return std::nullopt;
    }
    virtual bool particleSubFxIntSet(u32 subFx, i32 param, i32 index, i32 value) {
        (void)subFx; (void)param; (void)index; (void)value; return false;
    }
    virtual bool particleResetOldMatrix(u32 modifier) {
        (void)modifier; return false;
    }
    virtual std::optional<u32> mainActorGet(i32 slot) {
        (void)slot; return std::nullopt;
    }
    virtual bool mainActorSet(i32 slot, u32 actor) {
        (void)slot; (void)actor; return false;
    }
    virtual bool modifierIntSet(u32 modifier, i32 param, i32 index, i32 value) {
        (void)modifier; (void)param; (void)index; (void)value; return false;
    }
    virtual std::optional<u32> materialAnimCreate(u32 modifier, i32 sub) {
        (void)modifier; (void)sub; return std::nullopt;
    }
    virtual bool materialAnimFloatSet(u32 instance, i32 level, i32 param, f32 value) {
        (void)instance; (void)level; (void)param; (void)value; return false;
    }
    virtual bool materialAnimFloat4Set(u32 instance, i32 level, i32 param,
                                       std::array<f32, 4> value) {
        (void)instance; (void)level; (void)param; (void)value; return false;
    }
};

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
    enum Status { Returned, Waiting, Unsupported, Invalid, Aborted } status = Returned;
    size_t nextWord = 0;
    f32 waitSeconds = 0;
    u32 opcode = 0;
    std::string reason;
};

class Evaluator {
public:
    explicit Evaluator(const Variables& locals, const Variables* globals = nullptr,
                       const Program* program = nullptr, NativeHost* nativeHost = nullptr,
                       u32 baseObject = 0, RuleControl* ruleControl = nullptr,
                       std::vector<u8>* sharedGlobals = nullptr, TrackControl* trackControl = nullptr);
    EvalResult run(std::span<const u32> code, size_t firstWord = 0);
    const std::vector<u8>& locals() const { return localBytes_; }
    const std::vector<u8>& globals() const { return *globalStorage_; }
    std::optional<size_t> metaResumeWord() const { return metaResumeWord_; }
    std::optional<u32> stackScalar() const;
    void clearExpressionStack();
    void setFrameDt(f32 dt) { frameDt_ = dt; }

private:
    struct Address { u8* bytes = nullptr; size_t size = 0; bool writable = true; };
    u32 load(Address a) const;
    void store(Address a, u32 value);
    void pushValue(u32 value);
    void pushVector(std::array<f32, 3> value);
    void pushCopy(Address source, size_t size);
    std::array<f32, 3> vector(Address a) const;
    std::u16string wideString(Address a) const;
    std::string_view narrowString(Address a) const;
    u32 stringPointer(const u8* bytes, size_t size, bool wide, std::optional<i32> strIndex = {});
    void storeVector(Address a, std::array<f32, 3> value);
    void push(Address a);
    Address pop();
    Address variable(u32 index);
    Address global(u32 modifier, u32 position, u32 size);
    // The SCR frame's "me" modifier (+0x24014): the running SCR modifier (0x639550), none for an
    // event's script (0x839450). The ultramdf selection (+0x24010) starts there and returns there
    // after each native that consumes it.
    u32 me() const;
    u32 takeModifier();

    const Variables* localDefs_;
    const Program* program_;
    NativeHost* nativeHost_;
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
    // bytes (one token per literal, as its pointer is) or an STR slot's text
    struct StringRef { const u8* bytes = nullptr; size_t size = 0; bool wide = false;
                       std::optional<i32> strIndex; };
    std::unordered_map<u32, StringRef> stringRefs_;
    std::map<std::pair<const u8*, i32>, u32> stringTokens_;
    u32 nextStringRef_ = 0xE0000000u;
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

}  // namespace scr
