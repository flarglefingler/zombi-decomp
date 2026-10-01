#include "rabbids/human_puppet_fps.h"

#include <cmath>

#include "core/log.h"
#include "rabbids/curves.h"
#include "rabbids/interfaces.h"
#include "rabbids/playable_actor.h"
#include "rabbids/tuning.h"
#include "rabbids/matrix.h"
#include "rabbids/vector.h"

namespace rabbids {

namespace {

constexpr i64 kSpine2 = 0x1630ABF4;  // the bone the IK turns (0x10079530, 0x10078E90)
// The component classes the puppet's init asks its object for (OBJ_MDFGet)
constexpr i64 kSkeleton = 6, kDyn = 0x15;

core::Vec3 column(const core::Mat4& m, int c) { return {m.at(0, c), m.at(1, c), m.at(2, c)}; }
void setColumn(core::Mat4& m, int c, core::Vec3 v) {
    m.at(0, c) = v.x;
    m.at(1, c) = v.y;
    m.at(2, c) = v.z;
}

}  // namespace

HumanPuppetFPS::HumanPuppetFPS(const reflx::View& puppet) {
    Tuning t(puppet, kClassName);
    steering_.load(puppet.structField("m_Steering"));
    steering_.snapToGround = true;  // the puppet's init (vt+0x14, 0x1007B560) sets the steering's +0x23C
    lookUp_ = t.f("m_View_VerticalLookAtMax_Up");
    lookDown_ = t.f("m_View_VerticalLookAtMax_Down");
    runRollCurve_ = curveGet(t.key("m_IK_RunRollEffect_AngleFromRotationSpeed"));
    runRollDelay_ = t.f("m_IK_RunRollEffect_DelayToReachMaxAngleFromZero");
    rotationBlend_ = t.f("m_IK_Rotation_Blend");
    landingCoef_ = curveGet(t.key("m_IK_Landing_CoefCurve"));
    landingHips_ = curveGet(t.key("m_IK_Landing_HipsCurve"));
    // The animation's stamina weights (0x1007A8A0)
    restCurve_ = curveGet(t.key("m_Animation_StaminaBlendFilter_Resting"));
    runCurve_ = curveGet(t.key("m_Animation_StaminaBlendFilter_Running"));
    // The footsteps (0x10075D60)
    stepDelayCurve_ = curveGet(t.key("m_Footsteps_DelayToPlayFSFromSpeed"));
    foleyDelay_ = t.f("m_Footsteps_FolleyDelay");
    scuffFrequency_ = u8(t.u("m_SpinningTopFootsteps_ScuffFrequency"));
    spinDelayCurve_ = curveGet(t.key("m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed"));
    // The camera bone: m_HeadFrame_JointIndex, a bone name hash (CamProp1), which the DLL pushes
    // sign-extended
    headJoint_ = i64(i32(t.u("m_HeadFrame_JointIndex")));
    // The crouch's curves (X, Y, Z)
    auto curves3 = [&](const char* name, zd_MTH_tt_Curve** out) {
        for (size_t i = 0; i < 3 && i < puppet.arraySize(name); i++)
            if (auto key = puppet.keyElement(name, i)) out[i] = curveGet(*key);
    };
    curves3("m_IK_CrouchingUp_CameraCurve", upCamera_);
    curves3("m_IK_CrouchingDown_CameraCurve", downCamera_);
    curves3("m_IK_CrouchingUp_HipsCurve", upHips_);
    curves3("m_IK_CrouchingDown_HipsCurve", downHips_);
}

void HumanPuppetFPS::zd_Init() {
    // 0x1007B560 -> 0x10072C50 -> 0x10263C20 -> the base's init (0x10275DC0): the object's action
    // kit (+0xE4), the generic-action map (vt+0x144) and the action tree
    actions_.init(object, &genericActionsGet);
    // 0x1007B560: the object's skeleton and DYN
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    skeleton_ = ai.OBJ_MDFGet(object, kSkeleton, 0);
    dyn_ = ai.OBJ_MDFGet(object, kDyn, 0);
    table_ = ai.OBJ_MDFGet(object, 7, 0);  // the base's init (0x10275DC0): +0x200
    // 0x1007B5B6 -> the steering's init (0x102827D0), which takes the DYN and hands it to the
    // puppet's vt+0xB8 (0x10072500): DYN_CrossableSet(dyn, 0x40000002, 0), so the player crosses
    // the COBs and materials marked "player only crossable" (2 and 0x40000000; the Safe House's
    // MC_Home_crossablepart over the shop's counter)
    if (dyn_) ai.DYN_CrossableSet(dyn_, 0x40000002, 0);
    // Callback_Action_AfterApply on the action kit, run right after its apply (0x1000B2E0 with
    // id 0x2FFFF)
    g_ai_EngineInterface->zd_CallbackAdd(actions_.kit(), ai::kCallbackAfterApply, modifier, &callbackActionAfterApply);
    // The base's init (0x10275DC0): the sound helper on the object's sound kits
    sounds_.init(object);
    // 0x1007B780: the feet, head and torso spheres' centres (kept with their indices and radii,
    // +0x7E8.., which the crouch slides), and ten iterations
    ai.DYN_ZDMLocalPosSet(dyn_, feet_.index, &feet_.centre);
    ai.DYN_ZDMLocalPosSet(dyn_, head_.index, &head_.centre);
    ai.DYN_ZDMLocalPosSet(dyn_, torso_.index, &torso_.centre);
    ai.DYN_MaxRecSet(dyn_, 10);
    // 0x1007B560's end: the footsteps from the left, the first one's foley skipped, the scuff
    // counter at its frequency
    stepTime_ = 0;
    foleyDone_ = true;
    stepRight_ = false;
    spinTime_ = 0;
    scuffCount_ = scuffFrequency_;
}

i32 HumanPuppetFPS::playSound(i32 item, zd_SoundInstanceList& list, i32 switchVariable, i32 switchValue, i32 kitRank) {
    // 0x10274DE0
    i32 instance = -1;
    if (soundsAlways_ || &list != &ownSounds_) {
        // (the flags pushed as 0xFFFFFFFF, 0: SND_Play's for an untracked list)
        instance = sounds_.play(list, item, object, kitRank, false, i64(0xFFFFFFFFu), switchVariable, switchValue, 0);
        soundListParamSet(list, 0x78, soundParam10_ ? 1.0f : 0.0f);  // 0x10039E00
        if (recordedItem_ >= 0 && item == recordedItem_) recordedInstance_ = instance;
        if (followMode_ != 0) g_slib_ai->zd_InstanceOwnerSet(instance, object, 1, 1, followMode_);
    }
    return instance;
}

void HumanPuppetFPS::setActor(PlayableActor* actor) {
    // 0x10274B00: the actor (+0xBC); the puppet's apply rank is the actor's + 1
    actor_ = actor;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (actor && actor->object != object) ai.OBJ_ApplyRankSet(object, ai.OBJ_ApplyRankGet(actor->object) + 1);
}

core::Mat4 HumanPuppetFPS::matrix() const {
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);
    return m;
}

