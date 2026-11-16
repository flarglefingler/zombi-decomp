#include "Rabbids/Zombies/base_enemy_puppet.h"

#include "Rabbids/Math/curves.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/vector.h"

namespace rabbids {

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
            core::Vec3 n, field4;
            ai.DYN_ReportGetV(dyn_, 0, 1, 0, &n);
            ai.DYN_ReportGetV(dyn_, 0, 1, 4, &field4);
            const core::Vec3 s = object->sightGet();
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
    headMatrix_ = spineMatrix_ = camBox_ = core::Mat4::identity();
    camBoxBlend_ = 1.0f;
    camBoxOn_ = false;
    lookAtYaw_ = lookAtPitch_ = 0.0f;

    // The steering's init (0x102827D0): the puppet's DYN (+0x1BC) handed to the puppet's vt+0xB8
    // (0x1005EB50: nothing for the enemies), its gravity 0 and sphere 0 off; a rabbids::BunnyPuppet's
    // (+0x23E: the class test, hash 0xC69212B6) sphere 1 off too; the variations' ten draws
    steering_.bind(this, dyn_, bunny);
    steering_.initVariations();
    if (dyn_) {
        const core::Vec3 zero{};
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
    core::Mat4 m;
    object->matrixGetM44(&m);
    steering_.sight(m, target_, dt, actions_.customFlags(), actions_.kit());
    object->matrixSetM44(&m);
    yawSpeed_ = steering_.yawRate();
    steering_.frameEnd();  // 0x10280C20

    // The pending sight (+0xD4, the move-and-play's: set with the banking, vt+0x34 / vt+0x30) and
    // turn (+0xE0, the path following's turn on the spot: the sight turned about the up,
    // 0x10301500, then vt+0x30)
    if (pendingSight_.x != 0.0f || pendingSight_.y != 0.0f || pendingSight_.z != 0.0f) {
        const core::Vec3 up = object->bankingGet();
        object->sightBankingSet(&pendingSight_, &up);
        pendingSight_ = {};
    }

    if (pendingTurn_ != 0.0f) {
        const core::Vec3 s = object->sightGet();  // vt+0x2C
        const core::Vec3 up = object->bankingGet();  // vt+0x34
        const core::Vec3 turned = rotateCW(s, pendingTurn_, up);

        object->sightBankingSet(&turned, &up);
        pendingTurn_ = 0.0f;
    }
}

void BaseEnemy_Puppet::place(const SteeringTarget& cmd) {
    // 0x100D0360
    placeObject(cmd);
    steering_.reset(cmd, dyn_, g_AIFunctionTable->TIME_GetDT(), object, groundTimer_, customFlags());  // 0x10282410
}

}  // namespace rabbids
