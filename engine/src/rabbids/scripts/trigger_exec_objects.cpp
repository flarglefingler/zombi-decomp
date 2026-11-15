// sharedLib::TriggerExec's methods on objects (docs/gameplay/flow/scripts.md 2): apply and render,
// modifiers, custom bits, teleports, copies, sounds, the fade. Each body reads its parameters' struct
// from the trigger (the struct path, param[2] 0xA423B612, isn't taken: the view is always the
// trigger's); without parameters it returns 0.

#include <cmath>
#include <cstdio>

#include "rabbids/flow/flow_log.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_exec.h"
#include "rabbids/vfx/fade_params.h"
#include "rabbids/vfx/sfx_manager.h"

namespace sharedLib {

using namespace rabbids;

namespace {

core::Vec3 axis(const core::Mat4& m, int c) { return {m.at(0, c), m.at(1, c), m.at(2, c)}; }

}  // namespace

namespace exec {

i32 gaoControlFlagSet(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x100201C0 {m_objects, m_mode}: mode 0 apply 0 render 0, 1 apply 1 render 1, 2 apply 1 render 0,
    // 3 apply 0 render 1 (another: 0, 0); each object the world has: OBJ_ControlApplySet, then
    // OBJ_ControlRenderSet
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const i32 mode = v->i32Field("m_mode").value_or(0);
    bool apply = false, render = false;
    switch (mode) {
        case 1:
            apply = render = true;
            break;
        case 2:
            apply = true;
            break;
        case 3:
            render = true;
            break;
        default:
            break;
    }

    for (zd_OBJ* o : paramObjects(*v, "m_objects")) {
        if (!o) continue;
        g_AIFunctionTable->OBJ_ControlApplySet(o, apply ? 1 : 0);
        g_AIFunctionTable->OBJ_ControlRenderSet(o, render ? 1 : 0);
    }

    return 1;
}

namespace {
// 0x10020F40 / 0x10021040 {m_active, m_mdfType, m_mdfRank, m_object}: the object's modifier of that
// type and rank (OBJ_MDFGet, both as i16), its apply (or render) flag set to m_active; 1 when done
i32 mdfFlagSet(const reflx::zd_MethodParams* p, bool render) {
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    zd_OBJ* o = paramObject(*v, "m_object");
    if (!o) return 0;

    // (two-byte fields: read at their width)
    const i64 type = i16(v->u32Field("m_mdfType").value_or(0));
    const i64 rank = i16(v->u32Field("m_mdfRank").value_or(0));
    zd_MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, type, rank);

    if (!m) return 0;
    const i64 on = v->boolField("m_active").value_or(false) ? 1 : 0;
    if (render)
        g_AIFunctionTable->MDF_ControlRenderSet(m, on);
    else
        g_AIFunctionTable->MDF_ControlApplySet(m, on);

    return 1;
}
}  // namespace

i32 mdfActive(ai::Model*, const reflx::zd_MethodParams* p) { return mdfFlagSet(p, false); }   // 0x10020F40
i32 mdfVisible(ai::Model*, const reflx::zd_MethodParams* p) { return mdfFlagSet(p, true); }   // 0x10021040

i32 objMultipleCustomBitsSet(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10021520 {m_objects, m_bitTrue, m_bitFalse}: each object's custom bits |= m_bitTrue, &= ~m_bitFalse
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const i64 set = v->i32Field("m_bitTrue").value_or(0), clear = v->i32Field("m_bitFalse").value_or(0);
    for (zd_OBJ* o : paramObjects(*v, "m_objects"))
        if (o) g_AIFunctionTable->OBJ_CustomBitsSet(o, set, clear);

    return 1;
}

i32 teleport(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x100230B0 {m_target, m_dest, m_MaxSpeed}: m_target moved to m_dest's position (vt+0x1C), or with
    // m_MaxSpeed > 0 toward it by at most m_MaxSpeed × TIME's dt (0x10029BF0: the move scaled to that
    // length); 1, or 0 without parameters
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    zd_OBJ* target = paramObject(*v, "m_target");
    zd_OBJ* dest = paramObject(*v, "m_dest");
    if (target && dest) {
        core::Vec3 at = dest->zd_PosGet();
        const f32 maxSpeed = v->f32Field("m_MaxSpeed").value_or(0.0f);
        if (0.0f < maxSpeed) {
            const core::Vec3 from = target->zd_PosGet();
            core::Vec3 d = at - from;
            const f32 step = g_AIFunctionTable->TIME_GetDT() * maxSpeed;
            const f32 len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);

            if (step < len) {
                d = d * (step / len);
                at = from + d;
            }
        }

        target->zd_PosSet(&at);
    }