core::Vec3 HumanPuppetFPS::sight() const { return column(matrix(), 1); }
core::Vec3 HumanPuppetFPS::right() const { return column(matrix(), 0); }
core::Vec3 HumanPuppetFPS::up() const { return column(matrix(), 2); }

void HumanPuppetFPS::setMatrix(const core::Mat4& m) {
    object->zd_MatrixSetM44(&m);
    const core::Vec3 pos{m.at(0, 3), m.at(1, 3), m.at(2, 3)};
    g_AIFunctionTable->OBJ_PosSetCut(object, &pos);  // placed, not moved: the DYN sweeps from here next time
    lookDirty_ = true;
}

void HumanPuppetFPS::stopDyn() {
    const core::Vec3 zero{};
    g_AIFunctionTable->DYN_SpeedSet(dyn_, &zero);
}

core::Mat4 HumanPuppetFPS::headFrame() const {
    core::Mat4 m;
    g_AIFunctionTable->SKL_GlobalGet(skeleton_, headJoint_, &m);
    return m;
}

void HumanPuppetFPS::unColAdd(zd_OBJ* o) {
    // 0x10272350: kept (a reference, +0x254), then DYN_UnColAdd
    if (!dyn_) return;
    unCol_.push_back(o);
    g_AIFunctionTable->DYN_UnColAdd(dyn_, o);
}

