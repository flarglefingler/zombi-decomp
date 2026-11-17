// The OBJ_* and MDF_* natives of the AI function table (Abi/AiFunctionTable.h): reads and writes of a game object
// (its control bits, ranks, transform, hierarchy, bounding volume, duplication, destruction) and of its modifiers
// (their flags and parameters), then scrRegister, the scripts' stack wrappers of the same natives (the SCR words
// ending in FFFF that 0xB7E6E0 registers). A null object or modifier does nothing (reads give 0 or null).
// The natives keep the table's spelling; the cited addresses are the exe's, the numbers its table slot ids.
// Was: ObjectNatives.h / ObjectNatives.cpp (the same two files; nothing was folded in).
// Specified by the comments below and docs/deviations.md (T26, T108, T140).

#include "Objects/ObjectNatives.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <optional>

#include "Abi/AiEngineInterface.h"
#include "Camera/View.h"
#include "CRuntime/Libm.h"
#include "Dynamics/DynamicsModifier.h"
#include "Events/TrackList.h"
#include "K3D/Visual/VisualModifier.h"
#include "Math/matrix.h"
#include "Objects/GameObject.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"
#include "Particles/ParticleModifier.h"
#include "World/Objects.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::Objects {

namespace {

// The object's run-time control word (+0x14) and the sound library's object events.
constexpr u32 kControlOldTransformBit = 0x100u;  // OBJ_ControlOldPosSet (0x6CD5D0): the old transform block exists
constexpr u32 kSoundEventObjectDestroyed = 0xE;  // OBJ_DestroyRequest: SLib's event broadcast (DAT_00D9CCAC vt+0x2C)

// The box of an object without a bounding volume: half an extent of 0.2 on each axis (0x6CCF80).
constexpr f32 kDefaultBoxHalfExtent = 0.2f;

// A modifier's parameter key: the parameter | index << 16 (__allshl(index, 16) | param).
constexpr int kParameterIndexShift = 16;

// The MDF_Geti parameters of a particle modifier (0x7ECAB0) that answer a 32-bit sub-FX pointer: the scripts get a
// token for it, checked against the live PAR modifier when PAR_SubFX_Seti takes it (T108).
constexpr i32 kParticleSubFxParamFirst = 0x33;
constexpr i32 kParticleSubFxParamSecond = 0x34;
constexpr i32 kParticleSubFxParamThird = 0x35;

// The SCR words of the object natives (0x....FFFF: the natives' ids of the scripts, one per native; the name of
// each is the AI table's, the address the exe's stack wrapper).
constexpr u32 kScrObjRotateGlobalZ = 0x1BC7FFFF;       // OBJ_RotateGlobalZ (0x6D1430 -> 0x6D14C0 -> 0x6D1500)
constexpr u32 kScrObjRotateLocalX = 0x1BC2FFFF;        // OBJ_RotateLocalX (0x6D1790 -> 0x6D1820 -> 0x6D1A00)
constexpr u32 kScrObjRotateLocalZ = 0x1BC4FFFF;        // OBJ_RotateLocalZ (0x6D1930 -> 0x6D19C0 -> 0x6D1A00)
constexpr u32 kScrObjRotateLocal = 0x1BBCFFFF;         // OBJ_RotateLocal (0x6D1670: x y z)
constexpr u32 kScrObjRotateLocalY = 0x1BC3FFFF;        // OBJ_RotateLocalY (0x6D1860 -> 0x6D18F0)
constexpr u32 kScrObjRejoin = 0x1BC0FFFF;              // OBJ_Rejoin (0x6D0B20 -> 0x6D0C70)
constexpr u32 kScrObjRejoinAndOrient = 0x1BC1FFFF;     // OBJ_RejoinAndOrient (0x6D0BA0 -> 0x6D0C20)
constexpr u32 kScrObjDist = 0x18CEFFFF;                // OBJ_Dist (0x6CDF10 -> 0x6CDFD0)
constexpr u32 kScrObjDuplicate = 0x19C8FFFF;           // OBJ_Duplicate (0x6CE090 -> 0x6CE3F0)
constexpr u32 kScrObjDuplicatePosSet = 0x1C23FFFF;     // OBJ_DuplicatePosSet (0x6CE260 -> 0x6CE340)
constexpr u32 kScrObjDestroyRequest = 0x19D2FFFF;      // OBJ_DestroyRequest (0x6CDDC0 -> 0x6CDCF0)
constexpr u32 kScrObjResurrect = 0x1BEFFFFF;           // OBJ_Resurrect (0x6D0EF0 -> 0x6D0F30)
constexpr u32 kScrObjPosGet = 0x189CFFFF;              // OBJ_PosGet (0x6D04B0 -> 0x6D0510)
constexpr u32 kScrObjPosInitGet = 0x189DFFFF;          // OBJ_PosInitGet (0x6D0560)
constexpr u32 kScrObjHorizonGet = 0x18A2FFFF;          // OBJ_HorizonGet (0x6CEAF0: the matrix's X)
constexpr u32 kScrObjSightGet = 0x18A3FFFF;            // OBJ_SightGet (0x6D3070)
constexpr u32 kScrObjBankingGet = 0x18A4FFFF;          // OBJ_BankingGet (0x6CD010)
constexpr u32 kScrObjPosSet = 0x18A0FFFF;              // OBJ_PosSet (0x6D05F0 -> 0x6D0A50 -> 0x710F40)
constexpr u32 kScrObjPosSetCut = 0x18A1FFFF;           // OBJ_PosSetCut (0x6D06A0 -> 0x6D0730)
constexpr u32 kScrObjHorizonSet = 0x18A8FFFF;          // OBJ_HorizonSet (0x6CEBD0 -> 0x6CEC90 -> 0xB62F00)
constexpr u32 kScrObjBankingSet = 0x18AAFFFF;          // OBJ_BankingSet (0x6CD150 -> 0x6CD210)
constexpr u32 kScrObjSightSet = 0x18A9FFFF;            // OBJ_SightSet (0x6D31B0 -> 0x6D3270 -> 0xB63050)
constexpr u32 kScrObjMdfGet = 0x3AADFFFF;              // OBJ_MDFGet (0x754610 -> 0x754850): type, index
constexpr u32 kScrObjControlGet = 0x1901FFFF;          // OBJ_ControlGet (0x6CD4B0: control +0x14)
constexpr u32 kScrObjCustomBitsGet = 0x1B59FFFF;       // OBJ_CustomBitsGet (0x6CD9A0 -> 0x6CDA30)
constexpr u32 kScrObjControlApplySet = 0x1902FFFF;     // OBJ_ControlApplySet (0x6CD3D0)
constexpr u32 kScrObjControlRenderSet = 0x1903FFFF;    // OBJ_ControlRenderSet (0x6CD620)
constexpr u32 kScrObjCustomBitsSet = 0x1B58FFFF;       // OBJ_CustomBitsSet (0x6CDAE0 -> 0x6CDBA0): set, clear
constexpr u32 kScrObjCustomBitsTest = 0x1B5AFFFF;  // [I] the custom-bit test (0x6CDBE0 -> 0x6CDCB0): any bit asked
constexpr u32 kScrMdfControlApplySet = 0x3A9AFFFF;  // MDF_ControlApplySet (0x7527D0)
constexpr u32 kScrMdfControlRenderSet = 0x3A9BFFFF;  // MDF_ControlRenderSet (0x752AE0)
constexpr u32 kScrMdfSetf = 0x3A9EFFFF;  // MDF_Setf (0x753F70 -> 0x7540F0): param, index, value
constexpr u32 kScrMdfGeti = 0x3A9DFFFF;  // MDF_Geti (0x753050 -> 0x7531D0): param, index
constexpr u32 kScrMdfSetv = 0x3AA0FFFF;  // MDF_Setv (0x754470 -> 0x7545E0): param, index, vector
constexpr u32 kScrMdfSeti = 0x3A9CFFFF;  // MDF_Seti (0x754130 -> 0x7542A0): param, index, value

}  // namespace

