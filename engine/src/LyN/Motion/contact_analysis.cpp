#include "Motion/contact_analysis.h"

#include <cmath>

#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/physics.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/sound_play.h"
#include "Objects/GameObject.h"
#include "Sound/SLib/SlibAI.h"

namespace LyN::Motion {

namespace {

// 0x478EA0 then SQRTSS: √((x·x + y·y) + z·z)
f32 norm3(Gear::Vec3 v) { return std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z); }

}  // namespace

void ContactAnalysis::analyze(PhysicsEntity& entity, f32 dt) {
    // 0x72F470: this frame's contact cleared (0x72EB20), the averages moved on
    found = {};
    previous = current;
    current = {};
    bool contact = false;
    const size_t n = bodies.size();
    for (size_t i = 0; i < n; i++) {
        if (bodies[i] >= entity.bodyCount()) continue;  // vt+0x24
        PhysicsBody& b = entity.body(bodies[i]);         // vt+0x28
        if (!b.enabled()) continue;                      // vt+0xE0

        // The first listed body with a report gives this frame's contact (0x72EFA0)
        if (!contact && b.contactCount() != 0) {
            contact = true;
            found = b.contact(0);
        }

        const Gear::Vec3 v = b.linearVelocity();  // vt+0x24
        current = {current.x + v.x, current.y + v.y, current.z + v.z};
    }

    // The average over every listed body (the disabled ones count)
    if (n != 0) {
        const f32 count = f32(n);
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
            const f32 t = persistenceTimer - dt;
            persistenceTimer = 0.0f - t >= 0.0f ? 0.0f : t;
            found = held;  // 0x72EFA0(+0x58)
        }
    } else {
        persistenceTimer = persistence;
        held = found;  // 0x72F1F0(+0xDC)
    }

    u32 s;
    if (!contact)
        s = (state & 3) == 0 ? 1 : 2;
    else
        s = (state & 0xC) == 0 ? 4 : 8;
    if (!moving)
        s |= (state & 0x30) == 0 ? 0x10 : 0x20;
    else
        s |= (state & 0xC0) == 0 ? 0x40 : 0x80;
    if (impact) s |= 0x100;
    state = s;
}

void ContactAnalysis::playSounds(PhysicsEntity& entity) {
    // 0x72FCF0, with the entity's MTN modifier (vt+4) and the sound interface (DAT_00DF81FC)
    Modifier* m = entity.owner;
    if (!m) return;
    Physics* physics = Physics::instance();
    LyN::Sound::SlibAi* slib = physics ? physics->sound : nullptr;
    auto active = [&](int i) {
        return slib && slib->system() && slib->system()->playing(LyN::Sound::System::InstanceId(sound[i]));
    };  // 0x72DFC0

    const bool inContact = (state & 0xC) != 0;
    const bool isMoving = (state & 0xC0) != 0;
    const bool contactMoving = inContact && isMoving;
    const bool stopSlide = ((state & 4) == 0 && (state & 0x40) == 0) && !contactMoving;

    // Nothing in the first 20 physics frames after the activation
    const bool settled = physics && !(physics->frame() < entity.activationFrame + 20);

    // 0x72ED60 (Motion/sound_play.h), following the modifier's object
    auto play = [&](int slot, u32 surface) { return soundPlay(m->contactSound(slot), surface, m->owner(), *m); };
    if ((state & 0x104) != 0 && !active(0) && settled) {
        sound[0] = play(0, found.surface(1.0f, 1));
        const f32 jump = norm3({current.x - previous.x, current.y - previous.y, current.z - previous.z});
        if (slib) slib->instanceParamSet(sound[0], 0x7D, jump);  // vt+0x88
    }

    const bool canSlide = !impactStopsOthers || !active(0);
    if (contactMoving && canSlide && !active(1) && settled) sound[1] = play(1, found.surface(1.0f, 1));
    if (active(1) && slib) slib->instanceParamSet(sound[1], 0x7D, norm3(current));
    const bool impactStops = impactStopsOthers && active(0);
    if ((stopSlide || impactStops) && active(1)) {
        slib->stop(sound[1]);  // vt+0x68
        sound[1] = 0;
    }
}

}  // namespace LyN::Motion
