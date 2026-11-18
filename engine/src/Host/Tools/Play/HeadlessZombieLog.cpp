// What --zombies (with --outfits, --look-rows, --penetration, --melee, --player-zombie) prints of the zombies, and the rows
// after the frame's row that --motion, --motion-support, --zombies and --player-zombie add.
// Was: the old headlessMain's objName, zombieShown, zombieRow, zombiesCheck, and the last block of afterFrame's rows.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

std::string HeadlessRun::objName(OBJ* o) {
    LyN::BigFile::Library& lib = *library_;

    return o ? lib.nameOf(LyN::Objects::GameObject::from(o)->key()) : std::string("-");
}

bool HeadlessRun::zombieShown(const ZombieState& z) {
    return zombieFilter.empty() || objName(z.spawner).find(zombieFilter) != std::string::npos;
}

void HeadlessRun::zombieRow(u32 f, const ZombieState& z) {
    const f32& dt = dt_;

    if (!zombieShown(z)) return;

    // (neck: the Neck bone in the body's space, X right, Y the sight, Z up: the pose its skeleton plays)
    Gear::Vec3 neck;
    if (z.puppet)
        if (auto* skl = static_cast<LyN::Skeleton::Modifier*>(
                LyN::Objects::GameObject::from(z.puppet)->modifier(LyN::Skeleton::kComponent, 0)))
            neck = [&] {
                const Gear::Mat4 m = skl->boneDrawn(0x8023796D);
                return Gear::Vec3{m.m[12], m.m[13], m.m[14]};
            }();
    std::printf("%6u %7.3f zombie %s st %d at %.4f,%.4f,%.4f sight %.5f,%.5f act %d node %d cat %d gt %.3f spd %.4f "
                "hp %.1f neck %.4f,%.4f,%.4f\n",
                f, f * dt, objName(z.spawner).c_str(), z.status, z.position.x, z.position.y, z.position.z, z.sight.x,
                z.sight.y, z.action, z.nodeAction, z.category, z.groundTimer, z.speed, z.health, neck.x, neck.y,
                neck.z);

    // The brain: its state, its behaviour (id, flags) and the manager's list, the target, the
    // point, the scripted phase, the path move's outcome, crossing state and waypoint, the
    // detector (perceived type, player slot 0's flags and memory, ran, best target), the rage,
    // the puppet's speed category and maximum speed
    if (lookRows && z.puppet) {
        // The Head bone's sight in the body's space (its owner matrix's Y row) and the target's
        // bearing from the body's sight, both about Z, left positive
        Gear::Vec3 head{0, 1, 0};
        if (auto* skl = static_cast<LyN::Skeleton::Modifier*>(
                LyN::Objects::GameObject::from(z.puppet)->modifier(LyN::Skeleton::kComponent, 0))) {
            const Gear::Mat4 h = skl->boneDrawn(0x07C159A2);
            head = {h.m[4], h.m[5], h.m[6]};
        }

        f32 bearing = 0;
        if (z.target) {
            const Gear::Vec3 t = LyN::Objects::GameObject::from(z.target)->posGet();
            const f32 dx = t.x - z.position.x, dy = t.y - z.position.y;
            bearing = std::atan2(z.sight.x * dy - z.sight.y * dx, z.sight.x * dx + z.sight.y * dy) * 57.29578f;
        }

        std::printf("%6u %7.3f look %s w %.3f type %d head %.4f,%.4f,%.4f yaw %.1f tgt %.1f\n", f, f * dt,
                    objName(z.spawner).c_str(), z.lookAtWeight, z.lookType, head.x, head.y, head.z,
                    std::atan2(-head.x, head.y) * 57.29578f, bearing);
    }

    if (penetrationRows && z.puppet)
        std::printf("%6u %7.3f penetration %s reach %.4f,%.4f,%.4f shift %.4f,%.4f,%.4f\n", f, f * dt,
                    objName(z.spawner).c_str(), z.penetrationReach.x, z.penetrationReach.y, z.penetrationReach.z,
                    z.penetrationShift.x, z.penetrationShift.y, z.penetrationShift.z);
    if (z.brainState < 0) return;
    std::printf(
        "%6u %7.3f brain %s st 0x%X beh 0x%X/%03X [%s] tgt %s pt %d %.3f,%.3f,%.3f stim 0x%X phase %u path %d/%d "
        "wp %.3f,%.3f,%.3f det 0x%X slot 0x%X %.2f run %d best %s rage %.2f spdcat %d max %.3f\n",
        f, f * dt, objName(z.spawner).c_str(), u32(z.brainState), u32(z.behaviour), z.behaviourFlags, z.behaviours,
        objName(z.target).c_str(), z.pointValid ? 1 : 0, z.point.x, z.point.y, z.point.z, z.pointStimulus, z.phase,
        z.pathOutcome, z.pathCrossing, z.waypoint.x, z.waypoint.y, z.waypoint.z, z.perceived, z.slotFlags, z.slotTimer,
        z.detectorRun ? 1 : 0, objName(z.bestTarget).c_str(), z.rage, z.puppetSpeedCategory, z.maxSpeed);
    if (melee)
        std::printf("%6u %7.3f zombie %s hits %u last dmg %.4f bone %08X headshot %d level %d down %d hp %.3f/%.1f\n",
                    f, f * dt, objName(z.spawner).c_str(), z.hits, z.lastHitDamage, z.lastHitBone,
                    z.lastHitHeadshot ? 1 : 0, z.lastHitLevel, z.lastHitDown ? 1 : 0, z.health, z.maxHealth);
    if (z.stuckBolts)
        std::printf("%6u %7.3f bolt %s stuck %d at %.4f,%.4f,%.4f loot type 104 count %d\n", f, f * dt,
                    objName(z.spawner).c_str(), z.stuckBolts, z.firstBoltPosition.x, z.firstBoltPosition.y,
                    z.firstBoltPosition.z, z.boltLootCount);
}

