// Tools only, not in the original DLL: what the tools read of the level's gameplay objects: a mounted weapon, a
// ladder, a C4 wall, a mine, a destructible and an explosion. Each member looks the object up by its class
// (instanceOf), fills the ABI's state struct and says whether the object is one of that class.
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of.)

#include "Rabbids/Inspection/Tools.h"

#include "Abi/Inspection.h"
#include "Rabbids/Gameplay/Hazards/C4_Wall.h"
#include "Rabbids/Gameplay/Hazards/Destructible.h"
#include "Rabbids/Gameplay/Hazards/Traps.h"
#include "Rabbids/Gameplay/MountedWeapon.h"
#include "Rabbids/Gameplay/Traversal/MovementAreas.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Weapons/Projectiles/Effect_Explosion.h"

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
    auto* destructible = instanceOf<GPE_Destructible_Gen>(object);
    if (!destructible || !out) return false;
    destructible->stateGet(out);
    return true;
}

bool Tools::explosionGet(OBJ* object, ExplosionState* out) {
    auto* explosion = instanceOf<Effect_Explosion>(object);
    if (!explosion || !out) return false;
    explosion->stateGet(out);
    return true;
}

}  // namespace Rabbids::Inspection