void OBJ_ControlApplySet(OBJ* object, i64 apply) {
    if (object) GameObject::from(object)->controlApplySet(apply != 0);
}

void OBJ_ControlRenderSet(OBJ* object, i64 render) {
    // 0x63E620(0, 0x20) or (0x20, 0): the object's vt+0x74 does the same
    if (object) GameObject::from(object)->controlRenderSet(render != 0);
}

void OBJ_HieSetFather(OBJ* object, OBJ* father) {
    // 1091, 0x6CEA60: the hierarchy made (zd_OBJ_CreateHierarchy) or the father changed (0x62F1D0:
    // the transform brought up to date, out of the old father's children, into the new one's,
    // 0x62EC80). [I] The child keeps its place: its local is its matrix in the father's space
    if (!object) return;
    GameObject& child = *GameObject::from(object);
    if (!father) {
        child.fatherSet(nullptr);
        return;
    }

    GameObject& fatherObject = *GameObject::from(father);
    child.fatherSet(&fatherObject);
    child.hierarchyLocal = LyN::Math::mul(child.matrix, LyN::Math::invertAffine(fatherObject.matrix));
}

OBJ* OBJ_HieGetFather(OBJ* object) {
    // 1088, 0x6CE960: the hierarchy's (+0xC) father (+8), null without one
    return object ? GameObject::from(object)->father : nullptr;
}

void OBJ_SetViewportVisibility(OBJ* object, i64 value, i64 mask) {
    // 2409, 0x6D2F10 -> 0x632B40: the bits under the mask take the value's (0x4C2C00's command 0x45)
    if (object) GameObject::from(object)->viewportVisibilitySet(u32(value), u32(mask));
}

void OBJ_HieResetFather(OBJ* object) {
    // 1090, 0x6CE9C0: with a hierarchy, 0x62F1D0(0): out of its father's children, where it is
    if (object) GameObject::from(object)->fatherSet(nullptr);
}

void OBJ_Rejoin(OBJ* object, OBJ* to) {
    // 1123, 0x6D0C70: `to`'s transform brought up to date (0x62F340 with its flag 0x8000000), its
    // translation (+0x80 of its block) given to zd_OBJ_SetPosition(.., 1, 1)
    if (!object || !to) return;
    const Gear::Vec3 position = GameObject::from(to)->posGet();
    GameObject::from(object)->posSet(&position);
}

void OBJ_RejoinAndOrient(OBJ* object, OBJ* to) {
    // 1124, 0x6D0C20: `to`'s transform brought up to date (0x62F340 with its flag 0x8000000) and
    // set as the object's (0x62F880(block, 1, 1): a matrix change)
    if (!object || !to) return;
    const Gear::Mat4 matrix = GameObject::from(to)->matrix;
    GameObject::from(object)->matrixSetM44(&matrix);
}

namespace {

// 0x6D1500 / 0x6D1A00: the angles times DAT_00DAD3BC while DAT_00DAD3B8 is set (an event
// modifier applying its tracks, eve::eventCueScale), else as given
f32 rotationScale() {
    const LyN::Events::EventCueScale& scale = LyN::Events::eventCueScale();
    return scale.applying ? scale.fraction : 1.0f;
}

// The block both rotate (0x48AD10 copies its +0x40 rotation): a child's local one in its
// father's space (+0xC's +0x10), else the object's (+0x74). [I] The engine's matrix keeps the
// axes with their scale, which these rotate: the same for an unscaled or uniformly scaled
// object (docs/deviations.md T140).
Gear::Mat4 rotationBlock(const GameObject& gameObject) {
    return gameObject.father ? gameObject.hierarchyLocal : gameObject.matrix;
}

// 0x62FA40(block, 1, 1), or 0x62F650 for a child's local block, the child then placed in its
// father's space
void rotationBlockSet(GameObject& gameObject, Gear::Mat4 block) {
    if (gameObject.father) {
        gameObject.hierarchyLocal = block;
        gameObject.hierarchyMatrixSet(LyN::Math::mul(block, gameObject.father->matrix));
    } else {
        gameObject.matrixSetM44(&block);
    }
}

}  // namespace

void OBJ_RotateLocal(OBJ* object, f32 x, f32 y, f32 z) {
    // 1135, 0x6D1A00: about the object's own X, then Y, then Z axis (its rows, 0x6D7D30,
    // 0x6D7E60, 0x6D7F90), each only when its angle isn't 0
    if (!object) return;
    const f32 scale = rotationScale();
    x *= scale;
    y *= scale;
    z *= scale;
    GameObject& gameObject = *GameObject::from(object);
    Gear::Mat4 block = rotationBlock(gameObject);
    auto turn = [&block](int fromAxis, int toAxis, f32 angle) {  // axis fromAxis toward axis toAxis
        const f32 cosine = LyN::CRuntime::libm_sse2_cosf(angle);
        const f32 sine = LyN::CRuntime::libm_sse2_sinf(angle);
        for (int row = 0; row < 3; ++row) {
            const f32 first = block.at(row, fromAxis);
            const f32 second = block.at(row, toAxis);
            block.at(row, fromAxis) = first * cosine + second * sine;
            block.at(row, toAxis) = second * cosine - first * sine;
        }
    };

    if (x != 0.0f) turn(1, 2, x);  // 0x6D7D30
    if (y != 0.0f) turn(2, 0, y);  // 0x6D7E60: Z toward X
    if (z != 0.0f) turn(0, 1, z);  // 0x6D7F90
    rotationBlockSet(gameObject, block);
}

