#pragma once

#include <functional>
#include <string>
#include <unordered_map>
#include <span>
#include <string_view>
#include <memory>
#include <optional>
#include <vector>

#include "Gear/Types.h"
#include "Abi/Handles.h"

// The SCR interpreter's native table, the SCR_* natives and the world an SCR evaluation acts on. In this order:
//   Registry     the table of natives (a word of the bytecode to its handler) and natives(), the engine's table
//   SCR_*        the script module's own natives and the services the gamecode reaches through the AI table
//   Environment  the world's objects, modifiers and tokens that the 32-bit bytecode words stand for
// Was: registry.h, natives.h, environment.h.
// Specified by docs/gameplay/flow/scripts.md (the SCR interpreter: Script/Evaluator.h) and docs/engine.md.

namespace LyN::Script {

class Evaluator;

// The SCR interpreter's natives: the handlers 0x63A5F0 calls for the words that aren't its own
// keywords (the base types of 0x618F30 and the SCR_eval_KEYWORD_* of 0x657520, evaluator.cpp).
// The exe fills one table (zd_g_AIRegistry) module by module: 0x657520 the SCR's, TIME's, STR's,
// MTH's, COLOR's, CAM's and DBG's natives beside the keywords; 0xB7E6E0 each AI native's script
// wrapper (the ...FFFF words: OBJ_*, MDF_*, WOR_*); the visual component's interface 3 (VIS_*,
// MATANIM_*, 0x7D7630), the particles' interface 10 (PAR_*, 0x7EEA90) and the sound kits'
// component 22 (SND_Play, 0x80CDC0). Here each module registers its own in its natives file
// (scrRegister), and natives() is the engine's table.
// What a native leaves: done (the stream goes on after its word), status 3 (Aborted: the frame's
// own object destroyed, 0x6CDDC0), or the host's explicit stop with its reason
struct NativeResult {
    enum Status { kDone, kAborted, kUnsupported } status = kDone;
    std::string reason;
    static NativeResult stop(std::string reason) { return {kUnsupported, std::move(reason)}; }
};

using Native = std::function<NativeResult(Evaluator&)>;

// The table: the handler of each word of the bytecode that is a native
class Registry {
public:
    void add(u32 word, Native native);
    const Native* find(u32 word) const;

private:
    std::unordered_map<u32, Native> natives_;
};

// The engine's table, filled at its first use by each module's registration
const Registry& natives();

}  // namespace LyN::Script

namespace LyN::AiNative {
class ClassRegistrator;
}
namespace LyN::K3D {
class MatAnimInstance;
}
namespace LyN::Objects {
class GameObject;
class Modifier;
}  // namespace LyN::Objects
namespace LyN::World {
class Objects;
}
namespace LyN::Particles {
struct Emitter;
}

// The SCR_* natives: the script module's services the gamecode calls through the AI function
// table (Abi/AiFunctionTable.h), and those 0x657520 registers for the scripts, with DBG_Error
// (their stack wrappers: scrRegister, Script/Registry.h).
namespace LyN::Script {

// 1329 (0x667E20 -> 0x63C7C0): a filter (its type in the low 16 bits, < 5; up to 5 dwords) queued
// in the world's query context (+0x6958, World/WorldNatives.h) for the next zone or ray query, which
// clears it (0x63C8C0): ZDE_OverlapSnPBvBvGetAllObj reads them (the RAY_ natives aren't implemented).
void SCR_AddFilter(i64 filter, i64 a, i64 b, i64 c, i64 d);

// 1381 (0x66E120 -> 0x606D50): the object a reference names (OBJ_ObjRefGet), null once it's
// destroyed
OBJ* SCR_ObjRefResolve(OBJRef* ref);

// 0x6688B0: the object's first class-69 AI modifier whose class registered the method (by the
// name's hash, 0x680C20) runs it with the script's raw 0x8C-byte stock (class 0xA423B612); -1 for
// none. The class's own methods (0x6DADA0's base-class search isn't mirrored: scripts.md)
i32 SCR_CallAINativeOperation(LyN::Objects::GameObject& object, const LyN::AiNative::ClassRegistrator& classes,
                              std::string_view name, std::span<u8> stock);

// The four SCR_MainActor slots (DAT_00DA7338..0xDA7344) zeroed, as the world's SCR reinit
// (0x618D10) does
void mainActorsClear();

// Fills `registry` with the SCR natives (the words 0x657520 gives them)
void scrRegister(Registry& registry);

// The world an SCR evaluation's natives act on: the running SCR modifier the frame's "me" slot
// holds (+0x24014, 0x639550; none for an event's script, 0x839450), and the 32-bit words that
// stand in the bytecode for the PC's pointers [I, T108]: objects (shipped keys or the world's
// tokens, wor::Objects::scrObject), modifiers (even handles, checked against their owner's
// serial and its modifier list before use), material animation instances (weak), particle
// sub-effects and the visual materials STR_MaterialSet takes.
class Environment {
public:
    explicit Environment(LyN::World::Objects& world, LyN::Objects::Modifier* script = nullptr);