void HumanPuppetFPS::unColRemove(zd_OBJ* o) {
    // 0x102724B0: its first reference out of +0x254, then DYN_UnColRemove
    if (!dyn_) return;
    for (auto it = unCol_.begin(); it != unCol_.end(); ++it)
        if (*it == o) {
            unCol_.erase(it);
            break;
        }
    g_AIFunctionTable->DYN_UnColRemove(dyn_, o);
}

void HumanPuppetFPS::zdmOff(i64 index) {
    // 0x102723F0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!dyn_) return;
    if (index != -1) {
        ai.DYN_ZDMFlagsSet(dyn_, index, 2, 0);
        return;
    }
    for (i64 i = 0; ai.DYN_ZDMTypeGet(dyn_, i) != -1; i++) ai.DYN_ZDMFlagsSet(dyn_, i, 2, 0);
}

void HumanPuppetFPS::zdmOn(i64 index) {
    // 0x10272520
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!dyn_) return;
    if (index != -1) {
        ai.DYN_ZDMFlagsSet(dyn_, index, 0, 2);
        return;
    }
    for (i64 i = 0; ai.DYN_ZDMTypeGet(dyn_, i) != -1; i++) ai.DYN_ZDMFlagsSet(dyn_, i, 0, 2);
}

void HumanPuppetFPS::place(const SteeringTarget& cmd) {
    // vt+0xD8 (0x1007A850) -> 0x10072BF0 -> 0x10275080 (then the other puppet's, +0x2DC: none)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    object->zd_SightBankingSet(&cmd.dir, &cmd.up);  // vt+0x30
    if (!cmd.f51) {
        core::Vec3 old;
        ai.OBJ_OldPosGet(object, &old);
        ai.OBJ_PosSetCut(object, &old);
        object->zd_PosSet(&cmd.pos);  // vt+0x1C: a move from the old position
    } else {
        ai.OBJ_PosSetCut(object, &cmd.pos);
    }
    // (the object's MOTION bodies, OBJ_MDFGet class 0x44 -> physics vt+0x2C -> vt+0x40: not mirrored)
    target_ = cmd;  // +0x68
    lookDirty_ = true;
    steering_.reset(cmd, dyn_, ai.TIME_GetDT(), object, groundTimer_, actions_.customFlags());  // 0x10282410
    if (skeleton_) ai.SKL_GlobalGet(skeleton_, headJoint_, &headCache_);  // +0x6D8
}

void HumanPuppetFPS::depthRangeSet(bool on) {
    // vt+0x14C (0x1007B210): every visual (class 3) of the table's shape objects, or of the
    // object itself without a table (0x10275430)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 set = on ? 0x100 : 0, clear = on ? 0 : 0x100;
    auto visuals = [&](zd_OBJ* o) {
        const i64 n = ai.OBJ_MdfCountGet(o);
        for (i64 r = 0; r < n; r++)
            if (zd_MDF* m = ai.OBJ_MdfByRankGet(o, r); m && ai.MDF_GetType(m) == 3) ai.VIS_DrawMaskSet(m, set, clear);
    };
    if (!table_) {
        visuals(object);
        return;
    }
    const i64 count = ai.TBL_NumShapeObjsGet(table_);
    if (count <= 0) return;
    std::vector<zd_OBJ*> objs(size_t(count), nullptr);
    ai.TBL_ShapeObjsGet(table_, objs.data(), count);
    for (zd_OBJ* o : objs)
        if (o) visuals(o);
}

