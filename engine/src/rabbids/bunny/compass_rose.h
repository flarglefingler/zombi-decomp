#pragma once

#include "abi/handles.h"
#include "gear/math.h"

// rabbids::CompassRose (hash 0x590BC77F, 0x14 bytes, registration 0x1026CE70; a BaseEnemy_Puppet's
// m_CompassRose, +0x4F4): picks a zombie's locomotion action and its speed. While the body has a
// command it asks for the move generic of its speed category (0x20058 roaming, 0x20057 walking,
// 0x2004F close range; 0x20057 crawling, 0x20059 on a ladder, 0x20050 / 0x20051 in water) through
// the body's generic map, and keeps the action's track-list speed (ACT_ItemSpeedGet), which the
// movement step writes into the steering's maximum every frame; the root motion takes the action
// node's magic box. Its registered fields are two debug flags; the tables its reflection data
// carries are fields the DLL no longer registers. docs/gameplay/zombies.md 7.4.
namespace rabbids {

class Puppet;

class CompassRose {
public:
    // 0x1026CD30 (from the tree's build, vt+0x114 = 0x100864C0): the puppet (+0xC), its object (+4,
    // a reference), its action kit (+8, the puppet's +0xE4), the speed (+0x10) 0
    void init(Puppet* puppet);

    // 0x1026CD60(dt, command, +0x78A (unread), speed category): with a command, the move generic
    // (0x1026CCD0) played when it isn't the puppet's current one (PlayGenericAction(g, 1, 1, 0),
    // unless ACT_CurIsBlending), and its kit action's item speed kept (+0x10, 0 when the kit lacks
    // the action)
    void update(bool command, i32 speedCategory);

    // 0x1026CCC0
    f32 speed() const { return speed_; }

    // 0x1026CC10: the custom flags a command adds (the body's vt+0x118): 0x16000 (the magic box's
    // direction and speed, and bit 0x10000), none on a ladder
    u32 customFlags() const;

    // 0x1026CC30: the root action node's magic-box move (ACT_NodeMBMoveGet) in the world's axes
    // (OBJ_VecLocalToGlobal)
    core::Vec3 mbMove() const;

    // 0x1026CCD0(speed category, category, -, in water)
    static i32 genericFor(i32 speedCategory, i32 category, bool water);

private:
    Puppet* puppet_ = nullptr;  // +0xC
    zd_OBJ* object_ = nullptr;  // +4
    zd_MDF* kit_ = nullptr;     // +8
    f32 speed_ = 0;             // +0x10
};

}  // namespace rabbids
