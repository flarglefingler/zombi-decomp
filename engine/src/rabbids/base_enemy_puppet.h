#pragma once

#include "rabbids/compass_rose.h"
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

    const Steering& steering() const { return steering_; }
    const CompassRose& compassRose() const { return compassRose_; }
    const ObstacleAvoidance& obstacleAvoidance() const { return avoidance_; }
    const sharedLib::SoftCol& softCol() const { return softCol_; }
    // vt+0xA4 (0x100C0860): the steering's maximum speed
    f32 maxSpeed() { return steering_.maxSpeed(); }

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
    i32 speedCategory_ = 0;     // +0x944
    bool closeRange_ = false;   // +0x948
    bool sightSteering_ = true; // +0x271 (1 from the constructor's 0x100 at +0x270)
};

}  // namespace rabbids