// --zombies: the spawners as the last frame left them
void HeadlessRun::zombiesCheck(u32 f) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    const std::vector<ZombieState> now = player.zombies();
    if (lastZombies.empty()) {
        u32 applied = 0;
        for (const ZombieState& z : now) {
            applied += z.applied ? 1 : 0;
            if (!zombieShown(z)) continue;
            const Gear::Mat4& m = LyN::Objects::GameObject::from(z.spawner)->matrix;
            std::printf("%6u %7.3f spawner %s applies %d delay %.3f type %d at %.3f,%.3f,%.3f\n", f, f * dt,
                        objName(z.spawner).c_str(), z.applied ? 1 : 0, z.delay, z.zombieType, m.at(0, 3), m.at(1, 3),
                        m.at(2, 3));
        }

        std::printf("%6u %7.3f spawners %zu, %u applied\n", f, f * dt, now.size(), applied);
    }

    for (size_t i = 0; i < now.size(); i++) {
        const ZombieState& z = now[i];
        if (!zombieShown(z)) continue;
        const ZombieState* before =
            i < lastZombies.size() && lastZombies[i].spawner == z.spawner ? &lastZombies[i] : nullptr;
        const bool appliedChange = before && before->applied != z.applied;

        if (appliedChange)
            std::printf("%6u %7.3f spawner %s applies %d\n", f, f * dt, objName(z.spawner).c_str(), z.applied ? 1 : 0);
        if (before && before->status == z.status) continue;
        if (!before && z.status == -1) continue;
        std::printf(
            "%6u %7.3f spawner %s status %d actor %s (%d rank %d) body %s (%d rank %d) family %d outfit %d shape %d "
            "variant %d head %d %s accessory %d hp %.1f/%.1f speedcat %d registered %d\n",
            f, f * dt, objName(z.spawner).c_str(), z.status, objName(z.actor).c_str(), z.actorApplies ? 1 : 0,
            z.actorRank, objName(z.puppet).c_str(), z.puppetApplies ? 1 : 0, z.puppetRank, z.family, z.outfit, z.shape,
            z.variant, z.head, objName(z.headObject).c_str(), z.accessory, z.health, z.maxHealth, z.speedCategory,
            z.registered ? 1 : 0);

        // A spawner that lies its zombie dead (stances 18, 23 and 32: the Tower beach's RavenOfDee corpse) has its
        // first status 1, never 0: its look is listed when it first appears
        const bool appeared = !before || before->status == -1;
        if (outfits && z.puppet && (z.status == 0 || (z.status == 1 && appeared))) {
            const auto head = visibleMaterial(z.headObject, 0), upper = visibleMaterial(z.upperObject, 0),
                       lower = visibleMaterial(z.lowerObject, 0), upperCloth = visibleMaterial(z.upperObject, 1),
                       lowerCloth = visibleMaterial(z.lowerObject, 1);

            std::printf(
                "%6u %7.3f spawner %s outfit %s family %d outfit %d shape %d variant %d head %d skin %d/%d up %d/%d "
                "low %d/%d accessory %d hat %d skinDraw %08X/%08X %08X/%08X %08X/%08X clothDraw %08X %08X clothTint %06X %06X parts %s %s "
                "subs %d/%d %d/%d\n",
                f, f * dt, objName(z.spawner).c_str(), objName(z.puppet).c_str(), z.family, z.outfit, z.shape,
                z.variant, z.head, z.skinSet, z.skinColor, z.upBodyMat, z.upBodyColor, z.lowBodyMat, z.lowBodyColor,
                z.accessory, z.hat ? 1 : 0, head.first, head.second, upper.first, upper.second, lower.first,
                lower.second, upperCloth.first, lowerCloth.first, visibleExtra(z.upperObject),
                visibleExtra(z.lowerObject), objName(z.upperObject).c_str(), objName(z.lowerObject).c_str(),
                z.upSkinSub, z.upClothSub, z.lowSkinSub, z.lowClothSub);
        }

        if (z.puppet) {
            // The body's components in their order (class ids: 69 AI, 15 action kit, 21 DYN, ...)
            std::string mdf;
            for (const auto& m : LyN::Objects::GameObject::from(z.puppet)->modifiers())
                mdf += Gear::format("%s%u", mdf.empty() ? "" : " ", m->type());
            std::printf("%6u %7.3f spawner %s body components %s\n", f, f * dt, objName(z.spawner).c_str(),
                        mdf.c_str());
        }

        if (z.status >= 0) zombieRow(f, z);
    }

    // --melee: a line per hit a zombie took (its behaviour, the reaction's generic action, the
    // combo's grade, dead or knocked down, the fall, the side, the bone, the damage, the health,
    // the combo meter), one when its action, category or behaviours change, and the effects'
    // calls (recorded, not mirrored)
    if (melee)
        for (size_t i = 0; i < now.size(); i++) {
            const ZombieState& z = now[i];
            if (!zombieShown(z) || z.status < 0) continue;
            const ZombieState* b =
                i < lastZombies.size() && lastZombies[i].spawner == z.spawner ? &lastZombies[i] : nullptr;
            if (b && b->hits != z.hits)
                std::printf(
                    "%6u %7.3f zombie %s hit %u beh %d generic 0x%X level %d down %d fall %d %s bone %08X dmg %.4f "
                    "hp %.3f combo %d/%u\n",
                    f, f * dt, objName(z.spawner).c_str(), z.hits, z.lastHitBehaviour, u32(z.lastHitGeneric),
                    z.lastHitLevel, z.lastHitDown ? 1 : 0, z.lastHitFall, z.lastHitFront ? "front" : "back",
                    z.lastHitBone, z.lastHitDamage, z.health, z.comboLevel, z.comboCount);
            if (b && b->hits != z.hits && z.jammer)
                std::printf("%6u %7.3f zombie %s jammer damage %.3f\n", f, f * dt, objName(z.spawner).c_str(),
                            z.jammerDamage);
            if (b && (b->action != z.action || b->category != z.category ||
                      std::strcmp(b->behaviours, z.behaviours) != 0 || b->finishHimEnabled != z.finishHimEnabled))
                std::printf(
                    "%6u %7.3f zombie %s act %d node %d cat %d beh [%s] brain 0x%X hp %.1f at %.3f,%.3f,%.3f finish %d\n",
                    f, f * dt, objName(z.spawner).c_str(), z.action, z.nodeAction, z.category, z.behaviours,
                    u32(z.brainState), z.health, z.position.x, z.position.y, z.position.z, z.finishHimEnabled ? 1 : 0);
            if (z.effects[0])
                std::printf("%6u %7.3f zombie %s effects %s\n", f, f * dt, objName(z.spawner).c_str(), z.effects);

            // The ragdoll: the commands sent, and a line when its flags, the corpse's state or
            // the enemy manager's counts change
            if (z.ragdollCommands[0] || !b || b->ragdollFlags != z.ragdollFlags || b->cheap != z.cheap ||
                b->released != z.released || b->ragdollsAwake != z.ragdollsAwake || b->deadCount != z.deadCount ||
                b->cadaverCount != z.cadaverCount || (b->timeDead == 0.0f) != (z.timeDead == 0.0f))
                std::printf("%6u %7.3f zombie %s ragdoll [%s] flags 0x%02X dead %.3f cheap %d released %d awake %u/%u "
                            "dead %u cadavers %u\n",
                            f, f * dt, objName(z.spawner).c_str(), z.ragdollCommands, z.ragdollFlags, z.timeDead,
                            z.cheap ? 1 : 0, z.released ? 1 : 0, z.ragdollsAwake, z.ragdollMax, z.deadCount,
                            z.cadaverCount);
        }
    lastZombies = now;
}

