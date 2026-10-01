#pragma once

#include <algorithm>
#include <utility>
#include <vector>

#include "rabbids/compass_rose.h"
#include "rabbids/hit_action_map.h"
#include "rabbids/obstacle_avoidance.h"
#include "rabbids/puppet.h"
#include "rabbids/soft_col.h"
#include "rabbids/steering.h"
#include "reflx/reflection.h"

// rabbids::BaseEnemy_Puppet (hash 0xCC47DB34, size 0xA40, registration 0x100D07F0 (abstract),
// constructor 0x100CDD80, vtable 0x10328838; base rabbids::Puppet): an enemy's body, the zombie's
// (rabbids::BunnyPuppet). It holds its steering (m_Steering +0x2B0), its compass rose (+0x4F4), soft
// collision (+0x508), obstacle avoidance (+0x52C), effects (+0x5D4), look-at (+0x930..) and speed
// category (+0x944). Mirrored: the init (the Puppet's, the steering's with its DYN switches and table
// draws, the obstacle avoidance's and the soft collision's), the sight steering after the DYN
// (0x100D0200) and the speed category (0x100D01D0); the movement step is the class's
// (rabbids::BunnyPuppet, docs/gameplay/zombies.md 6.4). docs/gameplay/zombies.md 7.1.
namespace rabbids {

class BaseEnemy_Puppet : public Puppet {
public:
    // The reflected fields (0x100D07F0): m_Steering (the instance over the class defaults)
    explicit BaseEnemy_Puppet(const reflx::View& values);

    // 0x100D01D0: the speed category (+0x944); true the first time it's 2 (+0x948)
    bool speedCategorySet(i32 c);
    i32 speedCategory() const { return speedCategory_; }

    // vt+0xFC (0x100CF040): the head's horizontal sight (SKL_GlobalSightGet of the Head bone, its z
    // dropped below 0.8). [I] SKL_GlobalSightGet isn't implemented: the object's sight.
    core::Vec3 look() override { return sight(); }

    // vt+0xD8 (0x100D0360): placed by a target block: the Puppet's (0x10275080), then the
    // steering's reset to it (0x10282410: its speeds and directions, the DYN pushed)
    void place(const SteeringTarget& cmd) override;

    const Steering& steering() const { return steering_; }
    // vt+0xD4 (0x1008D6F0): the steering, which the path following's turn writes
    Steering& steeringMutable() { return steering_; }
    const CompassRose& compassRose() const { return compassRose_; }
    const ObstacleAvoidance& obstacleAvoidance() const { return avoidance_; }
    const sharedLib::SoftCol& softCol() const { return softCol_; }
    sharedLib::SoftCol& softCol() { return softCol_; }  // vt+0xE0
    sharedLib::SoftCol* softColGet() override { return &softCol_; }  // vt+0xE0
    // vt+0xA4 (0x100C0860): the steering's maximum speed
    f32 maxSpeed() { return steering_.maxSpeed(); }
    // vt+0xB0 (0x1008D710): the steering's measured velocity (+0x1D4 × +0x1FC)
    core::Vec3 steeringVelocity() const override { return steering_.measuredVelocity(); }
    // +0xE0: a turn (rad) the next after-DYN step applies about the up (the path following's turn
    // on the spot, 0x100A8A60)
    void pendingTurnSet(f32 a) { pendingTurn_ = a; }
    // +0xD4: a sight the next after-DYN step sets (the move-and-play's, 0x100AA4D0)
    void pendingSightSet(core::Vec3 s) { pendingSight_ = s; }
    // vt+0xF0 (0x1008D630): the head's position, the translation of its matrix cached after the
    // physics (+0x99C)
    core::Vec3 headPosition() const { return {headMatrix_.m[12], headMatrix_.m[13], headMatrix_.m[14]}; }
    // vt+0xF4 (0x1008D5A0): that matrix (+0x96C), the finishing blow's anchor
    const core::Mat4& headMatrix() const { return headMatrix_; }
    // 0x100CF140 (BunnyActor's vt+0x17C through it): the obstacle avoidance's two rays both hit
    // (+0x548; with `strict` a DYN wall report whose normal is against the sight, cos < −0.7071,
    // 0x102727A0), or an obstacle nearer than its immediate distance (+0x549; with `strict` the
    // soft collision pushed, +0x524)
    bool blocked(bool walls, bool actors, bool strict) const;

