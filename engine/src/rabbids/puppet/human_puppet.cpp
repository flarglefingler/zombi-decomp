#include "rabbids/puppet/human_puppet.h"

#include "rabbids/player/human_puppet_fps.h"

#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/tuning.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

void HumanPuppet::zd_InteractionFrameAdjust(core::Mat4& frame, i32 action, i32 lootAction) const {
    // HumanPuppetFPS 0x10076000 / HumanPuppetThird 0x1007EBA0. Most actions stand one
    // target-Y unit back; 0xE8 uses 0.3333. Loot uses the animation's root translation
    // length and faces the target from the puppet's current position.
    core::Vec3 offset{frame.m[4], frame.m[5], frame.m[6]};
    if (action == 0xE8) {
        offset = offset * 0.3333f;
    } else if (action == 0x123 || action == 0x124 || action == 0x125 ||
               action == lootAction || action == lootAction + 1) {
        core::Mat4 sample;
        actionBone(0x9BD6CFAB, lootAction, 0, 0.0f, sample);
        const f32 length = std::sqrt(sample.m[12] * sample.m[12] + sample.m[13] * sample.m[13] +
                                    sample.m[14] * sample.m[14]);
        const core::Vec3 from = position();
        core::Vec3 direction{frame.m[12] - from.x, frame.m[13] - from.y, 0.0f};
        if (std::fabs(direction.x) > 1e-07f || std::fabs(direction.y) > 1e-07f) {
            direction = direction * (1.0f / std::sqrt(direction.x * direction.x + direction.y * direction.y));
            core::Vec3 axes[3];
            frameRows(direction, {frame.m[8], frame.m[9], frame.m[10]}, axes);
            // 0x10300440 copies the rotation, preserving the target translation.
            for (int i = 0; i < 3; ++i) {
                frame.m[i * 4] = axes[i].x;
                frame.m[i * 4 + 1] = axes[i].y;
                frame.m[i * 4 + 2] = axes[i].z;
                frame.m[i * 4 + 3] = 0.0f;
            }
            frame.m[15] = 1.0f;
            offset = direction * length;
        }
    }
    frame.m[12] -= offset.x;
    frame.m[13] -= offset.y;
    frame.m[14] -= offset.z;
}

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
    keepSyringeShown_ = false;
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
    // 0x10278EB0
    if (Shape_Manager* s = object ? instanceOf<Shape_Manager>(object) : nullptr) s->zd_PartsControlSet(apply, render);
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
    // 0x10071CC0: not in the update it took over in (+0x2F4), nor without a kit (+0xE4)
    if (const AIManager* m = AIManager::instance(); m && takenOver_ == m->updates()) return false;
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
    // +0xE4F of the actor's playable actor: signal list 6002 (0x1772) live now, set or cleared every
    // update; +0xE58 takes list 1013 (0x3F5) the same way (the actor's update hides the weapon in
    // hand while it's set, PlayableActor::weaponRenderFollow)
    if (PlayableActor* held = playableActor()) {
        held->heldSet(signalNow(0x1772));
        held->weaponHiddenSet(signalNow(0x3F5));
    }
    autoRefireSignals();
    cameraSignals();
    if (signalNow(0x3F4))
        if (PlayableActor* actor = playableActor()) actor->lowerWeapon(-1.0f);  // 0x100E5A40
    syringeSignals();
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

void HumanPuppet::syringeSignals() {
    // 0x10071D10: the first nonnegative action in list 6011, visibility from list 6004.
    zd_MDF* kit = actions_.kit();
    if (!syringe_ || !kit) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 action = -1;
    const i64 n = ai.ACT_CurNumSignalsGet(kit, 0x177B);
    for (i64 i = 0; i < n && action < 0; i++) action = i32(ai.ACT_CurSignalIdIdGet(kit, 0x177B, i));
    syringeSet(ai.ACT_CurNumSignalsGet(kit, 0x1774) > 0, action);
}

void HumanPuppet::syringeHoldSet(bool hold) {
    for (HumanPuppet* puppet = this; puppet; puppet = puppet->other_) puppet->keepSyringeShown_ = hold;
}

void HumanPuppet::syringeSet(bool show, i32 action) {
    // 0x10072040: show on RightProp1, turning the identity about Y and then X by -pi/2.
    if (!show) {
        if (!syringeShown_ || keepSyringeShown_) return;
        syringeShown_ = false;
        if (!syringe_) return;
        syringe_->zd_ControlApplySet(false);
        syringe_->zd_ControlRenderSet(false);
        boneUnlink(syringeLink_);
        return;
    }
    if (!syringeShown_) {
        syringeShown_ = true;
        if (!syringe_) return;
        syringe_->zd_ControlApplySet(true);
        syringe_->zd_ControlRenderSet(true);
        core::Mat4 grip = core::Mat4::identity();
        grip.at(0, 0) = grip.at(1, 1) = grip.at(2, 2) = 0.0f;
        grip.at(2, 0) = grip.at(0, 1) = grip.at(1, 2) = 1.0f;
        syringeLink_ = boneLink(syringe_, 0x9820BF06, &grip);
        if (zd_MDF* kit = g_AIFunctionTable->OBJ_MDFGet(syringe_, 0xF, 0)) g_AIFunctionTable->ACT_CurSet(kit, 0, 0);
    }
    if (syringe_ && action >= 0) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (zd_MDF* kit = ai.OBJ_MDFGet(syringe_, 0xF, 0); kit && ai.ACT_CurGet(kit) != action)
            ai.ACT_CurSet(kit, action, 0);
    }
}

