#include "Tools/Sound/SoundCommon.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "Gear/Logging/Fatal.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "Sound/SLib/Resources/ChainSource.h"
#include "Sound/SLib/Mixer/AuxBus.h"
#include "Sound/SnkKit.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SoundWorld.h"
#include "Sound/SLib/System/PropagationWorld.h"
#include "Tools/Sound/SoundMixerChecks.h"
#include "Tools/Sound/SoundVoiceChecks.h"
#include "Sound/SnlModifier.h"
#include "World/WorldGroup.h"
#include "Math/Trmatrix.h"
#include "Zones/Zone.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Tools {

// --kit mode: plays one bank item with switches and parameters and prints what plays.
int playItem(const LyN::BigFile::Library& lib, LyN::Sound::System& system, const ItemOptions& o) {
    char* end = nullptr;
    u32 key = u32(std::strtoul(o.kit.c_str(), &end, 16));
    if (!(end && *end == 0 && lib.find(key))) key = findByName(lib, o.kit, ".skm");
    if (!key) key = findByName(lib, o.kit, ".snk");
    if (!key) key = findByName(lib, o.kit, ".set");
    if (!key) {
        std::fprintf(stderr, "no kit, bank or set %s\n", o.kit.c_str());
        return 2;
    }

    LyN::Sound::SoundKit kit;
    const std::string name = lib.nameOf(key);
    const bool playsSet = name.size() > 4 && name.substr(name.size() - 4) == ".set";

    if (playsSet) {
        // A set by itself (SLib's play of a type-3 resource: the play modes' files, 0x5C7980)
        if (const auto set = system.set(key)) {
            std::printf("set %08X %s: mode %u, %u files, loop %u..%u x%d, flags %02X\n", key, name.c_str(),
                        set->playMode, set->fileCount, set->loopBegin, set->loopEnd, set->loopCount, set->modeFlags);
            for (u32 i = 0; i < set->fileCount && i < set->files.size(); i++) {
                const LyN::Sound::WaveFormat* format =
                    set->fileTypes[i] == u32(LyN::Sound::SlibType::Wave) ? system.waveFormat(set->files[i]) : nullptr;
                std::printf("  file %u: %s, %u frames at %u Hz, delay %.2f s, chance %.0f\n", i,
                            format ? lib.nameOf(set->files[i]).c_str() : "(none)", format ? format->frames() : 0,
                            format ? format->sampleRate : 0, i < set->fileDescs.size() ? set->fileDescs[i].delay : 0.0f,
                            i < set->fileDescs.size() ? set->fileDescs[i].chance : 0.0f);
            }
        }
    } else if (name.size() > 4 && name.substr(name.size() - 4) == ".snk") {
        kit.useBank = true;
        kit.banks.push_back(key);
    } else {
        auto bytes = lib.read(key);
        if (!bytes) return 1;
        kit = LyN::Sound::parseSoundKit(LyN::Resource::Resource(std::move(*bytes)));
    }

    if (!playsSet && (!kit.useBank || kit.banks.empty())) {
        std::fprintf(stderr, "%s has no bank\n", name.c_str());
        return 1;
    }

    std::shared_ptr<const LyN::Sound::Bank> bank;
    if (!playsSet) {
        bank = system.bank(kit.banks[0]);
        if (!bank) return 1;
        std::printf("kit %08X %s: bank %08X %s, %zu items\n", key, name.c_str(), kit.banks[0],
                    lib.nameOf(kit.banks[0]).c_str(), bank->items.size());
    }

    if (o.listItems && bank) {
        for (size_t i = 0; i < bank->items.size(); i++) {
            if (bank->items[i].key) {
                // A set's (type 3) priority, playing limit and category, with its parents' fields
                std::string limits;
                if (bank->items[i].type == 3)
                    if (auto set = system.set(bank->items[i].key))
                        limits = Gear::format(" (priority %u, max %u, limitation %u, category %08X)", set->priority,
                                              set->playingMax, set->playingLimitation, set->category);
                std::printf("  %3zu %08X type %u %s%s\n", i, bank->items[i].key, bank->items[i].type,
                            lib.nameOf(bank->items[i].key).c_str(), limits.c_str());
            }
        }
    }

    if (playsSet) const_cast<ItemOptions&>(o).item = 0;
    if (o.item < 0) return 0;
    if (bank && size_t(o.item) >= bank->items.size()) {
        std::fprintf(stderr, "item %d out of range\n", o.item);
        return 2;
    }

    const LyN::Sound::Owner owner = key;  // the kit's key stands for the kit component
    for (const std::string& a : o.switches) {
        u32 var = 0, value = 0;
        if (!parseSwitch(system.switchVariables(), a, var, value)) {
            std::fprintf(stderr, "bad --switch %s\n", a.c_str());
            return 2;
        }

        system.setSwitch(owner, var, value);
        std::printf("switch %u = %u (reads %u)\n", var, value, system.switchValue(owner, var));
    }

    for (const std::string& a : o.globals) {
        u32 n = 0;
        f32 v = 0;
        if (!parsePair(a, n, v) || !system.setParam(0, LyN::Sound::System::kGlobalParamId + n, v)) {
            std::fprintf(stderr, "bad --global %s\n", a.c_str());
            return 2;
        }

        std::printf("global %u = %g\n", n, v);
    }

    if (bank) {
        const LyN::Sound::Bank::Item& it = bank->items[o.item];
        std::printf("item %d: %08X %s (type %u)\n", o.item, it.key, lib.nameOf(it.key).c_str(), it.type);
    }

    LyN::Sound::PlayParams params;
    params.owner = owner;
    Gear::Vec3 velocity;
    if (!o.move.empty()) {
        // The owner (the puppet, at the feet) moves at that velocity and the listener (the
        // camera, at the eye) moves with it, like the player.
        std::sscanf(o.move.c_str(), "%f,%f,%f", &velocity.x, &velocity.y, &velocity.z);
        params.positioned = true;
    }

    LyN::Sound::InstanceList list;
    LyN::Sound::ItemPlayer player(system);
    auto start = [&] {
        const LyN::Sound::System::InstanceId id = playsSet ? system.play(key, u32(LyN::Sound::SlibType::Set), params)
                                                           : player.play(list, kit, u32(o.item), params);
        if (playsSet && id) list.ids = {id};
        for (const std::string& a : o.iparams) {
            u32 n = 0;
            f32 v = 0;
            if (parsePair(a, n, v)) system.setParam(id, LyN::Sound::System::kInstanceParamId + n, v);
        }

        std::printf("play -> instance %u: %s\n", id, id ? system.describe(id).c_str() : "nothing plays");
        return id;
    };

    LyN::Sound::System::InstanceId id = start();
    if (o.renderPath.empty()) return 0;

    const u32 rate = system.outputRate();
    const u32 block = rate / 60;  // one game frame
    const u32 blocks = u32(o.seconds * 60);
    std::vector<f32> mix(size_t(block) * 2);
    std::vector<i16> out;
    f64 sum2 = 0, peak = 0;
    f32 sinceStart = 0;
    bool stopped = false;
    std::string last;
    f32 pauseAt = o.pauseAt, resumeAt = o.resumeAt, reinitAt = o.reinitAt;

    for (u32 b = 0; b < blocks; b++) {
        const f32 t = b / 60.0f;
        if (o.every > 0 && sinceStart >= o.every) {
            id = start();
            sinceStart = 0;
        }

        if (o.stopAt > 0 && !stopped && t >= o.stopAt) {
            system.stop(id);
            stopped = true;
            std::printf("t %5.2f s  stop\n", t);
        }

        // The world's pause and resume (level 0, SLib's 0xC31AA0 codes 0 / 1) and its reinit (0x5C0D60)
        if (pauseAt >= 0 && t >= pauseAt) {
            system.worldPause(0);
            std::printf("t %5.2f s  world pause\n", t);
            pauseAt = -1;
        }

        if (resumeAt >= 0 && t >= resumeAt) {
            system.worldPause(1);
            std::printf("t %5.2f s  world resume\n", t);
            resumeAt = -1;
        }

        if (reinitAt >= 0 && t >= reinitAt) {
            system.worldReinit();
            std::printf("t %5.2f s  world reinit: %zu instances", t, system.instanceCount());
            for (const std::string& a : o.switches) {
                u32 var = 0, value = 0;
                if (parseSwitch(system.switchVariables(), a, var, value))
                    std::printf(", switch %u reads %u", var, system.switchValue(owner, var));
            }

            std::printf("\n");
            reinitAt = -1;
        }

        if (!o.move.empty()) {  // the instances follow their owner (slib::ai +0x90)
            params.position = params.position + velocity * (1.0f / 60.0f);
            for (LyN::Sound::System::InstanceId i : list.ids) system.setPosition(i, params.position);
            LyN::Sound::Listener listener;
            listener.position = params.position + Gear::Vec3{0, 0, 1.66f};
            if (Gear::length(velocity) > 1e-4f) listener.forward = Gear::normalize(velocity);
            system.setListener(listener);
        }

        system.update(1.0f / 60.0f);
        sinceStart += 1.0f / 60.0f;
        system.render(mix.data(), block);
        f64 rms = 0;
        for (f32 s : mix) {
            sum2 += f64(s) * s;
            rms += f64(s) * s;
            peak = std::max(peak, f64(std::fabs(s)));
            out.push_back(i16(std::clamp(s, -1.0f, 1.0f) * 32767.0f));
        }

        rms = std::sqrt(rms / mix.size());

        // A line whenever what plays changes, and every quarter second while something does.
        std::string now;
        for (const auto& v : system.voices(id)) {
            if (v.snapshot) {
                now += Gear::format("\n      snapshot %s: weight %.3f (fade %d mB)", lib.nameOf(v.setKey).c_str(),
                                    v.weight, v.level);
            } else {
                now += Gear::format("\n      %s / %s: bus %u, level %d mB (user inserts %d mB), pitch x%.4f",
                                    lib.nameOf(v.setKey).c_str(), lib.nameOf(v.waveKey).c_str(), v.bus, v.level,
                                    v.userVolume, v.pitch);
                if (v.userLowCut < 20000) now += Gear::format(", user low-pass %u Hz", v.userLowCut);
            }
        }

        if (now != last || (!now.empty() && b % 15 == 14)) {
            std::printf("t %5.2f s  %zu instances %zu voices  block rms %6.1f dB%s\n", (b + 1) / 60.0,
                        system.instanceCount(), system.voiceCount(), rms > 0 ? 20 * std::log10(rms) : -999.0,
                        now.c_str());
            for (const LyN::Sound::SceneMix::Group& g : system.sceneMix().groups) {
                if (g.defined && system.busOffset(g.id)) {
                    std::printf("      bus %u %s: snapshot %+d mB -> chain %d mB\n", g.id, g.name.c_str(),
                                system.busOffset(g.id), system.busLevel(g.id));
                }
            }

            last = now;
        }
    }

    const f64 rms = std::sqrt(sum2 / std::max<size_t>(1, out.size()));
    std::printf("rendered %.1f s: rms %.1f dBFS, peak %.1f dBFS -> %s\n", o.seconds,
                rms > 0 ? 20 * std::log10(rms) : -999.0, peak > 0 ? 20 * std::log10(peak) : -999.0,
                o.renderPath.c_str());
    writeWav(o.renderPath, out, 2, rate);

    return 0;
}

