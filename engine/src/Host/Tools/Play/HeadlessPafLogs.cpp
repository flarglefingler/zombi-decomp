// What --melee and --ray print of the frame's hits: the shots, bullets, stimuli and pafs, and the probe rays.
//   pafsCheck (--melee): the capsule sweep of the shooting update, a fire-arm's presses and shot records, the bullets,
//     the stimuli the shots emitted and the pafs the gamecode sent, one printed line each (docs/gameplay/melee.md 5.2,
//     docs/gameplay/firearms.md 4).
//   probesCheck (--ray, --ray-eye): each probe ray, cast after its frame through the engine's physics::Interface as
//     the gamecode's own rays are, with its hits.
// Was: the old headlessMain's pafsCheck and probesCheck.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

// BulletInfo::kind (Abi/Inspection.h): what a bullet's line says happened to it
constexpr i32 kBulletLaunch = 0;  // launched from the muzzle
constexpr i32 kBulletImpact = 1;  // its impact, where the flight's first update left it
constexpr i32 kBulletFlight = 2;  // the arrow's in-flight sample

// PafInfo::partFlags (Abi/Inspection.h): bits 1-2 the body-part record's kind, from bit 3 the part
constexpr u32 kPartKindShift = 1;
constexpr u32 kPartKindMask = 3;
constexpr u32 kPartShift = 3;

// The world a probe ray is cast in, and the query context its queries run in (the gamecode's rays use 0 and 0)
constexpr i32 kProbeWorld = 0;
constexpr i32 kProbeQueryContext = 0;

// The view matrix's columns --ray-eye reads: the translation is the eye, the second column the sight
constexpr i32 kCameraPositionColumn = 3;
constexpr i32 kCameraSightColumn = 1;

}  // namespace

// --melee: the pafs the gamecode sent this frame, one line each
void HeadlessRun::pafsCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    // The capsule sweep of this frame's shooting update, and the stimuli the shots emitted
    const PlayerState playerState = player.state();
    if (playerState.sweep)
        std::printf(
            "%6u %7.3f sweep axis %.4f,%.4f,%.4f r %.3f hl %.3f centre %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f len %.4f "
            "hits %d\n",
            frame, frame * dt, playerState.sweepAxis.x, playerState.sweepAxis.y, playerState.sweepAxis.z,
            playerState.sweepRadius, playerState.sweepHalfLength, playerState.sweepCentre.x, playerState.sweepCentre.y,
            playerState.sweepCentre.z, playerState.sweepDirection.x, playerState.sweepDirection.y,
            playerState.sweepDirection.z, playerState.sweepLength, playerState.sweepHits);

    // A fire-arm's presses (the aim ray, the cone and its two draws, the bullet's direction and
    // its ray's hits, the critical's bonus) with their hits, and its shots' paf records
    for (const ShotInfo& shotInfo : player.shots()) {
        if (!shotInfo.shot)
            std::printf(
                "%6u %7.3f press from %.4f,%.4f,%.4f view %.5f,%.5f,%.5f aim point %.4f,%.4f,%.4f cone %.3f deg "
                "draws %.5f %.5f dir %.5f,%.5f,%.5f ray hits %d critical %.1f\n",
                frame, frame * dt, shotInfo.origin.x, shotInfo.origin.y, shotInfo.origin.z, shotInfo.aim.x,
                shotInfo.aim.y, shotInfo.aim.z, shotInfo.aimPoint.x, shotInfo.aimPoint.y, shotInfo.aimPoint.z,
                shotInfo.angle, shotInfo.tilt, shotInfo.roll, shotInfo.dir.x, shotInfo.dir.y, shotInfo.dir.z,
                shotInfo.rayHits, shotInfo.criticalBonus);

        for (i32 k = 0; k < shotInfo.count; k++) {
            const ShotRecordInfo& record = shotInfo.records[k];

            std::printf(
                "%6u %7.3f %s %s kind %d part %d one %d mat %d at %.4f,%.4f,%.4f normal %.4f,%.4f,%.4f order %d", frame,
                frame * dt, shotInfo.shot ? "shot record" : "press hit", objName(record.entity).c_str(), record.kind,
                record.part, record.one ? 1 : 0, record.material, record.position.x, record.position.y,
                record.position.z, record.normal.x, record.normal.y, record.normal.z, record.order);

            if (shotInfo.shot) std::printf(" dist %.4f", record.distance);
            std::printf("\n");
        }
    }

    // The bullets: launched (the muzzle, the direction, the speed), their impact (where the
    // flight's first update left them; its effects with --gore)
    for (const BulletInfo& bullet : player.bullets()) {
        // (the kind's name stays a nested ternary: an if chain that sets it first lays the blocks out differently)
        std::printf("%6u %7.3f bullet %s %s at %.4f,%.4f,%.4f dir %.5f,%.5f,%.5f speed %.1f life %.4f order %d\n",
                    frame, frame * dt,
                    bullet.kind == kBulletImpact ? "impact" : (bullet.kind == kBulletFlight ? "flight" : "launch"),
                    objName(bullet.object).c_str(), bullet.position.x, bullet.position.y, bullet.position.z,
                    bullet.dir.x, bullet.dir.y, bullet.dir.z, bullet.speed, bullet.life, bullet.order);

        // A thrown item's launch velocity (the guns' is zero: no line)
        const Gear::Vec3 velocity = bullet.velocity;
        if (bullet.kind == kBulletLaunch && (velocity.x != 0.0f || velocity.y != 0.0f || velocity.z != 0.0f))
            std::printf("%6u %7.3f bullet velocity %.4f,%.4f,%.4f |v| %.4f\n", frame, frame * dt, velocity.x,
                        velocity.y, velocity.z,
                        std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z));
    }

    for (const StimulusInfo& stimulus : player.stimuli())
        std::printf("%6u %7.3f stimulus type %d at %.4f,%.4f,%.4f timer %.2f radius %.2f prio %d\n", frame, frame * dt,
                    stimulus.type, stimulus.position.x, stimulus.position.y, stimulus.position.z, stimulus.timer,
                    stimulus.radius, stimulus.priority);

    for (const PafInfo& paf : player.pafs())
        std::printf("%6u %7.3f paf to %s type 0x%X dmg %.4f imp %.3f pos %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f wt %d "
                    "part kind %d part %d normal %.4f,%.4f,%.4f mat %u from %s\n",
                    frame, frame * dt, objName(paf.target).c_str(), paf.type, paf.damage, paf.impulse, paf.pos.x,
                    paf.pos.y, paf.pos.z, paf.dir.x, paf.dir.y, paf.dir.z, paf.weaponType,
                    (paf.partFlags >> kPartKindShift) & kPartKindMask, paf.partFlags >> kPartShift, paf.partNormal.x,
                    paf.partNormal.y, paf.partNormal.z, paf.partMaterial, objName(paf.sender).c_str());
}

