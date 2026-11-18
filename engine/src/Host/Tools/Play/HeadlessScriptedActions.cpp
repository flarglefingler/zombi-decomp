// What the test switches that act at a frame do before it runs: --paf, --zpaf, --zreset, --opaf, --zcmd, --matanim, --drc-level,
// --shortcut, --give-item, --weather-set, --mission, --custom-bits, --bed, --loot-zombie, --zone-pairs, --mdf-active,
// --object-apply, --call, --eval-triggers, --area-change and --teleport.
// Was: the old headlessMain's frame loop (the statements before the frame's player.frame).

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

// The scripted actions due at this frame, in the order the options are listed
void HeadlessRun::scriptedActions() {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (pafEvery && frame > 0 && frame % pafEvery == 0 && (!pafCount || pafSent < pafCount)) {
        player.playerPaf(pafType, pafDamage, pafF2C, pafFrom);
        pafSent++;
    }

    // --zpaf: `count` pafs to the nearest zombie, the first at `start` s, then every `period`
    for (const ZPaf& z : zpafs)
        for (i32 k = 0; k < z.count; k++)
            if (frame == u32(std::lround((z.start + f32(k) * z.period) / dt))) {
                const bool sent = player.zombiePaf(z.type, z.damage, z.weapon, z.part);
                std::printf("%6u %7.3f zpaf type 0x%X dmg %.1f wt %d part %d%s\n", frame, frame * dt, z.type, z.damage,
                            z.weapon, z.part, sent ? "" : " (no zombie)");
            }

    // --zreset: the nearest zombie's reset at the second, its special flags before and after
    for (const f32 start : zresets)
        if (frame == u32(std::lround(start / dt))) {
            char text[640] = {};
            const bool done = player.zombieReset(text, i32(sizeof(text)));
            std::printf("%6u %7.3f zreset %s\n", frame, frame * dt, done ? text : "(no zombie)");
        }

    // --opaf: one paf to the named object (its first live copy in the world's order)
    for (const OPaf& op : opafs)
        if (frame == u32(std::lround(op.start / dt))) {
            // (the name, or the object's key in hex)
            char* end = nullptr;
            const u32 key = u32(std::strtoul(op.name.c_str(), &end, 16));
            const bool byKey = end && !*end && op.name.size() == 8;
            OBJ* target = nullptr;

            for (const auto& object : player.objects().all())
                if (!object->destroyed && (byKey ? object->key() == key : lib.nameOf(object->key()) == op.name)) {
                    target = object.get();
                    break;
                }
            const bool sent = target && player.objectPaf(target, op.type, op.damage, op.weapon, op.part);
            std::printf("%6u %7.3f opaf %s type 0x%X dmg %.1f wt %d%s\n", frame, frame * dt, op.name.c_str(), op.type,
                        op.damage, op.weapon, sent ? "" : " (not sent)");
        }

    // --zcmd: the commands, before the frame, to the filtered zombies' ragdoll (the puppet's
    // MTN of rank 1, its entity's vt+0x48: the engine's side, the gamecode's gate bypassed)
    for (const RagdollCommand& c : zcmds)
        if (frame == u32(std::lround(c.start / dt)))
            for (const ZombieState& z : player.zombies()) {
                if (!z.puppet || z.status != 0 || !zombieShown(z)) continue;
                auto* m = dynamic_cast<LyN::Motion::Modifier*>(
                    LyN::Objects::GameObject::from(z.puppet)->modifier(LyN::Motion::kComponent, 1));
                if (!m || !m->entity()) continue;
                m->entity()->command(c.id, c.value);
                std::printf("%6u %7.3f zcmd %s %s 0x%X %.3f\n", frame, frame * dt, objName(z.spawner).c_str(),
                            objName(z.puppet).c_str(), u32(c.id), c.value);
            }

    // --matanim: the channel switched at `start`, before the frame
    for (const MatAnimSwitch& ms : matSwitches)
        if (frame == u32(std::lround(ms.start / dt))) {
            const i32 n = player.matAnimChannelSet(ms.target, ms.channel, ms.on != 0);
            std::printf("%6u %7.3f matanim %s channel 0x%X %s: %d levels\n", frame, frame * dt,
                        ms.target == 0   ? "zombie"
                        : ms.target == 1 ? "weapon"
                                         : "arms",
                        ms.channel, ms.on ? "on" : "off", n);
        }

    // --drc-level: the Prepper pad's level set before its frame
    for (const ItemGive& g : drcLevels)
        if (g.frame == frame) {
            const bool ok = player.drcLevelSet(g.type);
            std::printf("%6u %7.3f drc level %d%s\n", frame, frame * dt, g.type, ok ? "" : " refused");
        }

    // --shortcut: the shortcut discovered before its frame
    for (const ItemGive& g : shortcuts)
        if (g.frame == frame) {
            const bool ok = player.shortcutDiscover(g.type);
            std::printf("%6u %7.3f shortcut %d discovered%s\n", frame, frame * dt, g.type, ok ? "" : " refused");
        }

    // --give-item: the items given before their frame
    for (const ItemGive& g : itemGives)
        if (g.frame == frame) {
            const bool ok = player.inventoryItemGive(g.type, g.count, g.countMax);
            std::printf("%6u %7.3f give item %d count %d%s\n", frame, frame * dt, g.type, g.count,
                        ok ? "" : " refused");
        }

    // --mission, --custom-bits: at `start`, before the frame
    for (const WeatherSet& w : weatherSets)
        if (frame == u32(std::lround(w.start / dt)))
            std::printf("%6u %7.3f weather set %d: %s\n", frame, frame * dt, w.target,
                        player.weatherSet(w.target) ? "done" : "refused");
    for (const MissionAct& m : missionActs)
        if (frame == u32(std::lround(m.start / dt))) {
            static const char* const kActions[] = {"activate", "validate", "silence", "osilence", "reset"};
            const bool done = player.missionAct(m.action, m.mission, m.objective);
            std::printf("%6u %7.3f mission %s %d %d: %s\n", frame, frame * dt, kActions[m.action], m.mission,
                        m.objective, done ? "done" : "refused");
        }
    for (const CustomBitsSet& c : customBits)
        if (frame == u32(std::lround(c.start / dt))) {
            const bool done = player.customBitsSet(lib, c.name, c.set, c.clear);
            std::printf("%6u %7.3f custom bits %s +0x%X -0x%X%s\n", frame, frame * dt, c.name.c_str(), c.set, c.clear,
                        done ? "" : " (no object)");
        }

    for (const BedUse& b : bedUses)
        if (frame == u32(std::lround(b.start / dt))) {
            const u32 key = lib.keyByName(b.name + ".obj");
            const bool used = key && player.bedUse(key);
            std::printf("%6u %7.3f bed use %s: %s\n", frame, frame * dt, b.name.c_str(), used ? "done" : "refused");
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

    for (const MdfActive& m : mdfActives)
        if (frame == u32(std::lround(m.start / dt))) {
            const bool done = player.mdfActive(lib, m.object, m.type, m.rank, m.on != 0);
            std::printf("%6u %7.3f mdf active %s class 0x%X rank %d %s%s\n", frame, frame * dt, m.object.c_str(),
                        m.type, m.rank, m.on ? "on" : "off", done ? "" : " (no modifier)");
        }
    for (const ObjectApply& item : objectApplies)
        if (frame == u32(std::lround(item.start / dt))) {
            const bool done = player.objectApply(lib, item.object, item.on != 0);
            std::printf("%6u %7.3f object apply %s %s%s\n", frame, frame * dt, item.object.c_str(),
                        item.on ? "on" : "off", done ? "" : " (no object)");
        }
    for (const ScriptCall& call : scriptCalls) {
        const u32 first = u32(std::lround(call.start / dt));
        const u32 period = call.period > 0.0f ? std::max(1u, u32(std::lround(call.period / dt))) : 0u;
        if (frame == first || (period && frame > first && (frame - first) % period == 0)) {
            const i32 result = player.scriptMethodCall(lib, call.object, call.className, call.rank, call.method,
                                                       call.argument, call.argument1, call.stockObject);
            std::printf("%6u %7.3f call %s %s[%d].%s(%u) -> %d%s\n", frame, frame * dt, call.object.c_str(),
                        call.className.c_str(), call.rank, call.method.c_str(), call.argument, result,
                        result == -4 ? " (no object)"
                                     : (result == -3 ? " (no method)" : (result == -2 ? " (no instance)" : "")));
        }
    }

    for (const EvalTriggers& item : evalTriggers) {
        const u32 first = u32(std::lround(item.start / dt));
        const u32 period = std::max(1u, u32(std::lround(item.period / dt)));
        if (frame >= first && (frame - first) % period == 0) {
            const i32 passed = player.sequencerTriggersRun(lib, item.object, item.sequence, item.execution != 0);
            std::printf("%6u %7.3f eval %s triggers %s: %d passed%s\n", frame, frame * dt,
                        item.execution ? "execution" : "activation", item.object.c_str(), passed,
                        passed == -2 ? " (no object)" : (passed == -1 ? " (no sequencer)" : ""));
        }
    }

    for (const AreaChange& change : areaChanges)
        if (frame == u32(std::lround(change.time / dt))) {
            const bool done = player.testAreaChange(change.state, change.map);
            std::printf("%6u %7.3f area change %08X map %d: %s\n", frame, frame * dt, change.state, change.map,
                        done ? "done" : "not in play");
        }
    for (const Teleport& t : teleports)
        if (frame == u32(std::lround(t.start / dt))) {
            const f32 c = std::cos(t.yaw * 0.017453292f), sn = std::sin(t.yaw * 0.017453292f);
            Gear::Mat4 m = Gear::Mat4::identity();
            const Gear::Vec3 axes[3] = {{sn, -c, 0}, {c, sn, 0}, {0, 0, 1}};

            for (int col = 0; col < 3; col++) {
                m.at(0, col) = axes[col].x;
                m.at(1, col) = axes[col].y;
                m.at(2, col) = axes[col].z;
            }

            m.at(0, 3) = t.x;
            m.at(1, 3) = t.y;
            m.at(2, 3) = t.z;
            player.teleport(m);
            std::printf("%6u %7.3f teleport %.3f,%.3f,%.3f yaw %.1f\n", frame, frame * dt, t.x, t.y, t.z, t.yaw);
        }
}

}  // namespace Host::Tools
