#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"

#include <cmath>

#include "Gear/Logging/Log.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Math/InverseKinematics.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Puppet/ActionMaps.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

// rabbids::HumanPuppetFPS (the first-person body the player's actor drives; header: HumanPuppetFPS.h).
// This file holds the puppet's own part: the constructor (the tuning fields), init / start, the turn and the pitch
// (updateLook, 0x1007AEC0), the animation's weights (0x1007A8A0), the after-apply callback (0x10074AE0) with the
// first-person IK it runs (ik, 0x10079530, cut into its steps), the generic-action map (vt+0x144, 0x10074D10), the
// crunch effect (vt+0x58, 0x100746F0), the lower body's show / hide (vt+0x54, 0x10074860) and the hand IK
// (0x10077BB0). The footsteps, the crouch and the recoil are in HumanPuppetFPSMotion.cpp, the arms' offsets in
// HumanPuppetFPSArms.cpp. docs/player.md: Objects and frame order, Movement, Camera, Footsteps, Interactions.
// Was: human_puppet_fps.cpp, human_puppet_fps_generic_actions.cpp, human_puppet_fps_effects.cpp,
// human_puppet_fps_lower_body.cpp, human_puppet_fps_hand_ik.cpp

namespace Rabbids {

namespace {

// The bones the IK turns (SKL_OwnerGet / Set keys, sign-extended)
constexpr i64 kSpine2 = 0x1630ABF4;           // the bone the IK turns (0x10079530, 0x10078E90)
constexpr i64 kHips = i64(i32(0xDED10611u));  // the hips, which the crouch and the landing move (0x10077E10)

// The shoulders the deep water's blend sets (0x10079530: SKL_OwnerGet / Set, sign-extended)
constexpr i64 kLeftShoulder = 0x2D4660A8;
constexpr i64 kRightShoulder = i64(i32(0xF60647E5u));

// The component classes the puppet's init asks its object for (OBJ_MDFGet)
constexpr i64 kSkeleton = 6;
constexpr i64 kDyn = 0x15;
constexpr i64 kShapeTable = 7;  // the base's init (0x10275DC0): +0x200

// The DYN's crossable bits the player's DYN sets (0x10072500): "player only crossable", 2 and 0x40000000
constexpr i64 kPlayerOnlyCrossable = 0x40000002;

// The first-person depth range (vt+0x14C, 0x1007B210): the draw mask bit set on the visuals (component class 3)
constexpr i64 kDepthRangeDrawMask = 0x100;
constexpr i64 kVisualClass = 3;

// The DYN's collision iterations (0x1007B780: "ten iterations")
constexpr i64 kDynMaxIterations = 10;

// The footstep MODEL sets' volume and pitch: sound global 11 (id 0xA1; docs/player.md, Footsteps)
constexpr i64 kFootstepSoundGlobal = 0xA1;

// The gait (setGait) and the view modes (viewModeSet) the puppet tells apart
constexpr i32 kGaitRun = 1;
constexpr i32 kViewModeNormal = 0;
constexpr i32 kViewModeFreeLook = 1;  // the ladder's: the IK turns CamProp1 by the free look

// The action's custom flags this file reads (PuppetActions::customFlags)
constexpr u32 kCustomFlagLowerBody = 0x10;          // shows the outfit's lower body (0x10074860)
constexpr u32 kCustomFlagNoLandingReaction = 0x20;  // no landing reaction (0x10079530)

// The IK's numbers
constexpr f32 kVecNullTolerance = 0.001f;  // MTH_VecNullToler: a vector this near null counts as null
constexpr f32 kLandingMinAirTime = 0.3f;   // seconds in the air before a landing starts the curves (0x10079530)
constexpr f32 kPitchEaseRate = 5.0f;       // pitchEase: the pitch eased toward 0 by 5 per second (0x100F68A0)
constexpr f32 kSpineSlide = 0.2f;          // how far Spine2 slides forward and down with the pitch (0x10079530)

Gear::Vec3 column(const Gear::Mat4& matrix, int columnIndex) {
    return {matrix.at(0, columnIndex), matrix.at(1, columnIndex), matrix.at(2, columnIndex)};
}

void setColumn(Gear::Mat4& matrix, int columnIndex, Gear::Vec3 value) {
    matrix.at(0, columnIndex) = value.x;
    matrix.at(1, columnIndex) = value.y;
    matrix.at(2, columnIndex) = value.z;
}

}  // namespace

HumanPuppetFPS::HumanPuppetFPS(const reflx::View& puppet) {
    Tuning tuning(puppet, kClassName);
    weaponFieldsRead(puppet.base("rabbids::Puppet"));
    ragdollFieldRead(puppet.base("rabbids::Puppet"));  // the same registration's m_bAuthorize* (+0x44, +0x45)
    humanFieldsRead(puppet.base("rabbids::HumanPuppet"));  // the templates (0x10072FF0)
    idleVariationsRead(puppet);
    actions_.variationEnable();  // the first person's vt+0x148 (0x10076290)
    steering_.load(puppet.structField("m_Steering"));
    steering_.snapToGround = true;  // the puppet's init (vt+0x14, 0x1007B560) sets the steering's +0x23C
    m_SoftCol.load(puppet.structField("m_SoftCol"));
    m_View_VerticalLookAtMax_Up = tuning.readFloat("m_View_VerticalLookAtMax_Up");
    lookDown_ = tuning.readFloat("m_View_VerticalLookAtMax_Down");
    m_IK_RunRollEffect_AngleFromRotationSpeed = curveGet(tuning.readKey("m_IK_RunRollEffect_AngleFromRotationSpeed"));
    m_IK_RunRollEffect_DelayToReachMaxAngleFromZero =
        tuning.readFloat("m_IK_RunRollEffect_DelayToReachMaxAngleFromZero");
    m_IK_Rotation_Blend = tuning.readFloat("m_IK_Rotation_Blend");
    m_IK_Landing_CoefCurve = curveGet(tuning.readKey("m_IK_Landing_CoefCurve"));
    m_IK_Landing_HipsCurve = curveGet(tuning.readKey("m_IK_Landing_HipsCurve"));
    m_IK_DeepWater_VerticalRotationCurve = curveGet(tuning.readKey("m_IK_DeepWater_VerticalRotationCurve"));
    m_IK_DeepWater_VerticalPositionCurve = curveGet(tuning.readKey("m_IK_DeepWater_VerticalPositionCurve"));
    recoilDefaultsRead(puppet);
    armsFieldsRead(puppet);

    // The animation's stamina weights (0x1007A8A0)
    m_Animation_StaminaBlendFilter_Resting = curveGet(tuning.readKey("m_Animation_StaminaBlendFilter_Resting"));
    m_Animation_StaminaBlendFilter_Running = curveGet(tuning.readKey("m_Animation_StaminaBlendFilter_Running"));

    // The footsteps (0x10075D60)
    m_Footsteps_DelayToPlayFSFromSpeed = curveGet(tuning.readKey("m_Footsteps_DelayToPlayFSFromSpeed"));
    m_Footsteps_FolleyDelay = tuning.readFloat("m_Footsteps_FolleyDelay");
    m_SpinningTopFootsteps_ScuffFrequency = u8(tuning.readUint("m_SpinningTopFootsteps_ScuffFrequency"));
    m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed =
        curveGet(tuning.readKey("m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed"));

    // The camera bone: m_HeadFrame_JointIndex, a bone name hash (CamProp1), which the DLL pushes
    // sign-extended
    m_HeadFrame_JointIndex = i64(i32(tuning.readUint("m_HeadFrame_JointIndex")));

    // The crouch's curves (X, Y, Z)
    auto curves3 = [&](const char* fieldName, MathCurve** curves) {
        for (size_t i = 0; i < 3 && i < puppet.arraySize(fieldName); i++)
            if (auto key = puppet.keyElement(fieldName, i)) curves[i] = curveGet(*key);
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
    if (object->controlAppliedGet()) {
        if (HumanPuppet* otherPuppet = other(); otherPuppet && otherPuppet->object) {
            const Gear::Vec3 position = object->posGet();
            otherPuppet->object->posSet(&position);
        }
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
    table_ = ai.OBJ_MDFGet(object, kShapeTable, 0);

    // 0x1007B5B6 -> the steering's init (0x102827D0), which takes the DYN and hands it to the
    // puppet's vt+0xB8 (0x10072500): DYN_CrossableSet(dyn, 0x40000002, 0), so the player crosses
    // the COBs and materials marked "player only crossable" (2 and 0x40000000; the Safe House's
    // MC_Home_crossablepart over the shop's counter)
    if (dyn_) ai.DYN_CrossableSet(dyn_, kPlayerOnlyCrossable, 0);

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
    ai.DYN_MaxRecSet(dyn_, kDynMaxIterations);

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
    if (id == 0) {
        if (PlayableActor* playable = actor()) playable->rumbleDefault();
    }
}

void HumanPuppetFPS::setMatrix(const Gear::Mat4& newMatrix) {
    HumanPuppet::setMatrix(newMatrix);
    lookDirty_ = true;
}

Gear::Mat4 HumanPuppetFPS::headFrame() const {
    Gear::Mat4 frame;
    g_AIFunctionTable->SKL_GlobalGet(skeleton_, m_HeadFrame_JointIndex, &frame);
    return frame;
}

void HumanPuppetFPS::place(const SteeringTarget& command) {
    // vt+0xD8 (0x1007A850) -> 0x10072BF0 (HumanPuppet::place: 0x10275080, then the other puppet's)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    HumanPuppet::place(command);
    lookDirty_ = true;
    steering_.reset(command, dyn_, ai.TIME_GetDT(), object, groundTimer_, actions_.customFlags());  // 0x10282410
    if (skeleton_) ai.SKL_GlobalGet(skeleton_, m_HeadFrame_JointIndex, &headCache_);  // +0x6D8
}

void HumanPuppetFPS::depthRangeSet(bool on, bool shapes) {
    // vt+0x14C (0x1007B210): every visual (class 3) of the table's shape objects, or, without a
    // table, Puppet's (0x10275430, the object's own)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 maskSet = on ? kDepthRangeDrawMask : 0;
    const i64 maskClear = on ? 0 : kDepthRangeDrawMask;

    auto visuals = [&](OBJ* shapeObject) {
        const i64 modifierCount = ai.OBJ_MdfCountGet(shapeObject);
        for (i64 rank = 0; rank < modifierCount; rank++)
            if (MDF* modifier = ai.OBJ_MdfByRankGet(shapeObject, rank);
                modifier && ai.MDF_GetType(modifier) == kVisualClass)
                ai.VIS_DrawMaskSet(modifier, maskSet, maskClear);
    };

    if (!table_) {
        Puppet::depthRangeSet(on, shapes);
        return;
    }

    const i64 count = ai.TBL_NumShapeObjsGet(table_);
    if (count <= 0) return;
    std::vector<OBJ*> shapeObjects(size_t(count), nullptr);
    ai.TBL_ShapeObjsGet(table_, shapeObjects.data(), count);
    for (OBJ* shapeObject : shapeObjects)
        if (shapeObject) visuals(shapeObject);
}

void HumanPuppetFPS::setGait(int gait) {
    gait_ = gait;
    steering_.running = gait == kGaitRun;
}

void HumanPuppetFPS::lookSet(Gear::Vec3 look, Gear::Vec3, f32 pitch) {
    // 0x1007A720. (The up, +0x6B4, is the one look() rebuilds from the pitch: [I] not kept apart.)
    look_ = look;
    pitch_ = pitch;
}

void HumanPuppetFPS::pitchEase(f32 dt) {
    // 0x100F68A0: t = dt * 5, 1 once it passes 1; +0x6A4 set (the look rebuilt by 0x1007A630, look());
    // +0x6A0 = -pitch * t + pitch
    f32 t = dt * kPitchEaseRate;
    if (1.0f - t < 0.0f) t = 1.0f;
    lookDirty_ = true;
    pitch_ = -pitch_ * t + pitch_;
    look();  // 0x1007A630
}

Gear::Vec3 HumanPuppetFPS::look() {
    // vt+0xFC (0x10076670 -> 0x1007A630): when the pitch changed (+0x6A4), the up pitched about the
    // body's X (+0x6B4), crossed with X
    if (lookDirty_) {
        const Gear::Mat4 bodyMatrix = matrix();
        const Gear::Vec3 bodyX = column(bodyMatrix, 0);
        const Gear::Vec3 pitchedUp = rotateCW(column(bodyMatrix, 2), pitch_ * -1.0f, bodyX);

        lookDirty_ = false;
        look_ = {pitchedUp.y * bodyX.z - pitchedUp.z * bodyX.y, pitchedUp.z * bodyX.x - pitchedUp.x * bodyX.z,
                 pitchedUp.x * bodyX.y - pitchedUp.y * bodyX.x};
    }

    return look_;
}

Gear::Vec3 HumanPuppetFPS::lookUp() {
    // vt+0x100 (0x10076660): +0x6B4, which 0x1007A630 rebuilds with the look. [I] Not kept apart:
    // rebuilt here as look() does
    const Gear::Mat4 bodyMatrix = matrix();
    return rotateCW(column(bodyMatrix, 2), pitch_ * -1.0f, column(bodyMatrix, 0));
}

void HumanPuppetFPS::updateLook(f32 dt) {
    // vt+0x6C (0x1007AEC0). (OBJ_ZoomSet(object, +0x3C) first: the object's zoom, not mirrored.)
    // The sight steering (0x1027F1E0 -> 0x1027E6E0) turns the object's matrix toward the target's
    // sight: the walk and run behaviours ask it exactly (command +0x80, target +0x50), the
    // interactions at the sight's turn rates
    Gear::Mat4 turned = matrix();  // vt+0x3C
    steering_.sight(turned, target_, dt, actions_.customFlags(), actions_.kit());
    object->matrixSetM44(&turned);  // vt+0x40
    const f32 oldPitch = pitch_;
    yawSpeed_ = steering_.yawRate();  // +0x268 = the steering's +0x204

    // The view's pitch: the target's look, clamped. (With a game flag's bit 12, [DAT_10379E8C +
    // 0x10CC] + 0x84, it follows a curve toward a script's pitch instead; and the view mode +0x6C4
    // == 1 keeps the look's own: [I] neither for the player.)
    f32 clampedPitch = std::asin(std::fmin(1.0f, std::fmax(-1.0f, target_.look.z)));
    if (clampedPitch - lookDown_ < 0.0f) clampedPitch = lookDown_;
    if (m_View_VerticalLookAtMax_Up - clampedPitch < 0.0f) clampedPitch = m_View_VerticalLookAtMax_Up;
    pitch_ = clampedPitch;
    if (viewMode_ == kViewModeFreeLook) {
        // The free look (the ladder's): the pitch the target's look's, unclamped, and +0x6C0 the
        // angle from the look's horizontal part (FUN_103012D0, against the body's up) to the sight
        // (MTH_VecAngle about the up). The IK turns CamProp1 by them (0x10076760's mode-1 branch:
        // +0x73C / +0x740, below).
        pitch_ = std::asin(std::fmin(1.0f, std::fmax(-1.0f, target_.look.z)));
        const Gear::Mat4 bodyMatrix = matrix();
        const Gear::Vec3 up{bodyMatrix.at(0, 2), bodyMatrix.at(1, 2), bodyMatrix.at(2, 2)};
        const Gear::Vec3 sight{bodyMatrix.at(0, 1), bodyMatrix.at(1, 1), bodyMatrix.at(2, 1)};
        const f32 upLength = std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
        const Gear::Vec3 upDirection =
            upLength == 0.0f ? Gear::Vec3{} : Gear::Vec3{up.x / upLength, up.y / upLength, up.z / upLength};
        const Gear::Vec3 targetLook = target_.look;
        const f32 alongUp = targetLook.x * upDirection.x + targetLook.y * upDirection.y + targetLook.z * upDirection.z;
        const Gear::Vec3 horizontal{targetLook.x - alongUp * upDirection.x, targetLook.y - alongUp * upDirection.y,
                                    targetLook.z - alongUp * upDirection.z};

        freeLookYaw_ = vecAngle(horizontal, sight, up);  // 0x10300540
    }

    lookDirty_ = true;  // +0x6A4
    pitchSpeed_ = (pitch_ - oldPitch) / dt;  // +0x26C

    // 0x1007AEC0's end: sound global 11 (id 0xA1) is the speed (vt+0xAC, +0x264, last frame's
    // measure), or −|the yaw rate| (vt+0xD0, +0x268) while it's at most 1e-7: the footstep MODEL
    // sets' volume and pitch (docs/player.md, Footsteps)
    f32 footstepValue = speed_;
    if (std::fabs(footstepValue) <= 1e-07f) footstepValue = -std::fabs(yawSpeed_);
    g_AIFunctionTable->SND_InstanceParamSet(-1, kFootstepSoundGlobal, footstepValue);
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

    PuppetAnimationInputs inputs;
    inputs.speed = speed_;
    inputs.maxSpeed = maxSpeed();
    inputs.stamina = actor_ ? actor()->stamina() : 1.0f;
    inputs.restCurve = m_Animation_StaminaBlendFilter_Resting;
    inputs.runCurve = m_Animation_StaminaBlendFilter_Running;
    if (actor_) inputs.crouchSpeedFactor = actor()->crouchSpeedFactor();
    actions_.variablesSet(inputs);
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
        const Gear::Vec3 softPush = m_SoftCol.compute(1.0f);
        const f32 speedMax = maxSpeed();
        push = {softPush.x * speedMax, softPush.y * speedMax, softPush.z * speedMax};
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

// The first-person IK, cut at its seams into the steps below (ik runs them in the DLL's order).
void HumanPuppetFPS::ik(f32 dt) {
    // 0x10079530, the first-person IK, on the pose the animation gave (the action kit's apply,
    // just before). Everything is in owner (object) space.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    ikViewBlend(dt);

    handIk();  // 0x10077BB0, after the view blend (0x100795AC)

    ikHips(dt);

    Gear::Mat4 spine;
    Gear::Mat4 cam;
    ai.SKL_OwnerGet(skeleton_, kSpine2, &spine);
    ai.SKL_OwnerGet(skeleton_, m_HeadFrame_JointIndex, &cam);

    ikRunRoll(dt, spine, cam);

    // 0x10078E90's strafe: Spine2 tilts into the strafe (HumanPuppetFPSArms.cpp)
    strafeTilt(dt, spine);

    ikArmsOffsets(dt, spine, cam);

    // (0x1007967D..: the shoulders' owner matrices as the offsets left them, for the deep water's
    // blend below)
    Gear::Mat4 shouldersBefore[2];
    ai.SKL_OwnerGet(skeleton_, kLeftShoulder, &shouldersBefore[0]);
    ai.SKL_OwnerGet(skeleton_, kRightShoulder, &shouldersBefore[1]);

    ikViewPitch(dt, spine, cam);

    ikDeepWaterShoulders(shouldersBefore);
}

void HumanPuppetFPS::ikViewBlend(f32 dt) {
    // The view mode's blend (+0x6CC) toward 1 over +0x6C8 s
    if (viewBlend_ < 1.0f) {
        if (std::fabs(viewModeTime_) <= 1e-07f) {
            viewBlend_ = 1.0f;
        } else {
            f32 blend = dt / viewModeTime_ + viewBlend_;
            if (1.0f - blend < 0.0f) blend = 1.0f;
            viewBlend_ = blend;
        }
    }
}

void HumanPuppetFPS::ikHips(f32 dt) {
    // FUN_10077E10: the crouch, then the landing, move the hips (SKL_OwnerTranslationSet), which
    // carry the upper body: Spine2 and CamProp1 are under them
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    Gear::Vec3 hips;
    crouchUpdate(hips);

    const bool airborne = inAir();  // vt+0x180
    if (airborne) airTime_ += dt;

    if (landT_ < 0.0f) {
        if (!airborne) {
            // After more than 0.3 s in the air, with the actor's landing reactions on (+0xC70; the
            // vault turns them off) and the action without custom flag 0x20
            if (kLandingMinAirTime < airTime_ && 0.0f < landCoef_) {
                bool coefCurved = false;
                if (actor_ && actor()->landingReactions()) {
                    landT_ = 0;
                    if ((actions_.customFlags() & kCustomFlagNoLandingReaction) == 0) {
                        landCoef_ = evalCurve(m_IK_Landing_CoefCurve, landCoef_, 0.0f);
                        coefCurved = true;
                    }
                }

                if (!coefCurved) landCoef_ = 0.0f;
            }
        } else {
            const f32 velocityZ = steering_.measuredVelocity().z;  // vt+0xB0
            landCoef_ = 0.0f <= velocityZ ? 0.0f : -velocityZ;
        }
    }

    if (0.0f <= landT_) hips.z += evalCurve(m_IK_Landing_HipsCurve, landT_, 0.0f) * landCoef_;
    if (!airborne) airTime_ = 0;

    // MTH_VecNullToler
    if (std::fabs(hips.x) > kVecNullTolerance || std::fabs(hips.y) > kVecNullTolerance ||
        std::fabs(hips.z) > kVecNullTolerance) {
        Gear::Vec3 hipsPosition;
        ai.SKL_OwnerTranslationGet(skeleton_, kHips, &hipsPosition);
        hipsPosition = {hipsPosition.x + hips.x, hipsPosition.y + hips.y, hipsPosition.z + hips.z};
        ai.SKL_OwnerTranslationSet(skeleton_, kHips, &hipsPosition);
    }
}

void HumanPuppetFPS::ikRunRoll(f32 dt, Gear::Mat4& spine, Gear::Mat4& cam) {
    // FUN_10078E90: while running, the upper body rolls into turns, about Spine2's forward axis
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    f32 rollTarget = 0;
    if (gait_ == kGaitRun)
        rollTarget = (yawSpeed_ < 0.0f ? -1.0f : 1.0f) *
                     evalCurve(m_IK_RunRollEffect_AngleFromRotationSpeed, std::fabs(yawSpeed_), 0.0f) * -1.0f;
    const f32 maxAngle = m_IK_RunRollEffect_AngleFromRotationSpeed
                             ? ai.MTH_FloatCurveMaxYGet(m_IK_RunRollEffect_AngleFromRotationSpeed)
                             : 0.0f;

    roll_ = moveToward(roll_, rollTarget, (maxAngle * dt) / m_IK_RunRollEffect_DelayToReachMaxAngleFromZero);

    if (roll_ != 0.0f) {
        const f32 rollCos = std::cos(roll_);
        const f32 rollSin = std::sin(roll_);
        const Gear::Vec3 spineX = column(spine, 0);
        const Gear::Vec3 spineZ = column(spine, 2);
        Gear::Mat4 rolled = spine;

        setColumn(rolled, 0, spineX * rollCos - spineZ * rollSin);
        setColumn(rolled, 2, spineZ * rollCos + spineX * rollSin);
        cam = rolled * spine.inverse() * cam;  // CamProp1 rides on Spine2
        spine = rolled;
    }
}

void HumanPuppetFPS::ikArmsOffsets(f32 dt, Gear::Mat4& spine, Gear::Mat4& cam) {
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
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    Gear::Vec3 arms{};  // (DAT_1039A3B0)
    const bool force = armsOffset(dt, arms);
    const f32 modeBlend = viewMode_ == kViewModeFreeLook ? viewBlend_ : 1.0f - viewBlend_;
    const f32 yaw = freeLookYawIk_ * modeBlend;
    const f32 pitch = freeLookPitchIk_ * modeBlend;

    // MTH_VecNullToler
    const bool offset = std::fabs(arms.x) > kVecNullTolerance || std::fabs(arms.y) > kVecNullTolerance ||
                        std::fabs(arms.z) > kVecNullTolerance;
    if (force || offset || 1e-07f < std::fabs(yaw) || 1e-07f < std::fabs(pitch)) {
        Gear::Vec3 localOffset;
        ai.OBJ_VecGlobalToLocal(object, &arms, &localOffset);
        cam.at(0, 3) = localOffset.x + cam.at(0, 3);
        cam.at(1, 3) = localOffset.y + cam.at(1, 3);
        cam.at(2, 3) = localOffset.z + cam.at(2, 3);

        if (viewMode_ == kViewModeFreeLook) {
            const Gear::Vec3 translation{cam.at(0, 3), cam.at(1, 3), cam.at(2, 3)};
            const f32 yawCos = std::cos(yaw);
            const f32 yawSin = std::sin(yaw);

            // F: each axis turned about the object's Z (M · Rz in the DLL's rows)
            Gear::Mat4 turnedAboutObjectZ = cam;
            for (int axis = 0; axis < 3; axis++) {
                const Gear::Vec3 camAxis = column(cam, axis);
                setColumn(
                    turnedAboutObjectZ, axis,
                    {camAxis.x * yawCos - camAxis.y * yawSin, camAxis.x * yawSin + camAxis.y * yawCos, camAxis.z});
            }

            // L: X and Y turned about its own Z
            Gear::Mat4 turnedAboutOwnZ = cam;
            const Gear::Vec3 camX = column(cam, 0);
            const Gear::Vec3 camY = column(cam, 1);

            setColumn(turnedAboutOwnZ, 0, camX * yawCos + camY * yawSin);
            setColumn(turnedAboutOwnZ, 1, camY * yawCos - camX * yawSin);

            Gear::Mat4 freeLook = matrixSlerp(turnedAboutObjectZ, turnedAboutOwnZ, 0.5f);
            const f32 pitchCos = std::cos(pitch);
            const f32 pitchSin = std::sin(pitch);
            const Gear::Vec3 freeLookY = column(freeLook, 1);
            const Gear::Vec3 freeLookZ = column(freeLook, 2);

            setColumn(freeLook, 1, freeLookY * pitchCos + freeLookZ * pitchSin);
            setColumn(freeLook, 2, freeLookZ * pitchCos - freeLookY * pitchSin);
            freeLook.at(0, 3) = translation.x;
            freeLook.at(1, 3) = translation.y;
            freeLook.at(2, 3) = translation.z;
            cam = freeLook;
        }

        // (Spine2 set first, as the DLL does: CamProp1 under it keeps its own owner matrix)
        spine.at(0, 3) = spine.at(0, 3) + localOffset.x;
        spine.at(1, 3) = spine.at(1, 3) + localOffset.y;
        spine.at(2, 3) = spine.at(2, 3) + localOffset.z;
        ai.SKL_OwnerSet(skeleton_, kSpine2, &spine);

        cam.at(0, 3) = cam.at(0, 3) - localOffset.x;
        cam.at(1, 3) = cam.at(1, 3) - localOffset.y;
        cam.at(2, 3) = cam.at(2, 3) - localOffset.z;
        ai.SKL_OwnerSet(skeleton_, m_HeadFrame_JointIndex, &cam);
    }
}

void HumanPuppetFPS::ikViewPitch(f32 dt, Gear::Mat4& spine, Gear::Mat4& cam) {
    // The view's pitch, times the view mode's blend (written back): Spine2 turns so that CamProp1
    // turns about owner X through the camera point (FUN_103000A0 on CamProp1, then Spine2 =
    // Spine2 x CamProp1^-1 x the turned CamProp1), then Spine2 slides forward and down; set into
    // the skeleton (SKL_OwnerSet(Spine2)), it carries the arms, the head and CamProp1 under it,
    // where the camera reads it. [I] The inverse is core::Mat4's (the DLL's FUN_1005F560 is an
    // affine one by cofactors) and the products' arithmetic order isn't the DLL's; the run roll,
    // which the game sets into the skeleton before (SKL_OwnerRotationSet(Spine2) in 0x10078E90),
    // reaches it only through this set (docs/deviations.md T20).
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    f32 viewPitch = (viewMode_ == kViewModeNormal ? viewBlend_ : 1.0f - viewBlend_) * pitch_;
    pitch_ = viewPitch;

    // The recoil's kick (HumanPuppetFPSMotion.cpp) on top of the view's pitch, which keeps none
    // of it; then CamProp1 turned about owner X by the pitch (0x103000A0 with DAT_1035C0D0) and
    // about owner Z by the kick's yaw (DAT_1035C0E8: [I] the yaw is 0 for every weapon mirrored,
    // docs/known-bugs.md #57, so its sense isn't checked)
    f32 kickYaw = 0.0f;
    recoil(dt, viewPitch, kickYaw);
    recoilPitch_ = viewPitch - pitch_;
    recoilYaw_ = kickYaw;

    const f32 pitchCos = std::cos(viewPitch);
    const f32 pitchSin = std::sin(viewPitch);
    const Gear::Mat4 spineInCam = cam.inverse() * spine;  // Spine2 in CamProp1's frame

    for (int axis = 0; axis < 3; axis++) {
        const Gear::Vec3 camAxis = column(cam, axis);
        setColumn(
            cam, axis,
            {camAxis.x, camAxis.y * pitchCos - camAxis.z * pitchSin, camAxis.y * pitchSin + camAxis.z * pitchCos});
    }

    if (kickYaw != 0.0f) {
        const f32 kickCos = std::cos(kickYaw);
        const f32 kickSin = std::sin(kickYaw);
        for (int axis = 0; axis < 3; axis++) {
            const Gear::Vec3 camAxis = column(cam, axis);
            setColumn(
                cam, axis,
                {camAxis.x * kickCos - camAxis.y * kickSin, camAxis.x * kickSin + camAxis.y * kickCos, camAxis.z});
        }
    }

    spine = cam * spineInCam;
    spine.at(1, 3) -= viewPitch * kSpineSlide;
    spine.at(2, 3) -= (1.0f - pitchCos) * kSpineSlide;
    ai.SKL_OwnerSet(skeleton_, kSpine2, &spine);
}

void HumanPuppetFPS::ikDeepWaterShoulders(const Gear::Mat4 (&shouldersBefore)[2]) {
    // 0x1007A222..0x1007A4A9: in deep water (0x10273F60; the bag held over the head, behaviour
    // 0x58) the shoulders come back part of the way to where they were before the pitch carried
    // them: each one's rotation slerped from the one before toward the one now by the rotation
    // curve at the pitch (0x102FEFB0), its translation (before + (now − before) × the position
    // curve at the pitch, within 0..1), set (SKL_OwnerSet); docs/gameplay/water.md 4
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    Gear::Mat4 shouldersNow[2];
    ai.SKL_OwnerGet(skeleton_, kLeftShoulder, &shouldersNow[0]);
    ai.SKL_OwnerGet(skeleton_, kRightShoulder, &shouldersNow[1]);

    if (inDeepWater()) {
        const f32 positionCurve =
            ai.MTH_FloatCurve(m_IK_DeepWater_VerticalPositionCurve, pitch_);  // +0x648 (0x10011490)
        const f32 rotationCurve = ai.MTH_FloatCurve(m_IK_DeepWater_VerticalRotationCurve, pitch_);  // +0x640

        for (int i = 0; i < 2; i++) {
            f32 positionBlend = 0.0f <= positionCurve ? positionCurve : 0.0f;
            if (!(0.0f <= 1.0f - positionCurve)) positionBlend = 1.0f;

            // (m[12], m[13], m[14]: a matrix's translation)
            const Gear::Mat4& before = shouldersBefore[i];
            const Gear::Mat4& now = shouldersNow[i];
            const Gear::Vec3 translation{(now.m[12] - before.m[12]) * positionBlend + before.m[12],
                                         (now.m[13] - before.m[13]) * positionBlend + before.m[13],
                                         (now.m[14] - before.m[14]) * positionBlend + before.m[14]};
            Gear::Mat4 shoulder = matrixSlerp(before, now, rotationCurve);

            shoulder.m[12] = translation.x;
            shoulder.m[13] = translation.y;
            shoulder.m[14] = translation.z;
            ai.SKL_OwnerSet(skeleton_, i == 0 ? kLeftShoulder : kRightShoulder, &shoulder);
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
    // {generic id, kit action}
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
        for (const auto& entry : kGenericActions) map.add(kit, entry.generic, entry.action, 0, false);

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
    const u32 effectTemplate = sfx->templateGet(id);
    if (!effectTemplate) return;

    Gear::Mat4 neckWorld;
    g_AIFunctionTable->SKL_GlobalGet(skeleton_, i64(i32(kNeck)), &neckWorld);  // (the key's high dword is −1 here)
    Gear::Mat4 frame = frameFromZ({neckWorld.m[4], neckWorld.m[5], neckWorld.m[6]});
    frame.m[12] = neckWorld.m[12];
    frame.m[13] = neckWorld.m[13];
    frame.m[14] = neckWorld.m[14];
    effectSpawn(effectTemplate, kNeck, &frame, true);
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
constexpr u32 kSignalBegins = 1;  // flag 1: the signal begins (shows the lower body)
constexpr u32 kSignalEnds = 2;    // flag 2: the signal ends (hides it)
}  // namespace

void HumanPuppetFPS::lowerBodyUpdate() {
    // 0x10074860, after FUN_10071D10
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* kit = actions_.kit();  // +0xE4
    bool show = false;
    bool hide = false;

    if (!kit || ai.ACT_CurNumSignalsGet(kit, kLowerBodySignals) <= 0) {
        if (actions_.customFlags() & kCustomFlagLowerBody) {  // vt+0x118
            if (lowerBodyShown_) return;
            show = true;
        } else {
            hide = lowerBodyShown_;
        }
    } else {
        const u32 flags = u32(ai.ACT_CurSignalFlagsGet(kit, kLowerBodySignals, 0));
        if (flags & kSignalBegins) {
            show = true;
        } else {
            hide = (flags & kSignalEnds) != 0;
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

// The weapon's attach index (0x10053460)
constexpr i32 kAttachRight = 0;
constexpr i32 kAttachLeft = 1;

// The weapon types that get no hand IK (0x10077BB0): the throwables, the unarmed and the tools
constexpr i32 kWeaponTypeTrap12E = 0x12E;      // a throwable trap (trapPlace, 0x10055620)
constexpr i32 kWeaponTypeTrap12F = 0x12F;      // a throwable trap (trapPlace, 0x10055620)
constexpr i32 kWeaponTypeThrowable53 = 0x53;   // a throwable (the throwables are 0x51..0x55)
constexpr i32 kWeaponTypeMolotov = 0x52;       // docs/gameplay/throwables.md
constexpr i32 kWeaponTypeFlare = 0x55;         // docs/gameplay/throwables.md
constexpr i32 kWeaponTypeGrenade = 0x51;       // docs/gameplay/throwables.md
constexpr i32 kWeaponTypeBat = 6;              // the bat (Weapon_Entity.h)
constexpr i32 kWeaponType15 = 0x15;            // the unarmed or the tools' type (the DLL's list)
constexpr i32 kWeaponType16 = 0x16;            // the unarmed or the tools' type (the DLL's list)

i64 key(u32 hash) { return i64(i32(hash)); }

}  // namespace

void HumanPuppetFPS::handIk() {
    // 0x10077BB0. The actor alive (its vt+0xAC's +0x1B4 above 0) and a weapon in hand
    // (+0x27C) whose type (+0x278) is none of the throwables', the unarmed or the tools'
    // (0x12E, 0x12F, 0x53, 0x52, 0x55, 0x51, 6, 0x15, 0x16)
    PlayableActor* owner = actor();
    if (!owner || !(0.0f < owner->healthOf(false)) || !weapon()) return;
    switch (weapon()->weaponType()) {
        case kWeaponTypeTrap12E:
        case kWeaponTypeTrap12F:
        case kWeaponTypeThrowable53:
        case kWeaponTypeMolotov:
        case kWeaponTypeFlare:
        case kWeaponTypeGrenade:
        case kWeaponTypeBat:
        case kWeaponType15:
        case kWeaponType16:
            return;
        default:
            break;
    }

    const i32 attach = weapon()->attachIndex();  // 0x10053460

    // (a nested ternary on purpose: an if chain compiles to other instructions)
    const ArmBones* bones = attach == kAttachRight ? &kRightArm : attach == kAttachLeft ? &kLeftArm : nullptr;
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
    const f32 dx = now.m[12] - target.m[12];
    const f32 dy = now.m[13] - target.m[13];
    const f32 dz = now.m[14] - target.m[14];

    handIkGap_ = std::sqrt((dx * dx + dy * dy) + dz * dz);
    handIkRuns_++;
}

}  // namespace Rabbids