// --ray: each probe after its frame, cast as the gamecode's rays are (world 0, query context 0)
void HeadlessRun::probesCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    for (const Probe& probe : probes) {
        if (probe.frame != frame) continue;

        Gear::Vec3 origin = probe.origin, delta = probe.delta;
        if (probe.eye) {
            const Gear::Mat4& camera = player.viewMatrix();
            origin = {camera.at(0, kCameraPositionColumn), camera.at(1, kCameraPositionColumn),
                      camera.at(2, kCameraPositionColumn)};
            delta = Gear::Vec3{camera.at(0, kCameraSightColumn), camera.at(1, kCameraSightColumn),
                               camera.at(2, kCameraSightColumn)} *
                    probe.length;
        }

        physics::Interface& physicsInterface = player.physics();
        physics::QueryParams* query = physicsInterface.queryParamsNew();
        physics::Ray* ray = physicsInterface.rayNew();

        ray->set(&origin, &delta);
        query->queryMaskSet(u32(probe.mask), 0);

        // (the player's first-person puppet ignored, as the weapons' rays ignore it)
        if (LyN::Objects::GameObject* self = player.puppetObject()) query->ignoreObject(self);

        ray->commit();
        query->commit();

        physics::Result* result = physicsInterface.castRayWorld(
            kProbeQueryContext, physicsInterface.worldGet(kProbeWorld), ray, probe.max, query);
        physicsInterface.queriesRun(0);

        const i32 hitCount = result ? result->countGet() : 0;
        std::printf("%6u %7.3f ray from %.4f,%.4f,%.4f delta %.4f,%.4f,%.4f mask 0x%X max %d: hit %d, %d hits\n", frame,
                    frame * dt, origin.x, origin.y, origin.z, delta.x, delta.y, delta.z, probe.mask, probe.max,
                    result && result->hasHit() ? 1 : 0, hitCount);

        for (i32 i = 0; i < hitCount; i++) {
            const physics::CastHit* hit = result->hitGet(i);

            std::printf(
                "%6u %7.3f ray hit %d dist %.4f at %.4f,%.4f,%.4f normal %.4f,%.4f,%.4f obj %s kind %u part %u sound "
                "%u gmat %u\n",
                frame, frame * dt, i, hit->distance, hit->position.x, hit->position.y, hit->position.z, hit->normal.x,
                hit->normal.y, hit->normal.z, objName(hit->objectGet()).c_str(), hit->bodyKindGet(),
                hit->shapePartGet(), hit->materialGet(), hit->gameMaterialGet());
        }

        if (result) physicsInterface.resultRelease(result);
        physicsInterface.queryParamsRelease(query);
        physicsInterface.rayRelease(ray);
    }
}

}  // namespace Host::Tools