void HumanPuppet::viewportSet(u32 value, u32 mask) {
    // 0x100726C0
    viewportMask_ = (viewportMask_ & ~mask) | (value & mask);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.OBJ_SetViewportVisibility(object, viewportMask_, ~viewportMask_);
    if (syringe_) ai.OBJ_SetViewportVisibility(syringe_, viewportMask_, ~viewportMask_);  // vt+0x1BC
    if (other_) other_->viewportSet(value ^ 0xF, mask);
}

void HumanPuppet::stateFrom(Puppet& oldPuppet) {
    // 0x10072850
    Puppet::stateFrom(oldPuppet);  // +0x1E0..+0x1EC
    kitMerge();                    // vt+0x194 -> vt+0x190
    auto* old = dynamic_cast<HumanPuppet*>(&oldPuppet);
    if (!old) return;  // (the actor's puppets are both survivors)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 p = old->pitch();          // vt+0x104
    const core::Vec3 up = old->lookUp();  // vt+0x100
    lookSet(old->look(), up, p);          // vt+0xFC, vt+0x108
    // vt+0x1C8 with vt+0x1CC's value: the 0 vt+0x1CC's call left on the stack is the time
    viewModeSet(old->viewMode(), 0.0f);
    old->effectsReset();  // vt+0x1C4
    if (syringe_) {
        syringeHoldSet(old->keepSyringeShown_);
        syringeSet(old->syringeShown_, -1);
    }
    targetSet(old->target());  // vt+0x110
    setGait(old->gait());      // vt+0x90 (0x100DF6B0: itself) -> vt+0x1A4, then vt+0x1A0
    if (sharedLib::SoftCol* mine = softColGet())
        if (const sharedLib::SoftCol* theirs = old->softColGet()) mine->excludedCopy(*theirs);  // vt+0xE0's +0x10
    // `old`'s hammer (vt+0x1C0) hidden while it renders (vt+0x70, vt+0x74(0)) and its link (+0x2F8)
    // undone (0x102722D0)
    if (zd_OBJ* h = old->hammer_; h && h->zd_ControlRenderGet()) {
        h->zd_ControlRenderSet(false);
        old->hammerUnlink();
    }
    if (dyn_ && old->dyn_) {
        core::Vec3 v;
        ai.DYN_SpeedGet(old->dyn_, &v);
        ai.DYN_SpeedSet(dyn_, &v);
        ai.DYN_TractionGet(old->dyn_, &v);
        ai.DYN_TractionSet(dyn_, &v);
        ai.DYN_FrictionGet(old->dyn_, &v);
        ai.DYN_FrictionSet(dyn_, &v);
    }
    // 0x102725E0: its uncollidables taken out of its DYN and forgotten. (The copy of `old`'s that
    // follows walks this puppet's count, 0 by then, so none is added: docs/known-bugs.md #113)
    unColClear();
    // 0x1027E610: the steering's state; the control bits' low byte
    Steering& s = steeringMutable();
    const Steering& o = old->steeringMutable();
    s.copyFrom(o);
    s.controlBits = (s.controlBits & ~0xFFu) | (o.controlBits & 0xFFu);
    categorySet(old->categoryCurrent());  // vt+0x120 with `old`'s +0x130
    stopAction(actions_.action());        // vt+0x12C(+0xE8)
    actionTakeOver(*old);                 // 0x10272E80
    old->actionsCancel();                 // vt+0x130 (0x10072300)
    if (const AIManager* m = AIManager::instance()) takenOver_ = m->updates();  // +0x2F4 = DAT_1038D7B4 +0x34
}

void HumanPuppet::setMatrix(const core::Mat4& m) {
    object->zd_MatrixSetM44(&m);
    const core::Vec3 pos{m.at(0, 3), m.at(1, 3), m.at(2, 3)};
    g_AIFunctionTable->OBJ_PosSetCut(object, &pos);  // placed, not moved: the DYN sweeps from here next time
}

void HumanPuppet::stopDyn() {
    const core::Vec3 zero{};
    if (dyn_) g_AIFunctionTable->DYN_SpeedSet(dyn_, &zero);
}

void HumanPuppet::hammerUnlink() {
    // 0x102722D0(+0x2F8)
    boneUnlink(hammerLink_);
}

const HumanPuppetFPS* HumanPuppet::puppetOfType(int kind) const {
    return dynamic_cast<const HumanPuppetFPS*>(const_cast<HumanPuppet*>(this)->puppetOfKind(kind));
}

}  // namespace rabbids