// --music: ZombiU_Musics.sld through snd::SnlLink, each entry's sound described from the set
int listMusic(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    const u32 key = findByName(lib, "ZombiU_Musics", ".sld");
    const auto bytes = key ? lib.read(key) : std::nullopt;
    if (!bytes) {
        std::fprintf(stderr, "no ZombiU_Musics.sld\n");
        return 2;
    }

    const LyN::Sound::SnlLink link = LyN::Sound::SnlLink::parse(LyN::Resource::Resource(*bytes));
    std::printf("music %08X %s: version %u, %zu entries, %zu transitions\n", key, lib.nameOf(key).c_str(), link.version,
                link.entries.size(), link.transitions.size());
    auto name = [&](u32 k) { return k ? lib.nameOf(k) : std::string("-"); };
    for (size_t i = 0; i < link.entries.size(); i++) {
        const LyN::Sound::SnlLink::Entry& e = link.entries[i];
        std::printf("entry %3zu name %3u type %u %s%s%s\n", i, e.name, e.soundType,
                    e.sound ? name(e.sound).c_str() : "(hole)", e.mix ? " mix " : "", e.mix ? name(e.mix).c_str() : "");
        const auto set = (e.sound && e.soundType == u32(LyN::Sound::SlibType::Set)) ? system.set(e.sound) : nullptr;
        if (!set) continue;
        std::printf("    bus %u volume %d mB (random %d..%d) flags %04X mode %u files %u", set->group, set->volume,
                    set->volRandomMin, set->volRandomMax, set->flags, set->playMode, set->fileCount);
        for (size_t j = 0; j < set->files.size(); j++) {
            const auto* f = system.waveFormat(set->files[j]);
            if (!f) continue;
            std::printf(" | %s %u ch %.2f s%s", name(set->files[j]).c_str(), f->channels,
                        f->sampleRate ? double(f->frames()) / f->sampleRate : 0.0,
                        j < set->fileDescs.size() && set->fileDescs[j].loop() ? " loop" : "");
        }

        std::printf("\n");
        for (const LyN::Sound::Insert& in : set->inserts) {
            if (in.type == LyN::Sound::Insert::kPitch)
                std::printf("  pitch: ratio %.6f, random %.6f..%.6f\n", in.pitchRatio, in.pitchMin, in.pitchMax);
            if (in.isUser())
                std::printf("    user source %u target %u flags %08X mask %X curve %s\n", in.userSource(),
                            in.userTarget(), in.flags, in.insertFlag, name(in.curveKey).c_str());
            else if (in.type == LyN::Sound::Insert::kPan)
                std::printf("    pan flags %08X channel flags %08X\n", in.flags, in.pan.channelFlags[0]);
            else if (in.type == LyN::Sound::Insert::kVolume3d)
                std::printf("    3d volume\n");
            else if (in.type == LyN::Sound::Insert::kFadeIn || in.type == LyN::Sound::Insert::kFadeOut)
                std::printf("    fade %s %s %.2f s\n", in.type == LyN::Sound::Insert::kFadeIn ? "in" : "out",
                            name(in.curveKey).c_str(), in.duration);
            else
                std::printf("    insert %u\n", in.type);
        }
    }

    for (size_t t = 0; t < link.transitions.size(); t++) {
        const LyN::Sound::SnlLink::Transition& tr = link.transitions[t];
        std::printf(
            "transition %2zu users %u mode %u stop %u: out %s scale %g delay %g, in %s scale %g delay %g, back %g/%g, "
            "aux %s, stinger %s delay %g\n",
            t, tr.userCount, tr.transitionMode, tr.modeStop, name(tr.fadeOutCurve).c_str(), tr.fadeOutScale,
            tr.fadeOutDelay, name(tr.fadeInCurve).c_str(), tr.fadeInScale, tr.fadeInDelay, tr.backInDelay,
            tr.backOutDelay, name(tr.auxPunchCurve).c_str(), name(tr.xtraSound).c_str(), tr.xtraSoundDelay);
        if (t == 0) continue;  // the default, every pair without its own
        std::printf("   ");
        for (size_t i = 0; i < link.entries.size(); i++)
            for (size_t j = 0; j < link.entries.size(); j++)
                if (i != j && link.entries[i].transitionIdx[j] == t)
                    std::printf(" %u->%u", link.entries[i].name, link.entries[j].name);
        std::printf("\n");
    }

    return 0;
}

}  // namespace Host::Tools
