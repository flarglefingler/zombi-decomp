// A remote player's body (PlayableActor.h, remoteBodySetup). Ours: the DLL's SetupPuppets (0x100E47B0, PlayableActorPuppets.cpp)
// makes the actor's puppet of the kind its camera's views want; a remote player has no camera, and its body is always
// the third person's, so this makes that one, with the pieces of the set-up that put it in the world.
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include <cmath>

#include "Gear/Logging/Trace.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

namespace Rabbids {

namespace {
constexpr i32 kActionDeath = 2;  // the kit's death (the generic 0x100000's action): the body falls and lies
constexpr i32 kActionStand =
    283;  // a standing idle of the third-person kit (found by playing each action on a remote body and reading its
// bones: the head 1.63 m up all along, the arms at the sides; 2, 5 and 11 are deaths, 140 to 160 and
// the other movements are blend trees that stay in the bind pose without the weights the first-person
// puppet gives them)
constexpr i32 kKindThirdPerson = 2;  // the puppet kinds (PlayableActorPuppets.cpp): 1 first person, 2 third
constexpr u32 kFourViewsMask = 0xF;  // the views' bits that matter
constexpr f32 kTorchSide =
    0.15f;  // the torch in metres from the head: to the right, ahead and down (ours: a held torch)
constexpr f32 kTorchAhead = 0.2f;
constexpr f32 kTorchDown = -0.15f;
constexpr u32 kLeftLegBone = 0x060DF401;  // the legs' upper bones (ZombieHitReactions.cpp's table)
constexpr u32 kRightLegBone = 0x863D09FC;
constexpr u32 kSpine2Bone = 0x1630ABF4;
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
    if (auto* third = dynamic_cast<HumanPuppetThird*>(body)) third->remoteAimSet(true);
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

void PlayableActor::remoteBodyAnimate(const Gear::Vec3& velocity, const Gear::Vec3& sight, f32 pitch, bool dead,
                                      bool torchOn) {
    // The standing action, and the walk over it by the body's velocity (HumanPuppetThird::remoteStride: the data has no walk
    // for this body, docs/after-finishing/coop.md 12.13)
    HumanPuppet* body = puppet();
    if (!body) return;
    if (auto* third = dynamic_cast<HumanPuppetThird*>(body)) third->remoteMoveSet(dead ? Gear::Vec3{} : velocity);

    // The torch as its owner has it (the actor's own update of it follows the body's head)
    flashLightRemoteSet(torchOn && !dead);

    // The death: its health goes to 0 (so the zombies take it for a corpse), and the kit's death plays once; the owner's rebirth
    // (alive again) gives the health back and the body its idle
    if (remoteLife_ <= 0.0f && health() > 0.0f) remoteLife_ = health();
    if (dead) {
        if (health() > 0.0f) healthSet(0.0f, false, false);
        if (body->actions().action() != kActionDeath) body->playAction(kActionDeath, false, false, 0);

        return;
    }

    if (health() <= 0.0f && remoteLife_ > 0.0f) healthSet(remoteLife_, false, false);

    // What the actor's command would give the puppet each frame: the way it looks (its owner's yaw and pitch). The puppet's steering
    // turns the body toward the yaw only once it is more than 0.8 rad off and until it is within 0.3 (HumanPuppetThird::movementStep,
    // 0x1007F490), and its aiming IK turns the spine and the head toward the look within 1.2 rad of the body's sight
    // (aimingIk, 0x1007FBA0), as it does for a survivor aiming
    const f32 flat = std::sqrt(sight.x * sight.x + sight.y * sight.y);
    const Gear::Vec3 direction = flat > 1e-4f ? Gear::Vec3{sight.x / flat, sight.y / flat, 0.0f} : Gear::Vec3{0, 1, 0};
    body->targetMutable().dir = direction;
    body->targetMutable().look =
        Gear::Vec3{direction.x * std::cos(pitch), direction.y * std::cos(pitch), std::sin(pitch)};
    body->targetMutable().up = Gear::Vec3{0, 0, 1};

    // The torch: at the body's head a little to the side and ahead, aimed where its owner looks, with its up the world's (the actor's
    // own placement follows the head bone's axes, which put a third person's torch on the ground)
    if (body->skeleton() && flashLight_) {
        Gear::Vec3 head{};
        g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kHeadBone, &head);
        const Gear::Vec3 look = body->target().look;
        const Gear::Vec3 right{look.y * 1.0f - look.z * 0.0f, -look.x, 0.0f};  // look x up, the world's up
        const f32 rightLength = std::sqrt(right.x * right.x + right.y * right.y);
        const Gear::Vec3 side =
            rightLength > 1e-4f ? Gear::Vec3{right.x / rightLength, right.y / rightLength, 0.0f} : Gear::Vec3{1, 0, 0};
        const Gear::Vec3 up{side.y * look.z, -side.x * look.z, side.x * look.y - side.y * look.x};  // side x look
        Gear::Mat4 torch = Gear::Mat4::identity();
        torch.m[0] = side.x, torch.m[1] = side.y, torch.m[2] = 0.0f;
        torch.m[4] = look.x, torch.m[5] = look.y, torch.m[6] = look.z;
        torch.m[8] = up.x, torch.m[9] = up.y, torch.m[10] = up.z;
        torch.m[12] = head.x + side.x * kTorchSide + look.x * kTorchAhead;
        torch.m[13] = head.y + side.y * kTorchSide + look.y * kTorchAhead;
        torch.m[14] = head.z + kTorchDown;
        savedMatrix_ = torch;
        overrideMatrix_ = true;
    }