    return 1;
}

i32 teleportSight(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10023A60 {m_target, m_dest}: m_target at m_dest's position (vt+0x1C), then its axes from m_dest's
    // sight and banking (vt+0x30 with vt+0x2C, vt+0x34). [I] Both taken as there (the original reads them
    // unchecked)
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    zd_OBJ* target = paramObject(*v, "m_target");
    zd_OBJ* dest = paramObject(*v, "m_dest");
    if (!target || !dest) return 1;
    const core::Vec3 at = dest->zd_PosGet();
    target->zd_PosSet(&at);
    const core::Vec3 sight = dest->zd_SightGet(), banking = dest->zd_BankingGet();
    target->zd_SightBankingSet(&sight, &banking);

    return 1;
}

i32 teleporter(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10023BA0 {m_Destinations (two), m_WithOrientation, m_ZeroSpeed, m_MaxSpeed}: each of the first two
    // players with an actor (0x102DB610: state 0) to its destination, 1 cm up (DAT_1035C0E8 × 0.01), or
    // with m_MaxSpeed > 0 toward it by at most m_MaxSpeed × TIME's dt; its axes the destination's
    // (m_WithOrientation) or its own (their matrix, vt+0x3C), placed by its actor (0x1025C8C0 with
    // full, m_ZeroSpeed, look, cut)
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    PlayerManager* pm = PlayerManager::instance();
    zd_Player* player = pm ? pm->slot(0) : nullptr;
    if (!player || player->state != 0 || !player->actor) return 1;
    PlayableActor* actor = player->actor;
    const std::vector<zd_OBJ*> dests = paramObjects(*v, "m_Destinations");
    zd_OBJ* dest = dests.empty() ? nullptr : dests[0];

    if (!dest) return 1;  // ([I] the original reads a null destination unchecked)
    const core::Vec3 d0 = dest->zd_PosGet();
    core::Vec3 at{d0.x + 0.0f * 0.01f, d0.y + 0.0f * 0.01f, d0.z + 1.0f * 0.01f};
    const f32 maxSpeed = v->f32Field("m_MaxSpeed").value_or(0.0f);

    if (0.0f < maxSpeed) {
        const core::Vec3 from = actor->object->zd_PosGet();
        core::Vec3 d = at - from;
        const f32 step = g_AIFunctionTable->TIME_GetDT() * maxSpeed;
        const f32 len2 = d.x * d.x + d.y * d.y + d.z * d.z;

        if (step * step < len2) {
            const f32 len = std::sqrt(len2);
            const core::Vec3 n = len != 0.0f ? d * (1.0f / len) : core::Vec3{};
            at = from + n * step;
        }
    }

    core::Mat4 m;
    (v->boolField("m_WithOrientation").value_or(false) ? dest : actor->object)->zd_MatrixGetM44(&m);
    actor->placeAt(at, axis(m, 1), axis(m, 2), true, v->boolField("m_ZeroSpeed").value_or(false), true, true);
    return 1;
}

