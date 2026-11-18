// What ZOMBI --headless prints of the zombies, their corpses and ragdolls, one check per option, each a member of
// HeadlessRun that the frame loop calls after a frame:
//   --zombies (with --outfits, --look-rows, --penetration, --melee) each spawner's status, the zombie's body, brain,
//                      look and outfit, and what a hit, a ragdoll or an effect did; --zombie-filter picks the spawners
//   --player-zombie    the player's zombie actors: their sectors and activity, and the dyn reports (--reports)
//   --motion, --motion-support  the motion rows of the objects (and of the zombies' bodies with --motion-zombies)
// objName names an object by its key (used by every check that prints an object).
// Was: the old headlessMain's objName, zombieShown, zombieRow, zombiesCheck, and the last block of afterFrame's rows
// (player.cpp).

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

// The bones the --zombies rows read from the body's skeleton: the Neck (its position, in the body's space) and the Head
// (its sight), by the hash of their names
constexpr u32 kNeckBone = 0x8023796D;
constexpr u32 kHeadBone = 0x07C159A2;

// The factor from radians to degrees (the angles the rows print are in degrees)
constexpr f32 kDegreesPerRadian = 57.29578f;

// The object flag that marks an object inactive (+0x10000: the object pass's activity, 0x602FE0)
constexpr u32 kObjectInactiveFlag = 0x10000u;

}  // namespace

std::string HeadlessRun::objName(OBJ* object) {
    LyN::BigFile::Library& library = *library_;

    return object ? library.nameOf(LyN::Objects::GameObject::from(object)->key()) : std::string("-");
}

bool HeadlessRun::zombieShown(const ZombieState& zombie) {
    return zombieFilter.empty() || objName(zombie.spawner).find(zombieFilter) != std::string::npos;
}

void HeadlessRun::zombieRow(u32 frame, const ZombieState& zombie) {
    const f32& dt = dt_;

    if (!zombieShown(zombie)) return;

    // (neck: the Neck bone in the body's space, X right, Y the sight, Z up: the pose its skeleton plays)
    Gear::Vec3 neck;
    if (zombie.puppet) {
        if (auto* skeleton = static_cast<LyN::Skeleton::Modifier*>(
                LyN::Objects::GameObject::from(zombie.puppet)->modifier(LyN::Skeleton::kComponent, 0))) {
            neck = [&] {
                const Gear::Mat4 bone = skeleton->boneDrawn(kNeckBone);
                return Gear::Vec3{bone.m[12], bone.m[13], bone.m[14]};
            }();
        }
    }

    std::printf("%6u %7.3f zombie %s st %d at %.4f,%.4f,%.4f sight %.5f,%.5f act %d node %d cat %d gt %.3f spd %.4f "
                "hp %.1f neck %.4f,%.4f,%.4f\n",
                frame, frame * dt, objName(zombie.spawner).c_str(), zombie.status, zombie.position.x, zombie.position.y,
                zombie.position.z, zombie.sight.x, zombie.sight.y, zombie.action, zombie.nodeAction, zombie.category,
                zombie.groundTimer, zombie.speed, zombie.health, neck.x, neck.y, neck.z);

    // The brain: its state, its behaviour (id, flags) and the manager's list, the target, the
    // point, the scripted phase, the path move's outcome, crossing state and waypoint, the
    // detector (perceived type, player slot 0's flags and memory, ran, best target), the rage,
    // the puppet's speed category and maximum speed
    if (lookRows && zombie.puppet) {
        // The Head bone's sight in the body's space (its owner matrix's Y row) and the target's
        // bearing from the body's sight, both about Z, left positive
        Gear::Vec3 head{0, 1, 0};
        if (auto* skeleton = static_cast<LyN::Skeleton::Modifier*>(
                LyN::Objects::GameObject::from(zombie.puppet)->modifier(LyN::Skeleton::kComponent, 0))) {
            const Gear::Mat4 headBone = skeleton->boneDrawn(kHeadBone);
            head = {headBone.m[4], headBone.m[5], headBone.m[6]};
        }

        f32 bearing = 0;
        if (zombie.target) {
            const Gear::Vec3 target = LyN::Objects::GameObject::from(zombie.target)->posGet();
            const f32 dx = target.x - zombie.position.x;
            const f32 dy = target.y - zombie.position.y;

            bearing = std::atan2(zombie.sight.x * dy - zombie.sight.y * dx, zombie.sight.x * dx + zombie.sight.y * dy) *
                      kDegreesPerRadian;
        }

        std::printf("%6u %7.3f look %s w %.3f type %d head %.4f,%.4f,%.4f yaw %.1f tgt %.1f\n", frame, frame * dt,
                    objName(zombie.spawner).c_str(), zombie.lookAtWeight, zombie.lookType, head.x, head.y, head.z,
                    std::atan2(-head.x, head.y) * kDegreesPerRadian, bearing);
    }

    if (penetrationRows && zombie.puppet) {
        std::printf("%6u %7.3f penetration %s reach %.4f,%.4f,%.4f shift %.4f,%.4f,%.4f\n", frame, frame * dt,
                    objName(zombie.spawner).c_str(), zombie.penetrationReach.x, zombie.penetrationReach.y,
                    zombie.penetrationReach.z, zombie.penetrationShift.x, zombie.penetrationShift.y,
                    zombie.penetrationShift.z);
    }

    if (zombie.brainState < 0) return;

    std::printf(
        "%6u %7.3f brain %s st 0x%X beh 0x%X/%03X [%s] tgt %s pt %d %.3f,%.3f,%.3f stim 0x%X phase %u path %d/%d "
        "wp %.3f,%.3f,%.3f det 0x%X slot 0x%X %.2f run %d best %s rage %.2f spdcat %d max %.3f\n",
        frame, frame * dt, objName(zombie.spawner).c_str(), u32(zombie.brainState), u32(zombie.behaviour),
        zombie.behaviourFlags, zombie.behaviours, objName(zombie.target).c_str(), zombie.pointValid ? 1 : 0,
        zombie.point.x, zombie.point.y, zombie.point.z, zombie.pointStimulus, zombie.phase, zombie.pathOutcome,
        zombie.pathCrossing, zombie.waypoint.x, zombie.waypoint.y, zombie.waypoint.z, zombie.perceived,
        zombie.slotFlags, zombie.slotTimer, zombie.detectorRun ? 1 : 0, objName(zombie.bestTarget).c_str(), zombie.rage,
        zombie.puppetSpeedCategory, zombie.maxSpeed);

    if (melee) {
        std::printf("%6u %7.3f zombie %s hits %u last dmg %.4f bone %08X headshot %d level %d down %d hp %.3f/%.1f\n",
                    frame, frame * dt, objName(zombie.spawner).c_str(), zombie.hits, zombie.lastHitDamage,
                    zombie.lastHitBone, zombie.lastHitHeadshot ? 1 : 0, zombie.lastHitLevel, zombie.lastHitDown ? 1 : 0,
                    zombie.health, zombie.maxHealth);
    }

    if (zombie.stuckBolts) {
        std::printf("%6u %7.3f bolt %s stuck %d at %.4f,%.4f,%.4f loot type 104 count %d\n", frame, frame * dt,
                    objName(zombie.spawner).c_str(), zombie.stuckBolts, zombie.firstBoltPosition.x,
                    zombie.firstBoltPosition.y, zombie.firstBoltPosition.z, zombie.boltLootCount);
    }
}