    if (body->actions().action() == kActionStand && !body->actions().notPlaying(kActionStand)) return;
    body->playAction(kActionStand, true, false, 0);
}

void PlayableActor::remoteBodyStrideTrace() const {
    // For the walk's check (docs/after-finishing/coop.md 12.13): the body's speed, the stride's weight and phase, where it stands and its
    // shins' sights in its own space, traced often enough (every 6 frames) for a cycle of 36 frames at a walk's speed
    const auto* third = dynamic_cast<const HumanPuppetThird*>(puppet());
    if (!third || !third->skeleton()) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Vec3 shins[2]{};
    ai.SKL_GlobalSightGet(third->skeleton(), kLeftLegBone, &shins[0]);
    ai.SKL_GlobalSightGet(third->skeleton(), kRightLegBone, &shins[1]);
    for (Gear::Vec3& shin : shins) {
        const Gear::Vec3 global = shin;
        ai.OBJ_VecGlobalToLocal(third->object, &global, &shin);
    }
    const Gear::Vec3& velocity = third->strideVelocity();
    const Gear::Vec3 feet = object->posGet();
    Gear::trace(
        Gear::Channel::Coop,
        "coop body stride speed=%.2f blend=%.2f phase=%.2f at=%.2f,%.2f left=%.2f,%.2f,%.2f right=%.2f,%.2f,%.2f\n",
        double(std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y)), double(third->strideBlend()),
        double(third->stridePhase()), double(feet.x), double(feet.y), double(shins[0].x), double(shins[0].y),
        double(shins[0].z), double(shins[1].x), double(shins[1].y), double(shins[1].z));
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
    if (flashLight_) {
        const Gear::Vec3 torch = flashLight_->posGet();
        Gear::trace(Gear::Channel::Coop, "coop body torch on=%d at=%.2f,%.2f,%.2f\n", m_displayFlashLight ? 1 : 0,
                    double(torch.x - feet.x), double(torch.y - feet.y), double(torch.z - feet.z));
    }
    {
        const Gear::Vec3 facing = body->object->sightGet();
        const Gear::Vec3 looking = body->target().look;
        Gear::trace(Gear::Channel::Coop, "coop body facing=%.2f look=%.2f pitch=%.2f\n",
                    double(std::atan2(facing.y, facing.x)), double(std::atan2(looking.y, looking.x)),
                    double(std::asin(looking.z)));
    }
    {
        Gear::Vec3 leftLeg{}, rightLeg{}, headSight{}, spineSight{};
        ai.SKL_GlobalSightGet(body->skeleton(), kSpine2Bone, &spineSight);
        ai.SKL_GlobalSightGet(body->skeleton(), kLeftLegBone, &leftLeg);
        ai.SKL_GlobalSightGet(body->skeleton(), kRightLegBone, &rightLeg);
        ai.SKL_GlobalSightGet(body->skeleton(), kHeadBone, &headSight);
        Gear::trace(
            Gear::Channel::Coop,
            "coop body legs left=%.2f,%.2f,%.2f right=%.2f,%.2f,%.2f head=%.2f,%.2f,%.2f spine=%.2f,%.2f,%.2f\n",
            double(leftLeg.x), double(leftLeg.y), double(leftLeg.z), double(rightLeg.x), double(rightLeg.y),
            double(rightLeg.z), double(headSight.x), double(headSight.y), double(headSight.z), double(spineSight.x),
            double(spineSight.y), double(spineSight.z));
    }
    Gear::trace(Gear::Channel::Coop,
                "coop body bones head=%.2f,%.2f,%.2f neck=%.2f,%.2f,%.2f right=%.2f,%.2f,%.2f left=%.2f,%.2f,%.2f\n",
                double(head.x), double(head.y), double(head.z), double(neck.x), double(neck.y), double(neck.z),
                double(right.x), double(right.y), double(right.z), double(left.x), double(left.y), double(left.z));
}

}  // namespace Rabbids