void OBJ_RotateGlobal(OBJ* object, f32 x, f32 y, f32 z) {
    // 1131, 0x6D1500: each axis's components about the space's X, then Y, then Z axis
    // (0x6D79A0, 0x6D7AD0, 0x6D7C00), each only when its angle isn't 0
    if (!object) return;
    const f32 scale = rotationScale();
    x *= scale;
    y *= scale;
    z *= scale;
    GameObject& gameObject = *GameObject::from(object);
    Gear::Mat4 block = rotationBlock(gameObject);
    auto turn = [&block](int fromComponent, int toComponent, f32 angle) {  // component fromComponent toward toComponent
        const f32 cosine = LyN::CRuntime::libm_sse2_cosf(angle);
        const f32 sine = LyN::CRuntime::libm_sse2_sinf(angle);
        for (int axis = 0; axis < 3; ++axis) {
            const f32 first = block.at(fromComponent, axis);
            const f32 second = block.at(toComponent, axis);
            block.at(fromComponent, axis) = first * cosine - second * sine;
            block.at(toComponent, axis) = first * sine + second * cosine;
        }
    };

    if (x != 0.0f) turn(1, 2, x);  // 0x6D79A0
    if (y != 0.0f) turn(2, 0, y);  // 0x6D7AD0: z toward x
    if (z != 0.0f) turn(0, 1, z);  // 0x6D7C00
    rotationBlockSet(gameObject, block);
}

i64 OBJ_ApplyRankGet(OBJ* object) { return object ? GameObject::from(object)->applyRank : 0; }

void OBJ_ApplyRankSet(OBJ* object, i64 rank) {
    // (0x6CC9B0 also moves the object in the world's rank lists; the object pass sorts by rank)
    if (object) GameObject::from(object)->applyRank = u8(rank);
}

i64 OBJ_CustomBitsGet(OBJ* object) { return object ? i64(GameObject::from(object)->customBits) : 0; }

void OBJ_CustomBitsSet(OBJ* object, i64 set, i64 clear) {
    // 0x6CDBA0: +0x20 |= set, then &= ~clear
    if (!object) return;
    u32& bits = GameObject::from(object)->customBits;
    bits |= u32(set);
    bits &= ~u32(clear);
}

i64 OBJ_IsRender(OBJ* object) {
    return object && (GameObject::from(object)->control & GameObject::kControlRendered) ? 1 : 0;
}

void OBJ_OldPosGet(OBJ* object, Gear::Vec3* out) {
    // 0x6CFFB0: the old transform (0x633B20) +0x80. [I] The engine's old transform is its DYN's
    // (OBJ_PosSetCut); without one, or before the first frame's end, the position.
    if (!object) return;
    GameObject& gameObject = *GameObject::from(object);
    if (auto* dynamics = static_cast<LyN::Dynamics::Modifier*>(gameObject.modifier(LyN::Dynamics::kComponent, 0)))
        if (dynamics->dyn.oldPosition(*out)) return;
    *out = gameObject.posGet();
}

i64 MDF_GetType(MDF* modifier) {
    const Modifier* modifierObject = Modifier::from(modifier);
    return modifierObject ? i64(modifierObject->type()) : 0;
}

i64 MDF_IDGet(MDF* modifier) {
    // 0x7534A0: movzx +0x14, cdq. [I] A file without an ID (−1 here) reads 0xFFFF as the exe's
    // u16 would; 0 for a null modifier.
    const Modifier* modifierObject = Modifier::from(modifier);
    return modifierObject ? i64(u16(modifierObject->id())) : 0;
}

i64 OBJ_MdfCountGet(OBJ* object) { return object ? i64(GameObject::from(object)->modifiers().size()) : 0; }

MDF* OBJ_MdfByRankGet(OBJ* object, i64 rank) {
    if (!object) return nullptr;
    const auto& list = GameObject::from(object)->modifiers();
    return rank >= 0 && size_t(rank) < list.size() ? list[size_t(rank)]->handle() : nullptr;
}

void MDF_ControlApplySet(MDF* modifier, i64 apply) {
    // 0x752A30: the modifier's flag 2 set or cleared (a COB's is the one the DYN tests,
    // CollisionObject/CollisionModifier.h); on a change while its object applies (+0x14 & 0x400), its vt+0x9C with the
    // new state (a zone's body leaves or enters the Zde world, Zones/ZoneModifier.h; nothing for the
    // others). [I] The modifier's own +0xC bit 0x40, the other condition, isn't modelled
    Modifier* modifierObject = Modifier::from(modifier);
    if (!modifierObject) return;
    const bool before = modifierObject->applied();
    modifierObject->appliedSet(apply != 0);
    if (before != modifierObject->applied() && modifierObject->owner() &&
        (modifierObject->owner()->control & GameObject::kControlApplied))
        modifierObject->applyChanged(modifierObject->applied(), false);
}

void MDF_ControlRenderSet(MDF* modifier, i64 render) {
    // 0x752BE0: the modifier's flag 8 set or cleared; on a change, while its object renders (+0x14 &
    // 0x40), its vt+0xA0 (a visual's item registered or taken out)
    Modifier* modifierObject = Modifier::from(modifier);
    if (!modifierObject) return;
    const bool before = modifierObject->rendered();
    modifierObject->renderedSet(render != 0);
    const GameObject* owner = modifierObject->owner();
    if (before != modifierObject->rendered() && owner && (owner->control & GameObject::kControlRendered))
        modifierObject->renderChanged(modifierObject->rendered());
}

i64 MDF_IsApply(MDF* modifier) {
    const Modifier* modifierObject = Modifier::from(modifier);
    return modifierObject && modifierObject->applied() ? 1 : 0;
}

i64 OBJ_IsApply(OBJ* object) {
    return object && (GameObject::from(object)->control & GameObject::kControlApplied) ? 1 : 0;
}

i64 OBJ_IsDuplicated(OBJ* object) { return object && GameObject::from(object)->duplicated ? 1 : 0; }

i64 OBJ_IsDying(OBJ* object) { return object && GameObject::from(object)->destroyed ? 1 : 0; }

void OBJ_PosGet(OBJ* object, Gear::Vec3* out) {
    // [I] The engine's matrix is always up to date (T26 (3))
    if (!object || !out) return;
    *out = object->posGet();
}

void OBJ_ControlOldPosSet(OBJ* object, i64 on) {
    // 0x6CD5D0: run-time control bit 0x100 set (0x62E600(1)) or cleared (0x62E600(0)) when it
    // changes. [I] 0x62E600 (the old transform block made or freed) isn't traced: every object here
    // keeps an old transform (its DYN's, Dynamics/Dyn.h), so only the bit follows.
    if (!object) return;
    GameObject& gameObject = *GameObject::from(object);
    gameObject.control =
        on != 0 ? (gameObject.control | kControlOldTransformBit) : (gameObject.control & ~kControlOldTransformBit);
}

