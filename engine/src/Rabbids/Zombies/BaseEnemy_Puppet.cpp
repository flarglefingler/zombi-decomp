#include "Rabbids/Zombies/BaseEnemy_Puppet.h"

#include <cmath>

#include "Rabbids/Math/Curves.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Math/Matrix.h"

// BaseEnemy_Puppet (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   base_enemy_puppet.cpp              (no class of its own)
//   base_enemy_puppet_look_at.cpp      (no class of its own)

namespace Rabbids {

void BaseEnemy_Puppet::effectsReset(bool start) {
    // 0x100D01A0
    Puppet::effectsReset(start);
    effects_.clear(start);
}

namespace {
constexpr i64 kTable = 7, kDyn = 0x15;
constexpr i32 kNeck = i32(0x8023796Du);
}  // namespace

BaseEnemy_Puppet::BaseEnemy_Puppet(const reflx::View& values) : effects_(values.structField("m_CharacterVFX")) {
    // (0x100CDD80: the effects constructed after the steering, compass rose and obstacle
    // avoidance, 0x10264C00 taking a value of the table)
    steering_.load(values.structField("m_Steering"));
    softCol_.load(values.structField("m_SoftCol"));
    avoidance_.load(values.structField("m_ObstacleAvoidance"));
    headBone_ = effects_.headBone();

    // The look-at's (0x100D07F0: +0x930, +0x934, +0x93C; the class defaults on, both curves)
    m_bLookAt_Enabled = values.boolField("m_bLookAt_Enabled").value_or(false);
    if (const u32 k = values.keyField("m_LookAt_VerticalAngleFactor").value_or(0))
        m_LookAt_VerticalAngleFactor = curveGet(k);
    if (const u32 k = values.keyField("m_LookAt_HorizontalAngleFactor").value_or(0))
        m_LookAt_HorizontalAngleFactor = curveGet(k);
    footstepEffectLoad(values.base("rabbids::Puppet"));
    ragdollFieldRead(values.base("rabbids::Puppet"));
}

i32 BaseEnemy_Puppet::hitGeneric(const HitKey& key) const {
    // 0x100CEEF0: the map (+0x94C) found (0x100D0760), the entry's +0x24; 0x80000 at its end
    i32 generic = 0;
    return HitActionMap::get().find(key, &generic) ? generic : 0x80000;
}

bool BaseEnemy_Puppet::lyingPoseSet() {
    // 0x100CEF30
    const bool crawling = categoryDefault() == 4;  // vt+0x124
    if (!category(2)) return crawling;
    switch (stanceFromBody(5, 0.707f, -0.707f, 0.707f)) {  // 0x10276320 (0x3F34FDF4: 0.707, not √½)
        case 1:
            categorySet(0x17);
            break;
        case 3:
            categorySet(0x12);
            break;
        case 4:
            categorySet(0x13);
            break;
        case 5:
            categorySet(0x15);
            break;
        case 6:
            categorySet(0x14);
            break;
        default:
            categorySet(2);
            break;
    }

    return crawling;
}

bool BaseEnemy_Puppet::blocked(bool walls, bool actors, bool strict) const {
    // 0x100CF140
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    bool w = walls && avoidance_.bothRaysHit();  // +0x548
    if (w && strict) {
        // 0x102727A0: the first wall report's normal (field 0; its field 4 read too)
        w = false;
        if (dyn_ && ai.DYN_HasWallReport(dyn_)) {
            Gear::Vec3 n, field4;
            ai.DYN_ReportGetV(dyn_, 0, 1, 0, &n);
            ai.DYN_ReportGetV(dyn_, 0, 1, 4, &field4);
            const Gear::Vec3 s = object->sightGet();
            w = s.y * n.y + s.x * n.x + s.z * n.z < -0.70710677f;
        }
    }

    bool a = actors && avoidance_.actorNear();  // +0x549
    if (a && strict) a = softCol_.pushed();      // +0x524
    return w || a;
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
    ai.SKL_GlobalGet(skeleton_, 0x530EC1CB, &spineMatrix_);
}

bool BaseEnemy_Puppet::speedCategorySet(i32 c) {
    // 0x100D01D0
    speedCategory_ = c;
    if (c != 2) return false;
    const bool first = !closeRange_;
    closeRange_ = true;

    return first;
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
    followMode_ = kNeck;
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
    Gear::Mat4 m;
    object->matrixGetM44(&m);
    steering_.sight(m, target_, dt, actions_.customFlags(), actions_.kit());
    object->matrixSetM44(&m);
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
        const Gear::Vec3 s = object->sightGet();  // vt+0x2C
        const Gear::Vec3 up = object->bankingGet();  // vt+0x34
        const Gear::Vec3 turned = rotateCW(s, pendingTurn_, up);

        object->sightBankingSet(&turned, &up);
        pendingTurn_ = 0.0f;
    }
}

