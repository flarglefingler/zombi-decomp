#include "Rabbids/Zombies/compass_rose.h"

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"

namespace rabbids {

void CompassRose::init(Puppet* puppet) {
    // 0x1026CD30
    puppet_ = puppet;
    object_ = puppet->object;
    kit_ = puppet->actions().kit();
    speed_ = 0.0f;
}

i32 CompassRose::genericFor(i32 speedCategory, i32 category, bool water) {
    // 0x1026CCD0: the category itself is compared (3 a ladder, 4 crawling), not its ancestors
    const bool fast = 1 < speedCategory;
    if (category == 3) return 0x20059;
    if (category == 4) return 0x20057;
    if (water) return 0x20050 + (fast ? 1 : 0);
    if (speedCategory == 0) return 0x20058;

    return fast ? 0x2004F : 0x20057;
}

void CompassRose::update(bool command, i32 speedCategory) {
    // 0x1026CD60
    if (!command) return;
    const i32 current = puppet_->actions().generic();  // +0x21C

    // In deep water (0x10273F60: deeper than 1.2 m; docs/gameplay/water.md 5): the water moves
    const i32 g = genericFor(speedCategory, puppet_->categoryCurrent(), puppet_->inDeepWater());
    if (g == -1 || g == current) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.ACT_CurIsBlending(kit_) == 0) puppet_->playGenericAction(g, true, true, 0);  // vt+0x140
    speed_ = 0.0f;
    const i32 action = puppet_->genericLookup(g);  // 0x100D14C0 through the map (+0x218), −1 without one
    if (ai.ACT_ActionExists(kit_, action) != 0) speed_ = ai.ACT_ItemSpeedGet(kit_, action, 0);
}

u32 CompassRose::customFlags() const {
    // 0x1026CC10
    return puppet_->category(3) ? 0u : 0x16000u;
}

Gear::Vec3 CompassRose::mbMove() const {
    // 0x1026CC30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Vec3 local{};
    ai.ACT_NodeMBMoveGet(kit_, 0, puppet_->actions().node(), &local);
    Gear::Vec3 out;
    ai.OBJ_VecLocalToGlobal(object_, &local, &out);

    return out;
}

}  // namespace rabbids
