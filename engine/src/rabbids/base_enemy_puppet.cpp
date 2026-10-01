#include "rabbids/base_enemy_puppet.h"

#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
constexpr i64 kTable = 7, kDyn = 0x15;
constexpr i32 kNeck = i32(0x8023796Du);
}  // namespace

BaseEnemy_Puppet::BaseEnemy_Puppet(const reflx::View& values) {
    steering_.load(values.structField("m_Steering"));
    softCol_.load(values.structField("m_SoftCol"));
    avoidance_.load(values.structField("m_ObstacleAvoidance"));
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
    dyn_ = ai.OBJ_MDFGet(object, kDyn, 0);
    // 0x100D0490's own part: the sounds follow Neck (+0x1CC), the look-at's state and caches reset
    followMode_ = kNeck;
    // The steering's init (0x102827D0): the puppet's DYN (+0x1BC) handed to the puppet's vt+0xB8
    // (0x1005EB50: nothing for the enemies), its gravity 0 and sphere 0 off; a rabbids::BunnyPuppet's
    // (+0x23E: the class test, hash 0xC69212B6) sphere 1 off too; the variations' ten draws
    steering_.bind(this, dyn_);
    steering_.initVariations();
    if (dyn_) {
        const core::Vec3 zero{};
        ai.DYN_GravitySet(dyn_, &zero);
        ai.DYN_ZDMFlagsSet(dyn_, 0, 2, 0);
        if (bunny) ai.DYN_ZDMFlagsSet(dyn_, 1, 2, 0);
    }
    // (CharacterVFX's init, 0x1026B410: [I] not mirrored), the obstacle avoidance's (0x1026FE80) and
    // the soft collision's (0x100130E0 with its reflected bits and curve)
    avoidance_.init(this);
    softCol_.init(object);
}

void BaseEnemy_Puppet::afterDyna(f32 dt) {
    // 0x100D0200
    if (!sightSteering_) return;
    // 0x1027F1E0 -> 0x1027E6E0: the object's matrix turned toward the target's sight
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);
    steering_.sight(m, target_, dt, actions_.customFlags(), actions_.kit());
    object->zd_MatrixSetM44(&m);
    yawSpeed_ = steering_.yawRate();
    steering_.frameEnd();  // 0x10280C20
}

}  // namespace rabbids