void BaseEnemy_Puppet::place(const SteeringTarget& cmd) {
    // 0x100D0360
    placeObject(cmd);
    steering_.reset(cmd, dyn_, g_AIFunctionTable->TIME_GetDT(), object, groundTimer_, customFlags());  // 0x10282410
}

// rabbids::BaseEnemy_Puppet's look-at (0x100CF1F0, 0x100CF7C0, 0x100CF3A0) and its look
// (0x100CF040): docs/gameplay/zombies.md 7.6. The joints go through the AI function table as the
// DLL pushes them (zero-extended to 64 bits).
namespace {
constexpr u32 kHead = 0x07C159A2, kNeckBone = 0x8023796D, kSpine2 = 0x1630ABF4;
constexpr u32 kLeftEye = 0xF6BB36C7, kRightEye = 0x2DFB118A;  // LeftEye_FACE, RightEye_FACE
constexpr u32 kCamBox = 0x9AB57F8A;
constexpr f32 kHalfPi = 1.5707964f;

// The neck's or head's turn (0x100CF7C0's two blocks): about the object's Z by `r` (its translation
// kept: zeroed for the product, 0x10012790, then put back), then about its own Z (rotateLocalZ,
// inlined there with the same cosf and sinf)
void turn(Gear::Mat4& m, const Gear::Mat4& r, f32 own) {
    const f32 tx = m.m[12], ty = m.m[13], tz = m.m[14];
    m.m[12] = m.m[13] = m.m[14] = 0.0f;  // DAT_1039A3B0
    m = mulRows(m, r);
    m.m[12] = tx, m.m[13] = ty, m.m[14] = tz;
    rotateLocalZ(m, own);
}
}  // namespace

Gear::Vec3 BaseEnemy_Puppet::look() {
    // 0x100CF040
#pragma clang fp contract(off)
    g_AIFunctionTable->SKL_GlobalSightGet(skeleton_, kHead, &headSight_);  // +0x960
    Gear::Vec3& s = headSight_;

    // COMISS: a NaN z takes the object's sight, a NaN x, y or z counts as above 1e−4
    const bool nonNull = !(1e-04f >= std::fabs(s.x)) || !(1e-04f >= std::fabs(s.y)) || !(1e-04f >= std::fabs(s.z));
    if (std::fabs(s.z) < 0.8f && nonNull) {
        s.z = 0.0f;
        const f32 k = 1.0f / std::sqrt((s.x * s.x + s.y * s.y) + s.z * s.z);
        s = {s.x * k, s.y * k, s.z * k};
        return s;
    }

    s = object->sightGet();  // vt+0x2C
    return s;
}

void BaseEnemy_Puppet::lookAtUpdate(f32 dt) {
    // 0x100CF1F0
#pragma clang fp contract(off)
    const bool headOn = !effects_.boneCut(kHead);  // 0x10266DA0 on the effects (+0x5D4)
    f32 to = 0.0f;
    if (m_bLookAt_Enabled && headOn && u32(target_.i4C - 1) <= 2u) {  // +0x930, +0xB4
        to = 1.0f;
        lookAtDir_ = target_.look;  // +0x954 = +0x8C
    }

    lookAtWeight_ = moveToward(lookAtWeight_, to, dt * 2.0f);  // 0x100113D0
    if (lookAtWeight_ == 0.0f || !headOn) return;
    const Gear::Vec3 hp = headPosition();  // vt+0xF0 (0x1008D630: +0x99C, the last frame's)
    const Gear::Vec3 point{lookAtDir_.x + hp.x, lookAtDir_.y + hp.y, lookAtDir_.z + hp.z};
    const f32 eyeWeight = lookAtWeight_ * 0.9f;   // 0x1031DC54
    const f32 cone = 0.7853982f * 1.1111112f;     // DAT_10357648 × 0x10328AA0 (50°)

    lookAtHeadNeck(kHead, kNeckBone, kSpine2, lookAtDir_, lookAtWeight_);
    lookAtEye(kLeftEye, kHead, point, eyeWeight, cone, true);
    lookAtEye(kRightEye, kHead, point, eyeWeight, cone, true);
}