// --zombies: the spawners as the last frame left them
void HeadlessRun::zombiesCheck(u32 frame) {
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    const std::vector<ZombieState> now = player.zombies();

    // The first frame: every spawner listed, and how many apply
    if (lastZombies.empty()) {
        u32 applied = 0;
        for (const ZombieState& zombie : now) {
            applied += zombie.applied ? 1 : 0;
            if (!zombieShown(zombie)) continue;

            const Gear::Mat4& matrix = LyN::Objects::GameObject::from(zombie.spawner)->matrix;
            std::printf("%6u %7.3f spawner %s applies %d delay %.3f type %d at %.3f,%.3f,%.3f\n", frame, frame * dt,
                        objName(zombie.spawner).c_str(), zombie.applied ? 1 : 0, zombie.delay, zombie.zombieType,
                        matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3));
        }

        std::printf("%6u %7.3f spawners %zu, %u applied\n", frame, frame * dt, now.size(), applied);
    }

    for (size_t i = 0; i < now.size(); i++) {
        const ZombieState& zombie = now[i];
        if (!zombieShown(zombie)) continue;

        // The same spawner's state of the last frame (none: first seen)
        const ZombieState* before =
            i < lastZombies.size() && lastZombies[i].spawner == zombie.spawner ? &lastZombies[i] : nullptr;
        const bool appliedChange = before && before->applied != zombie.applied;

        if (appliedChange) {
            std::printf("%6u %7.3f spawner %s applies %d\n", frame, frame * dt, objName(zombie.spawner).c_str(),
                        zombie.applied ? 1 : 0);
        }

        if (before && before->status == zombie.status) continue;
        if (!before && zombie.status == -1) continue;

        std::printf(
            "%6u %7.3f spawner %s status %d actor %s (%d rank %d) body %s (%d rank %d) family %d outfit %d shape %d "
            "variant %d head %d %s accessory %d hp %.1f/%.1f speedcat %d registered %d\n",
            frame, frame * dt, objName(zombie.spawner).c_str(), zombie.status, objName(zombie.actor).c_str(),
            zombie.actorApplies ? 1 : 0, zombie.actorRank, objName(zombie.puppet).c_str(), zombie.puppetApplies ? 1 : 0,
            zombie.puppetRank, zombie.family, zombie.outfit, zombie.shape, zombie.variant, zombie.head,
            objName(zombie.headObject).c_str(), zombie.accessory, zombie.health, zombie.maxHealth, zombie.speedCategory,
            zombie.registered ? 1 : 0);

        // A spawner that lies its zombie dead (stances 18, 23 and 32: the Tower beach's RavenOfDee corpse) has its
        // first status 1, never 0: its look is listed when it first appears
        const bool appeared = !before || before->status == -1;
        if (outfits && zombie.puppet && (zombie.status == 0 || (zombie.status == 1 && appeared))) {
            const auto head = visibleMaterial(zombie.headObject, 0);
            const auto upper = visibleMaterial(zombie.upperObject, 0);
            const auto lower = visibleMaterial(zombie.lowerObject, 0);
            const auto upperCloth = visibleMaterial(zombie.upperObject, 1);
            const auto lowerCloth = visibleMaterial(zombie.lowerObject, 1);

            std::printf(
                "%6u %7.3f spawner %s outfit %s family %d outfit %d shape %d variant %d head %d skin %d/%d up %d/%d "
                "low %d/%d accessory %d hat %d skinDraw %08X/%08X %08X/%08X %08X/%08X clothDraw %08X %08X clothTint "
                "%06X %06X parts %s %s subs %d/%d %d/%d\n",
                frame, frame * dt, objName(zombie.spawner).c_str(), objName(zombie.puppet).c_str(), zombie.family,
                zombie.outfit, zombie.shape, zombie.variant, zombie.head, zombie.skinSet, zombie.skinColor,
                zombie.upBodyMat, zombie.upBodyColor, zombie.lowBodyMat, zombie.lowBodyColor, zombie.accessory,
                zombie.hat ? 1 : 0, head.first, head.second, upper.first, upper.second, lower.first, lower.second,
                upperCloth.first, lowerCloth.first, visibleExtra(zombie.upperObject), visibleExtra(zombie.lowerObject),
                objName(zombie.upperObject).c_str(), objName(zombie.lowerObject).c_str(), zombie.upSkinSub,
                zombie.upClothSub, zombie.lowSkinSub, zombie.lowClothSub);
        }

        if (zombie.puppet) {
            // The body's components in their order (class ids: 69 AI, 15 action kit, 21 DYN, ...)
            std::string components;
            for (const auto& component : LyN::Objects::GameObject::from(zombie.puppet)->modifiers()) {
                components += Gear::format("%s%u", components.empty() ? "" : " ", component->type());
            }

            std::printf("%6u %7.3f spawner %s body components %s\n", frame, frame * dt, objName(zombie.spawner).c_str(),
                        components.c_str());
        }

        if (zombie.status >= 0) zombieRow(frame, zombie);
    }

    // --melee: a line per hit a zombie took (its behaviour, the reaction's generic action, the
    // combo's grade, dead or knocked down, the fall, the side, the bone, the damage, the health,
    // the combo meter), one when its action, category or behaviours change, and the effects'
    // calls (recorded, not mirrored)
    if (melee) {
        for (size_t i = 0; i < now.size(); i++) {
            const ZombieState& zombie = now[i];
            if (!zombieShown(zombie) || zombie.status < 0) continue;

            const ZombieState* previous =
                i < lastZombies.size() && lastZombies[i].spawner == zombie.spawner ? &lastZombies[i] : nullptr;
            if (previous && previous->hits != zombie.hits) {
                std::printf(
                    "%6u %7.3f zombie %s hit %u beh %d generic 0x%X level %d down %d fall %d %s bone %08X dmg %.4f "
                    "hp %.3f combo %d/%u\n",
                    frame, frame * dt, objName(zombie.spawner).c_str(), zombie.hits, zombie.lastHitBehaviour,
                    u32(zombie.lastHitGeneric), zombie.lastHitLevel, zombie.lastHitDown ? 1 : 0, zombie.lastHitFall,
                    zombie.lastHitFront ? "front" : "back", zombie.lastHitBone, zombie.lastHitDamage, zombie.health,
                    zombie.comboLevel, zombie.comboCount);
            }

            if (previous && previous->hits != zombie.hits && zombie.jammer) {
                std::printf("%6u %7.3f zombie %s jammer damage %.3f\n", frame, frame * dt,
                            objName(zombie.spawner).c_str(), zombie.jammerDamage);
            }

            if (previous && (previous->action != zombie.action || previous->category != zombie.category ||
                             std::strcmp(previous->behaviours, zombie.behaviours) != 0 ||
                             previous->finishHimEnabled != zombie.finishHimEnabled)) {
                std::printf("%6u %7.3f zombie %s act %d node %d cat %d beh [%s] brain 0x%X hp %.1f at %.3f,%.3f,%.3f "
                            "finish %d\n",
                            frame, frame * dt, objName(zombie.spawner).c_str(), zombie.action, zombie.nodeAction,
                            zombie.category, zombie.behaviours, u32(zombie.brainState), zombie.health,
                            zombie.position.x, zombie.position.y, zombie.position.z, zombie.finishHimEnabled ? 1 : 0);
            }

            if (zombie.effects[0]) {
                std::printf("%6u %7.3f zombie %s effects %s\n", frame, frame * dt, objName(zombie.spawner).c_str(),
                            zombie.effects);
            }

            // The ragdoll: the commands sent, and a line when its flags, the corpse's state or
            // the enemy manager's counts change
            if (zombie.ragdollCommands[0] || !previous || previous->ragdollFlags != zombie.ragdollFlags ||
                previous->cheap != zombie.cheap || previous->released != zombie.released ||
                previous->ragdollsAwake != zombie.ragdollsAwake || previous->deadCount != zombie.deadCount ||
                previous->cadaverCount != zombie.cadaverCount ||
                (previous->timeDead == 0.0f) != (zombie.timeDead == 0.0f)) {
                std::printf("%6u %7.3f zombie %s ragdoll [%s] flags 0x%02X dead %.3f cheap %d released %d awake %u/%u "
                            "dead %u cadavers %u\n",
                            frame, frame * dt, objName(zombie.spawner).c_str(), zombie.ragdollCommands,
                            zombie.ragdollFlags, zombie.timeDead, zombie.cheap ? 1 : 0, zombie.released ? 1 : 0,
                            zombie.ragdollsAwake, zombie.ragdollMax, zombie.deadCount, zombie.cadaverCount);
            }
        }
    }

    lastZombies = now;
}

