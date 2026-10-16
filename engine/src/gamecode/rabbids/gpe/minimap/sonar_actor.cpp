#include "rabbids/gpe/minimap/sonar_actor.h"

#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

zd_SonarActor::~zd_SonarActor() {
    if (listedIn) listedIn->zd_SonarActorForget(this);
}

void zd_SonarActor::registerAs(zd_OBJ* owner) {
    // 0x101F10D0
    object = owner ? g_AIFunctionTable->OBJ_ObjRefGet(owner) : nullptr;
    if (PlayerManager* pm = PlayerManager::instance()) {
        if (pm->sonarActorAdd(this)) listedIn = pm;  // 0x101F0F60
        registered = true;
    }
}

void zd_SonarActor::unregister() {
    // 0x101F12C0
    if (PlayerManager* pm = PlayerManager::instance()) pm->sonarActorRemove(this);  // 0x101F1150
    registered = false;
}

void zd_SonarActor::reset() {
    // 0x101F12E0
    object = nullptr;
    registered = false;
    detectable = false;
    cycle = 0;
    position = {};
}

}  // namespace rabbids