    LyN::World::Objects& world() { return world_; }

    // +0x24014's handle while that SCR modifier lives (SCR_MdfMe), none without one
    std::optional<u32> script();
    LyN::Objects::Modifier* scriptModifier() const { return script_; }

    // The running or another SCR modifier's live variables (+0x104)
    std::vector<u8>* scriptGlobals(u32 handle);

    // 0x639690's section gate: the sector's active count is zero
    bool sectionInactive(u16 sector) const;

    // An object word, shipped key or token, taking a placed object in on demand (T22)
    LyN::Objects::GameObject* object(u32 keyOrToken);

    // 0x66E120 -> 0x606D50: a live object serial (the DLL's OBJ_ObjRefGet result) to its SCR word;
    // 0 for none or a destroyed one
    std::optional<u32> objectRef(u32 serial);
    LyN::Objects::Modifier* modifier(u32 handle) const;
    u32 handle(LyN::Objects::Modifier* modifier);

    // 0x66E140: an ultramdf word, a handle or a packed reference (bit 0; bits 17..31 the component
    // type, 1..15 its ordinal, bit 16 the main world rather than the selected object)
    std::optional<u32> modifierRef(u32 reference, u32 selectedObject);

    // MATANIM_CreateInstanceAnim's instances
    u32 animHandle(LyN::K3D::MatAnimInstance* instance);
    std::shared_ptr<LyN::K3D::MatAnimInstance> anim(u32 handle) const;

    // MDF_Geti's PAR sub-effects (0x7ECAB0's pointers), for PAR_SubFX_Seti
    u32 subFxToken(u32 modifierHandle, LyN::Particles::Emitter* emitter);
    struct SubFx {
        u32 modifier = 0;
        LyN::Particles::Emitter* emitter = nullptr;
    };

    std::optional<SubFx> subFx(u32 token) const;

    // VIS_MaterialGet's .mat pointers, for STR_MaterialSet: the visual modifier's handle
    u32 materialToken(u32 visualHandle);
    std::optional<u32> materialVisual(u32 token) const;

private:
    // The first token and the step between two: the PC stores an even pointer, so every token is even (nextToken)
    static constexpr u32 kFirstToken = 2;
    static constexpr u32 kTokenStep = 2;

    struct Handle {
        u32 ownerSerial = 0;
        LyN::Objects::Modifier* pointer = nullptr;
    };

    u32 nextToken();

    LyN::World::Objects& world_;
    LyN::Objects::Modifier* script_ = nullptr;
    u32 nextHandle_ = kFirstToken;
    std::unordered_map<u32, Handle> handles_;
    std::unordered_map<LyN::Objects::Modifier*, u32> reverseHandles_;
    std::unordered_map<u32, std::weak_ptr<LyN::K3D::MatAnimInstance>> animHandles_;
    std::unordered_map<LyN::K3D::MatAnimInstance*, u32> reverseAnimHandles_;
    std::unordered_map<u32, u32> materialTokens_;
    std::unordered_map<u32, SubFx> subFxTokens_;
    std::unordered_map<LyN::Particles::Emitter*, u32> reverseSubFxTokens_;
};

}  // namespace LyN::Script