void OBJ_ControlSet(OBJ* object, i64 set, i64 clear) {
    if (object) GameObject::from(object)->controlSet(u32(set), u32(clear));
}

OBJRef* OBJ_ObjRefGet(OBJ* object) { return object ? GameObject::from(object)->ref() : nullptr; }

void OBJ_MdfMergeById(OBJ* object, OBJ* from, i64 type, i64 id) {
    if (object) GameObject::from(object)->mdfMerge(from, i32(type), i32(id));
}

void OBJ_DestroyRequest(OBJ* object) {
    // 0x6CDCF0(object, 1), once (not with +0x18 & 2): its apply off (control 0x8, 0x632BA0), its
    // render off (0x63E620(0, 0x20)), its modifiers' callbacks of 0xCFFFF (0x630940) and control
    // 0x1000000, so that its deletion runs those of 0xEFFFF too. Only a copy is destroyed (0x632A60
    // when +0x18 & 0x10000200 is 0x10000000: OBJ_Duplicate's flag, not a table's shape object);
    // the world drops it at the next flush (wor::Objects::destroy). Another object (a level's or a
    // kit's) stays, switched off, until OBJ_Resurrect or the world's reinit (0x632250) switches it
    // on again: the cinematics' 0x19D2FFFF / 0x1BEFFFFF pairs on CinePj_Survivor. SLib's event
    // broadcast comes first (0xE, DAT_00D9CCAC vt+0x2C).
    if (!object) return;
    GameObject* gameObject = GameObject::from(object);
    if (gameObject->destroyed) return;
    gameObject->world().soundObjectEvent(kSoundEventObjectDestroyed, *gameObject);
    if (gameObject->control & GameObject::kControlApply) gameObject->controlApplySet(false);
    gameObject->controlRenderSet(false);
    for (const auto& modifier : gameObject->modifiers()) modifier->callbacksRun(ai::kCallbackDestroyRequest);
    gameObject->control |= GameObject::kControlDestroyRequested;
    if (gameObject->duplicated && !(gameObject->flags & GameObject::kFlagTableShape))
        gameObject->world().destroy(*gameObject);
    else
        gameObject->destroyRequestedOff = true;
}

i64 OBJ_RenderRankGet(OBJ* object) { return object ? GameObject::from(object)->renderRank : 0; }

void OBJ_RenderRankSet(OBJ* object, i64 rank) {
    // (0x6D0DF0 also moves the object in the world's render lists, 0x610740 / 0x610930: not modelled)
    if (object) GameObject::from(object)->renderRank = u8(rank);
}

void OBJ_PosInitGet(OBJ* object, Gear::Vec3* out) {
    if (!object || !out) return;
    const Gear::Mat4& initial = GameObject::from(object)->initTransform();
    *out = {initial.at(0, 3), initial.at(1, 3), initial.at(2, 3)};
}

void OBJ_SightInitGet(OBJ* object, Gear::Vec3* out) {
    // (+0x50: the rotation's row 1; [I] the matrix's Y axis, as OBJ::sightGet)
    if (!object || !out) return;
    const Gear::Mat4& initial = GameObject::from(object)->initTransform();
    *out = {initial.at(0, 1), initial.at(1, 1), initial.at(2, 1)};
}

void OBJ_SightGet(OBJ* object, Gear::Vec3* out) {
    // [I] The matrix's Y axis (T26 (3)); the engine's matrix is always up to date
    if (!object || !out) return;
    *out = object->sightGet();
}

void OBJ_BankingInitGet(OBJ* object, Gear::Vec3* out) {
    if (!object || !out) return;
    const Gear::Mat4& initial = GameObject::from(object)->initTransform();
    *out = {initial.at(0, 2), initial.at(1, 2), initial.at(2, 2)};
}

OBJ* OBJ_Duplicate(OBJ* model) { return model ? GameObject::from(model)->duplicate() : nullptr; }

OBJ* OBJ_DuplicatePosSet(OBJ* model, const Gear::Vec3* position) {
    // 0x6CE340: the model's transform block copied (0x48F550) with its translation set to the
    // position, the copy made with that block (0x633320(1, block, 1)) and initialised (0x632560)
    if (!model || !position) return nullptr;
    Gear::Mat4 block = GameObject::from(model)->matrix;
    block.at(0, 3) = position->x;
    block.at(1, 3) = position->y;
    block.at(2, 3) = position->z;

    return GameObject::from(model)->duplicate(&block);
}

void OBJ_BVCenterGet(OBJ* object, Gear::Vec3* out) {
    if (!out) return;
    *out = {};
    if (!object) return;
    const GameObject* gameObject = GameObject::from(object);
    if (gameObject->volume) *out = gameObject->volume->center;
}

void OBJ_BVMaxGet(OBJ* object, Gear::Vec3* out) {
    if (!out) return;
    *out = {};
    if (!object) return;
    const GameObject* gameObject = GameObject::from(object);
    Gear::Vec3 lowCorner{};
    Gear::Vec3 highCorner{};

    if (gameObject->volume) {
        gameObject->volume->box(lowCorner, highCorner);
        *out = highCorner;
    }
}

void OBJ_BVMinGet(OBJ* object, Gear::Vec3* out) {
    if (!out) return;
    *out = {};
    if (!object) return;
    const GameObject* gameObject = GameObject::from(object);
    Gear::Vec3 lowCorner{};
    Gear::Vec3 highCorner{};

    if (gameObject->volume) {
        gameObject->volume->box(lowCorner, highCorner);
        *out = lowCorner;
    }
}

i64 OBJ_BVView3Dto2DRect(OBJ* object, i64 viewport, Gear::Vec3* min, Gear::Vec3* max) {
    // 0x6CCF80
    if (!object || !min || !max) return 0;
    const GameObject* gameObject = GameObject::from(object);
    Gear::Vec3 lowCorner{-kDefaultBoxHalfExtent, -kDefaultBoxHalfExtent, -kDefaultBoxHalfExtent};
    Gear::Vec3 highCorner{kDefaultBoxHalfExtent, kDefaultBoxHalfExtent, kDefaultBoxHalfExtent};

    if (gameObject->volume) gameObject->volume->box(lowCorner, highCorner);

    return LyN::Camera::View3Dto2DRect(viewport, lowCorner, highCorner, gameObject->matrix, min, max) ? 1 : 0;
}