    // --- The hit reactions (docs/gameplay/melee.md 5.3) ---
    // 0x100CEEF0: the hit map's (+0x94C, rabbids/hit_action_map.h) generic action for the key,
    // 0x80000 without one
    i32 hitGeneric(const zd_HitKey& key) const;
    // 0x100CEF30 (the not-upright wait's enter, rabbids/behaviour_wait_upright.h): lying (category
    // 2), the lying category the body's pose gives (0x10276320 on the ragdoll's body 5, ±0.7071:
    // 1 → 0x17, 3 → 0x12, 4 → 0x13, 5 → 0x15, 6 → 0x14, else 2; vt+0x120); whether it crawls
    // (vt+0x124 is 4)
    bool lyingPoseSet();
    // The calls to the effects (m_CharacterVFX +0x5D4: the blood, 0x10267A00, 0x102657C0, 0x10267630,
    // 0x10265D90), the dismemberment (0x102663C0, 0x102668B0) and the hat (0x1008CA20) the zombie's
    // hits make, recorded for the tools: [I] blood and gore aren't mirrored (docs/deviations.md T38)
    void zd_EffectHook(const char* what) { zd_effectHooks_.push_back(what); }
    std::vector<const char*> zd_EffectHooksTake() { return std::exchange(zd_effectHooks_, {}); }
    // The effects' dismemberment (m_CharacterVFX's sets +0x2D0, +0x2D8): 0x10266D00 a bone cut off,
    // 0x10266D50 a bone holding a projectile; 0x102663C0 cuts one off when m_bCanGetDismembered
    // (+0x2D) and it isn't yet, 0x102668B0 sticks one. [I] Only the sets are kept: the limbs'
    // objects, the stumps and their effects aren't mirrored (gore, docs/deviations.md T38)
    bool boneCut(u32 bone) const { return std::find(cutBones_.begin(), cutBones_.end(), bone) != cutBones_.end(); }
    bool boneStuck(u32 bone) const { return std::find(stuckBones_.begin(), stuckBones_.end(), bone) != stuckBones_.end(); }
    void boneCutOff(u32 bone);
    void boneStick(u32 bone) {
        if (!boneStuck(bone)) stuckBones_.push_back(bone);
    }

protected:
    // 0x100D0490: the Puppet's init (0x10275DC0, through initActions with the class's map and
    // tree; the tree's build, vt+0x114, inits the compass rose), the sounds' bone (+0x1CC = Neck),
    // the look-at's caches, the steering's init (0x102827D0: its puppet and DYN, the DYN's gravity 0
    // and sphere 0 off, sphere 1 too for a rabbids::BunnyPuppet, the puppet's vt+0xB8 with the DYN,
    // its ten table draws), the obstacle avoidance's (0x1026FE80) and the soft collision's
    // (0x100130E0). [I] The effects' (0x1026B410) isn't mirrored.
    void baseEnemyInit(PuppetActions::GenericMapGet genericMap, i32 firstAction, bool bunny);
    // vt+0x74 (0x100D0200, after the DYN applied, Callback_AfterDyna_Update): with +0x271, the
    // sight steering turns the object to the target's sight (0x1027F1E0 -> 0x1027E6E0), the
    // per-frame states cleared (0x10280C20); a pending move (+0xD4) and turn (+0xE0) applied and
    // cleared ([I] nothing sets them here)
    void afterDyna(f32 dt);

    Steering steering_;         // +0x2B0
    CompassRose compassRose_;   // +0x4F4
    sharedLib::SoftCol softCol_;  // +0x508
    ObstacleAvoidance avoidance_; // +0x52C
    // The after-physics' caches (0x100867A0): the global matrices of the head bone (+0x5FC: the
    // effects' m_BoneId_Head) and of the spine (0x530EC1CB), the object's without a head bone
    void headMatricesCache();
    core::Vec3 pendingSight_;   // +0xD4
    f32 pendingTurn_ = 0;       // +0xE0
    core::Mat4 headMatrix_;     // +0x96C
    core::Mat4 spineMatrix_;    // +0x9AC
    u32 headBone_ = 0;          // +0x5FC (m_CharacterVFX's m_BoneId_Head, +0x5D4 + 0x28)
    i32 speedCategory_ = 0;     // +0x944
    bool closeRange_ = false;   // +0x948
    bool sightSteering_ = true; // +0x271 (1 from the constructor's 0x100 at +0x270)
    std::vector<const char*> zd_effectHooks_;
    bool canDismember_ = false;     // +0x5D4 + 0x2D: m_CharacterVFX's m_bCanGetDismembered
    std::vector<u32> cutBones_;     // +0x5D4 + 0x2D0
    std::vector<u32> stuckBones_;   // +0x5D4 + 0x2D8
};

}  // namespace rabbids
