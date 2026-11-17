#include "Motion/ContactReports.h"

#include <cmath>

#include "Abi/Physics.h"
#include "MotionLibrary/Body.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Objects/GameObject.h"
#include "Sound/SLib/SlibAI.h"

// A body's contact reports, an entity's contact analysis with its sounds, and MOTION's sound play (the declarations
// are in ContactReports.h).
//   ContactReport::from, surface, otherObjectGet  the report made from the library's contact (0x7A0990), its
//                                                  surface's sound id by a ray (0x7A06D0) and the other body's object
//                                                  (0x7A0890).
//   ContactAnalysis::analyze, playSounds          the entity's contact state per frame (0x72F470) and the impact and
//                                                  slide sounds (0x72FCF0).
//   soundPlay                                     0x72ED60.
// Was: contact_report.cpp (ContactReport), contact_analysis.cpp (ContactAnalysis), sound_play.cpp (soundPlay).
// Docs: docs/formats/motion.md 4.7, 4.8.
// The file is built with -ffp-contract=off and analyze / playSounds keep the exe's float expressions whole; the
// sound-play part holds no float operation.

namespace LyN::Motion {

namespace {

// The sound id's ray of a contact sound: the query mask 1 (docs/formats/motion.md 4.7: "mask 1", 0x647B30 -> 0x645540)
constexpr u32 kContactSoundRayMask = 1;

// Nothing plays in the first 20 physics frames after the entity's activation (0x72FCF0)
constexpr u32 kSoundActivationDelayFrames = 20;

// The entity's two sound instances (ContactAnalysis::sound, +0x160 / +0x164)
constexpr int kImpactSound = 0;
constexpr int kSlideSound = 1;

// The sound's parameter 0x7D (SLib vt+0x88, 0xC32B90): the impact's jump of the average velocity, the slide's speed
constexpr u32 kSoundSpeedParameter = 0x7D;

// 0x72C2F0's flags: bits 1 and 2 set, 4 to 0x40 clear (0xC33040 maps them to SLib's 0x20, the kits' player's)
constexpr u32 kSoundPlayFlags = 3;

// The last argument of vt+0x90 (0xC32AF0) in 0x72ED60: 0xFF [I] (its meaning is not traced; the position and
// orientation arguments before it are 1, 1)
constexpr i32 kInstanceOwnerMode = 0xFF;

// 0x478EA0 then SQRTSS: √((x·x + y·y) + z·z)
f32 norm3(Gear::Vec3 vector) { return std::sqrt((vector.x * vector.x + vector.y * vector.y) + vector.z * vector.z); }

}  // namespace

ContactReport ContactReport::from(const LyN::MotionLibrary::BodyContact& contact) {
    // 0x7A0990: each body's wrapper (the library body's +0x14)
    ContactReport report;
    report.body = static_cast<PhysicsBody*>(contact.body->userData);
    report.other = static_cast<PhysicsBody*>(contact.other->userData);
    report.shape = contact.shape;
    report.otherShape = contact.otherShape;
    report.local = contact.local;
    report.point = contact.point;
    report.otherLocal = contact.otherLocal;
    report.otherPoint = contact.otherPoint;
    report.normal = contact.normal;
    report.separation = contact.separation;

    return report;
}

u32 ContactReport::surface(f32 length, u32 mask) const {
    // 0x7A06D0: 0x647B30(the other's point, −normal, length, mask, 0): the ray from point + d·(length
    // ·0.5) along −d (d = −normal) over `length`
    physics::Interface* queries = Physics::instance() ? Physics::instance()->queries : nullptr;
    if (!queries) return 0;

    const Gear::Vec3 direction{-normal.x, -normal.y, -normal.z};
    const Gear::Vec3 half{(direction.x * length) * 0.5f, (direction.y * length) * 0.5f, (direction.z * length) * 0.5f};
    const Gear::Vec3 origin{otherPoint.x + half.x, otherPoint.y + half.y, otherPoint.z + half.z};
    const Gear::Vec3 delta{-direction.x * length, -direction.y * length, -direction.z * length};
    physics::Ray* ray = queries->rayNew();

    ray->set(&origin, &delta);
    ray->commit();
    physics::QueryParams* params = queries->queryParamsNew();
    params->queryMaskSet(mask, 0);  // +0x10 / +0x14
    params->commit();
    physics::Result* result = queries->castRayWorld(0, queries->worldGet(0), ray, 1, params);  // 0x5CFDB0
    queries->queriesRun(0);  // DAT_00DA7798 vt+0xFC(0)
    u32 surface = 0;
    if (result && result->countGet() != 0) surface = result->hitGet(0)->materialGet();  // vt+0xC
    queries->resultRelease(result);
    queries->queryParamsRelease(params);
    queries->rayRelease(ray);

    return surface;
}

OBJ* ContactReport::otherObjectGet() const {
    // 0x7A0890: null without the other body (+0x3C)
    if (!other) return nullptr;

    const Modifier* modifier = other->entity().owner;
    return modifier ? modifier->owner() : nullptr;
}

void ContactAnalysis::analyze(PhysicsEntity& entity, f32 dt) {
    // 0x72F470: this frame's contact cleared (0x72EB20), the averages moved on
    found = {};
    previous = current;
    current = {};
    bool contact = false;
    const size_t listedCount = bodies.size();
    for (size_t i = 0; i < listedCount; i++) {
        if (bodies[i] >= entity.bodyCount()) continue;  // vt+0x24
        PhysicsBody& body = entity.body(bodies[i]);      // vt+0x28
        if (!body.enabled()) continue;                   // vt+0xE0

        // The first listed body with a report gives this frame's contact (0x72EFA0)
        if (!contact && body.contactCount() != 0) {
            contact = true;
            found = body.contact(0);
        }

        const Gear::Vec3 velocity = body.linearVelocity();  // vt+0x24
        current = {current.x + velocity.x, current.y + velocity.y, current.z + velocity.z};
    }

    // The average over every listed body (the disabled ones count)
    if (listedCount != 0) {
        const f32 count = f32(listedCount);
        current = {current.x / count, current.y / count, current.z / count};
    }

    bool impact = false;
    if (contact)
        impact = norm3({current.x - previous.x, current.y - previous.y, current.z - previous.z}) > impactThreshold;

    // Moving: above the threshold less the hysteresis to stay, plus it to start
    const f32 limit = moving ? movementThreshold - hysteresis : movementThreshold + hysteresis;
    moving = norm3(current) > limit;
    if (!contact) {
        // The persistence: the contact kept (the held one) while its timer runs
        if (0.0f < persistenceTimer) {
            contact = true;
            const f32 remaining = persistenceTimer - dt;
            persistenceTimer = 0.0f - remaining >= 0.0f ? 0.0f : remaining;
            found = held;  // 0x72EFA0(+0x58)
        }
    } else {
        persistenceTimer = persistence;
        held = found;  // 0x72F1F0(+0xDC)
    }

    u32 newState;
    if (!contact)
        newState = (state & kNoContactBits) == 0 ? kNoContactNew : kNoContactKept;
    else
        newState = (state & kContactBits) == 0 ? kContactNew : kContactKept;
    if (!moving)
        newState |= (state & kNotMovingBits) == 0 ? kNotMovingNew : kNotMovingKept;
    else
        newState |= (state & kMovingBits) == 0 ? kMovingNew : kMovingKept;
    if (impact) newState |= kImpact;
    state = newState;
}

void ContactAnalysis::playSounds(PhysicsEntity& entity) {
    // 0x72FCF0, with the entity's MTN modifier (vt+4) and the sound interface (DAT_00DF81FC)
    Modifier* modifier = entity.owner;
    if (!modifier) return;

    Physics* physics = Physics::instance();
    LyN::Sound::SlibAi* slib = physics ? physics->sound : nullptr;
    auto active = [&](int slot) {
        return slib && slib->system() && slib->system()->playing(LyN::Sound::System::InstanceId(sound[slot]));
    };  // 0x72DFC0

    const bool inContact = (state & kContactBits) != 0;
    const bool isMoving = (state & kMovingBits) != 0;
    const bool contactMoving = inContact && isMoving;
    const bool stopSlide = ((state & kContactNew) == 0 && (state & kMovingNew) == 0) && !contactMoving;

    // Nothing in the first 20 physics frames after the activation
    const bool settled = physics && !(physics->frame() < entity.activationFrame + kSoundActivationDelayFrames);

    // 0x72ED60 (Motion/ContactReports.h), following the modifier's object
    auto play = [&](int slot, u32 surface) {
        return soundPlay(modifier->contactSound(slot), surface, modifier->owner(), *modifier);
    };

    if ((state & (kContactNew | kImpact)) != 0 && !active(kImpactSound) && settled) {
        sound[kImpactSound] = play(kImpactSound, found.surface(1.0f, kContactSoundRayMask));
        const f32 jump = norm3({current.x - previous.x, current.y - previous.y, current.z - previous.z});
        if (slib) slib->instanceParamSet(sound[kImpactSound], kSoundSpeedParameter, jump);  // vt+0x88
    }

    const bool canSlide = !impactStopsOthers || !active(kImpactSound);
    if (contactMoving && canSlide && !active(kSlideSound) && settled)
        sound[kSlideSound] = play(kSlideSound, found.surface(1.0f, kContactSoundRayMask));
    if (active(kSlideSound) && slib) slib->instanceParamSet(sound[kSlideSound], kSoundSpeedParameter, norm3(current));
    const bool impactStops = impactStopsOthers && active(kImpactSound);
    if ((stopSlide || impactStops) && active(kSlideSound)) {
        slib->stop(sound[kSlideSound]);  // vt+0x68
        sound[kSlideSound] = 0;
    }
}

i32 soundPlay(const SLibSound* sound, u32 surface, OBJ* object, Modifier& modifier) {
    // 0x72ED60
    Physics* physics = Physics::instance();
    LyN::Sound::SlibAi* slib = physics ? physics->sound : nullptr;
    if (!slib || !sound) return 0;

    const i32 variable = slib->switchVariableGet(sound);  // vt+0x38
    if (variable != -1) slib->switchSet(modifier.handle(), variable, i32(surface));  // vt+0x4C

    // 0x72C2F0's flags: bits 1 and 2 set, 4 to 0x40 clear (0xC33040 maps them to SLib's 0x20, the kits' player's)
    const i32 instance = slib->play(sound, kSoundPlayFlags, modifier.handle());  // vt+0x64
    if (object) slib->instanceOwnerSet(instance, object, 1, 1, kInstanceOwnerMode);  // vt+0x90
    return instance;
}

}  // namespace LyN::Motion