void OBJ_BankingSet(OBJ* object, const Gear::Vec3* banking, const Gear::Vec3* sight) {
    // 0x6CD210: 0xB63390(block, banking, sight), then 0x62FA40(block, 1, 1): the rotation set, the
    // position kept, a matrix change (0x62F3F0)
#pragma clang fp contract(off)
    if (!object || !banking || !sight) return;
    auto unit = [](Gear::Vec3 vector) {  // 0x498B70 (a zero vector stays zero)
        const f32 length = std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
        if (length == 0.0f) return Gear::Vec3{};
        const f32 inverseLength = 1.0f / length;
        return Gear::Vec3{vector.x * inverseLength, inverseLength * vector.y, vector.z * inverseLength};
    };

    auto cross = [](Gear::Vec3 lhs, Gear::Vec3 rhs) {  // 0x498B10: lhs × rhs
        return Gear::Vec3{lhs.y * rhs.z - rhs.y * lhs.z, rhs.x * lhs.z - lhs.x * rhs.z, rhs.y * lhs.x - lhs.y * rhs.x};
    };

    // 0xB63390: Y the sight, Z the banking, both normalised; X = Y × Z (Y.x + 1 first when that's
    // within 1e-7 of zero, 0x498CB0), normalised (0x498C00); then Y = Z × X
    Gear::Vec3 yAxis = unit(*sight);
    const Gear::Vec3 zAxis = unit(*banking);
    Gear::Vec3 xAxis = cross(yAxis, zAxis);

    if (std::fabs(xAxis.x) <= 1e-7f && std::fabs(xAxis.y) <= 1e-7f && std::fabs(xAxis.z) <= 1e-7f) {
        yAxis.x = yAxis.x + 1.0f;
        xAxis = cross(yAxis, zAxis);
    }

    xAxis = unit(xAxis);
    yAxis = cross(zAxis, xAxis);
    const Gear::Vec3 axes[3] = {xAxis, yAxis, zAxis};
    GameObject::from(object)->rotationSet(axes);
}

void OBJ_ScaleSet(OBJ* object, f32 x, f32 y, f32 z) {
    // 1145: the script's 0x6D2900 pops the three floats for 0x6D2AC0 (GameObject::scaleSet)
    if (object) GameObject::from(object)->scaleSet({x, y, z});
}

OBJ* OBJ_OwnerGet(OBJ* object) {
    // 0x6D0480: a table link's owner (+0x58[0]), else none
    if (!object) return nullptr;
    const GameObject* gameObject = GameObject::from(object);
    return gameObject->tableLink ? gameObject->tableLink->owner : nullptr;
}

MDF* OBJ_MDFGet(OBJ* object, i64 type, i64 index) {
    Modifier* found =
        object && index >= 0 ? GameObject::from(object)->modifier(u32(u16(type)), size_t(index)) : nullptr;
    return found ? found->handle() : nullptr;
}

MDF* OBJ_MDFGetByID(OBJ* object, i64 type, i64 id) {
    // 0x633930 compares the class (u16) and the header's ID (a short) of each modifier in list order
    Modifier* found = object ? GameObject::from(object)->modifierById(u32(u16(type)), i32(u16(id))) : nullptr;
    return found ? found->handle() : nullptr;
}

i64 OBJ_MdfCountGetByType(OBJ* object, i64 type) {
    return object ? i64(GameObject::from(object)->modifierCount(u32(u16(type)))) : 0;
}

void OBJ_VecLocalToGlobal(OBJ* object, const Gear::Vec3* vector, Gear::Vec3* out) {
    // 0x6D3CA0: the matrix brought up to date first when its flag 0x8000000 is set (0x62F340, [I]
    // this object's matrix is always current), then 0x479230 on it: the vector through the
    // rotation rows, scale included, without the translation
    if (!object) return;
    const f32* matrix = GameObject::from(object)->matrix.m;
    const Gear::Vec3 point = *vector;
    *out = {matrix[4] * point.y + point.x * matrix[0] + matrix[8] * point.z,
            matrix[1] * point.x + matrix[5] * point.y + matrix[9] * point.z,
            matrix[2] * point.x + matrix[6] * point.y + matrix[10] * point.z};
}

void OBJ_VecGlobalToLocal(OBJ* object, const Gear::Vec3* vector, Gear::Vec3* out) {
    // 0x6D3AB0: the matrix brought up to date first (0x62F340, as above), then its inverse as a
    // rigid one (0x478360: the rotation transposed) and 0x479230 on it: the vector through the
    // rotation's columns, without the translation (scale ignored)
#pragma clang fp contract(off)  // (the exe's SSE products and sums, each rounded)
    if (!object) return;
    const f32* matrix = GameObject::from(object)->matrix.m;
    const Gear::Vec3 point = *vector;
    *out = {matrix[1] * point.y + point.x * matrix[0] + matrix[2] * point.z,
            matrix[4] * point.x + matrix[5] * point.y + matrix[6] * point.z,
            matrix[8] * point.x + matrix[9] * point.y + matrix[10] * point.z};
}

OBJ* MDF_OwnerGet(MDF* modifier) {
    const Modifier* modifierObject = Modifier::from(modifier);
    return modifierObject ? modifierObject->owner() : nullptr;
}

void OBJ_PosSetCut(OBJ* object, const Gear::Vec3* position) {
    // 0x6D0730: the object's matrix with the position, set through 0x62F880(m, 1, 1) (the chain of
    // OBJ_PosSet / matrixSetM44: a child keeps its place in its father's space, 0x62EC80, the
    // change is queued for the flush and the object's children are placed), the old transform set
    // to the new one (0x62FA10), and the object's DYN (0x633D90(0x15, -1): its first component of class
    // 0x15) given flag 8 (SkipRest: BasicApply 0x7BEC80 then skips its resting and tiny-move shortcuts;
    // nothing in BasicApply clears it and the DLL's two DYN_FlagsSet calls set 0x40 and 0x200, so an
    // object that was placed once keeps it). Here the DYN's cut() stands for the old transform (the DYN
    // keeps it). Until 2026-11-11 the translation was
    // written into the matrix alone: a child's local stayed where it was and the next object pass
    // put the child back at it, so a parked puppet of the player's (the third person's, which the
    // backpack and every loot bring out) that had last been a rider of the Ravens Flat lift's car
    // came out of the swap in the car, wherever the player was (docs/gameplay/loot.md 9; check_lift_puppets.py).
    if (!object) return;
    GameObject& gameObject = *GameObject::from(object);
    gameObject.posSet(position);
    if (auto* dynamics = static_cast<LyN::Dynamics::Modifier*>(gameObject.modifier(LyN::Dynamics::kComponent, 0))) {
        dynamics->dyn.cut();

        // The flag is OFF by default until a retail timing of a straight walk settles it (OT-1195):
        // with it the player's 3.0 m/s keyboard walk covers 3.31 m/s (about 10% faster than the
        // retail feel the user has verified in play); ZD_CUT_SKIP_REST=1 sets it as the trace says
        // (docs/engine.md, docs/open-traces/a-physics-world.md)
        static const bool flagOn = Gear::switchGet("ZD_CUT_SKIP_REST") != nullptr;
        if (flagOn) dynamics->dyn.flagsSet(LyN::Dynamics::flag::SkipRest, 0);
    }
}

