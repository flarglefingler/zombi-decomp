#include "rabbids/behaviours/player/behaviour_stand_still.h"

#include "rabbids/entity/entity_command.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

i32 zd_BehaviourStandStill::update(f32, bool abort) {
    // 0x10104110: go to the actor's own position (within 1e-4, arriving at 0; 0x1025A460), the
    // sight's default (0x1025A520: type 0), submitted; then the same target resolved (0x10259D50,
    // 0x1025A840) and tested (vt+0xE8 against the actor's up, within its radius)
    PlayableActor& a = *actor_;
    const core::Vec3 pos = a.object->zd_PosGet();
    zd_EntityCommand c;

    c.goToValue(pos, 0.0001f, 0.0f);
    c.sight.type = 0;
    a.commandSubmit(c);
    zd_EntityCommand r;
    r.merge(c);
    r.resolveTarget(a.object->zd_PosGet(), a.maxSpeed());
    core::Mat4 m;
    a.object->zd_MatrixGetM44(&m);
    const core::Vec3 up{m.m[8], m.m[9], m.m[10]};
    const bool there = a.reached(r.targetPos, up, r.targetRadius);  // 0x10259B90, 0x10259BF0
    if (there) return kDone;

    return abort ? kAborted : kRunning;
}

}  // namespace rabbids
