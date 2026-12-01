// A remote player's body (PlayableActor.h, remoteBodySetup). Ours: the DLL's SetupPuppets (0x100E47B0, PlayableActorPuppets.cpp)
// makes the actor's puppet of the kind its camera's views want; a remote player has no camera, and its body is always
// the third person's, so this makes that one, with the pieces of the set-up that put it in the world.
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

namespace Rabbids {

namespace {
constexpr i32 kActionStand =
    283;  // a standing idle of the third-person kit (found by playing each action on a remote body and reading its
// bones: the head 1.63 m up all along, the arms at the sides; 2, 5 and 11 are deaths, 140 to 160 and
// the other movements are blend trees that stay in the bind pose without the weights the first-person
// puppet gives them)
constexpr i32 kKindThirdPerson = 2;  // the puppet kinds (PlayableActorPuppets.cpp): 1 first person, 2 third
constexpr u32 kFourViewsMask = 0xF;  // the views' bits that matter
constexpr u32 kHeadBone = 0x07C159A2;  // the skeleton's bones (HumanPuppetThirdIK.cpp)
constexpr u32 kNeckBone = 0x8023796D;
constexpr u32 kRightHandBone = 0x75F94D30;
constexpr u32 kLeftHandBone = 0xB675F36C;
}  // namespace

void PlayableActor::remoteBodySetup(i32 family, i32 outfit, const Shape_Manager::SpawnData& look) {
    survivorAppearanceSet(family, outfit, look);
    survivorAppearanceBound_ = true;

    bool created = false;
    HumanPuppet* body = puppetOfContext(kKindThirdPerson, &created);
    if (!body) return;

    puppetSet(body);
    if (auto* third = dynamic_cast<HumanPuppetThird*>(body)) third->aimingIkOffSet(true);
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

void PlayableActor::remoteBodyAnimate(f32 speed, const Gear::Vec3& sight) {
    // One standing action for now (the kit's weapon-less movement trees are weighed by the FPS puppet's inputs only,
    // and which action is a plain walk is not traced yet: docs/after-finishing/coop.md 12.8, what is missing)
    (void)speed;
    HumanPuppet* body = puppet();
    if (!body) return;

    // What the actor's command would give the puppet each frame: the way it faces and looks. The third-person puppet's aiming IK
    // turns the spine and the arms toward the look it is given, and a puppet with none looks at the world's +Y whichever way it stands
    body->targetMutable().dir = sight;
    body->targetMutable().look = sight;
    body->targetMutable().up = Gear::Vec3{0, 0, 1};

    if (body->actions().action() == kActionStand && !body->actions().notPlaying(kActionStand)) return;
    body->playAction(kActionStand, true, false, 0);
}

void PlayableActor::remoteBodyBonesTrace() const {
    // For the checks and a bug report: where the body's head, neck and hands are, in metres from its feet (docs/after-finishing/coop.md
    // 12.8): a head about 1.6 above the feet and hands within an arm's length of the body are a body standing as a survivor does
    const HumanPuppet* body = puppet();
    if (!body || !body->skeleton()) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 feet = object->posGet();
    auto from = [&](u32 bone) {
        Gear::Vec3 at{};
        ai.SKL_GlobalTranslationGet(body->skeleton(), bone, &at);
        return Gear::Vec3{at.x - feet.x, at.y - feet.y, at.z - feet.z};
    };

    const Gear::Vec3 head = from(kHeadBone);
    const Gear::Vec3 neck = from(kNeckBone);
    const Gear::Vec3 right = from(kRightHandBone);
    const Gear::Vec3 left = from(kLeftHandBone);
    Gear::trace(Gear::Channel::Coop, "coop body action=%d kit=%d has=%d playing=%d\n", body->actions().action(),
                body->actions().kitAction(), body->hasAction(kActionStand, false) ? 1 : 0,
                body->actions().notPlaying(kActionStand) ? 0 : 1);
    Gear::trace(Gear::Channel::Coop,
                "coop body bones head=%.2f,%.2f,%.2f neck=%.2f,%.2f,%.2f right=%.2f,%.2f,%.2f left=%.2f,%.2f,%.2f\n",
                double(head.x), double(head.y), double(head.z), double(neck.x), double(neck.y), double(neck.z),
                double(right.x), double(right.y), double(right.z), double(left.x), double(left.y), double(left.z));
}

}  // namespace Rabbids