namespace {

// __allshl(index, 16) | param
u64 parameterKey(i64 param, i64 index) { return u64(param) | (u64(index) << kParameterIndexShift); }

}  // namespace

f32 MDF_Getf(MDF* modifier, i64 param, i64 index) {
    const Modifier* modifierObject = Modifier::from(modifier);
    return modifierObject ? modifierObject->getf(parameterKey(param, index)) : 0.0f;
}

void MDF_Setf(MDF* modifier, i64 param, i64 index, f32 value) {
    if (Modifier* modifierObject = Modifier::from(modifier)) modifierObject->setf(parameterKey(param, index), value);
}

void MDF_Seti(MDF* modifier, i64 param, i64 index, i64 value) {
    if (Modifier* modifierObject = Modifier::from(modifier)) modifierObject->seti(parameterKey(param, index), value);
}

void MDF_Setv(MDF* modifier, i64 param, i64 index, const Gear::Vec3* value) {
    if (Modifier* modifierObject = Modifier::from(modifier); modifierObject && value)
        modifierObject->setv(parameterKey(param, index), *value);
}

i64 MDF_Geti(MDF* modifier, i64 param, i64 index) {
    const Modifier* modifierObject = Modifier::from(modifier);
    return modifierObject ? modifierObject->geti(parameterKey(param, index)) : 0;
}

namespace {

using LyN::Script::Evaluator;
using LyN::Script::NativeResult;
using Vector = std::array<f32, 3>;

Gear::Vec3 vec3(const Vector& vector) { return {vector[0], vector[1], vector[2]}; }

// The SCR's object natives act on the object ultraobj selected (+0x24008), which each sets back
// to the frame's own (+0x2400C): an object word (a shipped key or the world's token, T108)
GameObject* selectedObject(Evaluator& evaluator, LyN::Script::Environment& environment) {
    return environment.object(evaluator.takeObject());
}

// The SCR's modifier natives act on the modifier ultramdf selected (+0x24010), which each sets
// back to the frame's "me" (+0x24014): its handle, 0 for none. False for a handle whose modifier
// is gone.
bool selectedModifier(Evaluator& evaluator, LyN::Script::Environment& environment, Modifier*& out) {
    const u32 handle = evaluator.takeModifier();
    out = environment.modifier(handle);
    return !handle || out;
}

}  // namespace

namespace {

// The rotations: OBJ_RotateGlobalZ, OBJ_RotateLocal and its X / Y / Z forms
void registerRotationNatives(LyN::Script::Registry& registry) {
    registry.add(kScrObjRotateGlobalZ, [](Evaluator& evaluator) {  // 0x6D1430 -> 0x6D14C0: OBJ_RotateGlobalZ, 0x6D1500
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR object rotation has no world host");
        const f32 angle = evaluator.popFloat();
        GameObject* target = selectedObject(evaluator, *environment);
        if (!target) return NativeResult::stop("SCR rotated object is unresolved");
        OBJ_RotateGlobal(target, 0.0f, 0.0f, angle);

        return NativeResult{};
    });

    // OBJ_RotateLocalX / Z (0x6D1790 / 0x6D1930 -> 0x6D1820 / 0x6D19C0 -> 0x6D1A00)
    for (const u32 word : {kScrObjRotateLocalX, kScrObjRotateLocalZ}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR object rotation has no world host");
            const f32 angle = evaluator.popFloat();
            GameObject* target = selectedObject(evaluator, *environment);
            if (!target) return NativeResult::stop("SCR rotated object is unresolved");
            if (word == kScrObjRotateLocalX)
                OBJ_RotateLocal(target, angle, 0.0f, 0.0f);
            else
                OBJ_RotateLocal(target, 0.0f, 0.0f, angle);

            return NativeResult{};
        });
    }

    // OBJ_RotateLocal (0x6D1670, x y z) and OBJ_RotateLocalY (0x6D1860 -> 0x6D18F0) -> 0x6D1A00;
    // the event cue's scale (DAT_00DAD3BC) is the native's
    for (const u32 word : {kScrObjRotateLocal, kScrObjRotateLocalY}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR object rotation has no world host");
            const f32 z = word == kScrObjRotateLocal ? evaluator.popFloat() : 0.0f;
            const f32 y = evaluator.popFloat();
            const f32 x = word == kScrObjRotateLocal ? evaluator.popFloat() : 0.0f;
            GameObject* target = selectedObject(evaluator, *environment);

            if (!target) return NativeResult::stop("SCR local rotation object is unresolved");
            OBJ_RotateLocal(target, x, y, z);
            return NativeResult{};
        });
    }
}

// OBJ_Rejoin, OBJ_RejoinAndOrient, OBJ_Dist, OBJ_Duplicate, OBJ_DuplicatePosSet
void registerRejoinDistanceDuplicateNatives(LyN::Script::Registry& registry) {
    // OBJ_Rejoin / OBJ_RejoinAndOrient (0x6D0B20 / 0x6D0BA0): 0x6D0C70 passes only the target's
    // translation to zd_OBJ_SetPosition, 0x6D0C20 its transform to 0x62F880
    for (const u32 word : {kScrObjRejoin, kScrObjRejoinAndOrient}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR object rejoin has no world host");
            const u32 sourceWord = evaluator.popWord();
            GameObject* destination = selectedObject(evaluator, *environment);
            GameObject* source = environment->object(sourceWord);

            if (!destination || !source) return NativeResult::stop("SCR object rejoin target is unresolved");
            if (word == kScrObjRejoinAndOrient) {
                destination->matrixSetM44(&source->matrix);
            } else {
                const Gear::Vec3 position = source->posGet();
                destination->posSet(&position);
            }

            return NativeResult{};
        });
    }

    registry.add(kScrObjDist, [](Evaluator& evaluator) {  // 0x6CDF10 -> 0x6CDFD0: OBJ_Dist
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR object distance has no world host");
        const u32 otherWord = evaluator.popWord();
        GameObject* selfObject = selectedObject(evaluator, *environment);
        GameObject* otherObject = environment->object(otherWord);

        if (!selfObject || !otherObject) return NativeResult::stop("SCR object distance target is unresolved");

        // the two translations subtracted, then 0x478EA0's squared length and its square root
        const Gear::Vec3 selfPosition = selfObject->posGet();
        const Gear::Vec3 otherPosition = otherObject->posGet();
        const f32 dx = selfPosition.x - otherPosition.x;
        const f32 dy = selfPosition.y - otherPosition.y;
        const f32 dz = selfPosition.z - otherPosition.z;

        evaluator.pushFloat(std::sqrt((dx * dx + dy * dy) + dz * dz));

        return NativeResult{};
    });

    // OBJ_Duplicate (0x6CE090 -> 0x6CE3F0) at the model's transform, OBJ_DuplicatePosSet
    // (0x6CE260 -> 0x6CE340) at a position: the copy's SCR word, a live-serial token (T108)
    for (const u32 word : {kScrObjDuplicate, kScrObjDuplicatePosSet}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR object duplication has no world host");
            std::optional<Vector> position;
            if (word == kScrObjDuplicatePosSet) position = evaluator.popVector();
            GameObject* source = selectedObject(evaluator, *environment);
            if (!source) return NativeResult::stop("SCR duplicate source is unresolved");
            OBJ* copy = nullptr;
            if (position) {
                const Gear::Vec3 at = vec3(*position);
                copy = OBJ_DuplicatePosSet(source, &at);
            } else {
                copy = OBJ_Duplicate(source);
            }

            const auto copyWord = copy ? environment->objectRef(copy->debugSerialGet()) : std::optional<u32>(0);
            if (!copyWord) return NativeResult::stop("SCR duplicate source is unresolved");
            evaluator.pushWord(*copyWord);
            return NativeResult{};
        });
    }
}

