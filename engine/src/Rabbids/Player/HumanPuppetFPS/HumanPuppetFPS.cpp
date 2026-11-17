#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"

#include <cmath>

#include "Gear/Logging/Log.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Math/ik_arm.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Puppet/ActionMaps.h"
#include "Rabbids/Effects/sfx_manager.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

// HumanPuppetFPS (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   HumanPuppetFPS.cpp               (no class of its own)
//   HumanPuppetFPS.cpp (no class of its own)
//   HumanPuppetFPS.cpp       (no class of its own)
//   HumanPuppetFPS.cpp    (no class of its own)

namespace Rabbids {

namespace {

constexpr i64 kSpine2 = 0x1630ABF4;  // the bone the IK turns (0x10079530, 0x10078E90)

// The shoulders the deep water's blend sets (0x10079530: SKL_OwnerGet / Set, sign-extended)
constexpr i64 kLeftShoulder = 0x2D4660A8, kRightShoulder = i64(i32(0xF60647E5u));

// The component classes the puppet's init asks its object for (OBJ_MDFGet)
constexpr i64 kSkeleton = 6, kDyn = 0x15;

Gear::Vec3 column(const Gear::Mat4& m, int c) { return {m.at(0, c), m.at(1, c), m.at(2, c)}; }
void setColumn(Gear::Mat4& m, int c, Gear::Vec3 v) {
    m.at(0, c) = v.x;
    m.at(1, c) = v.y;
    m.at(2, c) = v.z;
}

}  // namespace

HumanPuppetFPS::HumanPuppetFPS(const reflx::View& puppet) {
    Tuning t(puppet, kClassName);
    weaponFieldsRead(puppet.base("rabbids::Puppet"));
    ragdollFieldRead(puppet.base("rabbids::Puppet"));  // the same registration's m_bAuthorize* (+0x44, +0x45)
    humanFieldsRead(puppet.base("rabbids::HumanPuppet"));  // the templates (0x10072FF0)
    idleVariationsRead(puppet);
    actions_.variationEnable();  // the first person's vt+0x148 (0x10076290)
    steering_.load(puppet.structField("m_Steering"));
    steering_.snapToGround = true;  // the puppet's init (vt+0x14, 0x1007B560) sets the steering's +0x23C
    m_SoftCol.load(puppet.structField("m_SoftCol"));
    m_View_VerticalLookAtMax_Up = t.f("m_View_VerticalLookAtMax_Up");
    lookDown_ = t.f("m_View_VerticalLookAtMax_Down");
    m_IK_RunRollEffect_AngleFromRotationSpeed = curveGet(t.key("m_IK_RunRollEffect_AngleFromRotationSpeed"));
    m_IK_RunRollEffect_DelayToReachMaxAngleFromZero = t.f("m_IK_RunRollEffect_DelayToReachMaxAngleFromZero");
    m_IK_Rotation_Blend = t.f("m_IK_Rotation_Blend");
    m_IK_Landing_CoefCurve = curveGet(t.key("m_IK_Landing_CoefCurve"));
    m_IK_Landing_HipsCurve = curveGet(t.key("m_IK_Landing_HipsCurve"));
    m_IK_DeepWater_VerticalRotationCurve = curveGet(t.key("m_IK_DeepWater_VerticalRotationCurve"));
    m_IK_DeepWater_VerticalPositionCurve = curveGet(t.key("m_IK_DeepWater_VerticalPositionCurve"));
    recoilDefaultsRead(puppet);
    armsFieldsRead(puppet);

    // The animation's stamina weights (0x1007A8A0)
    m_Animation_StaminaBlendFilter_Resting = curveGet(t.key("m_Animation_StaminaBlendFilter_Resting"));
    m_Animation_StaminaBlendFilter_Running = curveGet(t.key("m_Animation_StaminaBlendFilter_Running"));

    // The footsteps (0x10075D60)
    m_Footsteps_DelayToPlayFSFromSpeed = curveGet(t.key("m_Footsteps_DelayToPlayFSFromSpeed"));
    m_Footsteps_FolleyDelay = t.f("m_Footsteps_FolleyDelay");
    m_SpinningTopFootsteps_ScuffFrequency = u8(t.u("m_SpinningTopFootsteps_ScuffFrequency"));
    m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed =
        curveGet(t.key("m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed"));

    // The camera bone: m_HeadFrame_JointIndex, a bone name hash (CamProp1), which the DLL pushes
    // sign-extended
    m_HeadFrame_JointIndex = i64(i32(t.u("m_HeadFrame_JointIndex")));

    // The crouch's curves (X, Y, Z)
    auto curves3 = [&](const char* name, MathCurve** out) {
        for (size_t i = 0; i < 3 && i < puppet.arraySize(name); i++)
            if (auto key = puppet.keyElement(name, i)) out[i] = curveGet(*key);
    };

    curves3("m_IK_CrouchingUp_CameraCurve", m_IK_CrouchingUp_CameraCurve);
    curves3("m_IK_CrouchingDown_CameraCurve", m_IK_CrouchingDown_CameraCurve);
    curves3("m_IK_CrouchingUp_HipsCurve", m_IK_CrouchingUp_HipsCurve);
    curves3("m_IK_CrouchingDown_HipsCurve", m_IK_CrouchingDown_HipsCurve);
    user_.puppet = this;
}

HumanPuppetFPS::~HumanPuppetFPS() {
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userRemove(&user_);
}

void HumanPuppetFPS::start() {
    // 0x1007B520: the listener (+0x300) on event 0x2000 (LyNUserManagerInterface vt+0xC)
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userAdd(&user_, LyNUserManagerInterface::kObjectPassEnd);
}

void HumanPuppetFPS::objectPassEnd() {
    // 0x1007B6D0: while the object applies (vt+0x68), the other puppet's object at this object's
    // position (vt+0x1B4, 0x10072810: its vt+0x1C with this one's vt+0x18); then the water ray
    if (object->controlAppliedGet())
        if (HumanPuppet* o = other(); o && o->object) {
            const Gear::Vec3 p = object->posGet();
            o->object->posSet(&p);
        }
    waterRay();  // 0x102754D0
}

void HumanPuppetFPS::init() {
    // 0x1007B560 -> 0x10072C50 -> 0x10263C20 -> the base's init (0x10275DC0): the object's action
    // kit (+0xE4), the generic-action map (vt+0x144) and the action tree; its water fields
    actions_.init(object, &genericActionsGet);
    waterReset();

    // 0x10072C50's own part (HumanPuppet): the control flag 0x40000, the templates' copies
    humanInit();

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

    // (its ten draws of the random table; [I] its DYN's gravity and sphere 0 off, DYN_GravitySet and
    // DYN_ZDMFlagsSet, aren't mirrored for the player: the steering's push sets both every frame)
    steering_.bind(this, dyn_);
    steering_.initVariations();

    // 0x1007B5E8: the soft collision (0x100130E0 with its reflected bits 2 and curve): the zone of
    // ID 11 the zombies' zones push against
    m_SoftCol.init(object);

    // Callback_Action_AfterApply on the action kit, run right after its apply (0x1000B2E0 with
    // id 0x2FFFF)
    g_ai_EngineInterface->callbackAdd(actions_.kit(), ai::kCallbackAfterApply, modifier, &callbackActionAfterApply);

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
    scuffCount_ = m_SpinningTopFootsteps_ScuffFrequency;
}

PlayableActor* HumanPuppetFPS::actor() const {
    // (the first-person puppet's actor is the player's)
    return static_cast<PlayableActor*>(actor_);
}

void HumanPuppetFPS::rumbleSignal(i32 id) {
    // 0x100747E0 -> actor vt+0x14C (0x100E7890): only id 0 supplies a descriptor.
    if (id == 0)
        if (PlayableActor* a = actor()) a->rumbleDefault();
}

void HumanPuppetFPS::setMatrix(const Gear::Mat4& m) {
    HumanPuppet::setMatrix(m);
    lookDirty_ = true;
}

Gear::Mat4 HumanPuppetFPS::headFrame() const {
    Gear::Mat4 m;
    g_AIFunctionTable->SKL_GlobalGet(skeleton_, m_HeadFrame_JointIndex, &m);
    return m;
}

void HumanPuppetFPS::place(const SteeringTarget& cmd) {
    // vt+0xD8 (0x1007A850) -> 0x10072BF0 (HumanPuppet::place: 0x10275080, then the other puppet's)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    HumanPuppet::place(cmd);
    lookDirty_ = true;
    steering_.reset(cmd, dyn_, ai.TIME_GetDT(), object, groundTimer_, actions_.customFlags());  // 0x10282410
    if (skeleton_) ai.SKL_GlobalGet(skeleton_, m_HeadFrame_JointIndex, &headCache_);  // +0x6D8
}

void HumanPuppetFPS::depthRangeSet(bool on, bool shapes) {
    // vt+0x14C (0x1007B210): every visual (class 3) of the table's shape objects, or, without a
    // table, Puppet's (0x10275430, the object's own)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 set = on ? 0x100 : 0, clear = on ? 0 : 0x100;
    auto visuals = [&](OBJ* o) {
        const i64 n = ai.OBJ_MdfCountGet(o);
        for (i64 r = 0; r < n; r++)
            if (MDF* m = ai.OBJ_MdfByRankGet(o, r); m && ai.MDF_GetType(m) == 3) ai.VIS_DrawMaskSet(m, set, clear);
    };

    if (!table_) {
        Puppet::depthRangeSet(on, shapes);
        return;
    }

    const i64 count = ai.TBL_NumShapeObjsGet(table_);
    if (count <= 0) return;
    std::vector<OBJ*> objs(size_t(count), nullptr);
    ai.TBL_ShapeObjsGet(table_, objs.data(), count);
    for (OBJ* o : objs)
        if (o) visuals(o);
}

void HumanPuppetFPS::setGait(int gait) {
    gait_ = gait;
    steering_.running = gait == 1;
}

void HumanPuppetFPS::lookSet(Gear::Vec3 look, Gear::Vec3, f32 pitch) {
    // 0x1007A720. (The up, +0x6B4, is the one look() rebuilds from the pitch: [I] not kept apart.)
    look_ = look;
    pitch_ = pitch;
}

void HumanPuppetFPS::pitchEase(f32 dt) {
    // 0x100F68A0: t = dt * 5, 1 once it passes 1; +0x6A4 set (the look rebuilt by 0x1007A630, look());
    // +0x6A0 = -pitch * t + pitch
    f32 t = dt * 5.0f;
    if (1.0f - t < 0.0f) t = 1.0f;
    lookDirty_ = true;
    pitch_ = -pitch_ * t + pitch_;
    look();  // 0x1007A630
}

Gear::Vec3 HumanPuppetFPS::look() {
    // vt+0xFC (0x10076670 -> 0x1007A630): when the pitch changed (+0x6A4), the up pitched about the
    // body's X (+0x6B4), crossed with X
    if (lookDirty_) {
        const Gear::Mat4 m = matrix();
        const Gear::Vec3 x = column(m, 0);
        const Gear::Vec3 u = rotateCW(column(m, 2), pitch_ * -1.0f, x);

        lookDirty_ = false;
        look_ = {u.y * x.z - u.z * x.y, u.z * x.x - u.x * x.z, u.x * x.y - u.y * x.x};
    }

    return look_;
}

Gear::Vec3 HumanPuppetFPS::lookUp() {
    // vt+0x100 (0x10076660): +0x6B4, which 0x1007A630 rebuilds with the look. [I] Not kept apart:
    // rebuilt here as look() does
    const Gear::Mat4 m = matrix();
    return rotateCW(column(m, 2), pitch_ * -1.0f, column(m, 0));
}

void HumanPuppetFPS::updateLook(f32 dt) {
    // vt+0x6C (0x1007AEC0). (OBJ_ZoomSet(object, +0x3C) first: the object's zoom, not mirrored.)
    // The sight steering (0x1027F1E0 -> 0x1027E6E0) turns the object's matrix toward the target's
    // sight: the walk and run behaviours ask it exactly (command +0x80, target +0x50), the
    // interactions at the sight's turn rates
    Gear::Mat4 m = matrix();  // vt+0x3C
    steering_.sight(m, target_, dt, actions_.customFlags(), actions_.kit());
    object->matrixSetM44(&m);  // vt+0x40
    const f32 oldPitch = pitch_;
    yawSpeed_ = steering_.yawRate();  // +0x268 = the steering's +0x204

    // The view's pitch: the target's look, clamped. (With a game flag's bit 12, [DAT_10379E8C +
    // 0x10CC] + 0x84, it follows a curve toward a script's pitch instead; and the view mode +0x6C4
    // == 1 keeps the look's own: [I] neither for the player.)
    f32 p = std::asin(std::fmin(1.0f, std::fmax(-1.0f, target_.look.z)));
    if (p - lookDown_ < 0.0f) p = lookDown_;
    if (m_View_VerticalLookAtMax_Up - p < 0.0f) p = m_View_VerticalLookAtMax_Up;
    pitch_ = p;
    if (viewMode_ == 1) {
        // The free look (the ladder's): the pitch the target's look's, unclamped, and +0x6C0 the
        // angle from the look's horizontal part (FUN_103012D0, against the body's up) to the sight
        // (MTH_VecAngle about the up). The IK turns CamProp1 by them (0x10076760's mode-1 branch:
        // +0x73C / +0x740, below).
        pitch_ = std::asin(std::fmin(1.0f, std::fmax(-1.0f, target_.look.z)));
        const Gear::Mat4 mm = matrix();
        const Gear::Vec3 up{mm.at(0, 2), mm.at(1, 2), mm.at(2, 2)}, sight{mm.at(0, 1), mm.at(1, 1), mm.at(2, 1)};
        const f32 l = std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
        const Gear::Vec3 n = l == 0.0f ? Gear::Vec3{} : Gear::Vec3{up.x / l, up.y / l, up.z / l};
        const Gear::Vec3 v = target_.look;
        const f32 d = v.x * n.x + v.y * n.y + v.z * n.z;
        const Gear::Vec3 h{v.x - d * n.x, v.y - d * n.y, v.z - d * n.z};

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

void HumanPuppetFPS::update(f32 dt) {
    // vt+0x48 (0x10071BE0 -> 0x10272E20): the delegate, when it has a function (the commode's follow)
    delegateRun();

    // The object's DYN (component 2) applied just before, with the speed the steering set last
    // frame. With collision it may put back the old transform's rotation (a contact's matrix is
    // the old transform moved, docs/formats/physics.md 2.4): the old transform is last frame's
    // end, which already has last frame's turn.
    // vt+0x4C (0x10271390): the kit merge when asked (+0x2A8 -> vt+0x190), then vt+0x160
    // (0x10272690): the ground timer
    if (kitMergeRequested_) kitMerge();
    groundTimerUpdate(dt);

    // vt+0x6C (0x1007AEC0): the turn and the pitch; then vt+0x78 (0x1007A8A0) the animation's
    // action and its weights, for the action kit (component 9), which applies next, then its
    // callback.
    updateLook(dt);
    animationUpdate(dt);
}

void HumanPuppetFPS::kitMerge() {
    // vt+0x190 (0x10074960): the request cleared, then actions 20 to 100 of the puppet's kit
    // replaced, every slot (ACT_KitMerge flags 0: the source's empty slots empty the puppet's).
    // The source with a weapon held (+0x27C) is its object's action kit of ID 5 (OBJ_MDFGetByID);
    // with the game flags' bit 12 its kit of ID 7's filled slots go in after ([I] the flags are 0).
    // Without a weapon it is the first action kit of the player's first-person fixed part (the
    // playable actor's vt+0x208(1), 0x100DF670: Player_Fixed_Part_First.obj, the template this
    // puppet's own kit was copied from), which puts the unarmed actions back; the puppet's own
    // kit, which changes nothing, only when there is no actor or no fixed part.
    constexpr i64 kActionKit = 0xF;
    constexpr i64 kWeaponKitId = 5;
    constexpr i64 kFirstWeaponAction = 20;
    constexpr i64 kLastWeaponAction = 100;
    constexpr i64 kEverySlot = 0;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* kit = actions_.kit();
    kitMergeRequested_ = false;

    MDF* source = kit;
    if (weapon_) {
        source = ai.OBJ_MDFGetByID(weapon_->object, kActionKit, kWeaponKitId);
    } else if (PlayableActor* playable = actor()) {
        if (OBJ* fixedPart = playable->puppetFixedPart(1)) {
            if (MDF* unarmed = ai.OBJ_MDFGet(fixedPart, kActionKit, 0)) source = unarmed;
        }
    }

    if (source) ai.ACT_KitMerge(kit, source, kEverySlot, kFirstWeaponAction, kLastWeaponAction);
}

void HumanPuppetFPS::animationUpdate(f32 dt) {
    // 0x1007A8A0: the variations' timer (0x100765B0), the per-frame request (0x102751A0 ->
    // vt+0x134), then the current action's weights: the speed (+0x264), the gait's maximum speed
    // (vt+0xA4), the actor's stamina and crouch speed factor
    idleVariationsUpdate(dt);
    actions_.request(dt, object);
    PuppetAnimationInputs in;
    in.speed = speed_;
    in.maxSpeed = maxSpeed();
    in.stamina = actor_ ? actor()->stamina() : 1.0f;
    in.restCurve = m_Animation_StaminaBlendFilter_Resting;
    in.runCurve = m_Animation_StaminaBlendFilter_Running;
    if (actor_) in.crouchSpeedFactor = actor()->crouchSpeedFactor();
    actions_.variablesSet(in);
}

void HumanPuppetFPS::playAction(i32 action, bool b1, bool b2, i32 flags) {
    // vt+0x128 (0x100762D0): 0x10072320 (HumanPuppet::playAction: Puppet::PlayAction 0x10273710,
    // then the other puppet's); then the action's idle variations are armed from
    // m_GenericActionVariations
    const i32 previous = actions_.action();
    HumanPuppet::playAction(action, b1, b2, flags);
    idleVariationsArm(previous, action);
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
    // 0x10074AE0: the soft collision's push (0x10012C60, 0x10012D00) times the maximum speed
    // (vt+0xA4); then the steering (0x1027F580; its five speed variations, 0x102824B0, keep their
    // fixed coefficient) measures what the DYN did this frame, follows the target while the puppet
    // has a command (0x10272BF0; 0x10282610's wobble is off for the player's blocks), or slows down,
    // adds the push, clamps and corrects toward the target's error
    Gear::Vec3 push{};
    if (m_SoftCol.applied()) {
        const Gear::Vec3 p = m_SoftCol.compute(1.0f);
        const f32 m = maxSpeed();
        push = {p.x * m, p.y * m, p.z * m};
    }

    steering_.update(dt, push, 0.0f);

    // 0x1027FAF0: the root motion (unless +0x21C), then the DYN's values and speed, which it
    // applies next frame; 0x10280C20 clears the per-frame states
    steering_.afterAnim(dt);
    steering_.frameEnd();

    // +0x264, the speed the next frame's animation weights use: the steering's measured speed
    // (+0x500, 0x10074BF2)
    speed_ = steering_.measuredSpeed();
    footsteps(dt);  // 0x10075D60
    ik(dt);

    // CamProp1's world matrix cached at +0x6D8 (SKL_GlobalGet with m_HeadFrame_JointIndex), which
    // the torch reads at the end of the object pass
    if (skeleton_) g_AIFunctionTable->SKL_GlobalGet(skeleton_, m_HeadFrame_JointIndex, &headCache_);

    // 0x10276F90: the repulsive zone of its MOTION 0 (Puppet_HM_First_Repulsive_zone.mtn) switched
    // on with m_bAuthorizeForcefield (the player's: 1) unless fully ragdolled (+0x282, which the
    // player's puppet never updates: clear), so it pushes while the puppet is applied
    repulsiveZonesUpdate();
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

    handIk();  // 0x10077BB0, after the view blend (0x100795AC)

    // FUN_10077E10: the crouch, then the landing, move the hips (SKL_OwnerTranslationSet), which
    // carry the upper body: Spine2 and CamProp1 are under them
    Gear::Vec3 hips;
    crouchUpdate(hips);
    const bool inAir = this->inAir();  // vt+0x180
    if (inAir) airTime_ += dt;
    if (landT_ < 0.0f) {
        if (!inAir) {
            // After more than 0.3 s in the air, with the actor's landing reactions on (+0xC70; the
            // vault turns them off) and the action without custom flag 0x20
            if (0.3f < airTime_ && 0.0f < landCoef_) {
                bool coef = false;
                if (actor_ && actor()->landingReactions()) {
                    landT_ = 0;
                    if ((actions_.customFlags() & 0x20u) == 0) {
                        landCoef_ = evalCurve(m_IK_Landing_CoefCurve, landCoef_, 0.0f);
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

    if (0.0f <= landT_) hips.z += evalCurve(m_IK_Landing_HipsCurve, landT_, 0.0f) * landCoef_;
    if (!inAir) airTime_ = 0;
    constexpr i64 kHips = i64(i32(0xDED10611u));
    if (std::fabs(hips.x) > 0.001f || std::fabs(hips.y) > 0.001f || std::fabs(hips.z) > 0.001f) {  // MTH_VecNullToler
        Gear::Vec3 h;
        ai.SKL_OwnerTranslationGet(skeleton_, kHips, &h);
        h = {h.x + hips.x, h.y + hips.y, h.z + hips.z};
        ai.SKL_OwnerTranslationSet(skeleton_, kHips, &h);
    }

    Gear::Mat4 spine, cam;
    ai.SKL_OwnerGet(skeleton_, kSpine2, &spine);
    ai.SKL_OwnerGet(skeleton_, m_HeadFrame_JointIndex, &cam);

    // FUN_10078E90: while running, the upper body rolls into turns, about Spine2's forward axis
    f32 target = 0;
    if (gait_ == 1)
        target = (yawSpeed_ < 0.0f ? -1.0f : 1.0f) *
                 evalCurve(m_IK_RunRollEffect_AngleFromRotationSpeed, std::fabs(yawSpeed_), 0.0f) * -1.0f;
    const f32 maxY = m_IK_RunRollEffect_AngleFromRotationSpeed
                         ? ai.MTH_FloatCurveMaxYGet(m_IK_RunRollEffect_AngleFromRotationSpeed)
                         : 0.0f;
    roll_ = moveToward(roll_, target, (maxY * dt) / m_IK_RunRollEffect_DelayToReachMaxAngleFromZero);
    if (roll_ != 0.0f) {
        const f32 c = std::cos(roll_), s = std::sin(roll_);
        const Gear::Vec3 sx = column(spine, 0), sz = column(spine, 2);
        Gear::Mat4 rolled = spine;

        setColumn(rolled, 0, sx * c - sz * s);
        setColumn(rolled, 2, sz * c + sx * s);
        cam = rolled * spine.inverse() * cam;  // CamProp1 rides on Spine2
        spine = rolled;
    }

    // 0x10078E90's strafe: Spine2 tilts into the strafe (HumanPuppetFPSArms.cpp)
    strafeTilt(dt, spine);

    // 0x10076760: the arms' offsets (the strafe's and the turns' lag, the crouch's and the landing's
    // camera curves; HumanPuppetFPSArms.cpp, HumanPuppetFPSMotion.cpp) and the free look's
    // angles × the view mode's blend (1 − it in the modes other than 1). When the strafe is on, the
    // offset isn't null within 0.001 or an angle passes 1e-7: the offset into the object's axes
    // (OBJ_VecGlobalToLocal) added to CamProp1's translation; in the view mode 1 (a ladder's)
    // CamProp1's owner matrix turned by the free look: half about the object's Z and half about its
    // own (the two rotations slerped at 0.5, 0x102FEFB0), then about its own X by the pitch, its
    // translation kept; Spine2 moved by the offset and set into the skeleton (with the roll and the
    // tilt it holds), CamProp1's translation back by it and set (SKL_OwnerSet): the arms and the gun
    // move, not the view.
    {
        Gear::Vec3 arms{};  // (DAT_1039A3B0)
        const bool force = armsOffset(dt, arms);
        const f32 b = viewMode_ == 1 ? viewBlend_ : 1.0f - viewBlend_;
        const f32 yaw = freeLookYawIk_ * b, pitch = freeLookPitchIk_ * b;

        // MTH_VecNullToler
        const bool offset = std::fabs(arms.x) > 0.001f || std::fabs(arms.y) > 0.001f || std::fabs(arms.z) > 0.001f;
        if (force || offset || 1e-07f < std::fabs(yaw) || 1e-07f < std::fabs(pitch)) {
            Gear::Vec3 o;
            ai.OBJ_VecGlobalToLocal(object, &arms, &o);
            cam.at(0, 3) = o.x + cam.at(0, 3);
            cam.at(1, 3) = o.y + cam.at(1, 3);
            cam.at(2, 3) = o.z + cam.at(2, 3);
            if (viewMode_ == 1) {
                const Gear::Vec3 t{cam.at(0, 3), cam.at(1, 3), cam.at(2, 3)};
                const f32 c = std::cos(yaw), s = std::sin(yaw);

                // F: each axis turned about the object's Z (M · Rz in the DLL's rows)
                Gear::Mat4 f = cam;
                for (int axis = 0; axis < 3; axis++) {
                    const Gear::Vec3 a = column(cam, axis);
                    setColumn(f, axis, {a.x * c - a.y * s, a.x * s + a.y * c, a.z});
                }

                // L: X and Y turned about its own Z
                Gear::Mat4 l = cam;
                const Gear::Vec3 x = column(cam, 0), y = column(cam, 1);
                setColumn(l, 0, x * c + y * s);
                setColumn(l, 1, y * c - x * s);
                Gear::Mat4 m = matrixSlerp(f, l, 0.5f);
                const f32 pc = std::cos(pitch), ps = std::sin(pitch);
                const Gear::Vec3 my = column(m, 1), mz = column(m, 2);

                setColumn(m, 1, my * pc + mz * ps);
                setColumn(m, 2, mz * pc - my * ps);
                m.at(0, 3) = t.x;
                m.at(1, 3) = t.y;
                m.at(2, 3) = t.z;
                cam = m;
            }

            // (Spine2 set first, as the DLL does: CamProp1 under it keeps its own owner matrix)
            spine.at(0, 3) = spine.at(0, 3) + o.x;
            spine.at(1, 3) = spine.at(1, 3) + o.y;
            spine.at(2, 3) = spine.at(2, 3) + o.z;
            ai.SKL_OwnerSet(skeleton_, kSpine2, &spine);
            cam.at(0, 3) = cam.at(0, 3) - o.x;
            cam.at(1, 3) = cam.at(1, 3) - o.y;
            cam.at(2, 3) = cam.at(2, 3) - o.z;
            ai.SKL_OwnerSet(skeleton_, m_HeadFrame_JointIndex, &cam);
        }
    }

    // (0x1007967D..: the shoulders' owner matrices as the offsets left them, for the deep water's
    // blend below)
    Gear::Mat4 shouldersBefore[2];
    ai.SKL_OwnerGet(skeleton_, kLeftShoulder, &shouldersBefore[0]);
    ai.SKL_OwnerGet(skeleton_, kRightShoulder, &shouldersBefore[1]);

    // The view's pitch, times the view mode's blend (written back): Spine2 turns so that CamProp1
    // turns about owner X through the camera point (FUN_103000A0 on CamProp1, then Spine2 =
    // Spine2 x CamProp1^-1 x the turned CamProp1), then Spine2 slides forward and down; set into
    // the skeleton (SKL_OwnerSet(Spine2)), it carries the arms, the head and CamProp1 under it,
    // where the camera reads it. [I] The inverse is core::Mat4's (the DLL's FUN_1005F560 is an
    // affine one by cofactors) and the products' arithmetic order isn't the DLL's; the run roll,
    // which the game sets into the skeleton before (SKL_OwnerRotationSet(Spine2) in 0x10078E90),
    // reaches it only through this set (docs/deviations.md T20).
    f32 p = (viewMode_ == 0 ? viewBlend_ : 1.0f - viewBlend_) * pitch_;
    pitch_ = p;

    // The recoil's kick (HumanPuppetFPSMotion.cpp) on top of the view's pitch, which keeps none
    // of it; then CamProp1 turned about owner X by the pitch (0x103000A0 with DAT_1035C0D0) and
    // about owner Z by the kick's yaw (DAT_1035C0E8: [I] the yaw is 0 for every weapon mirrored,
    // docs/known-bugs.md #57, so its sense isn't checked)
    f32 yaw = 0.0f;
    recoil(dt, p, yaw);
    recoilPitch_ = p - pitch_;
    recoilYaw_ = yaw;
    const f32 c = std::cos(p), s = std::sin(p);
    const Gear::Mat4 spineInCam = cam.inverse() * spine;  // Spine2 in CamProp1's frame
    for (int axis = 0; axis < 3; axis++) {
        const Gear::Vec3 a = column(cam, axis);
        setColumn(cam, axis, {a.x, a.y * c - a.z * s, a.y * s + a.z * c});
    }

    if (yaw != 0.0f) {
        const f32 yc = std::cos(yaw), ys = std::sin(yaw);
        for (int axis = 0; axis < 3; axis++) {
            const Gear::Vec3 a = column(cam, axis);
            setColumn(cam, axis, {a.x * yc - a.y * ys, a.x * ys + a.y * yc, a.z});
        }
    }

    spine = cam * spineInCam;
    spine.at(1, 3) -= p * 0.2f;
    spine.at(2, 3) -= (1.0f - c) * 0.2f;
    ai.SKL_OwnerSet(skeleton_, kSpine2, &spine);

    // 0x1007A222..0x1007A4A9: in deep water (0x10273F60; the bag held over the head, behaviour
    // 0x58) the shoulders come back part of the way to where they were before the pitch carried
    // them: each one's rotation slerped from the one before toward the one now by the rotation
    // curve at the pitch (0x102FEFB0), its translation (before + (now − before) × the position
    // curve at the pitch, within 0..1), set (SKL_OwnerSet); docs/gameplay/water.md 4
    Gear::Mat4 shouldersNow[2];
    ai.SKL_OwnerGet(skeleton_, kLeftShoulder, &shouldersNow[0]);
    ai.SKL_OwnerGet(skeleton_, kRightShoulder, &shouldersNow[1]);
    if (inDeepWater()) {
        const f32 tp = ai.MTH_FloatCurve(m_IK_DeepWater_VerticalPositionCurve, pitch_);  // +0x648 (0x10011490)
        const f32 tr = ai.MTH_FloatCurve(m_IK_DeepWater_VerticalRotationCurve, pitch_);  // +0x640
        for (int i = 0; i < 2; i++) {
            f32 f = 0.0f <= tp ? tp : 0.0f;
            if (!(0.0f <= 1.0f - tp)) f = 1.0f;
            const Gear::Mat4& b = shouldersBefore[i];
            const Gear::Mat4& a = shouldersNow[i];
            const Gear::Vec3 t{(a.m[12] - b.m[12]) * f + b.m[12], (a.m[13] - b.m[13]) * f + b.m[13],
                               (a.m[14] - b.m[14]) * f + b.m[14]};
            Gear::Mat4 m = matrixSlerp(b, a, tr);

            m.m[12] = t.x;
            m.m[13] = t.y;
            m.m[14] = t.z;
            ai.SKL_OwnerSet(skeleton_, i == 0 ? kLeftShoulder : kRightShoulder, &m);
        }
    }
}

// rabbids::HumanPuppetFPS's generic actions: its map (vt+0x144, 0x10074D10), which PlayGenericAction
// (vt+0x140, Puppet 0x10273790, Rabbids/Puppet/Puppet.h) reads. docs/player.md, Interactions.
namespace {

// 0x10074D10's list: (generic id, kit action), each added for category 0 without reuse, in this
// order
constexpr struct {
    u32 generic;
    i32 action;
} kGenericActions[] = {
    {0x20001, 0x26},    {0x20002, 0x26},    {0x20003, 0x26},    {0x2002D, 0x2C},    {0x2002E, 0x2C},
    {0x2002F, 0x35},    {0x20031, 0x26},    {0x80000, 0x50},    {0x100000, 0x2},    {0x10001C, 0x3},
    {0x10001D, 0x4},    {0x1000000, 0xE6},  {0x1000001, 0xE6},  {0x1000002, 0x150}, {0x100001E, 0xEA},
    {0x1000003, 0x20},  {0x1000004, 0xE8},  {0x1000005, 0xE9},  {0x100001D, 0xE9},  {0x1000006, 0x14F},
    {0x1000007, 0x150}, {0x1000008, 0x151}, {0x1000009, 0x152}, {0x100000A, 0x15D}, {0x1000011, 0x14D},
    {0x1000012, 0x14E}, {0x100000B, 0x168}, {0x100000C, 0x169}, {0x100000D, 0x16A}, {0x100000E, 0x16B},
    {0x100000F, 0x16C}, {0x1000010, 0x16D}, {0x1000013, 0x172}, {0x1000014, 0x173}, {0x1000015, 0x153},
    {0x1000016, 0x154}, {0x1000017, 0x155}, {0x1000018, 0x156}, {0x1000019, 0x157}, {0x100001A, 0x158},
    {0x100001B, 0x159}, {0x100001C, 0x15A}, {0x100001F, 0x174}, {0x1000020, 0x175}, {0x1000021, 0x176},
    {0x1000022, 0x177}, {0x1000023, 0x178}, {0x1000024, 0x179}, {0x1000025, 0x17A}, {0x1000026, 0x17B},
    {0x1000027, 0x17A}, {0x1000028, 0x17B}, {0x1000029, 0x120}, {0x100002A, 0x121}, {0x100002B, 0x122},
    {0x100002C, 0x11D}, {0x100002D, 0x11E}, {0x100002E, 0x11F}, {0x100002F, 0x123}, {0x1000030, 0x124},
    {0x1000031, 0x125}, {0x1000032, 0x126}, {0x1000033, 0x127}, {0x1000034, 0x128}, {0x1000038, 0x12D},
    {0x1000039, 0x12E}, {0x100003A, 0x12F}, {0x1000035, 0x129}, {0x1000036, 0x12A}, {0x1000037, 0x12B},
    {0x100003D, 0x14F}, {0x100003E, 0x150}, {0x100003F, 0x17C}, {0x1000041, 0x17D}, {0x200001, 0x21},
    {0x200009, 0x25},   {0x200018, 0xF9},   {0x200044, 0xFA},   {0x200014, 0xFC},   {0x20000B, 0xED},
    {0x200016, 0xFE},   {0x20000C, 0xEE},   {0x20001B, 0xEF},   {0x200005, 0x1F},   {0x20000A, 0x32},
    {0x200019, 0xFB},   {0x200015, 0xFD},   {0x20000D, 0xF1},   {0x200017, 0xFF},   {0x20000E, 0xF2},
    {0x200046, 0x10E},  {0x200047, 0x10F},  {0x200048, 0x110},  {0x200049, 0x111},  {0x20001C, 0x190},
    {0x200028, 0x191},  {0x200029, 0x192},  {0x20002A, 0x193},  {0x20001D, 0x195},  {0x20001E, 0x195},
    {0x20001F, 0x195},  {0x20002B, 0x196},  {0x20002C, 0x197},  {0x20002D, 0x198},  {0x200022, 0x106},
    {0x200023, 0x107},  {0x200045, 0x108},  {0x200024, 0x10B},  {0x200025, 0x109},  {0x200026, 0x10A},
    {0x20002E, 0x19A},  {0x20002F, 0x19B},  {0x200030, 0x19C},  {0x200031, 0x19D},  {0x200032, 0x19F},
    {0x200033, 0x1A0},  {0x200034, 0x1A1},  {0x200035, 0x1A2},  {0x200036, 0x1A4},  {0x200037, 0x1A5},
    {0x200038, 0x1A6},  {0x200039, 0x1A7},  {0x20004A, 0x1AE},  {0x20004B, 0x1AF},  {0x20004C, 0x1B0},
    {0x20004D, 0x1B1},  {0x200040, 0x1A9},  {0x200041, 0x1AA},  {0x200042, 0x1AB},  {0x200043, 0x1AC},
};

}  // namespace

GenericActionMap* HumanPuppetFPS::genericActionsGet(MDF* kit) {
    // 0x10074D10: the global map 9 (0x10273CF0), filled once (0x100D1490: while it's empty) from
    // the kit (the variations of each action, 0x100D12F0)
    GenericActionMap& map = GenericActionMap::get(9);
    if (map.empty())
        for (const auto& e : kGenericActions) map.add(kit, e.generic, e.action, 0, false);

    return &map;
}

// rabbids::HumanPuppetFPS's list-4000 spawn (vt+0x58, 0x100746F0): the effect the first-person grab's
// crunch animations (FPS_GRBD_STD_Crunch, FPS_GRBD_STD_FirstCrunch) signal. docs/player.md, The
// survivor's puppets.
void HumanPuppetFPS::effectSpawnSignal(i32 id) {
    // 0x100746F0: nothing without the SFX manager (the AI manager's +0x4C), nor for another id than
    // 0x69. The manager's template of that type (0x1028E7A0) at Neck (0x8023796D): the bone's world
    // matrix (SKL_GlobalGet), a frame whose Z is its Y axis (0x102FFCF0) at its position, linked to
    // the bone (0x102728D0, can be destroyed) -- the third person's 0x1007DA00 for its type 100
    constexpr i32 kCrunchEffect = 0x69;
    constexpr u32 kNeck = 0x8023796D;
    if (id != kCrunchEffect) return;
    const SFXManager* sfx = SFXManager::instance();
    if (!sfx) return;
    const u32 tpl = sfx->templateGet(id);
    if (!tpl) return;
    Gear::Mat4 b;
    g_AIFunctionTable->SKL_GlobalGet(skeleton_, i64(i32(kNeck)), &b);  // (the key's high dword is −1 here)
    Gear::Mat4 m = frameFromZ({b.m[4], b.m[5], b.m[6]});
    m.m[12] = b.m[12];
    m.m[13] = b.m[13];
    m.m[14] = b.m[14];
    effectSpawn(tpl, kNeck, &m, true);
}

// The first-person puppet's lower body (HumanPuppetFPS vt+0x54, 0x10074860, after the base's
// signals): the survivor's outfit has a lower body (the legs), which the first-person set-up
// hides (Shape_Manager 0x1027B7F0(2, 0)); an animation shows it while it crosses a signal of list
// 6000 that begins (flag 1), and hides it again at one that ends (flag 2); without such a signal,
// the action's custom flag 0x10 shows it, and its absence hides it. docs/player.md, The
// first-person body.
namespace {
constexpr i64 kLowerBodySignals = 6000;
constexpr u32 kBodyPartLowerBody = 2;
}  // namespace

void HumanPuppetFPS::lowerBodyUpdate() {
    // 0x10074860, after FUN_10071D10
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* kit = actions_.kit();  // +0xE4
    bool show = false, hide = false;

    if (!kit || ai.ACT_CurNumSignalsGet(kit, kLowerBodySignals) <= 0) {
        if (actions_.customFlags() & 0x10) {  // vt+0x118
            if (lowerBodyShown_) return;
            show = true;
        } else {
            hide = lowerBodyShown_;
        }
    } else {
        const u32 flags = u32(ai.ACT_CurSignalFlagsGet(kit, kLowerBodySignals, 0));
        if (flags & 1) {
            show = true;
        } else {
            hide = (flags & 2) != 0;
        }
    }

    if (!show && !hide) return;

    // vt+0x94(0) is this puppet; its object's Shape_Manager (0x100717C0)
    Shape_Manager* shapes = instanceOf<Shape_Manager>(object);
    if (!shapes) return;
    shapes->partsShow(kBodyPartLowerBody, show);  // 0x1027B7F0(2, 1 / 0)
    lowerBodyShown_ = show;  // +0x824
}

// The first-person puppet's hand IK (0x10077BB0, the first step of the IK 0x10079530 runs each
// frame): the arm that holds the weapon reaches the weapon's attachment bone.
namespace {

// The chain by the weapon's attach index (0x10053460: 0 the right arm's, 1 the left's): the bone
// above the arm (the shoulder, whose owner matrix the arm's locals are taken against), the upper
// arm, the forearm, the hand and the target, the attachment bone the weapon sits on
// (SKL_OwnerGet keys, sign-extended as SKL_LocalSet's)
struct ArmBones {
    u32 shoulder, arm, foreArm, hand, target;
};

constexpr ArmBones kRightArm{0xF60647E5u, 0x6BB3F727u, 0x7257A1AAu, 0x75F94D30u, 0x63377FDDu};
constexpr ArmBones kLeftArm{0x2D4660A8u, 0xEB830ADAu, 0x89B93A80u, 0xB675F36Cu, 0x0129EEBCu};

i64 key(u32 hash) { return i64(i32(hash)); }

}  // namespace

void HumanPuppetFPS::handIk() {
    // 0x10077BB0. The actor alive (its vt+0xAC's +0x1B4 above 0) and a weapon in hand
    // (+0x27C) whose type (+0x278) is none of the throwables', the unarmed or the tools' (0x12E,
    // 0x12F, 0x53, 0x52, 0x55, 0x51, 6, 0x15, 0x16)
    PlayableActor* owner = actor();
    if (!owner || !(0.0f < owner->healthOf(false)) || !weapon()) return;
    switch (weapon()->weaponType()) {
        case 0x12E:
        case 0x12F:
        case 0x53:
        case 0x52:
        case 0x55:
        case 0x51:
        case 6:
        case 0x15:
        case 0x16:
            return;
        default:
            break;
    }

    const i32 attach = weapon()->attachIndex();  // 0x10053460
    const ArmBones* bones = attach == 0 ? &kRightArm : attach == 1 ? &kLeftArm : nullptr;
    if (!bones) return;

    // The five owner matrices (0x10273E90), the arm solved toward the target (0x10011820), then
    // the three joints' locals against the one before them (the inverse 0x1005F560, the product
    // 0x10012790); the hand takes the target's own frame
    const Gear::Mat4 shoulder = boneOrIdentity(bones->shoulder);
    Gear::Mat4 arm = boneOrIdentity(bones->arm);
    Gear::Mat4 foreArm = boneOrIdentity(bones->foreArm);
    Gear::Mat4 hand = boneOrIdentity(bones->hand);
    const Gear::Mat4 target = boneOrIdentity(bones->target);

    armSolve(arm, foreArm, hand, target);
    const Gear::Mat4 armLocal = mulRows(arm, inverseRows(shoulder));
    const Gear::Mat4 foreArmLocal = mulRows(foreArm, inverseRows(arm));
    const Gear::Mat4 handLocal = mulRows(target, inverseRows(foreArm));
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    ai.SKL_LocalSet(skeleton_, key(bones->arm), &armLocal);
    ai.SKL_LocalSet(skeleton_, key(bones->foreArm), &foreArmLocal);
    ai.SKL_LocalSet(skeleton_, key(bones->hand), &handLocal);

    // (the tools' check: the hand now sits on the target's frame)
    const Gear::Mat4 now = boneOrIdentity(bones->hand);
    const f32 dx = now.m[12] - target.m[12], dy = now.m[13] - target.m[13], dz = now.m[14] - target.m[14];
    handIkGap_ = std::sqrt((dx * dx + dy * dy) + dz * dz);
    handIkRuns_++;
}

}  // namespace Rabbids