// --motion, --motion-support, --zombies and --player-zombie: the rows after the row of the frame
void HeadlessRun::motionAndZombieRows(u32 frame) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (motionRows) {
        std::vector<const LyN::Objects::GameObject*> puppets;
        if (motionZombies)
            for (const ZombieState& z : lastZombies)
                if (z.puppet && zombieShown(z)) puppets.push_back(LyN::Objects::GameObject::from(z.puppet));
        Host::Tools::motionRows(lib, player.objects(), frame, frame * dt, motionFilter,
                                motionZombies ? &puppets : nullptr);
    }

    if (motionSupportRows) Host::Tools::motionSupport(lib, player.objects(), frame, frame * dt, motionSupportFilter);
    if (zombies)
        for (const ZombieState& z : lastZombies)
            if (z.status >= 0) zombieRow(frame, z);
    if (playerZombieRows)
        for (const ZombieState& z : player.playerZombies()) {
            if (!z.actor) continue;

            // (the object pass's activity: the sectors it's in and the inactive bit +0x10000, 0x602FE0)
            auto where = [&](OBJ* h) {
                if (!h) return std::string("-");
                const LyN::Objects::GameObject* g = LyN::Objects::GameObject::from(h);
                std::string w = (g->flags & 0x10000u) ? "inactive [" : "active [";
                for (u8 i = 0; i < g->sectors.count; i++) w += Gear::format("%s%u", i ? " " : "", g->sectors.sector[i]);

                return w + "]";
            };

            std::printf("%6u %7.3f player zombie actor %s applies %d rank %d %s body %s applies %d rank %d %s\n", frame,
                        frame * dt, objName(z.actor).c_str(), z.actorApplies ? 1 : 0, z.actorRank,
                        where(z.actor).c_str(), objName(z.puppet).c_str(), z.puppetApplies ? 1 : 0, z.puppetRank,
                        where(z.puppet).c_str());
            zombieRow(frame, z);
            if (!reports || !z.puppet) continue;
            if (auto* m = static_cast<const LyN::Dynamics::Modifier*>(
                    LyN::Objects::GameObject::from(z.puppet)->modifier(LyN::Dynamics::kComponent, 0)))
                dynReports(m->dyn);
        }
}

}  // namespace Host::Tools
