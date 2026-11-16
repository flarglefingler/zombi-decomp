#include "Rabbids/Zombies/Spawning/prohibited_player_zombie.h"

#include "Rabbids/Managers/GameManager.h"

namespace Rabbids {

ProhibitedPlayerZombie::~ProhibitedPlayerZombie() {
    // 0x1018D810: with a game manager, the object taken out of its list
    if (GameManager* game = GameManager::instance()) game->prohibitedZoneRemove(object);
}

void ProhibitedPlayerZombie::init() {
    // 0x1018D870
    if (GameManager* game = GameManager::instance()) game->prohibitedZoneAdd(object);
}

}  // namespace Rabbids
