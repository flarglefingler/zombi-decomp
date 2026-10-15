#include "obj/natives.h"

#include <cmath>

#include "abi/ai_engine_interface.h"
#include "cam/view.h"
#include "crt/libm.h"
#include "dyn/modifier.h"
#include "k3d/events.h"
#include "k3d/visual/visual_modifier.h"
#include "mth/matrix.h"
#include "obj/game_object.h"
#include "wor/objects.h"

namespace obj {

void OBJ_ControlApplySet(zd_OBJ* object, i64 apply) {
    if (object) GameObject::from(object)->zd_ControlApplySet(apply != 0);
}

void OBJ_ControlRenderSet(zd_OBJ* object, i64 render) {
    // 0x63E620(0, 0x20) or (0x20, 0): the object's vt+0x74 does the same
    if (object) GameObject::from(object)->zd_ControlRenderSet(render != 0);
}

void OBJ_HieSetFather(zd_OBJ* object, zd_OBJ* father) {
    // 1091, 0x6CEA60: the hierarchy made (zd_OBJ_CreateHierarchy) or the father changed (0x62F1D0:
    // the transform brought up to date, out of the old father's children, into the new one's,
    // 0x62EC80). [I] The child keeps its place: its local is its matrix in the father's space
    if (!object) return;
    GameObject& o = *GameObject::from(object);
    if (!father) {
        o.zd_FatherSet(nullptr);
        return;
    }
    GameObject& f = *GameObject::from(father);
    o.zd_FatherSet(&f);
    o.hierarchyLocal = mth::mul(o.matrix, mth::invertAffine(f.matrix));
}

zd_OBJ* OBJ_HieGetFather(zd_OBJ* object) {
    // 1088, 0x6CE960: the hierarchy's (+0xC) father (+8), null without one
    return object ? GameObject::from(object)->father : nullptr;
}

void OBJ_SetViewportVisibility(zd_OBJ* object, i64 v0, i64 v1) {
    // 2409, 0x6D2F10 -> 0x632B40
    if (object) GameObject::from(object)->viewportVisibilitySet(u32(v0), u32(v1));
}

void OBJ_HieResetFather(zd_OBJ* object) {
    // 1090, 0x6CE9C0: with a hierarchy, 0x62F1D0(0): out of its father's children, where it is
    if (object) GameObject::from(object)->zd_FatherSet(nullptr);
}

void OBJ_RejoinAndOrient(zd_OBJ* object, zd_OBJ* to) {
    // 1124, 0x6D0C20: `to`'s transform brought up to date (0x62F340 with its flag 0x8000000) and
    // set as the object's (0x62F880(block, 1, 1): a matrix change)
    if (!object || !to) return;
    const core::Mat4 m = GameObject::from(to)->matrix;
    GameObject::from(object)->zd_MatrixSetM44(&m);
}

namespace {

// 0x6D1500 / 0x6D1A00: the angles times DAT_00DAD3BC while DAT_00DAD3B8 is set (an event
// modifier applying its tracks, k3d::zd_eventCueScale), else as given
f32 rotationScale() {
    const k3d::zd_EventCueScale& scale = k3d::zd_eventCueScale();
    return scale.applying ? scale.fraction : 1.0f;
}

// The block both rotate (0x48AD10 copies its +0x40 rotation): a child's local one in its
// father's space (+0xC's +0x10), else the object's (+0x74). [I] The engine's matrix keeps the
// axes with their scale, which these rotate: the same for an unscaled or uniformly scaled
// object (docs/deviations.md T140).
core::Mat4 rotationBlock(const GameObject& o) { return o.father ? o.hierarchyLocal : o.matrix; }

// 0x62FA40(block, 1, 1), or 0x62F650 for a child's local block, the child then placed in its
// father's space
void rotationBlockSet(GameObject& o, core::Mat4 m) {
    if (o.father) {
        o.hierarchyLocal = m;
        m = mth::mul(m, o.father->matrix);
    }
    o.zd_MatrixSetM44(&m);
}

}  // namespace

void OBJ_RotateLocal(zd_OBJ* object, f32 x, f32 y, f32 z) {
    // 1135, 0x6D1A00: about the object's own X, then Y, then Z axis (its rows, 0x6D7D30,
    // 0x6D7E60, 0x6D7F90), each only when its angle isn't 0
    if (!object) return;
    const f32 scale = rotationScale();
    x *= scale;
    y *= scale;
    z *= scale;
    GameObject& o = *GameObject::from(object);
    core::Mat4 m = rotationBlock(o);
    auto turn = [&m](int a, int b, f32 angle) {  // axis a toward axis b
        const f32 c = crt::libm_sse2_cosf(angle), s = crt::libm_sse2_sinf(angle);
        for (int row = 0; row < 3; ++row) {
            const f32 first = m.at(row, a), second = m.at(row, b);
            m.at(row, a) = first * c + second * s;
            m.at(row, b) = second * c - first * s;
        }
    };
    if (x != 0.0f) turn(1, 2, x);   // 0x6D7D30
    if (y != 0.0f) turn(2, 0, y);   // 0x6D7E60: Z toward X
    if (z != 0.0f) turn(0, 1, z);   // 0x6D7F90
    rotationBlockSet(o, m);
}

void OBJ_RotateGlobal(zd_OBJ* object, f32 x, f32 y, f32 z) {
    // 1131, 0x6D1500: each axis's components about the space's X, then Y, then Z axis
    // (0x6D79A0, 0x6D7AD0, 0x6D7C00), each only when its angle isn't 0
    if (!object) return;
    const f32 scale = rotationScale();
    x *= scale;
    y *= scale;
    z *= scale;
    GameObject& o = *GameObject::from(object);
    core::Mat4 m = rotationBlock(o);
    auto turn = [&m](int a, int b, f32 angle) {  // component a toward component b
        const f32 c = crt::libm_sse2_cosf(angle), s = crt::libm_sse2_sinf(angle);
        for (int axis = 0; axis < 3; ++axis) {
            const f32 first = m.at(a, axis), second = m.at(b, axis);
            m.at(a, axis) = first * c - second * s;
            m.at(b, axis) = first * s + second * c;
        }
    };
    if (x != 0.0f) turn(1, 2, x);  // 0x6D79A0
    if (y != 0.0f) turn(2, 0, y);  // 0x6D7AD0: z toward x
    if (z != 0.0f) turn(0, 1, z);  // 0x6D7C00
    rotationBlockSet(o, m);
}

i64 OBJ_ApplyRankGet(zd_OBJ* object) { return object ? GameObject::from(object)->applyRank : 0; }

void OBJ_ApplyRankSet(zd_OBJ* object, i64 rank) {
    // (0x6CC9B0 also moves the object in the world's rank lists; the object pass sorts by rank)
    if (object) GameObject::from(object)->applyRank = u8(rank);
}

i64 OBJ_CustomBitsGet(zd_OBJ* object) { return object ? i64(GameObject::from(object)->customBits) : 0; }

void OBJ_CustomBitsSet(zd_OBJ* object, i64 set, i64 clear) {
    // 0x6CDBA0: +0x20 |= set, then &= ~clear
    if (!object) return;
    u32& bits = GameObject::from(object)->customBits;
    bits |= u32(set);
    bits &= ~u32(clear);
}

i64 OBJ_IsRender(zd_OBJ* object) {
    return object && (GameObject::from(object)->control & GameObject::kControlRendered) ? 1 : 0;
}

void OBJ_OldPosGet(zd_OBJ* object, core::Vec3* out) {
    // 0x6CFFB0: the old transform (0x633B20) +0x80. [I] The engine's old transform is its DYN's
    // (OBJ_PosSetCut); without one, or before the first frame's end, the position.
    if (!object) return;
    GameObject& o = *GameObject::from(object);
    if (auto* d = static_cast<dyn::Modifier*>(o.modifier(dyn::kComponent, 0)))
        if (d->dyn.oldPosition(*out)) return;
    *out = o.zd_PosGet();
}

i64 MDF_GetType(zd_MDF* modifier) {
    const Modifier* m = Modifier::from(modifier);
    return m ? i64(m->type()) : 0;
}

i64 MDF_IDGet(zd_MDF* modifier) {
    // 0x7534A0: movzx +0x14, cdq. [I] A file without an ID (−1 here) reads 0xFFFF as the exe's
    // u16 would; 0 for a null modifier.
    const Modifier* m = Modifier::from(modifier);
    return m ? i64(u16(m->id())) : 0;
}

i64 OBJ_MdfCountGet(zd_OBJ* object) { return object ? i64(GameObject::from(object)->modifiers().size()) : 0; }

zd_MDF* OBJ_MdfByRankGet(zd_OBJ* object, i64 rank) {
    if (!object) return nullptr;
    const auto& list = GameObject::from(object)->modifiers();
    return rank >= 0 && size_t(rank) < list.size() ? list[size_t(rank)]->handle() : nullptr;
}

void MDF_ControlApplySet(zd_MDF* modifier, i64 apply) {
    // 0x752A30: the modifier's flag 2 set or cleared (a COB's is the one the DYN tests,
    // cob/modifier.h); on a change while its object applies (+0x14 & 0x400), its vt+0x9C with the
    // new state (a zone's body leaves or enters the Zde world, zde/modifier.h; nothing for the
    // others). [I] The modifier's own +0xC bit 0x40, the other condition, isn't modelled
    Modifier* m = Modifier::from(modifier);
    if (!m) return;
    const bool before = m->applied();
    m->appliedSet(apply != 0);
    if (before != m->applied() && m->owner() && (m->owner()->control & GameObject::kControlApplied))
        m->zd_ApplyChanged(m->applied(), false);
}

void MDF_ControlRenderSet(zd_MDF* modifier, i64 render) {
    // 0x752BE0: the modifier's flag 8 set or cleared; on a change, while its object renders (+0x14 &
    // 0x40), its vt+0xA0 (a visual's item registered or taken out)
    Modifier* m = Modifier::from(modifier);
    if (!m) return;
    const bool before = m->rendered();
    m->renderedSet(render != 0);
    const GameObject* o = m->owner();
    if (before != m->rendered() && o && (o->control & GameObject::kControlRendered)) m->zd_RenderChanged(m->rendered());
}

i64 MDF_IsApply(zd_MDF* modifier) {
    const Modifier* m = Modifier::from(modifier);
    return m && m->applied() ? 1 : 0;
}

i64 OBJ_IsApply(zd_OBJ* object) {
    return object && (GameObject::from(object)->control & GameObject::kControlApplied) ? 1 : 0;
}

i64 OBJ_IsDuplicated(zd_OBJ* object) { return object && GameObject::from(object)->duplicated ? 1 : 0; }

i64 OBJ_IsDying(zd_OBJ* object) { return object && GameObject::from(object)->destroyed ? 1 : 0; }

void OBJ_PosGet(zd_OBJ* object, core::Vec3* out) {
    // [I] The engine's matrix is always up to date (T26 (3))
    if (!object || !out) return;
    *out = object->zd_PosGet();
}

void OBJ_ControlOldPosSet(zd_OBJ* object, i64 on) {
    // 0x6CD5D0: run-time control bit 0x100 set (0x62E600(1)) or cleared (0x62E600(0)) when it
    // changes. [I] 0x62E600 (the old transform block made or freed) isn't traced: every object here
    // keeps an old transform (its DYN's, dyn/dyn.h), so only the bit follows.
    if (!object) return;
    GameObject& o = *GameObject::from(object);
    o.control = on != 0 ? (o.control | 0x100u) : (o.control & ~0x100u);
}

void OBJ_ControlSet(zd_OBJ* object, i64 set, i64 clear) {
    if (object) GameObject::from(object)->zd_ControlSet(u32(set), u32(clear));
}

zd_OBJRef* OBJ_ObjRefGet(zd_OBJ* object) { return object ? GameObject::from(object)->ref() : nullptr; }

void OBJ_MdfMergeById(zd_OBJ* object, zd_OBJ* from, i64 type, i64 id) {
    if (object) GameObject::from(object)->zd_MdfMerge(from, i32(type), i32(id));
}

void OBJ_DestroyRequest(zd_OBJ* object) {
    // 0x6CDCF0(object, 1), once (not with +0x18 & 2): its apply off (control 0x8, 0x632BA0), its
    // render off (0x63E620(0, 0x20)), its modifiers' callbacks of 0xCFFFF (0x630940) and control
    // 0x1000000, so that its deletion runs those of 0xEFFFF too. Only a copy is destroyed (0x632A60
    // when +0x18 & 0x10000200 is 0x10000000: OBJ_Duplicate's flag, not a table's shape object);
    // the world drops it at the next flush (wor::Objects::destroy). Another object (a level's or a
    // kit's) stays, switched off, until OBJ_Resurrect or the world's reinit (0x632250) switches it
    // on again: the cinematics' 0x19D2FFFF / 0x1BEFFFFF pairs on CinePj_Survivor. [I] The event
    // broadcast first (0xE, DAT_00D9CCAC vt+0x2C) isn't mirrored.
    if (!object) return;
    GameObject* o = GameObject::from(object);
    if (o->destroyed) return;
    if (o->control & GameObject::kControlApply) o->zd_ControlApplySet(false);
    o->zd_ControlRenderSet(false);
    for (const auto& m : o->modifiers()) m->callbacksRun(ai::kCallbackDestroyRequest);
    o->control |= GameObject::kControlDestroyRequested;
    if (o->duplicated && !(o->flags & GameObject::kFlagTableShape)) o->world().destroy(*o);
    else o->zd_destroyRequestedOff = true;
}

i64 OBJ_RenderRankGet(zd_OBJ* object) { return object ? GameObject::from(object)->renderRank : 0; }

void OBJ_RenderRankSet(zd_OBJ* object, i64 rank) {
    // (0x6D0DF0 also moves the object in the world's render lists, 0x610740 / 0x610930: not modelled)
    if (object) GameObject::from(object)->renderRank = u8(rank);
}

void OBJ_PosInitGet(zd_OBJ* object, core::Vec3* out) {
    if (!object || !out) return;
    const core::Mat4& m = GameObject::from(object)->initTransform();
    *out = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
}

void OBJ_SightInitGet(zd_OBJ* object, core::Vec3* out) {
    // (+0x50: the rotation's row 1; [I] the matrix's Y axis, as zd_OBJ::zd_SightGet)
    if (!object || !out) return;
    const core::Mat4& m = GameObject::from(object)->initTransform();
    *out = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
}

void OBJ_SightGet(zd_OBJ* object, core::Vec3* out) {
    // [I] The matrix's Y axis (T26 (3)); the engine's matrix is always up to date
    if (!object || !out) return;
    *out = object->zd_SightGet();
}

void OBJ_BankingInitGet(zd_OBJ* object, core::Vec3* out) {
    if (!object || !out) return;
    const core::Mat4& m = GameObject::from(object)->initTransform();
    *out = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
}

zd_OBJ* OBJ_Duplicate(zd_OBJ* model) { return model ? GameObject::from(model)->duplicate() : nullptr; }

zd_OBJ* OBJ_DuplicatePosSet(zd_OBJ* model, const core::Vec3* position) {
    // 0x6CE340: the model's transform block copied (0x48F550) with its translation set to the
    // position, the copy made with that block (0x633320(1, block, 1)) and initialised (0x632560)
    if (!model || !position) return nullptr;
    core::Mat4 m = GameObject::from(model)->matrix;
    m.at(0, 3) = position->x;
    m.at(1, 3) = position->y;
    m.at(2, 3) = position->z;
    return GameObject::from(model)->duplicate(&m);
}

void OBJ_BVCenterGet(zd_OBJ* object, core::Vec3* out) {
    if (!out) return;
    *out = {};
    if (!object) return;
    const GameObject* o = GameObject::from(object);
    if (o->volume) *out = o->volume->center;
}

i64 OBJ_BVView3Dto2DRect(zd_OBJ* object, i64 viewport, core::Vec3* min, core::Vec3* max) {
    // 0x6CCF80
    if (!object || !min || !max) return 0;
    const GameObject* o = GameObject::from(object);
    core::Vec3 lo{-0.2f, -0.2f, -0.2f}, hi{0.2f, 0.2f, 0.2f};
    if (o->volume) o->volume->box(lo, hi);
    return cam::View3Dto2DRect(viewport, lo, hi, o->matrix, min, max) ? 1 : 0;
}

void OBJ_BankingSet(zd_OBJ* object, const core::Vec3* banking, const core::Vec3* sight) {
    // 0x6CD210: 0xB63390(block, banking, sight), then 0x62FA40(block, 1, 1): the rotation set, the
    // position kept, a matrix change (0x62F3F0)
#pragma clang fp contract(off)
    if (!object || !banking || !sight) return;
    auto unit = [](core::Vec3 v) {  // 0x498B70 (a zero vector stays zero)
        const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (l == 0.0f) return core::Vec3{};
        const f32 inv = 1.0f / l;
        return core::Vec3{v.x * inv, inv * v.y, v.z * inv};
    };
    auto cross = [](core::Vec3 a, core::Vec3 b) {  // 0x498B10: a × b
        return core::Vec3{a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
    };
    // 0xB63390: Y the sight, Z the banking, both normalised; X = Y × Z (Y.x + 1 first when that's
    // within 1e-7 of zero, 0x498CB0), normalised (0x498C00); then Y = Z × X
    core::Vec3 y = unit(*sight);
    const core::Vec3 z = unit(*banking);
    core::Vec3 x = cross(y, z);
    if (std::fabs(x.x) <= 1e-7f && std::fabs(x.y) <= 1e-7f && std::fabs(x.z) <= 1e-7f) {
        y.x = y.x + 1.0f;
        x = cross(y, z);
    }
    x = unit(x);
    y = cross(z, x);
    GameObject& o = *GameObject::from(object);
    core::Mat4 m = o.matrix;
    const core::Vec3 axes[3] = {x, y, z};
    for (int c = 0; c < 3; c++) {
        m.at(0, c) = axes[c].x;
        m.at(1, c) = axes[c].y;
        m.at(2, c) = axes[c].z;
    }
    o.zd_MatrixSetM44(&m);
}

zd_OBJ* OBJ_OwnerGet(zd_OBJ* object) {
    // 0x6D0480: a table link's owner (+0x58[0]), else none
    if (!object) return nullptr;
    const GameObject* o = GameObject::from(object);
    return o->zd_tableLink ? o->zd_tableLink->owner : nullptr;
}

zd_MDF* OBJ_MDFGet(zd_OBJ* object, i64 type, i64 index) {
    Modifier* m = object && index >= 0 ? GameObject::from(object)->modifier(u32(u16(type)), size_t(index)) : nullptr;
    return m ? m->handle() : nullptr;
}

zd_MDF* OBJ_MDFGetByID(zd_OBJ* object, i64 type, i64 id) {
    // 0x633930 compares the class (u16) and the header's ID (a short) of each modifier in list order
    Modifier* m = object ? GameObject::from(object)->modifierById(u32(u16(type)), i32(u16(id))) : nullptr;
    return m ? m->handle() : nullptr;
}

i64 OBJ_MdfCountGetByType(zd_OBJ* object, i64 type) {
    return object ? i64(GameObject::from(object)->modifierCount(u32(u16(type)))) : 0;
}

void OBJ_VecLocalToGlobal(zd_OBJ* object, const core::Vec3* v, core::Vec3* out) {
    // 0x6D3CA0: the matrix brought up to date first when its flag 0x8000000 is set (0x62F340, [I]
    // this object's matrix is always current), then 0x479230 on it: the vector through the
    // rotation rows, scale included, without the translation
    if (!object) return;
    const f32* m = GameObject::from(object)->matrix.m;
    const core::Vec3 p = *v;
    *out = {m[4] * p.y + p.x * m[0] + m[8] * p.z, m[1] * p.x + m[5] * p.y + m[9] * p.z,
            m[2] * p.x + m[6] * p.y + m[10] * p.z};
}

void OBJ_VecGlobalToLocal(zd_OBJ* object, const core::Vec3* v, core::Vec3* out) {
    // 0x6D3AB0: the matrix brought up to date first (0x62F340, as above), then its inverse as a
    // rigid one (0x478360: the rotation transposed) and 0x479230 on it: the vector through the
    // rotation's columns, without the translation (scale ignored)
#pragma clang fp contract(off)  // (the exe's SSE products and sums, each rounded)
    if (!object) return;
    const f32* m = GameObject::from(object)->matrix.m;
    const core::Vec3 p = *v;
    *out = {m[1] * p.y + p.x * m[0] + m[2] * p.z, m[4] * p.x + m[5] * p.y + m[6] * p.z,
            m[8] * p.x + m[9] * p.y + m[10] * p.z};
}

zd_OBJ* MDF_OwnerGet(zd_MDF* modifier) {
    const Modifier* m = Modifier::from(modifier);
    return m ? m->owner() : nullptr;
}

void OBJ_PosSetCut(zd_OBJ* object, const core::Vec3* position) {
    // 0x6D0730: the position set, the old transform set to the new one (0x62FA10), and the
    // object's DYN (0x633D90(0x15, -1)) given flag 8. Here the DYN's cut() stands for the old
    // transform (the DYN keeps it); flag 8 isn't set, as before the split [I: its effect on the
    // next apply isn't checked].
    if (!object) return;
    GameObject& o = *GameObject::from(object);
    o.matrix.at(0, 3) = position->x;
    o.matrix.at(1, 3) = position->y;
    o.matrix.at(2, 3) = position->z;
    if (auto* d = static_cast<dyn::Modifier*>(o.modifier(dyn::kComponent, 0))) d->dyn.cut();
}

namespace {
u64 parameterKey(i64 param, i64 index) { return u64(param) | (u64(index) << 16); }  // __allshl(index, 16) | param
}  // namespace

f32 MDF_Getf(zd_MDF* modifier, i64 param, i64 index) {
    const Modifier* m = Modifier::from(modifier);
    return m ? m->zd_Getf(parameterKey(param, index)) : 0.0f;
}

void MDF_Setf(zd_MDF* modifier, i64 param, i64 index, f32 value) {
    if (Modifier* m = Modifier::from(modifier)) m->zd_Setf(parameterKey(param, index), value);
}

void MDF_Seti(zd_MDF* modifier, i64 param, i64 index, i64 value) {
    if (Modifier* m = Modifier::from(modifier)) m->zd_Seti(parameterKey(param, index), value);
}

void MDF_Setv(zd_MDF* modifier, i64 param, i64 index, const core::Vec3* value) {
    if (Modifier* m = Modifier::from(modifier); m && value)
        m->zd_Setv(parameterKey(param, index), *value);
}

i64 MDF_Geti(zd_MDF* modifier, i64 param, i64 index) {
    const Modifier* m = Modifier::from(modifier);
    return m ? m->zd_Geti(parameterKey(param, index)) : 0;
}

}  // namespace obj
