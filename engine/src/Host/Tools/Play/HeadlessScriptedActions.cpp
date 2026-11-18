// What the test switches that act at a frame do before it runs, each printing one line when it acts:
//   --paf (a paf to the player every period), --zpaf and --opaf (pafs to the nearest zombie and to a named object),
//   --zreset (the nearest zombie's reset), --zcmd (commands to the filtered zombies' ragdoll), --matanim (a material
//   animation channel), --drc-level, --shortcut and --give-item (the Prepper pad's level, a discovered shortcut, an
//   item given), --weather-set, --mission and --custom-bits (the game's flow), --bed-use and --loot-zombie (a bed,
//   a corpse's loot), --zone-pairs, --mdf-active, --object-apply, --call and --eval-triggers (the level's objects
//   and scripts), --area-change (the snapshot request) and --teleport.
//   They are test switches, not the game's own behaviour (docs/deviations.md 7).
// Was: the old headlessMain's frame loop (the statements before the frame's player.frame).

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

// --zreset: the size of the text buffer the nearest zombie's reset writes its flags into
constexpr i32 kZombieResetTextSize = 640;

// --opaf: an object named by the key in hex is written as eight hex digits
constexpr std::size_t kHexKeyLength = 8;
constexpr i32 kHexBase = 16;

// --zcmd: the rank of the puppet's MTN modifier whose entity takes the ragdoll commands (its entity's vt+0x48)
constexpr i32 kRagdollModifierRank = 1;

// --matanim: the targets of a switch (MatAnimSwitch::target), the zombie nearest the player, the weapon in use, or the
// first-person arms
constexpr i32 kMatAnimTargetZombie = 0;
constexpr i32 kMatAnimTargetWeapon = 1;

// --call: the results scriptMethodCall gives when it found no object, no method or no instance
constexpr i32 kCallNoObject = -4;
constexpr i32 kCallNoMethod = -3;
constexpr i32 kCallNoInstance = -2;

// --eval-triggers: the results sequencerTriggersRun gives when it found no object or no sequencer
constexpr i32 kTriggersNoObject = -2;
constexpr i32 kTriggersNoSequencer = -1;

// --teleport: the yaw is in degrees; the placement matrix's rotation has three columns, and the translation is the
// fourth
constexpr f32 kDegreesToRadians = 0.017453292f;
constexpr int kRotationColumns = 3;
constexpr int kTranslationColumn = 3;

}  // namespace