core::Mat4 HumanPuppetFPS::boneOrIdentity(u32 hash) const {
    // 0x10273E90
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    core::Mat4 m;
    if (skeleton_ && ai.SKL_BoneExists(skeleton_, i64(i32(hash))) != 0) ai.SKL_OwnerGet(skeleton_, i64(i32(hash)), &m);
    return m;
}

void HumanPuppetFPS::setGait(int gait) {
    gait_ = gait;
    steering_.running = gait == 1;
}

void HumanPuppetFPS::lookSet(core::Vec3 look, core::Vec3, f32 pitch) {
    // 0x1007A720. (The up, +0x6B4, is the one look() rebuilds from the pitch: [I] not kept apart.)
    look_ = look;
    pitch_ = pitch;
}

core::Vec3 HumanPuppetFPS::look() {
    // vt+0xFC (0x10076670 -> 0x1007A630): when the pitch changed (+0x6A4), the up pitched about the
    // body's X (+0x6B4), crossed with X
    if (lookDirty_) {
        const core::Mat4 m = matrix();
        const core::Vec3 x = column(m, 0);
        const core::Vec3 u = rotateCW(column(m, 2), pitch_ * -1.0f, x);
        lookDirty_ = false;
        look_ = {u.y * x.z - u.z * x.y, u.z * x.x - u.x * x.z, u.x * x.y - u.y * x.x};
    }
    return look_;
}

bool HumanPuppetFPS::signalNow(i64 list) const {
    // 0x10071CC0. [I] Its first test, the puppet's +0x2F4 against the AI manager's +0x34, is
    // taken as passing (neither is traced)
    if (!actions_.kit()) return false;
    return g_AIFunctionTable->ACT_CurNumSignalsGet(actions_.kit(), list) > 0;
}

bool HumanPuppetFPS::hasCommand() {
    // FUN_10272BF0
    const bool c = category(0) || category(4) || category(5) || category(3);
    if (actor_) {
        // (pup +0xBC vt+0xAC -> vt+0x12C: the actor)
        if (!actions_.b1()) {
            if (!actions_.zd_NotPlaying(actions_.action()) || actions_.b2()) {
                if (!signalNow(6005)) return false;
            }
        }
        return c;
    }
    return false;  // (& the puppet's +0x1F0 without an actor: not the player's)
}