void BaseEnemy_Puppet::lookAtHeadNeck(u32 head, u32 neck, u32 parent, Gear::Vec3 look, f32 w) {
    // 0x100CF7C0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.SKL_BoneExists(skeleton_, head) == 0 || ai.SKL_BoneExists(skeleton_, neck) == 0) return;
    Gear::Mat4 objectMatrix;
    object->matrixGetM44(&objectMatrix);  // vt+0x3C (read, then not used)
    Gear::Mat4 lh, ln, op;
    ai.SKL_LocalGet(skeleton_, head, &lh);
    ai.SKL_LocalGet(skeleton_, neck, &ln);
    ai.SKL_OwnerGet(skeleton_, parent, &op);
    Gear::Mat4 n = mulRows(ln, op);  // the neck in the object's space
    Gear::Mat4 h = mulRows(lh, n);   // the head's

    // The animation's own angles: its locals' sights (0x102FF0C0), the yaws negated
    f32 yawN = 0.0f, pitchN = 0.0f, yawH = 0.0f, pitchH = 0.0f;
    sightAngles({ln.m[4], ln.m[5], ln.m[6]}, &yawN, &pitchN);
    yawN = -yawN;
    sightAngles({lh.m[4], lh.m[5], lh.m[6]}, &yawH, &pitchH);
    yawH = -yawH;

    // The frame: the identity at the head (0x1000C8C0 of DAT_1035C090), toward CamBox while the
    // body's custom flags have 0x10 (the detections' 0x7010), back after (0x102FEFB0)
    Gear::Mat4 f;
    f.m[12] = h.m[12], f.m[13] = h.m[13], f.m[14] = h.m[14];
    if (customFlags() & 0x10u) {  // vt+0x118
        ai.SKL_OwnerGet(skeleton_, kCamBox, &camBox_);
        camBoxBlend_ = moveToward(camBoxBlend_, 1.0f, ai.TIME_GetDT() * 2.0f);
        f = matrixSlerp(f, camBox_, camBoxBlend_);
        camBoxOn_ = true;
    } else if (camBoxOn_) {
        camBoxBlend_ = moveToward(camBoxBlend_, 0.0f, ai.TIME_GetDT() * 2.0f);
        f = matrixSlerp(f, camBox_, camBoxBlend_);
    }

    // The look in the object's axes, then the frame's; the frame's sight for a null look (COMISS:
    // a NaN component counts as above 1e−7)
    Gear::Vec3 v;
    if (1e-07f >= std::fabs(look.x) && 1e-07f >= std::fabs(look.y) && 1e-07f >= std::fabs(look.z)) {
        v = {f.m[4], f.m[5], f.m[6]};
    } else {
        ai.OBJ_VecGlobalToLocal(object, &look, &v);
        v = vecInFrame(f, v);  // 0x100247F0
    }

    // Its yaw and pitch (0x102FF0C0's code), the pitch negated past a quarter turn of yaw, times
    // the weight, kept to ±1.5 and ±1.3 (COMISS: a NaN takes the bound) and slewed at 8/s
    f32 yaw = 0.0f, pitch = 0.0f;
    sightAngles(v, &yaw, &pitch);
    if (std::fabs(yaw) > kHalfPi) pitch = -pitch;
    yaw = yaw * w;
    pitch = pitch * w;
    if (!(yaw - -1.5f >= 0.0f)) yaw = -1.5f;
    if (!(1.5f - yaw >= 0.0f)) yaw = 1.5f;
    if (!(pitch - -1.3f >= 0.0f)) pitch = -1.3f;
    if (!(1.3f - pitch >= 0.0f)) pitch = 1.3f;
    lookAtYaw_ = moveToward(lookAtYaw_, yaw, ai.TIME_GetDT() * 8.0f);        // +0xA34
    lookAtPitch_ = moveToward(lookAtPitch_, pitch, ai.TIME_GetDT() * 8.0f);  // +0xA38
    yaw = lookAtYaw_;
    pitch = lookAtPitch_;

    // Scaled down where the animation already turns the same way (0x10011490)
    const f32 a = pitchH + pitchN, b = yawH + yawN;
    if (0.0f < lookAtYaw_ * a && m_LookAt_HorizontalAngleFactor)
        yaw = ai.MTH_FloatCurve(m_LookAt_HorizontalAngleFactor, a) * lookAtYaw_;
    if (0.0f < lookAtPitch_ * b && m_LookAt_VerticalAngleFactor)
        pitch = ai.MTH_FloatCurve(m_LookAt_VerticalAngleFactor, b) * lookAtPitch_;

    // 0.4 of each to the neck, and 0.4 more to the head after it
    const f32 yawPart = yaw * -0.4f, pitchPart = pitch * 0.4f;
    const Gear::Mat4 r = eulerRotation({0.0f, 0.0f, yawPart});  // 0x102FF2B0
    turn(n, r, pitchPart);
    h = mulRows(lh, n);
    turn(h, r, pitchPart);

    // The locals back (0x1005F560, 0x10012790)
    const Gear::Mat4 lnNew = mulRows(n, inverseRows(op));
    const Gear::Mat4 lhNew = mulRows(h, inverseRows(n));
    ai.SKL_LocalSet(skeleton_, neck, &lnNew);
    ai.SKL_LocalSet(skeleton_, head, &lhNew);
}

