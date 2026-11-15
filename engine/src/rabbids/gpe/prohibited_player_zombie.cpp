#include "rabbids/gpe/prohibited_player_zombie.h"

#include "rabbids/managers/game_manager.h"

namespace rabbids {

ProhibitedPlayerZombie::~ProhibitedPlayerZombie() {
    // 0x1018D810: with a game manager, the object taken out of its list
    if (GameManager* game = GameManager::instance()) game->prohibitedZoneRemove(object);
}

void ProhibitedPlayerZombie::zd_Init() {
    // 0x1018D870
    if (GameManager* game = GameManager::instance()) game->prohibitedZoneAdd(object);
}

}  // namespace rabbids
