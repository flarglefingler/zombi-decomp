#pragma once

#include "Abi/AiFunctionTable.h"
#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Abi/Reflection.h"

// AiEngineInterface: ai::EngineInterface, the engine's AI services, the interface the DLL asks the
// registry for under that name (kept in its global 0x1035C2E4). Slots are the original's; the names are
// ours because the methods' own aren't known. Before the class: the ids a modifier's callbacks run
// under (kCallback*). After the original's slots: the stand-ins, which are not in the original's
// interface and are logged in docs/deviations.md ([I]).
// Specified by docs/conventions.md (the engine / gamecode boundary) and docs/player.md.
namespace ai {

// A modifier callback: the gamecode function the engine calls on an AI instance.
using ModifierCallback = void (*)(Model* model);

// The id 0x63D530 runs a modifier's callbacks under right after the modifier's apply (0x63E7F0).
constexpr u32 kCallbackAfterApply = 0x2FFFF;

// The id an object's deletion (0x6311A0 -> 0x630940) runs its modifiers' callbacks under
// ("BeforeDestroy_CB": rabbids::SFX_ParticuleAutoDestroy's hooks onto its own AI modifier).
constexpr u32 kCallbackBeforeDestroy = 0xDFFFF;

// The id OBJ_DestroyRequest (0x6CDCF0 -> 0x630940) runs them under when it's asked, and the one
// the deletion runs after 0xDFFFF for an object it destroyed (its run-time control 0x1000000):
// rabbids::Entity's BeforeDestroy_CB (0x1025CE00 hooks it on its AI modifier)
constexpr u32 kCallbackDestroyRequest = 0xCFFFF;
constexpr u32 kCallbackBeforeDestroyRequested = 0xEFFFF;

// The ids an AI modifier runs its callbacks under when its object's rendered state changes (its
// vt+0xA0, 0x7030C0: 0x16FFFF rendered, 0x17FFFF not; the CinePj preview's Shape_Manager hooks
// RenderControlChange_CB on both, 0x102D9470)
constexpr u32 kCallbackRenderOn = 0x16FFFF;
constexpr u32 kCallbackRenderOff = 0x17FFFF;

// The ids an AI modifier runs its callbacks under when its object's apply changes (its vt+0x9C,
// 0x703080, from 0x630A10 for an applied modifier: 0x14FFFF applied, 0x15FFFF not; the gamecode's
// ApplyOn_CB / ApplyOff_CB, which 0x1000B280 hooks on the instance's own AI modifier)
constexpr u32 kCallbackApplyOn = 0x14FFFF;
constexpr u32 kCallbackApplyOff = 0x15FFFF;

class EngineInterface {
public:
    // vt+0xC: the AI function table (the DLL keeps it in 0x1035C308).
    virtual const AIFunctionTable* functionTableGet() = 0;

    // vt+0x2C: an AI modifier's gamecode instance (null if its class isn't in the gamecode).
    virtual Model* modelGet(MDF* aiModifier) = 0;

    // vt+0x48: calls `callback` on the instance of `aiModifier` whenever `modifier` runs its
    // callbacks of that id (0x1000B2E0 hooks the puppet's Callback_Action_AfterApply onto its
    // action kit this way). [I] The original finds the callback in the instance's class by the
    // name's hash (vt+0x20) and passes the class too; here the gamecode passes the function.
    virtual void callbackAdd(MDF* modifier, u32 id, MDF* aiModifier, ModifierCallback callback) = 0;

    // vt+0x54: remove a modifier callback. The host identifies it by owner and function instead
    // of the PC registration token, as callbackAdd identifies the registered method (T86).
    virtual void callbackRemove(MDF* modifier, u32 id, MDF* aiModifier, ModifierCallback callback) = 0;

    // vt+0x4C (0x6DA230 -> 0x60C860): calls `callback` on the instance of `aiModifier` when the
    // world's frame runs its callbacks of `event` (1: after the physics step), from list `list`
    // (0x1000B220 hooks rabbids::Entity's AfterPhysics_CB with list 0, event 1). [I] As for vt+0x48,
    // the gamecode passes the function where the original passes the class and the name's hash.
    virtual void worldCallbackAdd(MDF* aiModifier, u32 list, u32 event, ModifierCallback callback) = 0;

    // vt+0x58 (0x6DB900 -> 0x6059A0): every world callback of `aiModifier` taken out
    virtual void worldCallbacksRemove(MDF* aiModifier) = 0;