void BaseEnemy_Puppet::lookAtEye(u32 eye, u32 head, Gear::Vec3 point, f32 w, f32 cone, bool headAxis) {
    // 0x100CF3A0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.SKL_BoneExists(skeleton_, eye) == 0 || ai.SKL_BoneExists(skeleton_, head) == 0) return;
    Gear::Vec3 pe{};
    ai.SKL_GlobalTranslationGet(skeleton_, eye, &pe);
    const f32 dx = point.x - pe.x, dy = point.y - pe.y, dz = point.z - pe.z;
    const f32 l2 = (dy * dy + dx * dx) + dz * dz;
    if (1e-07f > l2) return;
    const f32 k = 1.0f / std::sqrt(l2);
    const Gear::Vec3 d{k * dx, k * dy, k * dz};

    // Kept within the cone about the head's sight
    Gear::Vec3 axis{};
    if (headAxis) ai.SKL_GlobalSightGet(skeleton_, head, &axis);
    const Gear::Vec3 c = coneClamp(d, axis, cone);  // 0x10300CD0

    // The eye's backward axis blended toward it by the look-at's weight
    Gear::Vec3 s{};
    ai.SKL_GlobalSightGet(skeleton_, eye, &s);
    const Gear::Vec3 e{-s.x, -s.y, -s.z};
    Gear::Vec3 blend{};
    ai.MTH_VecBlendRotate(&e, &c, lookAtWeight_, &blend);  // +0x950
    const Gear::Vec3 ax{blend.y * e.z - blend.z * e.y, blend.z * e.x - blend.x * e.z, blend.x * e.y - blend.y * e.x};
    if (1e-04f >= std::fabs(ax.x) && 1e-04f >= std::fabs(ax.y) && 1e-04f >= std::fabs(ax.z)) return;
    const f32 kk = 1.0f / std::sqrt((ax.y * ax.y + ax.x * ax.x) + ax.z * ax.z);
    const Gear::Vec3 n{kk * ax.x, kk * ax.y, kk * ax.z};
    const f32 angle = signedAngle(e, c, n) * w;  // 0x10300540
    Gear::Mat4 rot;

    ai.MTH_M44FromRotation(&n, angle, &rot);
    Gear::Mat4 g;
    ai.SKL_GlobalRotationGet(skeleton_, eye, &g);
    const Gear::Mat4 turned = mulRows(g, rot);
    ai.SKL_GlobalRotationSet(skeleton_, eye, &turned);
}

}  // namespace Rabbids