i32 duplicateObj(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001FA60 {m_dup, m_where, m_dupObj, m_offset, m_how, m_hierarchyWithWhere}: a copy of m_dup at
    // m_where's position plus m_offset in m_where's axes (vt+0x50), its axes from m_where's banking and
    // sight (vt+0x38), rendered and applied with m_how (else neither), a child of m_where with
    // m_hierarchyWithWhere; the copy kept as m_dupObj (the trigger's decoded struct, +0x78). Whether a
    // copy was made
    const reflx::View* v = methodParams(p);
    const ai::Trigger* t = ai::Trigger::from(p);
    if (!v || !t) return 0;
    zd_OBJ*& made = t->state<zd_OBJ*>([] { return static_cast<zd_OBJ*>(nullptr); });
    made = nullptr;
    zd_OBJ* where = paramObject(*v, "m_where");
    if (where) {
        const core::Vec3 off = v->vec3Field("m_offset").value_or(core::Vec3{});
        core::Mat4 m;
        where->zd_MatrixGetM44(&m);
        const core::Vec3 x = axis(m, 0), y = axis(m, 1), z = axis(m, 2), w = where->zd_PosGet();
        core::Vec3 at{x.x * off.x + y.x * off.y + z.x * off.z, x.y * off.x + y.y * off.y + z.y * off.z,
                      x.z * off.x + y.z * off.y + z.z * off.z};

        at = at + w;
        zd_OBJ* dup = paramObject(*v, "m_dup");
        made = dup ? g_AIFunctionTable->OBJ_DuplicatePosSet(dup, &at) : nullptr;
        if (made) {
            const core::Vec3 banking = where->zd_BankingGet(), sight = where->zd_SightGet();
            made->zd_BankingSightSet(&banking, &sight);  // vt+0x38
            const bool on = v->i32Field("m_how").value_or(0) != 0;
            g_AIFunctionTable->OBJ_ControlRenderSet(made, on ? 1 : 0);
            g_AIFunctionTable->OBJ_ControlApplySet(made, on ? 1 : 0);

            // (an int)
            if (v->i32Field("m_hierarchyWithWhere").value_or(0) != 0) g_AIFunctionTable->OBJ_HieSetFather(made, where);
        }
    }

    return made ? 1 : 0;
}

i32 playSnd(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // 0x1001BA60 -> 0x10021870: the SCR struct path reads {item, bankRank, ..., source,
    // position} at word offsets 0, 1, 10 and 11. The Trigger reflection path below uses the
    // same sound helper. Both return 0, including a missing source.
    if (const auto stock = methodStock(p); !stock.empty()) {
        auto* self = dynamic_cast<TriggerExec*>(instance);
        zd_OBJ* source = stockObject(stock, 0x28);
        if (!self || !source) return 0;
        self->sounds().init(source);
        self->soundList() = zd_SoundInstanceList{{-1}, -1};
        zd_OBJ* position = stockObject(stock, 0x2c);
        self->sounds().play(self->soundList(), i32(stockWord(stock, 0)), position ? position : source,
                            i32(stockWord(stock, 4)), false, 0xFFFFFFFF, -1, -1, 0);

        return 0;
    }

    // 0x10021870 {m_objSnd, m_objPositionSnd, m_indice, m_sndbnk_id}: the instance's sound helper (+0x70)
    // on m_objSnd (0x10039B30), its list (+0x7C) untracked (0x10039B10), item m_indice of the kit of rank
    // m_sndbnk_id played following m_objPositionSnd (else m_objSnd) (0x10039F00(list, item, owner, rank,
    // 0, 0xFFFFFFFF, -1, -1, 0)); always 0
    auto* self = dynamic_cast<TriggerExec*>(instance);
    const reflx::View* v = methodParams(p);
    if (!self || !v) return 0;
    zd_OBJ* snd = paramObject(*v, "m_objSnd");
    if (!snd) return 0;
    self->sounds().init(snd);
    self->soundList() = zd_SoundInstanceList{{-1}, -1};
    zd_OBJ* owner = paramObject(*v, "m_objPositionSnd");
    if (!owner) owner = snd;
    self->sounds().play(self->soundList(), v->i32Field("m_indice").value_or(0), owner,
                        v->i32Field("m_sndbnk_id").value_or(0), false, 0xFFFFFFFF, -1, -1, 0);

    return 0;
}

i32 startFade(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10022C70: the trigger's rabbids::FadeParams (from the SCR stock, 0xA423B612: its word 0 the way,
    // +0x14 the duration, word 1 the colour), to the SFX manager's fade (the AI manager's +0x4C,
    // 0x1028E960); 1. (The tools' flow log notes it.)
    FadeParams f;
    if (const auto stock = methodStock(p); !stock.empty()) {
        f.way = i32(stockWord(stock, 0));
        f.duration = stockFloat(stock, 0x14);
        f.color = i32(stockWord(stock, 4));
        f.smx = -1;  // [I] +0xC isn't written on this path (the stack's): none taken (T166)
    } else if (const reflx::View* v = methodParams(p)) {
        f = FadeParams::read(*v);
    } else {
        return 0;
    }

    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "fade way %d duration %.2f colour %d sound %d", f.way, f.duration, f.color,
                  f.smx);
    zd_FlowLogAdd(e);
    if (SFXManager* sfx = SFXManager::instance()) sfx->fade(f);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib
