// rabbids::BunnyActor's spitter (docs/gameplay/zombie_types.md 5): its range and its spit test
// (the brain's engage branch, bunny_controller_states.cpp) and the clock's rearm (state 0x1D).

#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/random.h"

namespace rabbids {

bool BunnyActor::spitRange(f32 d) {
    // 0x10098FF0
    if (!spitE4_) {
        if (d < spitCloseRange_) spitE4_ = true;  // +0x518
    } else if (spitLongRange_ <= d) {              // +0x514
        spitE4_ = false;
    }

    return !spitE4_ && d < spitTooFar_ && !crossing(true);  // +0x50C, 0x10255390(1)
}

bool BunnyActor::canSpit(Entity* target) {
    // 0x10098DB0
#pragma clang fp contract(off)
    if (!(spitIn_ <= spitClock_)) return false;  // +0xCE0, +0xCDC
    if (!target || crossing(true)) return false;

    // The puppet (vt+0x94(0)) crawling, eating, lying or on a ladder (0x102720B0)
    if (puppet_ && (puppet_->category(4) || puppet_->category(7) || puppet_->category(2) || puppet_->category(3)))
        return false;
    const core::Vec3 te = target->eye();  // vt+0x5C
    const core::Vec3 oe = eye();
    const core::Vec3 d{te.x - oe.x, te.y - oe.y, te.z - oe.z};
    const core::Vec3 s = object->zd_SightGet();  // vt+0x2C

    if (!(0.0f < s.y * d.y + s.x * d.x + s.z * d.z)) return false;

    // The ray from the own eye to the target's (0x1003C1C0: the default mask 0x52801)
    physics::Interface& phys = *g_physics_Interface;
    physics::zd_QueryParams* q = phys.zd_QueryParamsNew();
    physics::zd_Ray* r = phys.zd_RayNew();

    r->zd_Set(&oe, &d);  // vt+8
    if (puppet_) q->zd_IgnoreObject(puppet_->object);  // vt+0xC
    if (Puppet* tp = target->puppet(); tp && tp->object) q->zd_IgnoreObject(tp->object);
    r->zd_Commit();
    q->zd_Commit();
    physics::zd_Result* res = phys.zd_CastRayWorld(0, phys.zd_WorldGet(0), r, 1, q);  // 0x1003CAA0(1, 0)
    phys.zd_QueriesRun(0);
    const bool clear = !res || res->zd_CountGet() == 0;
    if (res) phys.zd_ResultRelease(res);
    phys.zd_QueryParamsRelease(q);  // 0x1003C1F0
    phys.zd_RayRelease(r);

    return clear;
}

void BunnyActor::spitRearm() {
    // 0x100B8A30's tail: +0xCDC = 0, +0xCE0 = a draw × m_Spitter_RandomTimeBetweenTwoSpits +
    // m_Spitter_TimeBetweenTwoSpits
    spitClock_ = 0.0f;
    spitIn_ = spitterSpitTime_[1] * g_zd_RandomTable.next() + spitterSpitTime_[0];
}

}  // namespace rabbids