// --motion, --motion-support, --zombies and --player-zombie: the rows after the row of the frame
void HeadlessRun::motionAndZombieRows(u32 frame) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (motionRows) {
        std::vector<const LyN::Objects::GameObject*> puppets;
        if (motionZombies) {
            for (const ZombieState& zombie : lastZombies) {
                if (zombie.puppet && zombieShown(zombie)) {
                    puppets.push_back(LyN::Objects::GameObject::from(zombie.puppet));
                }
            }
        }

        Host::Tools::motionRows(library, player.objects(), frame, frame * dt, motionFilter,
                                motionZombies ? &puppets : nullptr);
    }

    if (motionSupportRows) {
        Host::Tools::motionSupport(library, player.objects(), frame, frame * dt, motionSupportFilter);
    }

    if (zombies) {
        for (const ZombieState& zombie : lastZombies) {
            if (zombie.status >= 0) zombieRow(frame, zombie);
        }
    }

    if (playerZombieRows) {
        for (const ZombieState& zombie : player.playerZombies()) {
            if (!zombie.actor) continue;

            // (the object pass's activity: the sectors it's in and the inactive bit +0x10000, 0x602FE0)
            auto where = [&](OBJ* handle) {
                if (!handle) return std::string("-");

                const LyN::Objects::GameObject* object = LyN::Objects::GameObject::from(handle);
                std::string text = (object->flags & kObjectInactiveFlag) ? "inactive [" : "active [";
                for (u8 i = 0; i < object->sectors.count; i++) {
                    text += Gear::format("%s%u", i ? " " : "", object->sectors.sector[i]);
                }

                return text + "]";
            };

            std::printf("%6u %7.3f player zombie actor %s applies %d rank %d %s body %s applies %d rank %d %s\n", frame,
                        frame * dt, objName(zombie.actor).c_str(), zombie.actorApplies ? 1 : 0, zombie.actorRank,
                        where(zombie.actor).c_str(), objName(zombie.puppet).c_str(), zombie.puppetApplies ? 1 : 0,
                        zombie.puppetRank, where(zombie.puppet).c_str());
            zombieRow(frame, zombie);

            if (!reports || !zombie.puppet) continue;
            if (auto* dynamics = static_cast<const LyN::Dynamics::Modifier*>(
                    LyN::Objects::GameObject::from(zombie.puppet)->modifier(LyN::Dynamics::kComponent, 0)))
                dynReports(dynamics->dyn);
        }
    }
}

}  // namespace Host::Tools