// OBJ_DestroyRequest and OBJ_Resurrect
void registerDestroyResurrectNatives(LyN::Script::Registry& registry) {
    registry.add(kScrObjDestroyRequest, [](Evaluator& evaluator) {  // 0x6CDDC0 -> 0x6CDCF0: OBJ_DestroyRequest
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR object destroy has no world host");
        const u32 selected = evaluator.takeObject();

        // 0x6CDCF0 does nothing for a null object.
        if (selected) {
            GameObject* target = environment->object(selected);
            if (!target) return NativeResult::stop("SCR destroyed object is unresolved");
            OBJ_DestroyRequest(target);
        }

        // 0x6CDDC0 returns status 3 when it destroyed the frame's own object (+0x2400C): every
        // procedure returns it (0x6F46C0) and the tick ends.
        return selected == evaluator.baseObject() ? NativeResult{NativeResult::kAborted, {}} : NativeResult{};
    });

    registry.add(kScrObjResurrect, [](Evaluator& evaluator) {  // 0x6D0EF0 -> 0x6D0F30: OBJ_Resurrect
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR object resurrect has no world host");
        GameObject* target = selectedObject(evaluator, *environment);
        if (!target) return NativeResult::stop("SCR resurrect object is unresolved");

        // control +0x14 bits 0x8 and 0x20 set, each refresh only when its bit was off
        if (!(target->control & GameObject::kControlApply)) target->controlApplySet(true);
        if (!(target->control & GameObject::kControlRender)) target->controlRenderSet(true);
        return NativeResult{};
    });
}

// The position, sight, horizon and banking: the reads and the sets
void registerTransformNatives(LyN::Script::Registry& registry) {
    // OBJ_PosGet (0x6D04B0 -> 0x6D0510), OBJ_PosInitGet (0x6D0560), OBJ_HorizonGet (0x6CEAF0: the
    // matrix's X), OBJ_SightGet (0x6D3070), OBJ_BankingGet (0x6CD010)
    for (const u32 word : {kScrObjPosGet, kScrObjPosInitGet, kScrObjHorizonGet, kScrObjSightGet, kScrObjBankingGet}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR object vector has no world host");
            GameObject* target = selectedObject(evaluator, *environment);
            if (!target) return NativeResult::stop("SCR object vector source is unresolved");
            Gear::Vec3 value{};
            switch (word) {
                case kScrObjPosGet:
                    OBJ_PosGet(target, &value);
                    break;
                case kScrObjPosInitGet:
                    OBJ_PosInitGet(target, &value);
                    break;
                case kScrObjSightGet:
                    OBJ_SightGet(target, &value);
                    break;
                case kScrObjBankingGet:
                    value = target->bankingGet();
                    break;
                default:  // OBJ_HorizonGet
                    value = {target->matrix.at(0, 0), target->matrix.at(1, 0), target->matrix.at(2, 0)};
            }

            evaluator.pushVector({value.x, value.y, value.z});
            return NativeResult{};
        });
    }

    // OBJ_PosSet (0x6D05F0 -> 0x6D0A50 -> 0x710F40) and OBJ_PosSetCut (0x6D06A0 -> 0x6D0730)
    for (const u32 word : {kScrObjPosSet, kScrObjPosSetCut}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR object position has no world host");
            const Gear::Vec3 position = vec3(evaluator.popVector());
            GameObject* target = selectedObject(evaluator, *environment);
            if (!target) return NativeResult::stop("SCR positioned object is unresolved");
            if (word == kScrObjPosSet)
                target->posSet(&position);
            else
                OBJ_PosSetCut(target, &position);

            return NativeResult{};
        });
    }

    // OBJ_HorizonSet (0x6CEBD0 -> 0x6CEC90 -> 0xB62F00) and OBJ_BankingSet (0x6CD150 -> 0x6CD210)
    for (const u32 word : {kScrObjHorizonSet, kScrObjBankingSet}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR object axes have no world host");
            const Gear::Vec3 second = vec3(evaluator.popVector());
            const Gear::Vec3 first = vec3(evaluator.popVector());
            GameObject* target = selectedObject(evaluator, *environment);

            if (!target) return NativeResult::stop("SCR object axes target is unresolved");
            if (word == kScrObjHorizonSet)
                target->xAxisBankingSet(&first, &second);
            else
                OBJ_BankingSet(target, &first, &second);

            return NativeResult{};
        });
    }

    registry.add(kScrObjSightSet, [](Evaluator& evaluator) {  // 0x6D31B0 -> 0x6D3270 -> 0xB63050: OBJ_SightSet
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR object sight has no world host");
        const Gear::Vec3 banking = vec3(evaluator.popVector());
        const Gear::Vec3 sight = vec3(evaluator.popVector());
        GameObject* target = selectedObject(evaluator, *environment);

        if (!target) return NativeResult::stop("SCR sight object is unresolved");
        target->sightBankingSet(&sight, &banking);
        return NativeResult{};
    });
}

