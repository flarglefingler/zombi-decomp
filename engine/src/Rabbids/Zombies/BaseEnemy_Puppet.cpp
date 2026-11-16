#include "Rabbids/Zombies/BaseEnemy_Puppet.h"

#include <cmath>

#include "Rabbids/Math/Curves.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Math/Matrix.h"

// rabbids::BaseEnemy_Puppet (abstract; hash 0xCC47DB34, registration 0x100D07F0): an enemy's body, the one the
// zombie's rabbids::BunnyPuppet is built on. This file holds its constructor (the reflected steering, soft collision,
// obstacle avoidance, effects and look-at fields), its init (0x100D0490), the sight steering after the DYN
// (0x100D0200), the speed category (0x100D01D0), the blocked test (0x100CF140), the lying pose (0x100CEF30), the hit
// map's generic action (0x100CEEF0) and the look-at (the head and neck 0x100CF7C0, the eyes 0x100CF3A0, the look
// 0x100CF040).
// Was: base_enemy_puppet.cpp, base_enemy_puppet_look_at.cpp (wave 4.2)
// Spec: docs/gameplay/zombies.md 6.4 and 7.1 (the look-at: docs/gameplay/zombies.md 7.6, below).

namespace Rabbids {

namespace {
// The object's modules (OBJ_MDFGet) that the init fetches
constexpr i64 kTable = 7;   // the action table (+0x200)
constexpr i64 kDyn = 0x15;  // the DYN (+0x1F8)

// The skeleton's bones, as hashes (the joints go through the AI function table as the DLL pushes them: zero-extended
// to 64 bits)
constexpr u32 kHead = 0x07C159A2;
constexpr u32 kNeckBone = 0x8023796D;
constexpr u32 kSpine = 0x530EC1CB;     // the spine matrix the after-physics cache keeps (+0x9AC)
constexpr u32 kSpine2 = 0x1630ABF4;    // the owner matrix the neck's and head's locals are composed with
constexpr u32 kLeftEye = 0xF6BB36C7;   // LeftEye_FACE
constexpr u32 kRightEye = 0x2DFB118A;  // RightEye_FACE
constexpr u32 kCamBox = 0x9AB57F8A;    // the camera box whose owner matrix the look-at frame slerps toward (+0x9EC)
constexpr i32 kSoundFollowBone = i32(kNeckBone);  // the sounds follow Neck (+0x1CC)

// The hit map's answer without an entry (0x100CEEF0): the paf type that kills (0x80000, as ActorDamage's kPafTypeKilled)
constexpr i32 kHitGenericDefault = 0x80000;

// The body categories (vt+0x120) of the lying pose (0x100CEF30), and the crawling one that vt+0x124 reports
constexpr i32 kCategoryLying = 2;
constexpr i32 kCategoryCrawling = 4;
constexpr i32 kLyingBodyIndex = 5;  // the ragdoll's body the pose is read on (0x10276320)
constexpr f32 kLyingPoseCosine = 0.707f;  // 0x3F34FDF4: 0.707, not the square root of one half

// [I] The pose rows 0x10276320 returns are named by their number; the category of each row (0x100CEF30)
constexpr i32 kStanceLyingPose1 = 1;
constexpr i32 kStanceLyingPose3 = 3;
constexpr i32 kStanceLyingPose4 = 4;
constexpr i32 kStanceLyingPose5 = 5;
constexpr i32 kStanceLyingPose6 = 6;
constexpr i32 kCategoryLyingPose1 = 0x17;
constexpr i32 kCategoryLyingPose3 = 0x12;
constexpr i32 kCategoryLyingPose4 = 0x13;
constexpr i32 kCategoryLyingPose5 = 0x15;
constexpr i32 kCategoryLyingPose6 = 0x14;

constexpr f32 kWallAgainstSightCos = -0.70710677f;  // 0x102727A0: a wall whose normal faces the sight, cos < -0.7071

// The speed category that arms the close range (0x100D01D0)
constexpr i32 kSpeedCategoryCloseRange = 2;

// The look (0x100CF040): the head's sight is flattened while its z is below this and a component is above 1e-4
constexpr f32 kHeadSightZLimit = 0.8f;

// The look-at (0x100CF1F0)
constexpr i32 kLookTypeFirst = 1;  // the target's look types 1 to 3 (a direction, a point, an entity)
constexpr u32 kLookTypeSpan = 2u;  // the last look type minus the first
constexpr f32 kLookAtWeightRate = 2.0f;  // the weight slews at 2/s
constexpr f32 kEyeWeightScale = 0.9f;  // 0x1031DC54: the eyes' share of the weight
constexpr f32 kEyeCone = 0.7853982f * 1.1111112f;  // DAT_10357648 x 0x10328AA0 (50 degrees) about the head's sight

// The head and neck (0x100CF7C0)
constexpr u32 kCustomFlagCamBox = 0x10u;  // the body's custom flag (vt+0x118) that blends the frame toward CamBox
constexpr f32 kCamBoxBlendRate = 2.0f;  // CamBox's share slews at 2/s
constexpr f32 kLookAngleRate = 8.0f;  // the yaw and the pitch slew at 8/s
constexpr f32 kLookYawLimit = 1.5f;  // the yaw is kept to +-1.5
constexpr f32 kLookPitchLimit = 1.3f;  // the pitch is kept to +-1.3
constexpr f32 kHalfPi = 1.5707964f;  // a quarter turn of yaw
constexpr f32 kNeckHeadShare = 0.4f;  // the neck and the head each turn by 0.4 of the yaw and pitch

// The neck's or head's turn (0x100CF7C0's two blocks): about the object's Z by `yawRotation` (its translation
// kept: zeroed for the product, 0x10012790, then put back), then about its own Z (rotateLocalZ,
// inlined there with the same cosf and sinf)
void turn(Gear::Mat4& matrix, const Gear::Mat4& yawRotation, f32 ownTurn) {
    const f32 translationX = matrix.m[12];
    const f32 translationY = matrix.m[13];
    const f32 translationZ = matrix.m[14];

    matrix.m[12] = matrix.m[13] = matrix.m[14] = 0.0f;  // DAT_1039A3B0
    matrix = mulRows(matrix, yawRotation);
    matrix.m[12] = translationX;
    matrix.m[13] = translationY;
    matrix.m[14] = translationZ;
    rotateLocalZ(matrix, ownTurn);
}
}  // namespace

void BaseEnemy_Puppet::effectsReset(bool start) {
    // 0x100D01A0
    Puppet::effectsReset(start);
    effects_.clear(start);
}

BaseEnemy_Puppet::BaseEnemy_Puppet(const reflx::View& values) : effects_(values.structField("m_CharacterVFX")) {
    // (0x100CDD80: the effects constructed after the steering, compass rose and obstacle
    // avoidance, 0x10264C00 taking a value of the table)
    steering_.load(values.structField("m_Steering"));
    softCol_.load(values.structField("m_SoftCol"));
    avoidance_.load(values.structField("m_ObstacleAvoidance"));
    headBone_ = effects_.headBone();

    // The look-at's (0x100D07F0: +0x930, +0x934, +0x93C; the class defaults on, both curves)
    m_bLookAt_Enabled = values.boolField("m_bLookAt_Enabled").value_or(false);
    if (const u32 curveKey = values.keyField("m_LookAt_VerticalAngleFactor").value_or(0))
        m_LookAt_VerticalAngleFactor = curveGet(curveKey);
    if (const u32 curveKey = values.keyField("m_LookAt_HorizontalAngleFactor").value_or(0))
        m_LookAt_HorizontalAngleFactor = curveGet(curveKey);
    footstepEffectLoad(values.base("rabbids::Puppet"));
    ragdollFieldRead(values.base("rabbids::Puppet"));
}

i32 BaseEnemy_Puppet::hitGeneric(const HitKey& key) const {
    // 0x100CEEF0: the map (+0x94C) found (0x100D0760), the entry's +0x24; 0x80000 at its end
    i32 generic = 0;
    return HitActionMap::get().find(key, &generic) ? generic : kHitGenericDefault;
}

bool BaseEnemy_Puppet::lyingPoseSet() {
    // 0x100CEF30
    const bool crawling = categoryDefault() == kCategoryCrawling;  // vt+0x124
    if (!category(kCategoryLying)) return crawling;
    switch (stanceFromBody(kLyingBodyIndex, kLyingPoseCosine, -kLyingPoseCosine, kLyingPoseCosine)) {  // 0x10276320
        case kStanceLyingPose1:
            categorySet(kCategoryLyingPose1);
            break;
        case kStanceLyingPose3:
            categorySet(kCategoryLyingPose3);
            break;
        case kStanceLyingPose4:
            categorySet(kCategoryLyingPose4);
            break;
        case kStanceLyingPose5:
            categorySet(kCategoryLyingPose5);
            break;
        case kStanceLyingPose6:
            categorySet(kCategoryLyingPose6);
            break;
        default:
            categorySet(kCategoryLying);
            break;
    }

    return crawling;
}

bool BaseEnemy_Puppet::blocked(bool walls, bool actors, bool strict) const {
    // 0x100CF140
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    bool wallBlocked = walls && avoidance_.bothRaysHit();  // +0x548
    if (wallBlocked && strict) {
        // 0x102727A0: the first wall report's normal (field 0; its field 4 read too)
        wallBlocked = false;
        if (dyn_ && ai.DYN_HasWallReport(dyn_)) {
            Gear::Vec3 wallNormal;
            Gear::Vec3 wallField4;
            ai.DYN_ReportGetV(dyn_, 0, 1, 0, &wallNormal);
            ai.DYN_ReportGetV(dyn_, 0, 1, 4, &wallField4);
            const Gear::Vec3 sight = object->sightGet();
            const f32 sightAlongNormal = sight.y * wallNormal.y + sight.x * wallNormal.x + sight.z * wallNormal.z;
            wallBlocked = sightAlongNormal < kWallAgainstSightCos;
        }
    }

    bool actorBlocked = actors && avoidance_.actorNear();  // +0x549
    if (actorBlocked && strict) actorBlocked = softCol_.pushed();  // +0x524

    return wallBlocked || actorBlocked;
}

void BaseEnemy_Puppet::headMatricesCache() {
    // 0x100867A0's part (after the physics): +0x96C and +0x9AC
    if (headBone_ == 0) {
        object->matrixGetM44(&headMatrix_);  // vt+0x3C
        object->matrixGetM44(&spineMatrix_);
        return;
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.SKL_GlobalGet(skeleton_, i64(headBone_), &headMatrix_);
    ai.SKL_GlobalGet(skeleton_, kSpine, &spineMatrix_);
}

bool BaseEnemy_Puppet::speedCategorySet(i32 category) {
    // 0x100D01D0
    speedCategory_ = category;
    if (category != kSpeedCategoryCloseRange) return false;
    const bool firstTime = !closeRange_;
    closeRange_ = true;

    return firstTime;
}

void BaseEnemy_Puppet::baseEnemyInit(PuppetActions::GenericMapGet genericMap, i32 firstAction, bool bunny) {
    // 0x100D0490 -> 0x10275DC0, the Puppet's init: the recorded sounds' state (+0x1E0..+0x1EC −1),
    // the action kit, the table (+0x200), the generic-action map (vt+0x144) and the tree (vt+0x114),
    // the node current (ACT_CurActionNodeSet), the action stopped (vt+0x12C); (vt+0x188 with a
    // weapon: none); the sound helper (0x10039B30) and its untracked lists; the DYN (+0x1F8)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    recordedItem_ = recordedInstance_ = -1;
    table_ = ai.OBJ_MDFGet(object, kTable, 0);
    actions_.init(object, genericMap, firstAction);
    compassRose_.init(this);  // (vt+0x114, 0x100864C0: between the node's add and its first action)
    sounds_.init(object);
    waterReset();  // (0x10275EE2: the water fields)
    dyn_ = ai.OBJ_MDFGet(object, kDyn, 0);

    // 0x100D0490's own part: the sounds follow Neck (+0x1CC), the look-at's state and caches reset
    // (the weight and look 0, the head's sight (0, 1, 0), the head's, spine's and CamBox's matrices
    // the identity, CamBox's share 1 and off, the slewed angles 0)
    followMode_ = kSoundFollowBone;
    lookAtWeight_ = 0.0f;
    lookAtDir_ = {};
    headSight_ = {0.0f, 1.0f, 0.0f};
    headMatrix_ = spineMatrix_ = camBox_ = Gear::Mat4::identity();
    camBoxBlend_ = 1.0f;
    camBoxOn_ = false;
    lookAtYaw_ = lookAtPitch_ = 0.0f;

    // The steering's init (0x102827D0): the puppet's DYN (+0x1BC) handed to the puppet's vt+0xB8
    // (0x1005EB50: nothing for the enemies), its gravity 0 and sphere 0 off; a rabbids::BunnyPuppet's
    // (+0x23E: the class test, hash 0xC69212B6) sphere 1 off too; the variations' ten draws
    steering_.bind(this, dyn_, bunny);
    steering_.initVariations();
    if (dyn_) {
        const Gear::Vec3 zero{};
        ai.DYN_GravitySet(dyn_, &zero);
        ai.DYN_ZDMFlagsSet(dyn_, 0, 2, 0);
        if (bunny) ai.DYN_ZDMFlagsSet(dyn_, 1, 2, 0);
    }

    // The effects' init (0x1026B410), the obstacle avoidance's (0x1026FE80) and the soft
    // collision's (0x100130E0 with its reflected bits and curve)
    effects_.init(this);
    avoidance_.init(this);
    softCol_.init(object);
}

void BaseEnemy_Puppet::afterDyna(f32 dt) {
    // 0x100D0200
    if (!sightSteering_) return;

    // 0x1027F1E0 -> 0x1027E6E0: the object's matrix turned toward the target's sight
    Gear::Mat4 objectMatrix;
    object->matrixGetM44(&objectMatrix);
    steering_.sight(objectMatrix, target_, dt, actions_.customFlags(), actions_.kit());
    object->matrixSetM44(&objectMatrix);
    yawSpeed_ = steering_.yawRate();
    steering_.frameEnd();  // 0x10280C20

    // The pending sight (+0xD4, the move-and-play's: set with the banking, vt+0x34 / vt+0x30) and
    // turn (+0xE0, the path following's turn on the spot: the sight turned about the up,
    // 0x10301500, then vt+0x30)
    if (pendingSight_.x != 0.0f || pendingSight_.y != 0.0f || pendingSight_.z != 0.0f) {
        const Gear::Vec3 up = object->bankingGet();
        object->sightBankingSet(&pendingSight_, &up);
        pendingSight_ = {};
    }

    if (pendingTurn_ != 0.0f) {
        const Gear::Vec3 sight = object->sightGet();  // vt+0x2C
        const Gear::Vec3 up = object->bankingGet();  // vt+0x34
        const Gear::Vec3 turned = rotateCW(sight, pendingTurn_, up);

        object->sightBankingSet(&turned, &up);
        pendingTurn_ = 0.0f;
    }
}

void BaseEnemy_Puppet::place(const SteeringTarget& cmd) {
    // 0x100D0360
    placeObject(cmd);
    steering_.reset(cmd, dyn_, g_AIFunctionTable->TIME_GetDT(), object, groundTimer_, customFlags());  // 0x10282410
}

// (0x100CF040): docs/gameplay/zombies.md 7.6; the joints are the hashes of the constants at the top.
// (0x100CF040): docs/gameplay/zombies.md 7.6.
Gear::Vec3 BaseEnemy_Puppet::look() {
    // 0x100CF040
#pragma clang fp contract(off)
    g_AIFunctionTable->SKL_GlobalSightGet(skeleton_, kHead, &headSight_);  // +0x960
    Gear::Vec3& sight = headSight_;

    // COMISS: a NaN z takes the object's sight, a NaN x, y or z counts as above 1e−4
    const bool nonNull =
        !(1e-04f >= std::fabs(sight.x)) || !(1e-04f >= std::fabs(sight.y)) || !(1e-04f >= std::fabs(sight.z));
    if (std::fabs(sight.z) < kHeadSightZLimit && nonNull) {
        sight.z = 0.0f;
        const f32 inverseLength = 1.0f / std::sqrt((sight.x * sight.x + sight.y * sight.y) + sight.z * sight.z);
        sight = {sight.x * inverseLength, sight.y * inverseLength, sight.z * inverseLength};
        return sight;
    }

    sight = object->sightGet();  // vt+0x2C
    return sight;
}

void BaseEnemy_Puppet::lookAtUpdate(f32 dt) {
    // 0x100CF1F0
#pragma clang fp contract(off)
    const bool headOn = !effects_.boneCut(kHead);  // 0x10266DA0 on the effects (+0x5D4)
    f32 targetWeight = 0.0f;
    if (m_bLookAt_Enabled && headOn && u32(target_.i4C - kLookTypeFirst) <= kLookTypeSpan) {  // +0x930, +0xB4
        targetWeight = 1.0f;
        lookAtDir_ = target_.look;  // +0x954 = +0x8C
    }

    lookAtWeight_ = moveToward(lookAtWeight_, targetWeight, dt * kLookAtWeightRate);  // 0x100113D0
    if (lookAtWeight_ == 0.0f || !headOn) return;
    const Gear::Vec3 headPos = headPosition();  // vt+0xF0 (0x1008D630: +0x99C, the last frame's)
    const Gear::Vec3 point{lookAtDir_.x + headPos.x, lookAtDir_.y + headPos.y, lookAtDir_.z + headPos.z};
    const f32 eyeWeight = lookAtWeight_ * kEyeWeightScale;  // 0x1031DC54
    const f32 cone = kEyeCone;  // DAT_10357648 × 0x10328AA0 (50°)

    lookAtHeadNeck(kHead, kNeckBone, kSpine2, lookAtDir_, lookAtWeight_);
    lookAtEye(kLeftEye, kHead, point, eyeWeight, cone, true);
    lookAtEye(kRightEye, kHead, point, eyeWeight, cone, true);
}

void BaseEnemy_Puppet::lookAtHeadNeck(u32 head, u32 neck, u32 parent, Gear::Vec3 lookDirection, f32 weight) {
    // 0x100CF7C0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.SKL_BoneExists(skeleton_, head) == 0 || ai.SKL_BoneExists(skeleton_, neck) == 0) return;
    Gear::Mat4 objectMatrix;
    object->matrixGetM44(&objectMatrix);  // vt+0x3C (read, then not used)
    Gear::Mat4 headLocal;
    Gear::Mat4 neckLocal;
    Gear::Mat4 parentOwner;

    ai.SKL_LocalGet(skeleton_, head, &headLocal);
    ai.SKL_LocalGet(skeleton_, neck, &neckLocal);
    ai.SKL_OwnerGet(skeleton_, parent, &parentOwner);
    Gear::Mat4 neckInObject = mulRows(neckLocal, parentOwner);  // the neck in the object's space
    Gear::Mat4 headInObject = mulRows(headLocal, neckInObject);  // the head's

    // The animation's own angles: its locals' sights (0x102FF0C0), the yaws negated
    f32 yawNeck = 0.0f;
    f32 pitchNeck = 0.0f;
    f32 yawHead = 0.0f;
    f32 pitchHead = 0.0f;

    sightAngles({neckLocal.m[4], neckLocal.m[5], neckLocal.m[6]}, &yawNeck, &pitchNeck);
    yawNeck = -yawNeck;
    sightAngles({headLocal.m[4], headLocal.m[5], headLocal.m[6]}, &yawHead, &pitchHead);
    yawHead = -yawHead;

    // The frame: the identity at the head (0x1000C8C0 of DAT_1035C090), toward CamBox while the
    // body's custom flags have 0x10 (the detections' 0x7010), back after (0x102FEFB0)
    Gear::Mat4 frame;
    frame.m[12] = headInObject.m[12];
    frame.m[13] = headInObject.m[13];
    frame.m[14] = headInObject.m[14];
    if (customFlags() & kCustomFlagCamBox) {  // vt+0x118
        ai.SKL_OwnerGet(skeleton_, kCamBox, &camBox_);
        camBoxBlend_ = moveToward(camBoxBlend_, 1.0f, ai.TIME_GetDT() * kCamBoxBlendRate);
        frame = matrixSlerp(frame, camBox_, camBoxBlend_);
        camBoxOn_ = true;
    } else if (camBoxOn_) {
        camBoxBlend_ = moveToward(camBoxBlend_, 0.0f, ai.TIME_GetDT() * kCamBoxBlendRate);
        frame = matrixSlerp(frame, camBox_, camBoxBlend_);
    }

    // The look in the object's axes, then the frame's; the frame's sight for a null look (COMISS:
    // a NaN component counts as above 1e−7)
    Gear::Vec3 lookInFrame;
    if (1e-07f >= std::fabs(lookDirection.x) && 1e-07f >= std::fabs(lookDirection.y) &&
        1e-07f >= std::fabs(lookDirection.z)) {
        lookInFrame = {frame.m[4], frame.m[5], frame.m[6]};
    } else {
        ai.OBJ_VecGlobalToLocal(object, &lookDirection, &lookInFrame);
        lookInFrame = vecInFrame(frame, lookInFrame);  // 0x100247F0
    }

    // Its yaw and pitch (0x102FF0C0's code), the pitch negated past a quarter turn of yaw, times
    // the weight, kept to ±1.5 and ±1.3 (COMISS: a NaN takes the bound) and slewed at 8/s
    f32 yaw = 0.0f;
    f32 pitch = 0.0f;
    sightAngles(lookInFrame, &yaw, &pitch);
    if (std::fabs(yaw) > kHalfPi) pitch = -pitch;
    yaw = yaw * weight;
    pitch = pitch * weight;
    if (!(yaw - -kLookYawLimit >= 0.0f)) yaw = -kLookYawLimit;
    if (!(kLookYawLimit - yaw >= 0.0f)) yaw = kLookYawLimit;
    if (!(pitch - -kLookPitchLimit >= 0.0f)) pitch = -kLookPitchLimit;
    if (!(kLookPitchLimit - pitch >= 0.0f)) pitch = kLookPitchLimit;
    lookAtYaw_ = moveToward(lookAtYaw_, yaw, ai.TIME_GetDT() * kLookAngleRate);  // +0xA34
    lookAtPitch_ = moveToward(lookAtPitch_, pitch, ai.TIME_GetDT() * kLookAngleRate);  // +0xA38
    yaw = lookAtYaw_;
    pitch = lookAtPitch_;

    // Scaled down where the animation already turns the same way (0x10011490)
    const f32 horizontalFactorInput = pitchHead + pitchNeck;  // A
    const f32 verticalFactorInput = yawHead + yawNeck;  // B
    if (0.0f < lookAtYaw_ * horizontalFactorInput && m_LookAt_HorizontalAngleFactor)
        yaw = ai.MTH_FloatCurve(m_LookAt_HorizontalAngleFactor, horizontalFactorInput) * lookAtYaw_;
    if (0.0f < lookAtPitch_ * verticalFactorInput && m_LookAt_VerticalAngleFactor)
        pitch = ai.MTH_FloatCurve(m_LookAt_VerticalAngleFactor, verticalFactorInput) * lookAtPitch_;

    // 0.4 of each to the neck, and 0.4 more to the head after it
    const f32 yawPart = yaw * -kNeckHeadShare;
    const f32 pitchPart = pitch * kNeckHeadShare;
    const Gear::Mat4 yawRotation = eulerRotation({0.0f, 0.0f, yawPart});  // 0x102FF2B0

    turn(neckInObject, yawRotation, pitchPart);
    headInObject = mulRows(headLocal, neckInObject);
    turn(headInObject, yawRotation, pitchPart);

    // The locals back (0x1005F560, 0x10012790)
    const Gear::Mat4 neckLocalNew = mulRows(neckInObject, inverseRows(parentOwner));
    const Gear::Mat4 headLocalNew = mulRows(headInObject, inverseRows(neckInObject));
    ai.SKL_LocalSet(skeleton_, neck, &neckLocalNew);
    ai.SKL_LocalSet(skeleton_, head, &headLocalNew);
}

void BaseEnemy_Puppet::lookAtEye(u32 eye, u32 head, Gear::Vec3 point, f32 weight, f32 cone, bool headAxis) {
    // 0x100CF3A0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.SKL_BoneExists(skeleton_, eye) == 0 || ai.SKL_BoneExists(skeleton_, head) == 0) return;
    Gear::Vec3 eyePosition{};
    ai.SKL_GlobalTranslationGet(skeleton_, eye, &eyePosition);
    const f32 dx = point.x - eyePosition.x;
    const f32 dy = point.y - eyePosition.y;
    const f32 dz = point.z - eyePosition.z;
    const f32 lengthSquared = (dy * dy + dx * dx) + dz * dz;

    if (1e-07f > lengthSquared) return;
    const f32 inverseLength = 1.0f / std::sqrt(lengthSquared);
    const Gear::Vec3 direction{inverseLength * dx, inverseLength * dy, inverseLength * dz};

    // Kept within the cone about the head's sight
    Gear::Vec3 headSight{};
    if (headAxis) ai.SKL_GlobalSightGet(skeleton_, head, &headSight);
    const Gear::Vec3 clamped = coneClamp(direction, headSight, cone);  // 0x10300CD0

    // The eye's backward axis blended toward it by the look-at's weight
    Gear::Vec3 eyeSight{};
    ai.SKL_GlobalSightGet(skeleton_, eye, &eyeSight);
    const Gear::Vec3 eyeBackward{-eyeSight.x, -eyeSight.y, -eyeSight.z};
    Gear::Vec3 blend{};
    ai.MTH_VecBlendRotate(&eyeBackward, &clamped, lookAtWeight_, &blend);  // +0x950
    const Gear::Vec3 crossAxis{blend.y * eyeBackward.z - blend.z * eyeBackward.y,
                               blend.z * eyeBackward.x - blend.x * eyeBackward.z,
                               blend.x * eyeBackward.y - blend.y * eyeBackward.x};

    if (1e-04f >= std::fabs(crossAxis.x) && 1e-04f >= std::fabs(crossAxis.y) && 1e-04f >= std::fabs(crossAxis.z))
        return;
    const f32 inverseCrossLength =
        1.0f / std::sqrt((crossAxis.y * crossAxis.y + crossAxis.x * crossAxis.x) + crossAxis.z * crossAxis.z);
    const Gear::Vec3 axis{inverseCrossLength * crossAxis.x, inverseCrossLength * crossAxis.y,
                          inverseCrossLength * crossAxis.z};
    const f32 angle = signedAngle(eyeBackward, clamped, axis) * weight;  // 0x10300540
    Gear::Mat4 rotation;
    ai.MTH_M44FromRotation(&axis, angle, &rotation);

    Gear::Mat4 eyeRotation;
    ai.SKL_GlobalRotationGet(skeleton_, eye, &eyeRotation);
    const Gear::Mat4 turned = mulRows(eyeRotation, rotation);
    ai.SKL_GlobalRotationSet(skeleton_, eye, &turned);
}

}  // namespace Rabbids
