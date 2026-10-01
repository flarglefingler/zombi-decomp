#include "rabbids/entity.h"

#include "rabbids/interfaces.h"

namespace rabbids {

Entity::Entity(const reflx::View& values, const char*) {
    // 0x1025AEA0 (the puppet reference; m_type, m_circleSelectionScale and m_NetPosition aren't read
    // by what's mirrored)
    puppetKey_ = values.keyField("m_aiPuppetObject").value_or(0);
}

void Entity::zd_Reset() {
    // 0x1025CE00. (BeforeDestroy_CB and ApplyOff_CB, hooked on the AI modifier with the ids
    // 0xEFFFF and 0x15FFFF, aren't: the engine fires neither event; docs/deviations.md T27)
    if (active_) active_ = false;  // (vt+0xBC: nothing for the doors)
    followMode_ = 0;               // vt+0xD4 (0x1006D420)
    // (+0xBC, the puppet: none; +0x198 / +0x19C, ids DAT_1035AD88 / 8C, not read here)
    const i64 r = rank();  // vt+0xC4
    g_AIFunctionTable->OBJ_ApplyRankSet(object, r);
    g_AIFunctionTable->OBJ_RenderRankSet(object, r);
}

void Entity::zd_Init() {
    // 0x1025CAA0. 0x1025BB10: the puppet from m_aiPuppetObject (a copy of it when the entity is
    // itself a copy); the doors have none, so +0xBC stays null and vt+0xC8 (0x1025C2D0 -> vt+0xA0,
    // the puppet's vt+0x150) does nothing.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.OBJ_IsApply(object) != 0) {
        // Out of the world until it's spawned: not applied, rendered unless it's a copy (vt+0x54)
        controlSet(false, ai.OBJ_IsDuplicated(object) == 0);
        // The entity manager (the AI manager's +0x58, rabbids::EntityManager) queues its spawn
        // (0x102A70E0 with the callback 0x1025C2F0), which places it where it is, applied and
        // rendered (vt+0x58 with 0x101). [I] There's no entity manager yet: the spawn runs at once
        // (docs/deviations.md T27).
        spawn(object->zd_PosGet(), object->zd_SightGet(), object->zd_BankingGet(), true, true);
    }
    sounds_.init(object);  // +0x78 (0x10039B30)
}

void Entity::zd_Start() {
    // 0x1025CA20: AfterPhysics_CB on the world's event 1 (0x1000B220, list 0); the puppet's
    // placement (follow mode 2 / vt+0xB0) only with a puppet
    g_ai_EngineInterface->zd_WorldCallbackAdd(modifier, 0, 1, &callbackAfterPhysics);
}

void Entity::zd_Update(f32 dt) {
    // 0x10251910
    zd_Update1(dt);
    zd_Update2(dt);
    zd_Update3(dt);
}

void Entity::entityUpdate(f32) {
    // 0x1025B790. 0x1025B980: active while the object and the AI modifier apply; a change calls
    // vt+0xB8 / vt+0xBC (nothing for the doors). (0x10259F00, the move command's reset, and the
    // puppet's distance check (vt+0xB0 beyond 0.5 m) have no part here: no command, no puppet.)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    active_ = ai.OBJ_IsApply(object) != 0 && ai.MDF_IsApply(modifier) != 0;
}

void Entity::controlSet(bool apply, bool render) {
    // 0x1025B820
    g_AIFunctionTable->OBJ_ControlApplySet(object, apply ? 1 : 0);
    g_AIFunctionTable->OBJ_ControlRenderSet(object, render ? 1 : 0);
}

void Entity::spawn(core::Vec3 position, core::Vec3 sight, core::Vec3 banking, bool apply, bool render) {
    // 0x1025C850: the banking read first (vt+0x34), the position set (vt+0x1C), the sight and
    // banking set (vt+0x30); no puppet to place (vt+0xB0); vt+0x60(1) does nothing for the doors
    object->zd_PosSet(&position);
    object->zd_SightBankingSet(&sight, &banking);
    controlSet(apply, render);
}

void Entity::callbackAfterPhysics(ai::Model* entity) {
    // 0x1025AD50 -> 0x1025B8B0
    static_cast<Entity*>(entity)->afterPhysics(g_AIFunctionTable->TIME_GetDT());
}

void Entity::afterPhysics(f32) {
    // 0x1025B140, follow mode 0 without a puppet: (+0x18's check: none) the position kept at +0x68
    // (and its sector at +0x64, 0x1009FB80: not kept)
    if (followMode_ == 0) position_ = object->zd_PosGet();
}

}  // namespace rabbids
