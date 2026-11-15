#include "rabbids/weapons/weapon_puppet.h"

#include "rabbids/interfaces.h"

namespace rabbids {

void Weapon_Puppet::controlSet(bool apply, bool render) {
    // 0x1005CDA0: the linked effects stay active if either control is on.
    Puppet::controlSet(apply, render);
    if (other_) other_->controlSet(apply, render);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const int on = apply || render;
    for (const zd_IdleEffect& link : idleEffects_) {
        zd_OBJ* effect = link.instance ? ai.SCR_ObjRefResolve(link.instance) : nullptr;
        if (!effect) continue;
        ai.OBJ_ControlRenderSet(effect, on);
        ai.OBJ_ControlApplySet(effect, on);
    }

    for (int i = 0; i < 4; ++i)
        if (zd_OBJ* shell = zd_Cartridge(i)) ai.OBJ_ControlRenderSet(shell, on);
}

void Weapon_Puppet::idleEffectsCreate() {
    // 0x1005D080: only links with a nonzero pivot offset; create once, place at the
    // puppet position plus the offset, parent to the puppet, then apply and render.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (zd_IdleEffect& link : idleEffects_) {
        if (link.instance && ai.SCR_ObjRefResolve(link.instance)) continue;
        if (!link.objectTemplate || (link.offset.x == 0 && link.offset.y == 0 && link.offset.z == 0)) continue;
        zd_OBJ* model = g_ai_EngineInterface->zd_ObjectGet(link.objectTemplate);
        if (!model) continue;
        core::Vec3 pos = object->zd_PosGet();
        zd_OBJ* o = ai.OBJ_DuplicatePosSet(model, &pos);
        if (!o) continue;
        link.instance = ai.OBJ_ObjRefGet(o);
        pos += link.offset;
        o->zd_PosSet(&pos);
        ai.OBJ_HieSetFather(o, object);
        ai.OBJ_ControlRenderSet(o, 1);
        ai.OBJ_ControlApplySet(o, 1);
    }
}

void Weapon_Puppet::idleEffectsShow(bool on) {
    // 0x1005EF30: visibility only; the effect keeps updating while hidden.
    for (const zd_IdleEffect& link : idleEffects_)
        if (zd_OBJ* o = link.instance ? g_AIFunctionTable->SCR_ObjRefResolve(link.instance) : nullptr)
            g_AIFunctionTable->OBJ_ControlRenderSet(o, on ? 1 : 0);
}

}  // namespace rabbids