// The scripted actions due at this frame, in the order the options are listed. (The nested ternaries that name a target
// or a result below stay ternaries: an if chain that sets the text first lays the blocks out differently.)
void HeadlessRun::scriptedActions() {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    // --paf: a paf to the player every period (the first a period in), before the frame
    if (pafEvery && frame > 0 && frame % pafEvery == 0 && (!pafCount || pafSent < pafCount)) {
        player.playerPaf(pafType, pafDamage, pafF2C, pafFrom);
        pafSent++;
    }

    // --zpaf: `count` pafs to the nearest zombie, the first at `start` s, then every `period`
    for (const ZPaf& zpaf : zpafs)
        for (i32 k = 0; k < zpaf.count; k++)
            if (frame == u32(std::lround((zpaf.start + f32(k) * zpaf.period) / dt))) {
                const bool sent = player.zombiePaf(zpaf.type, zpaf.damage, zpaf.weapon, zpaf.part);

                std::printf("%6u %7.3f zpaf type 0x%X dmg %.1f wt %d part %d%s\n", frame, frame * dt, zpaf.type,
                            zpaf.damage, zpaf.weapon, zpaf.part, sent ? "" : " (no zombie)");
            }

    // --zreset: the nearest zombie's reset at the second, its special flags before and after
    for (const f32 start : zresets)
        if (frame == u32(std::lround(start / dt))) {
            char text[kZombieResetTextSize] = {};
            const bool done = player.zombieReset(text, i32(sizeof(text)));

            std::printf("%6u %7.3f zreset %s\n", frame, frame * dt, done ? text : "(no zombie)");
        }

    // --opaf: one paf to the named object (its first live copy in the world's order)
    for (const OPaf& opaf : opafs)
        if (frame == u32(std::lround(opaf.start / dt))) {
            // (the name, or the object's key in hex)
            char* end = nullptr;
            const u32 key = u32(std::strtoul(opaf.name.c_str(), &end, kHexBase));
            const bool byKey = end && !*end && opaf.name.size() == kHexKeyLength;
            OBJ* target = nullptr;

            for (const auto& object : player.objects().all())
                if (!object->destroyed && (byKey ? object->key() == key : lib.nameOf(object->key()) == opaf.name)) {
                    target = object.get();
                    break;
                }

            const bool sent = target && player.objectPaf(target, opaf.type, opaf.damage, opaf.weapon, opaf.part);

            std::printf("%6u %7.3f opaf %s type 0x%X dmg %.1f wt %d%s\n", frame, frame * dt, opaf.name.c_str(),
                        opaf.type, opaf.damage, opaf.weapon, sent ? "" : " (not sent)");
        }

    // --zcmd: the commands, before the frame, to the filtered zombies' ragdoll (the puppet's
    // MTN of rank 1, its entity's vt+0x48: the engine's side, the gamecode's gate bypassed)
    for (const RagdollCommand& command : zcmds)
        if (frame == u32(std::lround(command.start / dt)))
            for (const ZombieState& zombie : player.zombies()) {
                if (!zombie.puppet || zombie.status != 0 || !zombieShown(zombie)) continue;

                auto* modifier =
                    dynamic_cast<LyN::Motion::Modifier*>(LyN::Objects::GameObject::from(zombie.puppet)
                                                             ->modifier(LyN::Motion::kComponent, kRagdollModifierRank));

                if (!modifier || !modifier->entity()) continue;

                modifier->entity()->command(command.id, command.value);

                std::printf("%6u %7.3f zcmd %s %s 0x%X %.3f\n", frame, frame * dt, objName(zombie.spawner).c_str(),
                            objName(zombie.puppet).c_str(), u32(command.id), command.value);
            }

    // --matanim: the channel switched at `start`, before the frame
    for (const MatAnimSwitch& matAnim : matSwitches)
        if (frame == u32(std::lround(matAnim.start / dt))) {
            const i32 levelCount = player.matAnimChannelSet(matAnim.target, matAnim.channel, matAnim.on != 0);

            std::printf("%6u %7.3f matanim %s channel 0x%X %s: %d levels\n", frame, frame * dt,
                        matAnim.target == kMatAnimTargetZombie   ? "zombie"
                        : matAnim.target == kMatAnimTargetWeapon ? "weapon"
                                                                 : "arms",
                        matAnim.channel, matAnim.on ? "on" : "off", levelCount);
        }

    // --drc-level: the Prepper pad's level set before its frame
    for (const ItemGive& give : drcLevels)
        if (give.frame == frame) {
            const bool accepted = player.drcLevelSet(give.type);

            std::printf("%6u %7.3f drc level %d%s\n", frame, frame * dt, give.type, accepted ? "" : " refused");
        }

    // --shortcut: the shortcut discovered before its frame
    for (const ItemGive& give : shortcuts)
        if (give.frame == frame) {
            const bool accepted = player.shortcutDiscover(give.type);

            std::printf("%6u %7.3f shortcut %d discovered%s\n", frame, frame * dt, give.type,
                        accepted ? "" : " refused");
        }

    // --give-item: the items given before their frame
    for (const ItemGive& give : itemGives)
        if (give.frame == frame) {
            const bool accepted = player.inventoryItemGive(give.type, give.count, give.countMax);

            std::printf("%6u %7.3f give item %d count %d%s\n", frame, frame * dt, give.type, give.count,
                        accepted ? "" : " refused");
        }

    // --mission, --custom-bits: at `start`, before the frame
    for (const WeatherSet& weather : weatherSets)
        if (frame == u32(std::lround(weather.start / dt)))
            std::printf("%6u %7.3f weather set %d: %s\n", frame, frame * dt, weather.target,
                        player.weatherSet(weather.target) ? "done" : "refused");

    for (const MissionAct& mission : missionActs)
        if (frame == u32(std::lround(mission.start / dt))) {
            // the names of the mission actions, indexed by MissionAct::action
            static const char* const kActions[] = {"activate", "validate", "silence", "osilence", "reset"};
            const bool done = player.missionAct(mission.action, mission.mission, mission.objective);

            std::printf("%6u %7.3f mission %s %d %d: %s\n", frame, frame * dt, kActions[mission.action],
                        mission.mission, mission.objective, done ? "done" : "refused");
        }

    for (const CustomBitsSet& bits : customBits)
        if (frame == u32(std::lround(bits.start / dt))) {
            const bool done = player.customBitsSet(lib, bits.name, bits.set, bits.clear);

            std::printf("%6u %7.3f custom bits %s +0x%X -0x%X%s\n", frame, frame * dt, bits.name.c_str(), bits.set,
                        bits.clear, done ? "" : " (no object)");
        }

    for (const BedUse& bed : bedUses)
        if (frame == u32(std::lround(bed.start / dt))) {
            const u32 key = lib.keyByName(bed.name + ".obj");
            const bool used = key && player.bedUse(key);

            std::printf("%6u %7.3f bed use %s: %s\n", frame, frame * dt, bed.name.c_str(), used ? "done" : "refused");
        }

    for (f32 time : zombieLootTimes)
        if (frame == u32(std::lround(time / dt)))
            std::printf("%6u %7.3f player zombie loot handed over %d\n", frame, frame * dt,
                        player.playerZombieLootTake());

    for (const std::string& name : zonePairObjects) {
        const std::string text = player.zonePairs(lib, name);
        std::size_t from = 0;

        for (std::size_t to; (to = text.find('\n', from)) != std::string::npos; from = to + 1)
            std::printf("%6u %7.3f zone-pairs %s\n", frame, frame * dt, text.substr(from, to - from).c_str());
    }

    for (const MdfActive& mdf : mdfActives)
        if (frame == u32(std::lround(mdf.start / dt))) {
            const bool done = player.mdfActive(lib, mdf.object, mdf.type, mdf.rank, mdf.on != 0);

            std::printf("%6u %7.3f mdf active %s class 0x%X rank %d %s%s\n", frame, frame * dt, mdf.object.c_str(),
                        mdf.type, mdf.rank, mdf.on ? "on" : "off", done ? "" : " (no modifier)");
        }

    for (const ObjectApply& apply : objectApplies)
        if (frame == u32(std::lround(apply.start / dt))) {
            const bool done = player.objectApply(lib, apply.object, apply.on != 0);

            std::printf("%6u %7.3f object apply %s %s%s\n", frame, frame * dt, apply.object.c_str(),
                        apply.on ? "on" : "off", done ? "" : " (no object)");
        }

    for (const ScriptCall& call : scriptCalls) {
        const u32 first = u32(std::lround(call.start / dt));
        const u32 period = call.period > 0.0f ? std::max(1u, u32(std::lround(call.period / dt))) : 0u;

        if (frame == first || (period && frame > first && (frame - first) % period == 0)) {
            const i32 result = player.scriptMethodCall(lib, call.object, call.className, call.rank, call.method,
                                                       call.argument, call.argument1, call.stockObject);

            std::printf(
                "%6u %7.3f call %s %s[%d].%s(%u) -> %d%s\n", frame, frame * dt, call.object.c_str(),
                call.className.c_str(), call.rank, call.method.c_str(), call.argument, result,
                result == kCallNoObject
                    ? " (no object)"
                    : (result == kCallNoMethod ? " (no method)" : (result == kCallNoInstance ? " (no instance)" : "")));
        }
    }

    for (const EvalTriggers& eval : evalTriggers) {
        const u32 first = u32(std::lround(eval.start / dt));
        const u32 period = std::max(1u, u32(std::lround(eval.period / dt)));

        if (frame >= first && (frame - first) % period == 0) {
            const i32 passed = player.sequencerTriggersRun(lib, eval.object, eval.sequence, eval.execution != 0);

            std::printf("%6u %7.3f eval %s triggers %s: %d passed%s\n", frame, frame * dt,
                        eval.execution ? "execution" : "activation", eval.object.c_str(), passed,
                        passed == kTriggersNoObject ? " (no object)"
                                                    : (passed == kTriggersNoSequencer ? " (no sequencer)" : ""));
        }
    }

    for (const AreaChange& change : areaChanges)
        if (frame == u32(std::lround(change.time / dt))) {
            const bool done = player.testAreaChange(change.state, change.map);

            std::printf("%6u %7.3f area change %08X map %d: %s\n", frame, frame * dt, change.state, change.map,
                        done ? "done" : "not in play");
        }

    for (const Teleport& teleport : teleports)
        if (frame == u32(std::lround(teleport.start / dt))) {
            const f32 cosine = std::cos(teleport.yaw * kDegreesToRadians),
                      sine = std::sin(teleport.yaw * kDegreesToRadians);
            Gear::Mat4 placement = Gear::Mat4::identity();
            const Gear::Vec3 axes[kRotationColumns] = {{sine, -cosine, 0}, {cosine, sine, 0}, {0, 0, 1}};

            for (int col = 0; col < kRotationColumns; col++) {
                placement.at(0, col) = axes[col].x;
                placement.at(1, col) = axes[col].y;
                placement.at(2, col) = axes[col].z;
            }

            placement.at(0, kTranslationColumn) = teleport.x;
            placement.at(1, kTranslationColumn) = teleport.y;
            placement.at(2, kTranslationColumn) = teleport.z;
            player.teleport(placement);

            std::printf("%6u %7.3f teleport %.3f,%.3f,%.3f yaw %.1f\n", frame, frame * dt, teleport.x, teleport.y,
                        teleport.z, teleport.yaw);
        }
}

}  // namespace Host::Tools
