// A remote player's body (PlayableActor.h, remoteBodySetup). Ours: the DLL's SetupPuppets (0x100E47B0, PlayableActorPuppets.cpp)
// makes the actor's puppet of the kind its camera's views want; a remote player has no camera, and its body is always
// the third person's, so this makes that one, with the pieces of the set-up that put it in the world.
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

namespace Rabbids {

namespace {
constexpr i32 kActionStand = 143;  // a standing movement of the third-person kit (141 and 142 show a weapon's prop)
constexpr i32 kKindThirdPerson = 2;  // the puppet kinds (PlayableActorPuppets.cpp): 1 first person, 2 third
constexpr u32 kFourViewsMask = 0xF;  // the views' bits that matter
}  // namespace

void PlayableActor::remoteBodySetup(i32 family, i32 outfit, const Shape_Manager::SpawnData& look) {
    survivorAppearanceSet(family, outfit, look);
    survivorAppearanceBound_ = true;

    bool created = false;
    HumanPuppet* body = puppetOfContext(kKindThirdPerson, &created);
    if (!body) return;

    puppetSet(body);
    body->kindSet(kKindThirdPerson);
    body->otherSet(nullptr);
    body->setActor(this);
    body->controlSet(true, true);

    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) {
        if (created) {
            shapes->spawnDataSet(survivorLook_);
            shapes->puppetSetup(nullptr, body->object, kKindThirdPerson, false);
            survivorLook_ = shapes->spawnDataGet();
        }
    }

    puppetChanged(nullptr);

    // What hits the body is heard (the zombies' pafs to its puppet go to CoopLink): the listener, once, whether the actor
    // was active for puppetChanged or not
    deactivated();
    activated();
    viewportSet(kFourViewsMask, kFourViewsMask);
    puppetPlace(false, false, true);
}

void PlayableActor::remoteBodyAnimate(f32 speed) {
    // One standing action for now (the kit's weapon-less movement trees are weighed by the FPS puppet's inputs only,
    // and which action is a plain walk is not traced yet: docs/after-finishing/coop.md 12.8, what is missing)
    (void)speed;
    HumanPuppet* body = puppet();
    if (!body) return;

    if (body->actions().action() == kActionStand && !body->actions().notPlaying(kActionStand)) return;
    body->playAction(kActionStand, true, false, 0);
}

}  // namespace Rabbids