    // vt+0x70 (0x6DAB70 -> 0x6DAB80): the build's version text, PTR_DAT_00D32904 ("----" on PC), which
    // the game flow's start screen prints (0x1019F440)
    virtual const char* versionGet() = 0;

    // vt+0x7C (0x6DB3B0 -> 0x462E70): the application is active: its window the active one
    // (GetActiveWindow), the platform overlay (DAT_00DA765C vt+0x64) not shown, +8 clear. The play
    // update pauses while it isn't (0x1019EFF0). [I] The host's window focus stands in for the three
    // (docs/deviations.md T124)
    virtual bool applicationActive() = 0;

    // vt+0x80: special-door readiness by index. The PC slot (0xB84780) always returns true.
    virtual bool specialDoorReady(i32 index) = 0;

    // --- Stand-ins, not in the original's interface ([I], docs/deviations.md) ---
    // In the original the engine applies an object's .reflx to the instance itself and resolves
    // its references on the way: a curve field holds the curve, an object field the object. The
    // gamecode reads its reflection data itself here (Abi/Reflection.h), so it asks for them by key:
    // a curve (loaded once; null for key 0 or a curve that can't be read), and a model object
    // (loaded once, not in the object pass; null if it can't be read, or when no world of the level
    // state loads it: the original's lookup, ai::EngineInterface vt+0x18 0x6DAB30, is the loader's,
    // which finds only what the state's loads made, docs/gameplay/flow/scripts.md 8).
    virtual MathCurve* curveGet(u32 key) = 0;
    virtual OBJ* objectGet(u32 key) = 0;

    // A model object by file name: the survivor template, which the save picks in the game
    // (docs/deviations.md T3).
    virtual OBJ* objectGetByName(const char* name) = 0;

    // A level object a reference names, as the world runs it: the object the level placed with
    // that key (taken into the world when it's first named, wor::Objects::levelObject), else the
    // model (objectGet: none for an object no world of the state loads). The original's
    // references all name the world's objects; the model stand-in above stays for the rest
    // (docs/deviations.md T9, T22).
    virtual OBJ* levelObjectGet(u32 key) = 0;

    // The class an AI modifier's .ai names (null without one). A model object's AI modifier has no
    // instance here (its copies get theirs), where the original's models have theirs: the gamecode
    // reads a model's class off this to test it as the original tests the instance (a projectile's
    // impact effect, 0x10044F30; docs/deviations.md T11)
    virtual const char* modelClassNameGet(MDF* aiModifier) = 0;

    // A kit object the world runs, by its key: one the tools took into the world by its key (the
    // kit's managers and the GamePad's applications), not a copy; null without one. The original's
    // kit worlds hold their objects and a reference names them (the DRC manager's
    // m_AvailableApplications, docs/gameplay/inventory.md 2.3); here the tools load them by name
    // (docs/deviations.md T71).
    virtual OBJ* kitObjectGet(u32 key) = 0;

    // A model object's AI values (its .reflx over its class's .rflxi), handed to `read` for the
    // call's length; false without an AI modifier or values. A model has no instance here (T11),
    // where the original reads the model's instance's fields: the inventory's item templates'
    // pickups (their m_Pickable_CapacityMax, their weapons' clip capacity; docs/gameplay/
    // inventory.md 6.1, docs/deviations.md T71)
    using ModelValuesFn = void (*)(void* context, const reflx::Resource* instance, const reflx::Resource* defaults);
    virtual bool modelValuesRead(MDF* aiModifier, ModelValuesFn read, void* context) = 0;

    // An SCR raw stock's object field (0x6688B0's 0x8C-byte struct): on PC the 32-bit field is
    // the OBJ* itself, which a method reads (0x1000B810) or writes (Exec_ZombieInfoGet,
    // 0x1023CE50). Here the field is a 32-bit word the SCR interpreter shares: a resolved
    // object's token or a shipped key (docs/deviations.md T108). Null for a word that names no
    // live object; 0 for no object.
    virtual OBJ* scrObjectGet(u32 word) = 0;
    virtual u32 scrObjectWordGet(OBJ* object) = 0;

    // [I] Not in the original's interface (T360, docs/deviations.md): zeroes the SH block of the object's
    // first visual item (0x5AE200's memset, which the exe does when it rebuilds a render instance), so
    // that the next lookup starts from nothing. The gamecode calls it once, where a locked cinematic
    // takes control of the player (PlayerManager::cinematicSet).
    virtual void visualShReset(OBJ* object) = 0;

protected:
    ~EngineInterface() = default;
};

}  // namespace ai
