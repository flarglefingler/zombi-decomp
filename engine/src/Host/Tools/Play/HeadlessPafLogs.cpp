// What --melee and --ray print of the frame's hits: the shots, bullets, stimuli and pafs, and the probe rays.
// Was: the old headlessMain's pafsCheck and probesCheck.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

// --melee: the pafs the gamecode sent this frame, one line each
void HeadlessRun::pafsCheck(u32 f) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    // The capsule sweep of this frame's shooting update, and the stimuli the shots emitted
    const PlayerState s = player.state();
    if (s.sweep)
        std::printf(
            "%6u %7.3f sweep axis %.4f,%.4f,%.4f r %.3f hl %.3f centre %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f len %.4f "
            "hits %d\n",
            f, f * dt, s.sweepAxis.x, s.sweepAxis.y, s.sweepAxis.z, s.sweepRadius, s.sweepHalfLength, s.sweepCentre.x,
            s.sweepCentre.y, s.sweepCentre.z, s.sweepDirection.x, s.sweepDirection.y, s.sweepDirection.z, s.sweepLength,
            s.sweepHits);

    // A fire-arm's presses (the aim ray, the cone and its two draws, the bullet's direction and
    // its ray's hits, the critical's bonus) with their hits, and its shots' paf records
    for (const ShotInfo& sh : player.shots()) {
        if (!sh.shot)
            std::printf(
                "%6u %7.3f press from %.4f,%.4f,%.4f view %.5f,%.5f,%.5f aim point %.4f,%.4f,%.4f cone %.3f deg "
                "draws %.5f %.5f dir %.5f,%.5f,%.5f ray hits %d critical %.1f\n",
                f, f * dt, sh.origin.x, sh.origin.y, sh.origin.z, sh.aim.x, sh.aim.y, sh.aim.z, sh.aimPoint.x,
                sh.aimPoint.y, sh.aimPoint.z, sh.angle, sh.tilt, sh.roll, sh.dir.x, sh.dir.y, sh.dir.z, sh.rayHits,
                sh.criticalBonus);
        for (i32 k = 0; k < sh.count; k++) {
            const ShotRecordInfo& r = sh.records[k];
            std::printf(
                "%6u %7.3f %s %s kind %d part %d one %d mat %d at %.4f,%.4f,%.4f normal %.4f,%.4f,%.4f order %d", f,
                f * dt, sh.shot ? "shot record" : "press hit", objName(r.entity).c_str(), r.kind, r.part, r.one ? 1 : 0,
                r.material, r.position.x, r.position.y, r.position.z, r.normal.x, r.normal.y, r.normal.z, r.order);
            if (sh.shot) std::printf(" dist %.4f", r.distance);
            std::printf("\n");
        }
    }

    // The bullets: launched (the muzzle, the direction, the speed), their impact (where the
    // flight's first update left them; its effects with --gore)
    for (const BulletInfo& b : player.bullets()) {
        std::printf("%6u %7.3f bullet %s %s at %.4f,%.4f,%.4f dir %.5f,%.5f,%.5f speed %.1f life %.4f order %d\n", f,
                    f * dt, b.kind == 1 ? "impact" : (b.kind == 2 ? "flight" : "launch"), objName(b.object).c_str(),
                    b.position.x, b.position.y, b.position.z, b.dir.x, b.dir.y, b.dir.z, b.speed, b.life, b.order);

        // A thrown item's launch velocity (the guns' is zero: no line)
        const Gear::Vec3 v = b.velocity;
        if (b.kind == 0 && (v.x != 0.0f || v.y != 0.0f || v.z != 0.0f))
            std::printf("%6u %7.3f bullet velocity %.4f,%.4f,%.4f |v| %.4f\n", f, f * dt, v.x, v.y, v.z,
                        std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
    }

    for (const StimulusInfo& st : player.stimuli())
        std::printf("%6u %7.3f stimulus type %d at %.4f,%.4f,%.4f timer %.2f radius %.2f prio %d\n", f, f * dt, st.type,
                    st.position.x, st.position.y, st.position.z, st.timer, st.radius, st.priority);
    for (const PafInfo& i : player.pafs())
        std::printf("%6u %7.3f paf to %s type 0x%X dmg %.4f imp %.3f pos %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f wt %d "
                    "part kind %d part %d normal %.4f,%.4f,%.4f mat %u from %s\n",
                    f, f * dt, objName(i.target).c_str(), i.type, i.damage, i.impulse, i.pos.x, i.pos.y, i.pos.z,
                    i.dir.x, i.dir.y, i.dir.z, i.weaponType, (i.partFlags >> 1) & 3, i.partFlags >> 3, i.partNormal.x,
                    i.partNormal.y, i.partNormal.z, i.partMaterial, objName(i.sender).c_str());
}

// --ray: each probe after its frame, cast as the gamecode's rays are (world 0, query context 0)
void HeadlessRun::probesCheck(u32 f) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    for (const Probe& pr : probes) {
        if (pr.frame != f) continue;
        Gear::Vec3 o = pr.origin, d = pr.delta;
        if (pr.eye) {
            const Gear::Mat4& cam = player.viewMatrix();
            o = {cam.at(0, 3), cam.at(1, 3), cam.at(2, 3)};
            d = Gear::Vec3{cam.at(0, 1), cam.at(1, 1), cam.at(2, 1)} * pr.length;
        }

        physics::Interface& phys = player.physics();
        physics::QueryParams* q = phys.queryParamsNew();
        physics::Ray* r = phys.rayNew();

        r->set(&o, &d);
        q->queryMaskSet(u32(pr.mask), 0);

        // (the player's first-person puppet ignored, as the weapons' rays ignore it)
        if (LyN::Objects::GameObject* self = player.puppetObject()) q->ignoreObject(self);
        r->commit();
        q->commit();
        physics::Result* res = phys.castRayWorld(0, phys.worldGet(0), r, pr.max, q);
        phys.queriesRun(0);
        const i32 n = res ? res->countGet() : 0;
        std::printf("%6u %7.3f ray from %.4f,%.4f,%.4f delta %.4f,%.4f,%.4f mask 0x%X max %d: hit %d, %d hits\n", f,
                    f * dt, o.x, o.y, o.z, d.x, d.y, d.z, pr.mask, pr.max, res && res->hasHit() ? 1 : 0, n);
        for (i32 i = 0; i < n; i++) {
            const physics::CastHit* h = res->hitGet(i);
            std::printf(
                "%6u %7.3f ray hit %d dist %.4f at %.4f,%.4f,%.4f normal %.4f,%.4f,%.4f obj %s kind %u part %u sound %u "
                "gmat %u\n",
                f, f * dt, i, h->distance, h->position.x, h->position.y, h->position.z, h->normal.x, h->normal.y,
                h->normal.z, objName(h->objectGet()).c_str(), h->bodyKindGet(), h->shapePartGet(), h->materialGet(),
                h->gameMaterialGet());
        }

        if (res) phys.resultRelease(res);
        phys.queryParamsRelease(q);
        phys.rayRelease(r);
    }
}

}  // namespace Host::Tools
