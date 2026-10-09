#include "rabbids/puppet/human_puppet.h"

#include "rabbids/player/human_puppet_fps.h"

#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/tuning.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

void HumanPuppet::humanFieldsRead(const reflx::View& humanBase) {
    Tuning t(humanBase, "rabbids::HumanPuppet");
    slaveTemplate_ = t.key("m_SlavePuppetTemplate");
    backpackTemplate_ = t.key("m_BackpackTemplate");
    syringeTemplate_ = t.key("m_SyringeTemplate");
    hammerTemplate_ = t.key("m_HammerTemplate");
}

void HumanPuppet::humanInit() {
    // 0x10072C50 (after 0x10263C20, the base's init)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.OBJ_ControlSet(object, 0x40000, 0);
    if (ai.OBJ_IsDuplicated(object) == 0) return;
    ai::EngineInterface& engine = *g_ai_EngineInterface;
    if (zd_OBJ* slave = engine.zd_ObjectGet(slaveTemplate_)) {
        // The slave puppet (none in the survivors' data): copied at the object's position, applied
        // and rendered right after it, its puppet the other one, of kind 2. [I] Its vt+0xDC(1)
        // (0x10072530: the slave's DYN and steering flags) isn't mirrored: never reached
        core::Vec3 pos;
        ai.OBJ_PosGet(object, &pos);
        slave_ = ai.OBJ_DuplicatePosSet(slave, &pos);
        if (slave_) {
            ai.OBJ_ApplyRankSet(slave_, ai.OBJ_ApplyRankGet(object) + 1);
            ai.OBJ_RenderRankSet(slave_, ai.OBJ_ApplyRankGet(object) + 1);
            other_ = instanceOf<HumanPuppet>(slave_);  // 0x10049530
            if (other_) other_->kind_ = 2;
        }
    }
    // The campaign's copies (the game flags' bit 6 clear: [I] the versus modes aren't mirrored, T18)
    if (zd_OBJ* t = engine.zd_ObjectGet(backpackTemplate_)) backpack_ = ai.OBJ_Duplicate(t);
    if (zd_OBJ* t = engine.zd_ObjectGet(syringeTemplate_)) {
        syringe_ = ai.OBJ_Duplicate(t);
        if (syringe_) syringe_->zd_ControlRenderSet(false);  // vt+0x74(0)
    }
    if (zd_OBJ* t = engine.zd_ObjectGet(hammerTemplate_)) {
        hammer_ = ai.OBJ_Duplicate(t);
        if (hammer_) hammer_->zd_ControlRenderSet(false);
    }
    syringeShown_ = false;
    f2ED_ = false;
    syringeLink_ = -1;
}

void HumanPuppet::controlSet(bool apply, bool render) {
    // 0x10071BF0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.OBJ_ControlApplySet(object, apply ? 1 : 0);
    ai.OBJ_ControlRenderSet(object, render ? 1 : 0);
    if (syringe_ && syringe_->zd_ControlRenderGet() != render)  // vt+0x70
        syringe_->zd_ControlRenderSet(syringeShown_ && render);
    if (other_) other_->controlSet(apply, render);
    if (Shape_Manager* s = object ? instanceOf<Shape_Manager>(object) : nullptr) s->zd_PartsControlSet(apply, render);  // 0x10278EB0
}

Puppet* HumanPuppet::puppetOfKind(int kind) {
    // 0x10072400
    if (kind != 0 && kind != kind_) return other_ ? other_->puppetOfKind(kind) : nullptr;
    return this;
}

void HumanPuppet::otherSet(HumanPuppet* other) {
    // 0x100725C0. [I] The other's vt+0xDC (0x10072530) isn't mirrored: SetupPuppets links one only
    // for a view of each kind at once (the split screen), never in the campaign
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (other) {
        slave_ = other->object;
        ai.OBJ_ApplyRankSet(slave_, ai.OBJ_ApplyRankGet(object) + 1);
        other_ = other;
        return;
    }
    slave_ = nullptr;
    other_ = nullptr;
}

void HumanPuppet::playAction(i32 action, bool b1, bool b2, i32 flags) {
    // 0x10072320
    actions_.play(action, b1, b2, flags);
    if (other_) other_->playAction(action, b1, b2, flags);
}

void HumanPuppet::stopAction(i32 action) {
    // 0x10072350
    actions_.stop(action);
    if (other_) other_->stopAction(action);
}

void HumanPuppet::place(const SteeringTarget& cmd) {
    // 0x10072BF0
    placeObject(cmd);
    if (other_) other_->place(cmd);
}

void HumanPuppet::weaponSet(Weapon_Entity* weapon) {
    // 0x10072C20
    Puppet::weaponSet(weapon);
    if (other_) other_->weaponSet(weapon);
}

void HumanPuppet::targetSet(const SteeringTarget& t) {
    // 0x10072770
    target_ = t;
    if (!other_) return;
    SteeringTarget c = t;  // 0x100719C0
    const core::Vec3 o = other_->object->zd_PosGet(), m = object->zd_PosGet();
    c.delta = {m.x - o.x, m.y - o.y, m.z - o.z};
    other_->targetSet(c);
}

bool HumanPuppet::signalNow(i64 list) const {
    // 0x10071CC0
    if (!actions_.kit()) return false;
    return g_AIFunctionTable->ACT_CurNumSignalsGet(actions_.kit(), list) > 0;
}

PlayableActor* HumanPuppet::playableActor() const {
    Entity* p = actor_ ? actor_->zd_PlayableGet() : nullptr;
    return static_cast<PlayableActor*>(p);
}

void HumanPuppet::humanSignals() {
    // 0x10071D10: the base's (0x10271420), then the lists
    signalsPlay();
    autoRefireSignals();
    cameraSignals();
}

void HumanPuppet::autoRefireSignals() {
    // 0x10071D10's part: with the actor's weapon in hand armed for the re-fire (+0x4B8, +0x4B9) and
    // its attack action playing (0x100E0690), signal list 6013 live (the end of the shot action's
    // chambering: the pump's, the bolt's) disarms it
    PlayableActor* pa = playableActor();
    Weapon_Entity* w = pa ? pa->weaponInHand() : nullptr;
    if (!w || !pa->attackActionPlaying()) return;
    if (w->autoRefireReady()) w->autoRefireSignal(signalNow(0x177D));  // vt+0x64
}

void HumanPuppet::cameraSignals() {
    // 0x10071D10: list 4001's count on the action kit (+0xE4), then with the actor's playable actor
    // (vt+0xAC -> vt+0x12C) and its player's camera (0x100723A0: the player's +0x38 slots, the
    // camera's class; the actor's +0xBC4 here, the same camera), each signal with flag 1 sets the
    // camera's death flag to its id being non-zero (0x10191E10)
    zd_MDF* kit = actions_.kit();
    if (!kit) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 n = ai.ACT_CurNumSignalsGet(kit, 0xFA1);
    PlayableActor* pa = playableActor();
    CAM_PlayableActorCamera* cam = pa ? pa->camera() : nullptr;
    if (!cam) return;
    for (i64 i = 0; i < n; i++)
        if (ai.ACT_CurSignalFlagsGet(kit, 0xFA1, i) & 1) cam->deadSet(ai.ACT_CurSignalIdIdGet(kit, 0xFA1, i) != 0);
}

const HumanPuppetFPS* HumanPuppet::puppetOfType(int kind) const {
    return dynamic_cast<const HumanPuppetFPS*>(const_cast<HumanPuppet*>(this)->puppetOfKind(kind));
}

}  // namespace rabbids