void HumanPuppetFPS::updateLook(f32 dt) {
    // vt+0x6C (0x1007AEC0). (OBJ_ZoomSet(object, +0x3C) first: the object's zoom, not mirrored.)
    // The sight steering (0x1027F1E0 -> 0x1027E6E0) turns the object's matrix toward the target's
    // sight: the walk and run behaviours ask it exactly (command +0x80, target +0x50), the
    // interactions at the sight's turn rates
    core::Mat4 m = matrix();  // vt+0x3C
    steering_.sight(m, target_, dt, actions_.customFlags(), actions_.kit());
    object->zd_MatrixSetM44(&m);  // vt+0x40
    const f32 oldPitch = pitch_;
    yawSpeed_ = steering_.yawRate();  // +0x268 = the steering's +0x204
    // The view's pitch: the target's look, clamped. (With a game flag's bit 12, [DAT_10379E8C +
    // 0x10CC] + 0x84, it follows a curve toward a script's pitch instead; and the view mode +0x6C4
    // == 1 keeps the look's own: [I] neither for the player.)
    f32 p = std::asin(std::fmin(1.0f, std::fmax(-1.0f, target_.look.z)));
    if (p - lookDown_ < 0.0f) p = lookDown_;
    if (lookUp_ - p < 0.0f) p = lookUp_;
    pitch_ = p;
    if (viewMode_ == 1) {
        // The free look (the ladder's): the pitch the target's look's, unclamped, and +0x6C0 the
        // angle from the look's horizontal part (FUN_103012D0, against the body's up) to the sight
        // (MTH_VecAngle about the up). The IK turns CamProp1 by them (0x10076760's mode-1 branch:
        // +0x73C / +0x740, below).
        pitch_ = std::asin(std::fmin(1.0f, std::fmax(-1.0f, target_.look.z)));
        const core::Mat4 mm = matrix();
        const core::Vec3 up{mm.at(0, 2), mm.at(1, 2), mm.at(2, 2)}, sight{mm.at(0, 1), mm.at(1, 1), mm.at(2, 1)};
        const f32 l = std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
        const core::Vec3 n = l == 0.0f ? core::Vec3{} : core::Vec3{up.x / l, up.y / l, up.z / l};
        const core::Vec3 v = target_.look;
        const f32 d = v.x * n.x + v.y * n.y + v.z * n.z;
        const core::Vec3 h{v.x - d * n.x, v.y - d * n.y, v.z - d * n.z};
        freeLookYaw_ = vecAngle(h, sight, up);  // 0x10300540
    }
    lookDirty_ = true;  // +0x6A4
    pitchSpeed_ = (pitch_ - oldPitch) / dt;  // +0x26C
    // 0x1007AEC0's end: sound global 11 (id 0xA1) is the speed (vt+0xAC, +0x264, last frame's
    // measure), or −|the yaw rate| (vt+0xD0, +0x268) while it's at most 1e-7: the footstep MODEL
    // sets' volume and pitch (docs/player.md, Footsteps)
    f32 v = speed_;
    if (std::fabs(v) <= 1e-07f) v = -std::fabs(yawSpeed_);
    g_AIFunctionTable->SND_InstanceParamSet(-1, 0xA1, v);
}

void HumanPuppetFPS::zd_Update(f32 dt) {
    // vt+0x48 (0x10071BE0 -> 0x10272E20): the delegate, when it has a function (the commode's follow)
    if (delegateFn_) delegateFn_(delegateObject_);
    // The object's DYN (component 2) applied just before, with the speed the steering set last
    // frame. With collision it may put back the old transform's rotation (a contact's matrix is
    // the old transform moved, docs/formats/physics.md 2.4): the old transform is last frame's
    // end, which already has last frame's turn.
    // vt+0x160 (0x10272690): the ground timer, the DYN's ground report with a grace time: 0.1 s
    // while it reports ground, counting down to 0 otherwise. (It also keeps the report's normal
    // and speed, +0x238 / +0x244, which nothing here reads yet.)
    if (g_AIFunctionTable->DYN_HasGroundReport(dyn_) != 0)
        groundTimer_ = 0.1f;
    else
        groundTimer_ = std::fmax(0.0f, groundTimer_ - dt);
    // vt+0x6C (0x1007AEC0): the turn and the pitch; then vt+0x78 (0x1007A8A0) the animation's
    // action and its weights, for the action kit (component 9), which applies next, then its
    // callback.
    updateLook(dt);
    animationUpdate(dt);
}

void HumanPuppetFPS::animationUpdate(f32 dt) {
    // 0x1007A8A0: the variations' timer (0x100765B0: no variation is armed, not mirrored), the
    // per-frame request (0x102751A0 -> vt+0x134), then the current action's weights: the speed
    // (+0x264), the gait's maximum speed (vt+0xA4), the actor's stamina and crouch speed factor
    actions_.request(dt, object);
    PuppetAnimationInputs in;
    in.speed = speed_;
    in.maxSpeed = maxSpeed();
    in.stamina = actor_ ? actor_->stamina() : 1.0f;
    in.restCurve = restCurve_;
    in.runCurve = runCurve_;
    if (actor_) in.crouchSpeedFactor = actor_->crouchSpeedFactor();
    actions_.variablesSet(in);
}

