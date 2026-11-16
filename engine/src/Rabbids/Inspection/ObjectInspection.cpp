// Tools only, not in the original DLL: what the tools read of the level's gameplay objects: a mounted weapon, a ladder, a C4 wall, a mine, a destructible, an explosion
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of).

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Hazards/mine_trap.h"
#include "Rabbids/Gameplay/Hazards/C4_Wall.h"
#include "Rabbids/Gameplay/MountedWeapon/MountedWeapon.h"
#include "Rabbids/Gameplay/Hazards/Destructible.h"
#include "Rabbids/Weapons/Projectiles/Effect_Explosion.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include "Abi/Inspection.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_text.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace Rabbids::Inspection {

bool Tools::mountedWeaponGet(OBJ* object, MountedWeaponState* out) {
    auto* weapon = instanceOf<MountedWeapon>(object);
    if (!weapon || !out) return false;
    weapon->stateGet(out);
    return true;
}

bool Tools::ladderGet(OBJ* object, LadderState* out) {
    auto* ladder = instanceOf<Ladder>(object);
    if (!ladder || !out) return false;
    *out = {ladder->type(), ladder->down().enabled(), ladder->up().reachPosition()};
    return true;
}

bool Tools::c4Get(OBJ* object, C4State* out) {
    auto* wall = instanceOf<C4_Wall>(object);
    if (!wall || !out) return false;
    *out = {wall->exploded(), wall->available(), wall->promptEnabled(), wall->countdown(), wall->chargeObject()};
    return true;
}

bool Tools::mineGet(OBJ* object, MineState* out) {
    auto* mine = instanceOf<AI_MineTrap>(object);
    if (!mine || !out) return false;
    *out = {mine->trapState(), mine->playerSafe(), mine->pickupEnabled(), mine->fuse(), mine->pafRecords()};
    return true;
}

bool Tools::destructibleGet(OBJ* object, DestructibleState* out) {
    auto* d = instanceOf<GPE_Destructible_Gen>(object);
    if (!d || !out) return false;
    d->stateGet(out);
    return true;
}

bool Tools::explosionGet(OBJ* object, ExplosionState* out) {
    auto* e = instanceOf<Effect_Explosion>(object);
    if (!e || !out) return false;
    e->stateGet(out);
    return true;
}

}  // namespace Rabbids::Inspection