// OBJ_MDFGet, the control word and the custom bits
void registerControlNatives(LyN::Script::Registry& registry) {
    registry.add(kScrObjMdfGet, [](Evaluator& evaluator) {  // 0x754610 -> 0x754850: OBJ_MDFGet(type, index)
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR OBJ_MDFGet has no world host");
        const i32 index = i32(evaluator.popWord());
        const u32 type = evaluator.popWord();
        GameObject* target = selectedObject(evaluator, *environment);

        // null when the object or the modifier is absent
        MDF* found = target ? OBJ_MDFGet(target, type, index) : nullptr;
        evaluator.pushWord(environment->handle(Modifier::from(found)));
        return NativeResult{};
    });

    // OBJ_ControlGet (0x6CD4B0: control +0x14) and OBJ_CustomBitsGet (0x6CD9A0 -> 0x6CDA30)
    for (const u32 word : {kScrObjControlGet, kScrObjCustomBitsGet}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR object getter has no world host");
            GameObject* target = selectedObject(evaluator, *environment);
            if (!target) return NativeResult::stop("SCR object getter is unresolved");
            evaluator.pushWord(word == kScrObjControlGet ? target->control : u32(OBJ_CustomBitsGet(target)));

            return NativeResult{};
        });
    }

    // OBJ_ControlApplySet (0x6CD3D0) and OBJ_ControlRenderSet (0x6CD620)
    for (const u32 word : {kScrObjControlApplySet, kScrObjControlRenderSet}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR object control has no world host");
            const bool on = evaluator.popWord() != 0;
            GameObject* target = selectedObject(evaluator, *environment);
            if (!target) return NativeResult::stop("SCR object control is unresolved");
            if (word == kScrObjControlApplySet)
                OBJ_ControlApplySet(target, on);
            else
                OBJ_ControlRenderSet(target, on);

            return NativeResult{};
        });
    }

    registry.add(kScrObjCustomBitsSet,
                 [](Evaluator& evaluator) {  // 0x6CDAE0 -> 0x6CDBA0: OBJ_CustomBitsSet(set, clear)
                     LyN::Script::Environment* environment = evaluator.environment();
                     if (!environment) return NativeResult::stop("SCR custom bits have no world host");
                     const u32 clear = evaluator.popWord();
                     const u32 set = evaluator.popWord();
                     GameObject* target = selectedObject(evaluator, *environment);

                     if (!target) return NativeResult::stop("SCR custom-bit setter is unresolved");
                     OBJ_CustomBitsSet(target, set, clear);

                     return NativeResult{};
                 });

    registry.add(kScrObjCustomBitsTest,
                 [](Evaluator& evaluator) {  // 0x6CDBE0 -> 0x6CDCB0: any of the custom bits asked
                     LyN::Script::Environment* environment = evaluator.environment();
                     if (!environment) return NativeResult::stop("SCR custom bits have no world host");
                     const u32 mask = evaluator.popWord();
                     GameObject* target = selectedObject(evaluator, *environment);
                     if (!target) return NativeResult::stop("SCR custom-bit test is unresolved");
                     evaluator.pushWord((u32(OBJ_CustomBitsGet(target)) & mask) != 0);

                     return NativeResult{};
                 });
}

// The MDF_* natives
void registerModifierNatives(LyN::Script::Registry& registry) {
    // MDF_ControlApplySet / MDF_ControlRenderSet (0x7527D0 / 0x752AE0): a null modifier is the
    // natives' no-op
    for (const u32 word : {kScrMdfControlApplySet, kScrMdfControlRenderSet}) {
        registry.add(word, [word](Evaluator& evaluator) {
            LyN::Script::Environment* environment = evaluator.environment();
            if (!environment) return NativeResult::stop("SCR MDF control has no world host");
            const bool on = evaluator.popWord() != 0;
            Modifier* selected = nullptr;
            if (!selectedModifier(evaluator, *environment, selected))
                return NativeResult::stop("SCR MDF control handle is unresolved");
            MDF* handle = selected ? selected->handle() : nullptr;
            if (word == kScrMdfControlApplySet)
                MDF_ControlApplySet(handle, on);
            else
                MDF_ControlRenderSet(handle, on);

            return NativeResult{};
        });
    }

    registry.add(kScrMdfSetf, [](Evaluator& evaluator) {  // 0x753F70 -> 0x7540F0: MDF_Setf(param, index, value)
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR MDF_Setf has no world host");
        const f32 value = evaluator.popFloat();
        const i32 index = i32(evaluator.popWord());
        const i32 param = i32(evaluator.popWord());
        Modifier* selected = nullptr;

        if (!selectedModifier(evaluator, *environment, selected))
            return NativeResult::stop("SCR MDF_Setf handle is unresolved");
        MDF_Setf(selected ? selected->handle() : nullptr, param, index, value);
        return NativeResult{};
    });

    registry.add(kScrMdfGeti, [](Evaluator& evaluator) {  // 0x753050 -> 0x7531D0: MDF_Geti(param, index)
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR MDF_Geti has no world host");
        const i32 index = i32(evaluator.popWord());
        const i32 param = i32(evaluator.popWord());
        const u32 handle = evaluator.takeModifier();
        Modifier* selected = environment->modifier(handle);

        if (handle && !selected) return NativeResult::stop("SCR MDF_Geti handle is unresolved");
        const i64 value = MDF_Geti(selected ? selected->handle() : nullptr, param, index);
        if (selected && selected->type() == LyN::Particles::kComponent &&
            (param == kParticleSubFxParamFirst || param == kParticleSubFxParamSecond ||
             param == kParticleSubFxParamThird)) {
            // 0x7ECAB0 returns a 32-bit sub-FX pointer: a token here, checked against the live
            // PAR modifier when PAR_SubFX_Seti takes it (T108)
            auto* emitter = reinterpret_cast<LyN::Particles::Emitter*>(static_cast<intptr_t>(value));
            evaluator.pushWord(environment->subFxToken(handle, emitter));

            return NativeResult{};
        }

        evaluator.pushWord(u32(value));
        return NativeResult{};
    });

    registry.add(kScrMdfSetv, [](Evaluator& evaluator) {  // 0x754470 -> 0x7545E0: MDF_Setv(param, index, vector)
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR MDF_Setv has no world host");
        const Gear::Vec3 value = vec3(evaluator.popVector());
        const i32 index = i32(evaluator.popWord());
        const i32 param = i32(evaluator.popWord());

        // 0x7545E0 calls its selected modifier's vt+0x84 without a check
        Modifier* selected = environment->modifier(evaluator.takeModifier());
        if (!selected || !selected->setv(u64(u32(param)) | (u64(u32(index)) << kParameterIndexShift), value))
            return NativeResult::stop("SCR MDF_Setv modifier has no mirrored vector setter");

        return NativeResult{};
    });

    registry.add(kScrMdfSeti, [](Evaluator& evaluator) {  // 0x754130 -> 0x7542A0: MDF_Seti(param, index, value)
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR MDF_Seti has no world host");
        const i32 value = i32(evaluator.popWord());
        const i32 index = i32(evaluator.popWord());
        const i32 param = i32(evaluator.popWord());
        Modifier* selected = nullptr;

        if (!selectedModifier(evaluator, *environment, selected))
            return NativeResult::stop("SCR MDF_Seti handle is unresolved");
        MDF_Seti(selected ? selected->handle() : nullptr, param, index, value);
        return NativeResult{};
    });
}

}  // namespace

void scrRegister(LyN::Script::Registry& registry) {
    registerRotationNatives(registry);
    registerRejoinDistanceDuplicateNatives(registry);
    registerDestroyResurrectNatives(registry);
    registerTransformNatives(registry);
    registerControlNatives(registry);
    registerModifierNatives(registry);
}

}  // namespace LyN::Objects