void HumanPuppetFPS::playAction(i32 action, bool b1, bool b2, i32 flags) {
    // vt+0x128 (0x100762D0): 0x10072320 -> Puppet::PlayAction (0x10273710; no other puppet,
    // +0x2DC); then the action's idle variations are armed from m_GenericActionVariations
    // (+0x828 = 0, +0x82C = +0x830 = −1 and the list's delays: not mirrored, docs/deviations.md T15)
    actions_.play(action, b1, b2, flags);
}

void HumanPuppetFPS::viewModeSet(i32 mode, f32 time) {
    // vt+0x1C8 (0x1007A5C0)
    if (mode == viewMode_) return;
    viewMode_ = mode;
    viewModeTime_ = time;
    viewBlend_ = 0.0f;
}

void HumanPuppetFPS::callbackActionAfterApply(ai::Model* puppet) {
    // 0x10074AE0 takes the frame's dt from TIME
    static_cast<HumanPuppetFPS*>(puppet)->afterApply(g_AIFunctionTable->TIME_GetDT());
}

void HumanPuppetFPS::afterApply(f32 dt) {
    // 0x10074AE0: the steering (0x1027F580; its five speed variations, 0x102824B0, keep their
    // fixed coefficient) measures what the DYN did this frame, then follows the target while the
    // puppet has a command (0x10272BF0; 0x10282610's wobble is off for the player's blocks), or
    // slows down
    steering_.measure(dyn_);
    if (hasCommand())
        steering_.goTo(target_, position(), dt);  // (category 3 would take 0x10281FF0)
    else
        steering_.noCommand(dt);
    // (FUN_1027F950 adds pushes such as the soft collision's, FUN_1027F6C0 corrects toward the
    // target's error: neither applies yet)
    if (!category(3)) steering_.clampToMaxSpeed();
    // 0x1027FAF0: the root motion (unless +0x21C), then the DYN's values and speed, which it
    // applies next frame; 0x10280C20 clears the per-frame states
    const u32 bits = actions_.customFlags();  // vt+0x118
    const f32 blend = hasCommand() ? target_.blend : 0.0f;
    steering_.rootMotion(dt, bits, blend, [&] { return actions_.mbMove(object); });
    steering_.applyToDyn(dyn_, dt, object, groundTimer_, bits);
    steering_.frameEnd();
    // +0x264, the speed the next frame's animation weights use: the steering's measured speed
    // (+0x500, 0x10074BF2)
    speed_ = steering_.measuredSpeed();
    footsteps(dt);  // 0x10075D60
    ik(dt);
    // CamProp1's world matrix cached at +0x6D8 (SKL_GlobalGet with m_HeadFrame_JointIndex), which
    // the torch reads at the end of the object pass
    if (skeleton_) g_AIFunctionTable->SKL_GlobalGet(skeleton_, headJoint_, &headCache_);
}

