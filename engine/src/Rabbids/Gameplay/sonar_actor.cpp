#include "Rabbids/Gameplay/MiniMap/sonar_actor.h"

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace Rabbids {

SonarActor::~SonarActor() {
    if (listedIn) listedIn->sonarActorForget(this);
}

void SonarActor::registerAs(OBJ* owner) {
    // 0x101F10D0
    object = owner ? g_AIFunctionTable->OBJ_ObjRefGet(owner) : nullptr;
    if (PlayerManager* pm = PlayerManager::instance()) {
        if (pm->sonarActorAdd(this)) listedIn = pm;  // 0x101F0F60
        registered = true;
    }
}

void SonarActor::unregister() {
    // 0x101F12C0
    if (PlayerManager* pm = PlayerManager::instance()) pm->sonarActorRemove(this);  // 0x101F1150
    registered = false;
}

void SonarActor::reset() {
    // 0x101F12E0
    object = nullptr;
    registered = false;
    detectable = false;
    cycle = 0;
    position = {};
}

}  // namespace Rabbids