void HumanPuppetFPS::ik(f32 dt) {
    // 0x10079530, the first-person IK, on the pose the animation gave (the action kit's apply,
    // just before). Everything is in owner (object) space.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    // The view mode's blend (+0x6CC) toward 1 over +0x6C8 s
    if (viewBlend_ < 1.0f) {
        if (std::fabs(viewModeTime_) <= 1e-07f) {
            viewBlend_ = 1.0f;
        } else {
            f32 b = dt / viewModeTime_ + viewBlend_;
            if (1.0f - b < 0.0f) b = 1.0f;
            viewBlend_ = b;
        }
    }
    // (0x10077BB0, the hands' IK: not mirrored)

    // FUN_10077E10: the crouch, then the landing, move the hips (SKL_OwnerTranslationSet), which
    // carry the upper body: Spine2 and CamProp1 are under them
    core::Vec3 hips;
    crouchUpdate(hips);
    const bool inAir = ai.DYN_HasGroundReport(dyn_) == 0;  // (vt+0x180)
    if (inAir) airTime_ += dt;
    if (landT_ < 0.0f) {
        if (!inAir) {
            // After more than 0.3 s in the air, with the actor's landing reactions on (+0xC70; the
            // vault turns them off) and the action without custom flag 0x20
            if (0.3f < airTime_ && 0.0f < landCoef_) {
                bool coef = false;
                if (actor_ && actor_->landingReactions()) {
                    landT_ = 0;
                    if ((actions_.customFlags() & 0x20u) == 0) {
                        landCoef_ = evalCurve(landingCoef_, landCoef_, 0.0f);
                        coef = true;
                    }
                }
                if (!coef) landCoef_ = 0.0f;
            }
        } else {
            const f32 vz = steering_.measuredVelocity().z;  // vt+0xB0
            landCoef_ = 0.0f <= vz ? 0.0f : -vz;
        }
    }
    if (0.0f <= landT_) hips.z += evalCurve(landingHips_, landT_, 0.0f) * landCoef_;
    if (!inAir) airTime_ = 0;
    constexpr i64 kHips = i64(i32(0xDED10611u));
    if (std::fabs(hips.x) > 0.001f || std::fabs(hips.y) > 0.001f || std::fabs(hips.z) > 0.001f) {  // MTH_VecNullToler
        core::Vec3 h;
        ai.SKL_OwnerTranslationGet(skeleton_, kHips, &h);
        h = {h.x + hips.x, h.y + hips.y, h.z + hips.z};
        ai.SKL_OwnerTranslationSet(skeleton_, kHips, &h);
    }

    core::Mat4 spine, cam;
    ai.SKL_OwnerGet(skeleton_, kSpine2, &spine);
    ai.SKL_OwnerGet(skeleton_, headJoint_, &cam);

    // FUN_10078E90: while running, the upper body rolls into turns, about Spine2's forward axis
    f32 target = 0;
    if (gait_ == 1) target = (yawSpeed_ < 0.0f ? -1.0f : 1.0f) * evalCurve(runRollCurve_, std::fabs(yawSpeed_), 0.0f) * -1.0f;
    const f32 maxY = runRollCurve_ ? ai.MTH_FloatCurveMaxYGet(runRollCurve_) : 0.0f;
    roll_ = moveToward(roll_, target, (maxY * dt) / runRollDelay_);
    if (roll_ != 0.0f) {
        const f32 c = std::cos(roll_), s = std::sin(roll_);
        const core::Vec3 sx = column(spine, 0), sz = column(spine, 2);
        core::Mat4 rolled = spine;
        setColumn(rolled, 0, sx * c - sz * s);
        setColumn(rolled, 2, sz * c + sx * s);
        cam = rolled * spine.inverse() * cam;  // CamProp1 rides on Spine2
        spine = rolled;
    }
    // 0x10076760: the crouch's clock, and its "_Camera" curves' offset of the arms
    // (human_puppet_fps_crouch.cpp). [I] That offset, the rotation lag and the strafe tilt, which
    // move Spine2 with CamProp1 restored, aren't applied (docs/deviations.md T20). It also advances
    // the landing time, below.
    core::Vec3 arms;
    crouchClock(dt, arms);
    // 0x10076760's free look: +0x73C toward the yaw from the look to the sight (+0x6C0) and +0x740
    // toward the pitch (+0x6A0) at m_IK_Rotation_Blend·dt in the view mode 1 (a ladder's), back
    // toward 0 in the others; turned by them × the mode's blend (1 − it in the others), CamProp1's
    // owner matrix turns: half about the object's Z and half about its own (the two rotations
    // slerped at 0.5, 0x102FEFB0), then about its own X by the pitch; set back into the skeleton
    // (SKL_OwnerSet(CamProp1)), so the view looks around and the arms don't follow. (The offsets
    // that move Spine2, the rotation lag and the strafe tilt, aren't mirrored: T20.)
    {
        f32 k = rotationBlend_ * dt;
        if (k < 0.0f) k = 0.0f;
        if (1.0f - k < 0.0f) k = 1.0f;
        if (viewMode_ == 1) {
            freeLookYawIk_ = (freeLookYaw_ - freeLookYawIk_) * k + freeLookYawIk_;
            freeLookPitchIk_ = (pitch_ - freeLookPitchIk_) * k + freeLookPitchIk_;
        } else {
            freeLookYawIk_ = -freeLookYawIk_ * k + freeLookYawIk_;
            freeLookPitchIk_ = -freeLookPitchIk_ * k + freeLookPitchIk_;
        }
        const f32 b = viewMode_ == 1 ? viewBlend_ : 1.0f - viewBlend_;
        const f32 yaw = freeLookYawIk_ * b, pitch = freeLookPitchIk_ * b;
        if (1e-07f < std::fabs(yaw) || 1e-07f < std::fabs(pitch)) {
            if (viewMode_ == 1) {
                const core::Vec3 t{cam.at(0, 3), cam.at(1, 3), cam.at(2, 3)};
                const f32 c = std::cos(yaw), s = std::sin(yaw);
                // F: each axis turned about the object's Z (M · Rz in the DLL's rows)
                core::Mat4 f = cam;
                for (int axis = 0; axis < 3; axis++) {
                    const core::Vec3 a = column(cam, axis);
                    setColumn(f, axis, {a.x * c - a.y * s, a.x * s + a.y * c, a.z});
                }
                // L: X and Y turned about its own Z
                core::Mat4 l = cam;
                const core::Vec3 x = column(cam, 0), y = column(cam, 1);
                setColumn(l, 0, x * c + y * s);
                setColumn(l, 1, y * c - x * s);
                core::Mat4 m = matrixSlerp(f, l, 0.5f);
                const f32 pc = std::cos(pitch), ps = std::sin(pitch);
                const core::Vec3 my = column(m, 1), mz = column(m, 2);
                setColumn(m, 1, my * pc + mz * ps);
                setColumn(m, 2, mz * pc - my * ps);
                m.at(0, 3) = t.x;
                m.at(1, 3) = t.y;
                m.at(2, 3) = t.z;
                cam = m;
            }
            ai.SKL_OwnerSet(skeleton_, headJoint_, &cam);
        }
    }

    // The view's pitch, times the view mode's blend (written back): Spine2 turns so that CamProp1
    // turns about owner X through the camera point (FUN_103000A0 on CamProp1, then Spine2 =
    // Spine2 x CamProp1^-1 x the turned CamProp1), then Spine2 slides forward and down; set into
    // the skeleton (SKL_OwnerSet(Spine2)), it carries the arms, the head and CamProp1 under it,
    // where the camera reads it. [I] The inverse is core::Mat4's (the DLL's FUN_1005F560 is an
    // affine one by cofactors) and the products' arithmetic order isn't the DLL's; the run roll,
    // which the game sets into the skeleton before (SKL_OwnerRotationSet(Spine2) in 0x10078E90),
    // reaches it only through this set (docs/deviations.md T20).
    const f32 p = (viewMode_ == 0 ? viewBlend_ : 1.0f - viewBlend_) * pitch_;
    pitch_ = p;
    const f32 c = std::cos(p), s = std::sin(p);
    const core::Mat4 spineInCam = cam.inverse() * spine;  // Spine2 in CamProp1's frame
    for (int axis = 0; axis < 3; axis++) {
        const core::Vec3 a = column(cam, axis);
        setColumn(cam, axis, {a.x, a.y * c - a.z * s, a.y * s + a.z * c});
    }
    spine = cam * spineInCam;
    spine.at(1, 3) -= p * 0.2f;
    spine.at(2, 3) -= (1.0f - c) * 0.2f;
    ai.SKL_OwnerSet(skeleton_, kSpine2, &spine);

    // 0x10076760: the landing curves' clock
    if (0.0f <= landT_) {
        landT_ += dt;
        if ((landingHips_ ? ai.MTH_FloatCurveMaxXGet(landingHips_) : 0.0f) < landT_) landT_ = landCoef_ = -1.0f;
    }
}

}  // namespace rabbids
