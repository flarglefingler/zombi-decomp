// zd_sound <Data dir> [--wog <level state>] [world key hex...] [options]
// Checks the sound module without an audio device: lists a level's emitters and sound fields,
// renders what a listener would hear to a WAV file, or decodes a single wave.
//
//   --list                       emitters and fields, with what each will do
//   --render out.wav             render offline (write it outside the repo: it's game audio)
//   --seconds N                  length of the render (default 10)
//   --camera x,y,z[,yawDeg]      listener position and heading (yaw 0 looks along +X)
//   --path x,y,z;x,y,z;...       walk the listener through these points over the render
//   --wave <key hex> out.wav     decode one .son to a plain WAV
//   --source-set <key|name>      play a positioned set in the loaded world
//   --source x,y,z              source position for --source-set
//   --inspect-set <key|name>    show a set's environmental inserts and aux sends
//   --inspect-mix <name>        show a room mix's reverb preset and aux sends
//   --source-only               render only --source-set; retain the world's room mix
//   --probe-propagation         print the source voice's resulting low-pass in the render log
//   --stop-source-at S          silence --source-set at S seconds for a reverb-tail check
//   --probe-fields --path ...   print the sound field areas at the path points
//   --scan-binds                sample every bind shape's progression over its box: range and jumps
//   --probe-sources --path ...  print the active field and kit sources as the listener walks
//   --scan-environment          list shipped filter/send data for trace checks
//   --scan-pan                  count shipped pan modes and stereo sets
//   --scan-aux                  the aux sends of the shipped sets and mixes by slot, and their effect classes
//   --selftest-chain            the chain queue's gapless hand-over, flush and cut (no data needed)
//   --selftest-echo             the echo effect's repeats for an impulse (no data needed)
//   --selftest-keyed-probes     the keyed propagation probes: one probe for the sounds that follow an object, the grace list, the 64 cap
//   --selftest-propagation-followers  the probes' perceived point (0x5D0310) and the followers by angle (0x5CF960, 0x5CD610)
//   --selftest-object-events    SLib's object events (an instance that follows an object is stopped or held by its set's flags)
//   --selftest-mic-angle        the sets' insert type 27: a voice heard from behind is 12 dB down and low-passed to 5 kHz
//   --selftest-mix-state        the scene-mix group states (a dialogue line on bus 35 makes 35 and the DIALOGS bus above
//                               it active for the next update, not the sibling bus 34) and the kits' custom play limit
//   --rng-check <file>          SLib's random draws and gain tables against the exe's own, to the bit
//                               (tools/sound_rng_golden.py makes the file; no data needed)
//   --scan-modes                census of the shipped sets' play modes (me_PlayMode, parents' fields
//                               inherited): unique sets per mode, and each chain / sequence set
//                               (modes 2, 3, 5, 6, 9) with its loop region, flags and who plays it
//   --scan-limits               the shipped sets per play limitation and maximum, and the ones the exe's SLib never admits (deviations.md T323 admits them)
//   --scan-voice-slots          the sets of play mode 7 (a voice per language): how many have English's slot 0, and the ones without
//   --kit-check FILE           the sound kits' pieces against the exe's own code (tools/sound_kit_golden.py)
//   --scan-fields               list the shipped sound-field flags
//   --scan-localizers           the kits whose sound is not placed at its object (mu_LocalizerMode 3 and up)
//   --scan-census               the sets' insert types and user-insert targets, the scene mixes' group inserts and
//                               overrides, the multi-players' histories and the sound kits' play and stop modes and
//                               limit kinds (the censuses of the "not applied" pieces, docs/formats/sound.md)
//   --scan-user N               list the sets whose user inserts read source N (3..18: instance
//                               parameter N - 3; 0x13..0x32: global parameter N - 0x13)
//   --music                     the music's description (ZombiU_Musics.sld, Sound/SnlModifier.h): each
//                               entry's name, sound (its bus, volume, us_Flags, play mode, waves and
//                               inserts) and mix; the transitions and which entry pairs use each
//
// Bank items (the gamecode's SND_Play), without a level:
//   --kit <key hex | name>       a sound kit (.skm, its first bank) or a bank (.snk)
//   --items                      list the bank's items
//   --item N                     play item N (with --render; the listener is at the origin)
//   --switch var=value           set a switch variable first (names or numbers: Material=Carpet)
//   --global n=value             global parameter n (0..31; SND_InstanceParamSet id 0x96 + n)
//   --iparam n=value             instance parameter n (0..15) of the played instance
//   --every S                    replay the item every S seconds (through an instance list)
//   --stop-at S                  stop the instance after S seconds
//   --pause-at S / --resume-at S / --reinit-at S   the world's pause (level 0), its resume and its
//                                reinit at that time (the voices' levels show the fade)
//   --move vx,vy,vz              the owner moves at this velocity, the listener 1.66 m above it (source 2)
//   --vars                       list the switch variables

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
#include "Sound/SLib/Resources/RandomDraws.h"
#include "Sound/SoundWorld.h"
#include "Sound/SLib/System/PropagationWorld.h"
#include "Tools/Sound/sound_mixer_check.h"
#include "Tools/Sound/sound_voices_check.h"
#include "Sound/SnlModifier.h"
#include "World/WorldGroup.h"
#include "Math/Trmatrix.h"
#include "Zones/Zone.h"
#include "Gear/Logging/DebugSwitches.h"

namespace {

void writeWav(const std::string& path, const std::vector<i16>& pcm, u32 channels, u32 rate) {
    std::ofstream f(path, std::ios::binary);
    auto u32le = [&](u32 v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16le = [&](u16 v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const u32 bytes = u32(pcm.size() * 2);

    f.write("RIFF", 4);
    u32le(36 + bytes);
    f.write("WAVEfmt ", 8);
    u32le(16);
    u16le(1);
    u16le(u16(channels));
    u32le(rate);
    u32le(rate * channels * 2);
    u16le(u16(channels * 2));
    u16le(16);
    f.write("data", 4);
    u32le(bytes);
    f.write(reinterpret_cast<const char*>(pcm.data()), bytes);
}

u32 findByName(const LyN::BigFile::Library& lib, std::string name, const std::string& ext) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(u8(c)));
        return s;
    };

    name = lower(name);
    for (const auto& a : lib.archives()) {
        for (const LyN::BigFile::Entry& e : a->entries()) {
            const std::string n = lower(e.name);
            if (n == name || n == name + ext) return e.key;
        }
    }

    return 0;
}

std::vector<Gear::Vec3> parsePath(const std::string& s) {
    std::vector<Gear::Vec3> out;
    std::stringstream in(s);
    std::string item;
    while (std::getline(in, item, ';')) {
        Gear::Vec3 v;
        if (std::sscanf(item.c_str(), "%f,%f,%f", &v.x, &v.y, &v.z) == 3) out.push_back(v);
    }

    return out;
}

// "Material=Carpet", "4=30", "MC_State=1" -> (variable id, value)
bool parseSwitch(const LyN::Sound::SwitchVariables& vars, const std::string& arg, u32& var, u32& value) {
    const size_t eq = arg.find('=');
    if (eq == std::string::npos) return false;
    const std::string a = arg.substr(0, eq), b = arg.substr(eq + 1);
    char* end = nullptr;
    const LyN::Sound::SwitchVariables::Variable* v = nullptr;
    const unsigned long n = std::strtoul(a.c_str(), &end, 0);

    if (end && *end == 0) {
        v = vars.find(u32(n));
    } else {
        for (const auto& x : vars.variables) {
            if (x.name == a) v = &x;
        }
    }

    if (!v) return false;
    var = v->id;
    const unsigned long m = std::strtoul(b.c_str(), &end, 0);
    if (end && *end == 0) {
        value = u32(m);
        return true;
    }

    for (size_t i = 0; i < v->valueNames.size(); i++) {
        if (v->valueNames[i] == b) {
            value = v->values[i];
            return true;
        }
    }

    return false;
}

bool parsePair(const std::string& arg, u32& a, f32& b) {
    const size_t eq = arg.find('=');
    if (eq == std::string::npos) return false;
    a = u32(std::strtoul(arg.substr(0, eq).c_str(), nullptr, 0));
    b = std::strtof(arg.substr(eq + 1).c_str(), nullptr);

    return true;
}

struct ItemOptions {
    std::string kit;
    int item = -1;
    bool listItems = false;
    std::vector<std::string> switches, globals, iparams;
    std::string renderPath;
    f32 seconds = 10, every = 0, stopAt = 0;
    f32 pauseAt = -1, resumeAt = -1, reinitAt = -1;  // the world's pause (level 0), its resume, its reinit
    std::string move;  // "vx,vy,vz": the sound's owner moves at this velocity (m/s)
};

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

// --selftest-chain: the chain's queue (Sound/SLib/Resources/ChainSource.h) hands its segments over without a gap, in
// one read or in many, a silence between two files included, and ends once it is sealed and drained
class RampSource final : public LyN::Sound::Source {
public:
    RampSource(i16 from, u32 length) : next_(from), left_(length) {}
    u32 channels() const override { return 1; }
    u32 sampleRate() const override { return 32000; }
    bool ready() const override { return true; }
    u32 read(i16* dst, u32 frames) override {
        const u32 n = std::min(frames, left_);
        for (u32 i = 0; i < n; i++) dst[i] = next_++;
        left_ -= n;
        return n;
    }

    bool ended() const override { return left_ == 0; }

private:
    i16 next_;
    u32 left_;
};

// The echo (Sound/SLib/Mixer/AuxBus.h): an impulse comes back once per delay, each repeat the feedback times the last,
// at the aux voice's wet gain, and not before the delay
int selfTestEcho() {
    int failures = 0;
    LyN::Sound::Echo echo(48000);
    LyN::Sound::EchoSettings settings;

    settings.enabled = true;
    settings.wetGain = 0.5f;
    settings.delayMs = 300.0f;
    settings.feedback = 0.5f;
    echo.set(settings);
    const u32 frames = 48000 * 2;
    std::vector<f32> sends(size_t(frames) * 2, 0.0f), out(size_t(frames) * 2, 0.0f);
    sends[0] = 1.0f;  // left only
    echo.process(out.data(), sends.data(), frames);
    const size_t delay = 14400;
    auto at = [&](size_t frame, int ch) { return out[frame * 2 + size_t(ch)]; };
    const bool first = std::fabs(at(delay, 0) - 0.5f) < 1e-6f && std::fabs(at(2 * delay, 0) - 0.25f) < 1e-6f &&
                       std::fabs(at(3 * delay, 0) - 0.125f) < 1e-6f && at(delay, 1) == 0.0f;
    bool quiet = true;

    for (size_t f = 0; f < frames; f++)
        if (f % delay != 0 && at(f, 0) != 0.0f) quiet = false;
    quiet = quiet && at(0, 0) == 0.0f;
    std::printf("echo 300 ms, feedback 0.5, wet 0.5: repeats %s (%.3f %.3f %.3f), nothing between them or before %s\n",
                first ? "yes" : "NO", at(delay, 0), at(2 * delay, 0), at(3 * delay, 0), quiet ? "yes" : "NO");
    failures += !first || !quiet;

    return failures;
}

// --rng-check: SLib's draws (Sound/SLib/Resources/RandomDraws.h) and gain tables (Sound/SLib/Mixer/Volume.h) on the inputs of
// tools/sound_rng_golden.txt, which the exe's own functions answered under an x86 emulator, with the same
// table and the cursor at the same start: every result and the cursor after it must be the same bits
int rngCheck(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "rng-check: cannot read %s\n", path.c_str());
        return 2;
    }

    Gear::RandomTable& table = Gear::randomTable();
    auto bitsOf = [](f32 f) { return std::bit_cast<u32>(f); };
    auto floatOf = [](u32 b) { return std::bit_cast<f32>(b); };
    std::string line;
    size_t checked = 0, failed = 0;
    std::map<std::string, size_t> counts;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind.empty()) continue;
        auto hex = [&]() {
            std::string w;
            words >> w;
            return u32(std::strtoul(w.c_str(), nullptr, 16));
        };

        auto dec = [&]() {
            i64 v = 0;
            words >> v;
            return v;
        };

        auto bar = [&]() {
            std::string w;
            words >> w;
        };

        bool ok = true;
        if (kind == "table") {
            u32 sum = 0;
            for (f32 v : table.values) sum += bitsOf(v);
            for (size_t i = 0; i < 8; i++) ok &= bitsOf(table.values[i]) == hex();
            ok &= sum == hex();
        } else if (kind == "weighted") {
            table.cursor = u32(dec());
            const u32 from = u32(dec()), to = u32(dec());
            const size_t n = size_t(dec());
            std::vector<f32> weights;

            for (size_t i = 0; i < n; i++) weights.push_back(floatOf(hex()));
            bar();
            const i64 expected = dec();
            const u32 cursor = u32(dec());
            const i32 got = LyN::Sound::weightedDraw(weights, from, to, table);

            ok = got == expected && table.cursor == cursor;
        } else if (kind == "pick") {
            table.cursor = u32(dec());
            const size_t n = size_t(dec());
            std::vector<u16> totals;
            for (size_t i = 0; i < n; i++) totals.push_back(u16(dec()));
            bar();
            const i64 expected = dec();
            const u32 cursor = u32(dec());
            const i32 got = LyN::Sound::multiPlayerPick(totals, table);

            ok = got == expected && table.cursor == cursor;
        } else if (kind == "delay") {
            table.cursor = u32(dec());
            dec();  // the descriptor's index in the exe's array
            LyN::Sound::FileDesc file;
            file.delay = floatOf(hex());
            file.deltaDelay = floatOf(hex());
            bar();
            const u32 expected = hex();
            const u32 cursor = u32(dec());
            const f32 got = LyN::Sound::startDelayDraw(file, table);

            ok = bitsOf(got) == expected && table.cursor == cursor;
        } else if (kind == "pitch") {
            table.cursor = u32(dec());
            LyN::Sound::Insert pitch;
            pitch.pitchRatio = floatOf(hex());
            pitch.pitchMax = floatOf(hex());
            pitch.pitchMin = floatOf(hex());
            const f32 last = floatOf(hex());
            bar();
            const u32 expected = hex();
            const u32 cursor = u32(dec());
            const f32 got = LyN::Sound::pitchDraw(pitch, last, table);

            ok = bitsOf(got) == expected && table.cursor == cursor;
        } else if (kind == "mb") {
            const f32 gain = floatOf(hex());
            bar();
            ok = LyN::Sound::linearToMb(gain) == dec();
        } else if (kind == "log10") {
            const f32 x = floatOf(hex());
            bar();
            ok = bitsOf(LyN::Sound::log10Table(x)) == hex();
        } else {
            std::fprintf(stderr, "rng-check: unknown line '%s'\n", kind.c_str());
            return 2;
        }

        checked++;
        counts[kind]++;
        if (!ok) {
            failed++;
            if (failed <= 10) std::printf("rng-check MISMATCH: %s\n", line.substr(0, 160).c_str());
        }
    }

    for (const auto& [kind, n] : counts) std::printf("rng-check %s: %zu\n", kind.c_str(), n);
    std::printf("rng-check: %zu checked, %zu mismatches\n", checked, failed);
    return failed ? 1 : 0;
}

// --kit-check FILE (tools/sound_kit_golden.py): the sound kits' pieces against ZOMBI.exe's own code under an x86
// emulator. zonepoint: the random point of an event zone (0x775940, the localizer mode 1's) from the zone's shape, its
// object's transform block and three draws, the boxes to the bit and the sphere (whose sinf and cosf are the host's) to 1e-5
int kitCheck(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "kit-check: cannot read %s\n", path.c_str());
        return 2;
    }

    auto bitsOf = [](f32 f) { return std::bit_cast<u32>(f); };
    auto floatOf = [](u32 b) { return std::bit_cast<f32>(b); };
    std::string line;
    size_t checked = 0, failed = 0;
    std::map<std::string, size_t> counts;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind.empty()) continue;
        auto hex = [&]() {
            std::string w;
            words >> w;
            return u32(std::strtoul(w.c_str(), nullptr, 16));
        };

        auto bar = [&]() {
            std::string w;
            words >> w;
        };

        bool ok = true;
        if (kind == "zonepoint") {
            u32 shape = 0, flags = 0;
            words >> shape >> flags;
            bar();
            LyN::Math::TrMatrix block;
            for (f32& v : block.m) v = floatOf(hex());
            for (f32& v : block.r) v = floatOf(hex());
            block.t = {floatOf(hex()), floatOf(hex()), floatOf(hex())};
            block.flags = hex();
            bar();
            f32 data[9];
            for (f32& v : data) v = floatOf(hex());
            bar();
            const Gear::Vec3 draw{floatOf(hex()), floatOf(hex()), floatOf(hex())};
            bar();
            const f32 expected[3] = {floatOf(hex()), floatOf(hex()), floatOf(hex())};
            LyN::Zones::Zone zone;
            zone.shape = u8(shape);
            zone.flags = u8(flags);
            zone.center = {data[0], data[1], data[2]};
            if (shape == 0) {
                zone.radius = data[3];
            } else {
                zone.min = {data[3], data[4], data[5]};
                zone.max = {data[6], data[7], data[8]};
            }

            const Gear::Vec3 got = zone.randomPoint(block, draw);
            const f32 gotv[3] = {got.x, got.y, got.z};
            for (int i = 0; i < 3; i++) {
                if (shape == 0)
                    ok &= std::fabs(gotv[i] - expected[i]) <= 1e-4f * std::max(1.0f, std::fabs(expected[i]));
                else
                    ok &= bitsOf(gotv[i]) == bitsOf(expected[i]);
            }

            kind += Gear::format(" shape %u", shape);
        } else {
            std::fprintf(stderr, "kit-check: unknown line '%s'\n", kind.c_str());
            return 2;
        }

        checked++;
        counts[kind]++;
        if (!ok) {
            failed++;
            if (failed <= 10) std::printf("kit-check MISMATCH: %s\n", line.substr(0, 160).c_str());
        }
    }

    for (const auto& [kind, n] : counts) std::printf("kit-check %s: %zu\n", kind.c_str(), n);
    std::printf("kit-check: %zu checked, %zu mismatches\n", checked, failed);
    return failed ? 1 : 0;
}

// --selftest-keyed-probes: the keyed propagation probes (0x5CFC50, 0x5D06E0, 0x5D00C0): the sounds that follow one object
// share one probe, which outlives the last of them by the grace time and is taken back by a new sound; 0x40 of them at
// most, a full table refusing a new object unless a probe waits on the grace list; the object's death frees its probes
int selfTestKeyedProbes(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    // A set whose filter insert has the propagation flag and whose category has no polyphony limit (64 of them play at once)
    u32 key = 0;
    for (const auto& a : lib.archives())
        for (const LyN::BigFile::Entry& e : a->entries()) {
            if (key || e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".set") continue;
            const auto set = system.set(e.key);
            const LyN::Sound::Insert* filter = set ? set->insert(LyN::Sound::Insert::kFilter) : nullptr;
            if (!filter || !(filter->insertFlag & LyN::Sound::Insert::kFilterPropagation)) continue;
            if (set->category != 0 || set->playingLimitation != 0 || set->playingMax != 0) continue;
            if (set->loops() || set->fileCount == 0) continue;
            key = e.key;
        }
    expect(key != 0, "a test set with the propagation flag and no limits is there");
    if (!key) return 1;
    system.setPropagationInterfaces(nullptr, nullptr);
    auto follow = [&](const void* object) {
        LyN::Sound::PlayParams params;
        params.positioned = true;
        const LyN::Sound::System::InstanceId id = system.play(key, u32(LyN::Sound::SlibType::Set), params);
        if (id) system.followObject(id, object, nullptr, 0xFF, true);

        return id;
    };

    auto settle = [&](f32 seconds) {
        for (int i = 0; i < int(seconds * 60.0f); i++) system.update(1.0f / 60);
    };

    const f32 grace = system.propagationGrace();
    expect(grace > 4.9f && grace < 5.1f, "the config's grace time is 5 s");
    int objects[80];
    {
        // SA-035: a deferred play (SLib's flag 0x20: the kits' player, SND_Play) starts at the next update, so the follow
        // that comes right after it (0x5C82B0 tests the instance's flag 0x80000, which the filter insert's start event
        // sets) joins no keyed probe; a follow of the started instance does
        LyN::Sound::PlayParams params;
        params.positioned = true;
        params.deferred = true;
        const LyN::Sound::System::InstanceId late = system.play(key, u32(LyN::Sound::SlibType::Set), params);
        if (late) system.followObject(late, &objects[75], nullptr, 0xFF, true);
        expect(late && system.keyedProbeCount() == 0 && !system.probeFollowsKeyed(late),
               "a follow before a deferred play's start joins no keyed probe");
        system.update(1.0f / 60);
        expect(system.keyedProbeCount() == 0 && !system.probeFollowsKeyed(late),
               "...the started instance has its own probe");
        system.followObject(late, &objects[75], nullptr, 0xFF, true);
        expect(system.keyedProbeCount() == 0,
               "...a follow of the same object changes nothing (0x5C82B0 tests the position object)");
        system.followObject(late, &objects[76], nullptr, 0xFF, true);
        expect(system.keyedProbeCount() == 1 && system.probeFollowsKeyed(late),
               "a follow of the started instance to another object joins its keyed probe");
        system.destroy(late);
        settle(6.0f);
        expect(system.keyedProbeCount() == 0 && system.keyedGraceCount() == 0,
               "...and it goes with the instance after the grace time");
    }

    const void* x = &objects[0];
    LyN::Sound::System::InstanceId a = follow(x), b = follow(x);
    expect(a && b && system.keyedProbeCount() == 1, "two sounds that follow one object share one keyed probe");
    expect(system.probeFollowsKeyed(a) && system.probeFollowsKeyed(b), "...and follow it");
    system.destroy(a);
    settle(0.1f);
    expect(system.keyedProbeCount() == 1 && system.keyedGraceCount() == 0,
           "one of them going leaves the probe with the other");
    system.destroy(b);
    settle(0.1f);
    expect(system.keyedProbeCount() == 1 && system.keyedGraceCount() == 1,
           "the last one going puts the probe on the grace list");
    settle(3.0f);
    expect(system.keyedProbeCount() == 1, "...where it stays for the grace time");
    const LyN::Sound::System::InstanceId c = follow(x);
    expect(c && system.keyedProbeCount() == 1 && system.keyedGraceCount() == 0,
           "a new sound of the object takes it back");
    system.destroy(c);
    settle(0.1f);
    expect(system.keyedGraceCount() == 1, "...and it waits again");
    settle(5.2f);
    expect(system.keyedProbeCount() == 0, "the grace time out, the probe is freed");

    // slib::ai vt+0x150 (0xC33640 -> 0x5CD200, the door shake's call): a probe made ahead of any sound
    system.keyedWarm(&objects[70], 0xFF, nullptr);
    expect(system.keyedProbeCount() == 1 && system.keyedGraceCount() == 1,
           "a probe made ahead (vt+0x150) waits on the grace list");
    system.keyedWarm(&objects[70], 0xFF, nullptr);
    expect(system.keyedProbeCount() == 1, "...and asking again for the same object makes no second");
    const LyN::Sound::System::InstanceId warm = follow(&objects[70]);
    expect(warm && system.keyedProbeCount() == 1 && system.keyedGraceCount() == 0 && system.probeFollowsKeyed(warm),
           "the first sound that follows the object takes it back");
    system.destroy(warm);
    settle(0.1f);
    expect(system.keyedGraceCount() == 1, "...and it waits again when the sound goes");
    settle(5.2f);
    expect(system.keyedProbeCount() == 0, "a probe nothing took is freed when the grace time runs out");
    for (int i = 0; i < 10; i++) system.keyedWarm(&objects[10 + i], 0xFF, nullptr);
    system.keyedWarm(&objects[20], 0xFF, nullptr);
    expect(system.keyedProbeCount() == 10 && system.keyedGraceCount() == 10,
           "the grace list takes 10 (0x5CF550): an 11th is refused");
    settle(5.2f);
    expect(system.keyedProbeCount() == 0, "...and they all go when the time is out");

    // 0x40 objects fill the table; a 65th is refused (its sound keeps its own probe)
    std::vector<LyN::Sound::System::InstanceId> ids;
    for (int i = 0; i < 64; i++) ids.push_back(follow(&objects[i]));
    expect(system.keyedProbeCount() == 64, "64 objects, 64 keyed probes");
    const LyN::Sound::System::InstanceId extra = follow(&objects[64]);
    expect(extra && system.keyedProbeCount() == 64 && !system.probeFollowsKeyed(extra),
           "a 65th sound gets no probe while 64 are live (the instance cap, 0x5CFBA0)");
    system.destroy(ids[3]);
    settle(0.1f);
    const LyN::Sound::System::InstanceId again = follow(&objects[65]);
    expect(system.keyedProbeCount() == 64 && system.probeFollowsKeyed(again),
           "a probe on the grace list is freed for a new object");

    // an object's death frees its probes and the sets that followed them go back to their own
    system.objectEvent(LyN::Sound::System::ObjectEvent::Destroyed, &objects[5]);
    expect(system.keyedProbeCount() == 63 && !system.probeFollowsKeyed(ids[5]),
           "an object's death frees its keyed probe and its sounds' follow");

    // 0x5CD200 makes room as 0x5CFC50 does: at 0x40 live probes it frees one on the grace list, with none there is no room
    for (int i = 10; i < 15; i++) system.destroy(ids[i]);  // five probes to the grace list (the instances are gone)
    settle(0.1f);
    expect(system.keyedProbeCount() == 63 && system.keyedGraceCount() == 5, "five probes wait on the grace list");
    system.keyedWarm(&objects[66], 0xFF, nullptr);
    expect(system.keyedProbeCount() == 64 && system.keyedGraceCount() == 6, "a probe made ahead takes the 64th place");
    system.keyedWarm(&objects[67], 0xFF, nullptr);
    expect(system.keyedProbeCount() == 64 && system.keyedGraceCount() == 6,
           "the next one frees the one with the least time left");
    const LyN::Sound::System::InstanceId held = follow(&objects[67]);
    expect(held && system.probeFollowsKeyed(held) && system.keyedGraceCount() == 5,
           "...and a sound of that object takes it");

    // the instance's vt+0x1C (0x5C8370 -> 0x5D01C0 with no object, 0x5D58A0): a position set ends the follow, the keyed
    // probe is let go of and the sound's own probe runs at the position (the localizers of the sound kits do this); the
    // position the object's follow gives (the instance's +0x9C) leaves it
    const LyN::Sound::System::InstanceId moved = follow(&objects[70]), carried = follow(&objects[71]);
    expect(moved && carried && system.probeFollowsKeyed(moved) && system.probeFollowsKeyed(carried),
           "two more sounds follow their objects");
    const size_t graced = system.keyedGraceCount();  // (the freed instances' probes wait there)
    system.setPosition(moved, {1.0f, 2.0f, 3.0f});
    system.followPosition(carried, {4.0f, 5.0f, 6.0f});
    expect(!system.probeFollowsKeyed(moved) && system.keyedGraceCount() == graced + 1,
           "a position set ends the follow: its keyed probe is let go of (the grace list)");
    expect(system.probeFollowsKeyed(carried) && system.keyedGraceCount() == graced + 1,
           "the object's own follow keeps its probe");

    return failures ? 1 : 0;
}

// --selftest-propagation-followers: a probe's perceived point (0x5D0310, the listener's plane: it turns towards the point the
// path gives by what the config's +0x20 does not keep of the angle) and the followers by angle (0x5CF960 joins the first
// leader within the config's 15 degrees, only while both results are paths; 0x5CD610 takes the leader's direction at its
// own distance and lets go after the config's 2 s)
int selfTestPropagationFollowers(LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    LyN::Sound::Propagation propagation(system.propagationConfig());
    const LyN::Sound::Propagation::Config& c = propagation.config();
    std::printf(
        "config: perceived angle %.3f distance %.3f, follow every %.2f s for %.2f s within %.1f degrees, height %.3f\n",
        c.perceivedAngle, c.perceivedDistance, c.followInterval, c.followTime, c.followAngle, c.listenerHeight);
    const f32 pi = 3.14159265f;

    // The point heard 10 m east, the path pointing north: it turns towards it by (1 - angle share) of 90 degrees
    {
        Gear::Vec3 perceived{10, 0, 0};
        propagation.perceive(perceived, {0, 10, 0}, {10, 0, 1.5f}, {0, 0, 0});
        const f32 angle = std::atan2(perceived.y, perceived.x) * 180.0f / pi;
        const f32 wanted = (1.0f - c.perceivedAngle) * 90.0f;
        expect(std::fabs(angle - wanted) < 0.01f,
               "the perceived point turns towards the target by (1 - the angle share) of the angle");
        expect(std::fabs(std::hypot(perceived.x, perceived.y) - 10.0f) < 0.01f,
               "...at the same distance when the target is as far");
        expect(perceived.z == 1.5f, "...at the source's height");
        Gear::Vec3 south{10, 0, 0};
        propagation.perceive(south, {0, -10, 0}, {10, 0, 1.5f}, {0, 0, 0});
        expect(std::fabs(std::atan2(south.y, south.x) * 180.0f / pi + wanted) < 0.01f,
               "...and the other way for a target the other side");
        Gear::Vec3 far{10, 0, 0};
        propagation.perceive(far, {0, 20, 0}, {10, 0, 1.5f}, {0, 0, 0});
        const f32 scale = ((400.0f - 100.0f) * c.perceivedDistance + 100.0f) / 100.0f;
        expect(std::fabs(std::hypot(far.x, far.y) - 10.0f * scale) < 0.01f,
               "...and its distance changes by the config's share of the change of squared distance");
    }

    // The followers by angle
    auto probe = [&](f32 degrees, f32 distance, u32 result) {
        LyN::Sound::Propagation::Probe p;
        p.listener = {0, 0, 0};
        const f32 radians = degrees * pi / 180.0f;
        p.perceived = {distance * std::cos(radians), distance * std::sin(radians), 0};
        p.source = p.perceived;
        p.result = result;
        p.state = 5;

        return p;
    };

    std::vector<LyN::Sound::Propagation::Probe*> leaders;
    LyN::Sound::Propagation::Probe first = probe(0, 10, 0), near = probe(10, 14, 1), far = probe(40, 8, 0),
                                   clear = probe(5, 6, 3), blocked = probe(2, 9, 2);

    propagation.join(first, leaders);
    expect(leaders.size() == 1 && first.leading && !first.leader, "a probe with no leader to follow leads");
    propagation.join(near, leaders);
    expect(near.leader == &first && near.fresh && !near.leading && leaders.size() == 1,
           "one within 15 degrees of a leader follows it");
    propagation.join(far, leaders);
    expect(!far.leader && far.leading && leaders.size() == 2, "one 40 degrees off leads");
    propagation.join(clear, leaders);
    expect(!clear.leader && clear.leading, "a clear line (result 3) follows none and leads");
    propagation.join(blocked, leaders);
    expect(blocked.leader == &first,
           "...but one whose result is a path follows the first leader in range, not the clear one");

    // Following: the leader's direction at the follower's own distance, its result and listener
    first.listener = {1, 2, 0};
    first.perceived = {1, 2 + 10, 0};  // due north of its listener
    near.perceived = {1 + 14, 2, 0};
    near.source = {20, 5, 0};
    near.timer = 0;
    propagation.follow(near, first, 0.5f);
    expect(near.leader == &first && std::fabs(near.perceived.x - 1) < 1e-4f &&
               std::fabs(near.perceived.y - (2 + 14)) < 1e-4f,
           "a follower is put on its leader's direction from the leader's listener, at its own distance");
    expect(near.listener.x == 1 && near.listener.y == 2 && near.result == first.result,
           "...with the leader's listener and result");
    expect(std::fabs(near.distance - std::hypot(19.0f, 3.0f)) < 1e-4f,
           "...and its distance is its source's from that listener");
    propagation.follow(near, first, c.followTime);
    expect(!near.leader, "after the config's follow time it lets go");
    near.leader = &first;
    first.result = 3;
    propagation.follow(near, first, 0.01f);
    expect(!near.leader, "a leader whose line turned clear lets go of its followers");

    return failures ? 1 : 0;
}

// --selftest-object-events: SLib's object events (0xC31AA0 cases 0xE .. 0x12, 0x5E6C10 ..): a sound that follows an object
// is stopped or held by its set's flags (us_Flags 0x100 / 0x200 / 0x400 for the object's death and apply, 0x800 / 0x1000
// for its sector), and an event for another object leaves it alone
int selfTestObjectEvents(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    using Event = LyN::Sound::System::ObjectEvent;
    const int object = 0, other = 0;  // two addresses to stand for objects
    const void* thing = &object;
    const void* another = &other;

    auto start = [&](const char* name, const void* follows) {
        const u32 key = findByName(lib, name, ".set");
        LyN::Sound::PlayParams params;
        params.positioned = true;
        const LyN::Sound::System::InstanceId id = key ? system.play(key, u32(LyN::Sound::SlibType::Set), params) : 0;
        if (id) system.trackObject(id, follows);
        for (int i = 0; i < 3; i++) system.update(1.0f / 60);

        return id;
    };

    // (a stop request: what SND_InstanceStop and the events make; the sound may play on for its release or its file's end)
    auto stopped = [&](LyN::Sound::System::InstanceId id) { return system.stopRequested(id); };

    // 0x200: stopped when the object stops applying (0xF)
    LyN::Sound::System::InstanceId id = start("Mus_Gen_Menu_Screen_Start_Lp", thing);
    expect(id && system.playing(id), "a flag 0x200 set plays");
    system.objectEvent(Event::Deactivated, another);
    expect(system.playing(id) && system.instancePauseFlags(id) == 0 && !stopped(id),
           "the event of another object leaves it alone");
    system.objectEvent(Event::SectorInactive, thing);
    expect(system.playing(id) && system.instancePauseFlags(id) == 0,
           "the sector event is not its (0x800 / 0x1000 are clear)");
    system.objectEvent(Event::Deactivated, thing);
    expect(stopped(id), "the object's apply going off (0xF) stops it");

    // 0x300: the object's death (0xE) stops it
    id = start("GPE_Door_Metal_Shutter_Safehouse_Slide_Lp", thing);
    expect(id && system.playing(id), "a flag 0x300 set plays");
    system.objectEvent(Event::Destroyed, thing);
    expect(stopped(id), "the object's death (0xE) stops it (flag 0x100)");

    // 0x1000: held while the object's sector is inactive (0x11), released with it (0x12)
    id = start("Amb_Sfx_Neon_Buzz_Lp_02", thing);
    expect(id && system.playing(id) && system.instancePauseFlags(id) == 0, "a flag 0x1000 set plays");
    system.objectEvent(Event::Deactivated, thing);
    expect(system.instancePauseFlags(id) == 0, "its apply going off does nothing (flags 0x200 / 0x400 clear)");
    system.objectEvent(Event::SectorInactive, thing);
    expect((system.instancePauseFlags(id) & 0x400) != 0, "its sector going inactive (0x11) holds it (0x400)");
    system.objectEvent(Event::SectorActive, thing);
    expect(system.instancePauseFlags(id) == 0 && system.playing(id), "its sector going active (0x12) releases it");
    system.destroy(id);

    // 0x800: stopped when the sector goes inactive
    id = start("Amb_Sfx_LowRumble_Mines_Lp", thing);
    expect(id && system.playing(id), "a flag 0x800 set plays");
    expect(!stopped(id), "...and it is not stopped before the event");
    system.objectEvent(Event::SectorInactive, thing);
    expect(stopped(id), "its sector going inactive (0x11) stops it");

    // a set without the flags is not touched by any of the events
    id = start("Wea_Imp_Bullet_Dirt", thing);
    for (Event e : {Event::Deactivated, Event::SectorInactive, Event::Destroyed}) system.objectEvent(e, thing);
    expect(id && system.instancePauseFlags(id) == 0 && !stopped(id),
           "a set without the flags is neither held nor stopped");

    return failures ? 1 : 0;
}

// --selftest-mic-angle: the sets' insert type 27 (0x5F6450): a zombie voice heard from the front, the side and behind the
// listener at one distance gets the micro's angle curves (Curves_Mic_Vol: 0 dB in front, -12 dB behind, Curves_Mic_Filt:
// 20 kHz in front, 5 kHz behind) on top of its distance law; a set without the insert does not
int selfTestMicAngle(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    // The first shipped set with the insert and a 3D volume (a Zmb_ voice), and one with a 3D volume but no insert
    u32 withKey = 0, withoutKey = 0;
    u32 withCount = 0;
    std::vector<u32> candidates;

    for (const auto& a : lib.archives())
        for (const LyN::BigFile::Entry& e : a->entries()) {
            if (e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".set") continue;
            const auto set = system.set(e.key);
            if (!set || !set->insert(LyN::Sound::Insert::kVolume3d)) continue;
            if (set->insert(LyN::Sound::Insert::kMicAngle)) {
                withCount++;

                // (a set with a propagation probe is silent until its probe has a result, which this tool has no
                // physics world to give)
                const LyN::Sound::Insert* filter = set->insert(LyN::Sound::Insert::kFilter);
                const bool probed = filter && (filter->insertFlag & LyN::Sound::Insert::kFilterPropagation);
                if (!probed && e.name.rfind("Zmb_", 0) == 0) candidates.push_back(e.key);
            } else if (!withoutKey && e.name.rfind("Wea_", 0) == 0) {
                withoutKey = e.key;
            }
        }
    expect(!candidates.empty() && withoutKey && withCount > 100,
           "the data has sets with the angle insert (Zmb_ voices) and sets without");
    const LyN::Sound::MicroConfig& micros = system.microConfig();
    expect(!micros.micros.empty() && micros.micros[0].hasAngleInsert,
           "micro 0 has the type 1 insert (Curves_Mic_Vol / _Filt)");
    if (failures) return 1;
    const auto volume = system.curve(micros.micros[0].angleInsert.volumeAngle);
    const auto filter = system.curve(micros.micros[0].angleInsert.filterAngle);
    expect(volume && filter && !micros.micros[0].angleInsert.volumeDistance,
           "the angle curves load, the distance curves are none");

    // The listener at the origin looking along +Y; the source 5 m away at 0, 90 and 180 degrees
    LyN::Sound::Listener listener;
    listener.position = {0, 0, 0};
    listener.forward = {0, 1, 0};
    listener.up = {0, 0, 1};
    system.setListener(listener);
    struct Place {
        const char* name;
        f32 angle;
        Gear::Vec3 at;
    };

    const Place places[3] = {{"front", 0, {0, 5, 0}}, {"side", 90, {5, 0, 0}}, {"behind", 180, {0, -5, 0}}};
    auto hear = [&](u32 key, Gear::Vec3 at, i32& level, u32& cutoff) {
        LyN::Sound::PlayParams params;
        params.positioned = true;
        params.position = at;
        const LyN::Sound::System::InstanceId id = system.play(key, u32(LyN::Sound::SlibType::Set), params);
        for (int frame = 0; frame < 20; frame++) system.update(1.0f / 60);  // (a voice starts after its delay)
        level = -100000;
        cutoff = 20000;
        for (const auto& voice : system.voices(id))
            if (!voice.snapshot) {
                level = std::max(level, voice.level);
                cutoff = std::min(cutoff, voice.lowpass);
            }
        system.destroy(id);

        return id != 0;
    };

    // The first candidate that is audible 5 m in front (the loops and one-shots of the flies, steps and cloth)
    for (u32 key : candidates) {
        i32 l;
        u32 c;
        if (hear(key, places[0].at, l, c) && l > -6000) {
            withKey = key;
            break;
        }
    }

    std::printf("  zombie set %s, weapon set %s, %u sets with the insert\n", lib.nameOf(withKey).c_str(),
                lib.nameOf(withoutKey).c_str(), withCount);
    expect(withKey != 0, "a zombie set with the insert is audible");
    if (!withKey) return 1;
    i32 level[2][3];
    u32 cutoff[2][3];
    for (int k = 0; k < 3; k++) {
        expect(hear(withKey, places[k].at, level[0][k], cutoff[0][k]), "the zombie voice plays");
        expect(hear(withoutKey, places[k].at, level[1][k], cutoff[1][k]), "the weapon sound plays");
    }

    for (int k = 0; k < 3; k++)
        std::printf("  %s: zombie voice %d mB %u Hz, weapon %d mB %u Hz\n", places[k].name, level[0][k], cutoff[0][k],
                    level[1][k], cutoff[1][k]);
    for (int k = 1; k < 3; k++) {
        const f32 x = std::clamp(places[k].angle, volume->minX, volume->maxX);
        const i32 wantLevel = LyN::Sound::roundAway(volume->evaluate(x) * 100.0f);
        const i32 gotLevel = level[0][k] - level[0][0];

        std::printf("  %s: level %+d mB against the front (the curve says %+d), cutoff %u Hz (front %u)\n",
                    places[k].name, gotLevel, wantLevel, cutoff[0][k], cutoff[0][0]);
        expect(std::abs(gotLevel - wantLevel) <= 2, "the level moves by the volume curve's value");
        const u32 wantCut = u32(filter->evaluate(std::clamp(places[k].angle, filter->minX, filter->maxX)));
        expect(cutoff[0][k] <= wantCut + 1, "the cutoff is at most the filter curve's value");
        expect(std::abs(level[1][k] - level[1][0]) <= 2, "a set without the insert is not moved by the angle");
    }

    expect(level[0][2] - level[0][0] <= -1000, "behind the listener the voice is at least 10 dB down");
    expect(cutoff[0][2] <= 5001 && cutoff[0][0] > 5001, "behind it is low-passed to 5 kHz, in front it is not");
    return failures ? 1 : 0;
}

// --selftest-mix-state: the group counts the sound kits' mode 7 reads (0x5C8A20 counts an updated set instance on its
// bus, 0x5DF210 adds a group's count to every group above it and commits them) and the custom limit's registry
// (0x6E1690: the play count plus what the kit registered before, against the limit)
int selfTestMixState(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    const u32 line = findByName(lib, "VO_ACT3_M15_FD_11_DRKNI_LOG_0007511", ".set");  // a dialogue line, bus 35
    const auto set = system.set(line);
    expect(line && set && set->group == 35, "the test line is on bus 35 (DIALOG_WITH_DUCKING)");
    expect(!system.groupActive(35) && !system.groupActive(4), "no group is active before a sound plays");
    const LyN::Sound::System::InstanceId id = system.play(line, u32(LyN::Sound::SlibType::Set));
    expect(id != 0, "the line plays");
    expect(!system.groupActive(35), "the count is committed by the update, not by the play");
    system.update(1.0f / 60);
    expect(system.groupActive(35), "after an update the line's bus is active");
    expect(system.groupActive(4), "and the DIALOGS bus above it");
    expect(!system.groupActive(34), "not DIALOG_NO_DUCKING beside it");
    system.destroy(id);
    system.update(1.0f / 60);
    expect(!system.groupActive(35) && !system.groupActive(4), "after the line ends the next update clears them");
    expect(!system.groupActive(64) && !system.groupActive(0xFFFFFFFFu), "a group past 63 is never active");

    // The signal insert's end (event 5, 0x5F6DA0, sent by the set instance's release 0x5C83C0): a set with a signal
    // insert raises its signal while it plays and drops it as the instance is destroyed, not at the next update
    const u32 shot = findByName(lib, "Wea_ShotGun_Shoot_Gen", ".set");
    const auto shotSet = system.set(shot);
    expect(shot && shotSet && shotSet->insert(LyN::Sound::Insert::kSignal),
           "the shotgun's shot set carries a signal insert");
    const LyN::Sound::System::InstanceId signalId = system.play(shot, u32(LyN::Sound::SlibType::Set));
    expect(signalId != 0 && system.signalTest(0xFFFF, 0), "while it plays its signal is raised");
    system.destroy(signalId);
    expect(!system.signalTest(0xFFFF, 0), "the destroy drops the signal at once (0x5C72B0 releases the set first)");
    system.update(1.0f / 60);

    // The custom limit: a kit that has played once (count 1) against a limit of 1: the first test adds nothing yet
    // registered, the next ones add its count again (the registry is the cumulative total)
    expect(system.customLimitHolds(0x1234, 0, 1), "custom limit: count 0 holds (total 0)");
    expect(system.customLimitHolds(0x1234, 1, 1), "custom limit: count 1 holds (total 1)");
    expect(!system.customLimitHolds(0x1234, 1, 1), "custom limit: the same count again does not (total 2 > 1)");
    expect(system.customLimitHolds(0x4321, 1, 1), "custom limit: another kit's total starts again");

    return failures ? 1 : 0;
}

int selfTestChain() {
    int failures = 0;
    for (const u32 piece : {1u, 7u, 1000u}) {
        LyN::Sound::ChainSource chain(1, 32000);
        chain.push(std::make_shared<RampSource>(0, 100), 0);
        chain.pushSilence(10, 1);
        chain.push(std::make_shared<RampSource>(200, 50), 1);
        chain.push(std::make_shared<RampSource>(300, 5), 2);
        std::vector<i16> all;
        std::vector<i16> block(piece);
        u32 earlyEnd = 0;

        for (int guard = 0; guard < 1000; guard++) {
            if (chain.ended()) earlyEnd++;
            const u32 n = chain.read(block.data(), piece);
            all.insert(all.end(), block.begin(), block.begin() + n);
            if (n == 0) break;
        }

        // before it is sealed the queue only starves; once sealed it ends
        const bool unsealedEnded = chain.ended();
        chain.seal();
        std::vector<i16> expect;
        for (i16 i = 0; i < 100; i++) expect.push_back(i);
        for (int i = 0; i < 10; i++) expect.push_back(0);
        for (i16 i = 200; i < 250; i++) expect.push_back(i);
        for (i16 i = 300; i < 305; i++) expect.push_back(i);
        const bool same = all == expect;
        const bool ends = chain.ended();
        std::printf(
            "chain read in %u-frame pieces: %zu frames, gapless %s, ends when sealed %s, never ended early %s\n", piece,
            all.size(), same ? "yes" : "NO", ends ? "yes" : "NO", !unsealedEnded && earlyEnd == 0 ? "yes" : "NO");
        failures += !same || !ends || unsealedEnded || earlyEnd != 0;
    }

    // a flush keeps the segment playing and drops what's queued; a cut drops that too
    {
        LyN::Sound::ChainSource chain(1, 32000);
        chain.push(std::make_shared<RampSource>(0, 100), 4);
        chain.push(std::make_shared<RampSource>(500, 100), 5);
        std::vector<i16> block(40);
        chain.read(block.data(), 40);
        const bool playingSlot = chain.playingSlot() == 4 && chain.queued() == 1;
        chain.flush();
        chain.push(std::make_shared<RampSource>(900, 10), 6);
        chain.seal();
        std::vector<i16> rest(200);
        const u32 n = chain.read(rest.data(), 200);
        const bool flushed = n == 70 && rest[0] == 40 && rest[59] == 99 && rest[60] == 900 && rest[69] == 909;
        LyN::Sound::ChainSource cut(1, 32000);

        cut.push(std::make_shared<RampSource>(0, 100), 4);
        cut.read(block.data(), 40);
        cut.cut();
        cut.push(std::make_shared<RampSource>(700, 3), 7);
        cut.seal();
        std::vector<i16> after(10);
        const u32 m = cut.read(after.data(), 10);
        const bool cutOk = m == 3 && after[0] == 700 && cut.ended();

        std::printf(
            "chain flush keeps the playing file and drops the queue %s (playhead in slot 4 with one queued %s), cut drops "
            "everything %s\n",
            flushed ? "yes" : "NO", playingSlot ? "yes" : "NO", cutOk ? "yes" : "NO");
        failures += !flushed || !playingSlot || !cutOk;
    }

    std::printf(failures ? "chain self-test FAILED\n" : "chain self-test passed\n");
    return failures ? 1 : 0;
}

// --scan-aux: the aux sends the shipped sets and scene mixes use, by slot and by effect class (SLib's
// 0x5EBE20 makes the effect of a slot's preset by its type; the engine routes slot 0's type 1 to its reverb)
// --scan-census: how many shipped resources reach each piece of SLib the engine doesn't apply, so that each is
// either a piece to build or one nothing uses (the counts are in docs/formats/sound.md, Not done)
int scanCensus(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    std::map<u32, u32> insertTypes, userTargets, groupInsertTypes, histories, playModes, stopModes, playKinds,
        stopKinds;
    std::map<u32, std::set<std::string>> examples;
    std::set<u32> seen;

    auto ext = [](const std::string& name, const char* e) {
        const size_t n = std::strlen(e);
        return name.size() >= n && name.compare(name.size() - n, n, e) == 0;
    };

    u32 sets = 0, mixes = 0, multiPlayers = 0, kits = 0, groupOverrides = 0, mixFiles = 0, mixOverriding = 0,
        ducking = 0;
    u32 historyDepth = 0, kind2Play = 0, kind2Stop = 0, mode7Play = 0, mode7Stop = 0, kind2Negative = 0;

    for (const auto& archive : lib.archives())
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (!seen.insert(entry.key).second) continue;
            if (ext(entry.name, ".set")) {
                const auto set = system.set(entry.key);
                if (!set) continue;
                sets++;
                std::set<u32> own;
                for (const LyN::Sound::Insert& in : set->inserts) {
                    if (in.isUser()) {
                        userTargets[in.userTarget()]++;
                        if (in.userTarget() != 1 && in.userTarget() != 2 && examples[1000 + in.userTarget()].size() < 3)
                            examples[1000 + in.userTarget()].insert(entry.name);
                        own.insert(100);
                    } else {
                        own.insert(in.type);
                    }
                }

                for (u32 type : own) {
                    insertTypes[type]++;
                    if (examples[type].size() < 3) examples[type].insert(entry.name);
                }
            } else if (ext(entry.name, ".smx")) {
                const auto mix = system.sceneMixResource(entry.key);
                if (!mix) continue;
                mixes++;
                if (mix->mixFiles) mixFiles++;
                if (mix->overriding) mixOverriding++;
                if (mix->autoDucking) ducking++;
                for (const LyN::Sound::SceneMix::Group& g : mix->groups) {
                    if (!g.defined) continue;
                    if (g.flags & 1) groupOverrides++;
                    for (const LyN::Sound::SceneMix::GroupInsert& in : g.inserts) groupInsertTypes[in.type]++;
                }
            } else if (ext(entry.name, ".smp")) {
                const auto smp = system.multiPlayer(entry.key);

                if (!smp) continue;
                multiPlayers++;
                if (smp->mode == LyN::Sound::MultiPlayer::kRandom) histories[smp->history]++;
                if (smp->history) historyDepth++;
            } else if (ext(entry.name, ".skm")) {
                try {
                    if (auto bytes = lib.read(entry.key)) {
                        const LyN::Sound::SoundKit kit =
                            LyN::Sound::parseSoundKit(LyN::Resource::Resource(std::move(*bytes)));
                        kits++;
                        playModes[kit.mode()]++;
                        stopModes[kit.stopModeByte()]++;
                        playKinds[kit.limitKind()]++;
                        stopKinds[u8((kit.stopMode >> 16) & 0xFF)]++;
                        if (kit.mode() != 0 && kit.limitKind() == 2) {
                            kind2Play++;
                            if (kit.playDelay < 0.0f) kind2Negative++;
                            if (examples[2000].size() < 4) examples[2000].insert(entry.name);
                        }

                        if (kit.stopModeByte() != 0 && ((kit.stopMode >> 16) & 0xFF) == 2) kind2Stop++;
                        if (kit.mode() == LyN::Sound::SoundKit::kMixState) {
                            mode7Play++;
                            examples[2001].insert(entry.name + " (play, group " + std::to_string(kit.playArg) + ")");
                        }

                        if (kit.stopModeByte() == LyN::Sound::SoundKit::kMixState) {
                            mode7Stop++;
                            examples[2001].insert(entry.name + " (stop)");
                        }
                    }
                } catch (const std::exception&) {}
            }
        }
    std::printf("%u sets, %u scene mixes, %u multi-players, %u sound kits\n", sets, mixes, multiPlayers, kits);
    for (const auto& [type, n] : insertTypes) {
        std::printf("sets with an insert of type %u%s: %u", type, type == 100 ? " (user)" : "", n);
        for (const std::string& name : examples[type]) std::printf(" [%s]", name.c_str());
        std::printf("\n");
    }

    for (const auto& [target, n] : userTargets) std::printf("user inserts with target %u: %u\n", target, n);
    for (const auto& [target, n] : userTargets) {
        if (target == 1 || target == 2) continue;
        std::printf("  target %u example sets:", target);
        for (const std::string& name : examples[1000 + target]) std::printf(" [%s]", name.c_str());
        std::printf("\n");
    }

    for (const auto& [type, n] : groupInsertTypes) std::printf("scene-mix group inserts of type %u: %u\n", type, n);
    std::printf(
        "scene-mix groups with the override flag: %u; mixes with mixFiles: %u, mb_MixIsOverriding: %u, auto ducking: %u\n",
        groupOverrides, mixFiles, mixOverriding, ducking);
    for (const auto& [h, n] : histories) std::printf("random multi-players with history depth %u: %u\n", h, n);
    for (const auto& [m, n] : playModes) std::printf("sound kits with play mode %u: %u\n", m, n);
    for (const auto& [m, n] : stopModes) std::printf("sound kits with stop mode %u: %u\n", m, n);
    for (const auto& [k, n] : playKinds) std::printf("sound kits with play limit kind %u: %u\n", k, n);
    for (const auto& [k, n] : stopKinds) std::printf("sound kits with stop limit kind %u: %u\n", k, n);
    std::printf("kits with a player and limit kind 2 (custom): %u play, %u stop (%u with a negative play delay)",
                kind2Play, kind2Stop, kind2Negative);
    for (const std::string& name : examples[2000]) std::printf(" [%s]", name.c_str());
    std::printf("\nkits with play mode 7 (scene-mix group state): %u, with stop mode 7: %u", mode7Play, mode7Stop);
    for (const std::string& name : examples[2001]) std::printf(" [%s]", name.c_str());
    std::printf("\n");

    return 0;
}

int scanAuxSends(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    std::map<u32, u32> setSlots, groupSlots;  // slot -> sets / (mix, group) pairs that send on it
    std::map<std::pair<u32, u32>, u32> presets;  // (slot, type + 1) -> mixes
    std::map<std::pair<u32, u32>, std::set<std::string>> examples;
    std::set<u32> seen;

    auto ext = [](const std::string& name, const char* e) {
        const size_t n = std::strlen(e);
        return name.size() >= n && name.compare(name.size() - n, n, e) == 0;
    };

    u32 sets = 0, mixes = 0;
    for (const auto& archive : lib.archives())
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (!seen.insert(entry.key).second) continue;
            if (ext(entry.name, ".set")) {
                const auto set = system.set(entry.key);
                if (!set) continue;
                sets++;
                for (u32 slot = 0; slot < 4; slot++) {
                    if (!set->auxSends[slot].present) continue;
                    setSlots[slot]++;
                    if (slot != 0 && examples[{slot, 0}].size() < 3) examples[{slot, 0}].insert(entry.name);
                }
            } else if (ext(entry.name, ".smx")) {
                const auto mix = system.sceneMixResource(entry.key);
                if (!mix) continue;
                mixes++;
                for (u32 slot = 0; slot < 4; slot++) {
                    if (mix->auxTypes[slot]) {
                        presets[{slot, mix->auxTypes[slot]}]++;
                        if (examples[{slot, mix->auxTypes[slot]}].size() < 3)
                            examples[{slot, mix->auxTypes[slot]}].insert(entry.name);
                    }

                    for (const LyN::Sound::SceneMix::Group& g : mix->groups)
                        if (g.defined && g.auxSends[slot].present) groupSlots[slot]++;
                }
            }
        }
    std::printf("%u sets, %u scene mixes\n", sets, mixes);
    for (const auto& [slot, n] : setSlots) std::printf("sets with a send on slot %u: %u\n", slot, n);
    for (const auto& [slot, n] : groupSlots) std::printf("mix groups with a send on slot %u: %u\n", slot, n);
    for (const auto& [key, n] : presets) {
        std::printf("mixes with a preset of effect type %u on slot %u: %u", key.second - 1, key.first, n);
        for (const std::string& e : examples[key]) std::printf(" [%s]", e.c_str());
        std::printf("\n");
    }

    for (const auto& [key, names] : examples) {
        if (key.second != 0 || names.empty()) continue;
        std::printf("sets sending on slot %u, for example:", key.first);
        for (const std::string& e : names) std::printf(" [%s]", e.c_str());
        std::printf("\n");
    }

    return 0;
}

// --scan-modes: the play modes of every shipped set (the inherited me_PlayMode), and for the chains and
// sequences which banks, multi-players and kits name them
int scanPlayModes(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    std::map<u32, std::vector<u32>> byMode;  // mode -> unique set keys
    std::map<u32, std::set<std::string>> users;  // set key -> the resources that play it
    std::set<u32> seen;

    auto ext = [](const std::string& name, const char* e) {
        const size_t n = std::strlen(e);
        return name.size() >= n && name.compare(name.size() - n, n, e) == 0;
    };

    for (const auto& archive : lib.archives())
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (ext(entry.name, ".set") && seen.insert(entry.key).second) {
                if (auto set = system.set(entry.key)) byMode[set->playMode].push_back(entry.key);
            } else if (ext(entry.name, ".snk")) {
                if (auto bank = system.bank(entry.key))
                    for (const LyN::Sound::Bank::Item& item : bank->items)
                        if (item.key) users[item.key].insert("bank " + entry.name);
            } else if (ext(entry.name, ".smp")) {
                if (auto smp = system.multiPlayer(entry.key))
                    for (const LyN::Sound::MultiPlayer::Child& child : smp->children)
                        if (child.key) users[child.key].insert("smp " + entry.name);
            } else if (ext(entry.name, ".skm")) {
                try {
                    if (auto bytes = lib.read(entry.key)) {
                        const LyN::Sound::SoundKit kit =
                            LyN::Sound::parseSoundKit(LyN::Resource::Resource(std::move(*bytes)));
                        if (!kit.useBank && kit.soundKey) users[kit.soundKey].insert("kit " + entry.name);
                    }
                } catch (const std::exception&) {}
            }
        }
    for (const auto& [mode, keys] : byMode) std::printf("play mode %u: %zu sets\n", mode, keys.size());

    // The random mode's first-play draw (0x5C9260): a set's mode flags start as 0x80000000 (constructor 0x5D64A0)
    // and its tag 11 or its parent's replaces them, so the top bit survives only for a set whose chain has no
    // tag 11, and that set's first instance draws its current slot (and clears the bit)
    if (const auto it = byMode.find(1); it != byMode.end()) {
        size_t withTag = 0, noTag = 0, topBitInData = 0;
        for (u32 key : it->second) {
            auto chain = system.set(key);
            for (int depth = 0; chain && !chain->has(11) && chain->parentKey && depth < 16; depth++)
                chain = system.set(chain->parentKey);
            if (chain && chain->has(11)) {
                withTag++;
                if (chain->modeFlags & 0x80000000u) topBitInData++;
            } else {
                noTag++;
            }
        }

        std::printf("play mode 1 mode flags: %zu sets with a tag 11 in their chain (%zu with the top bit), %zu without"
                    " (top bit from the constructor)\n",
                    withTag, topBitInData, noTag);
    }

    for (u32 mode : {2u, 3u, 5u, 6u, 9u}) {
        const auto it = byMode.find(mode);
        if (it == byMode.end()) continue;
        std::printf("--- mode %u\n", mode);
        for (u32 key : it->second) {
            const auto set = system.set(key);
            std::printf(
                "%08X %-48s files %u loop %u..%u x%d flags %02X volume %d xfade %08X/%08X parent %08X users %zu", key,
                lib.nameOf(key).c_str(), set->fileCount, set->loopBegin, set->loopEnd, set->loopCount, set->modeFlags,
                set->volume, set->curveKey, set->xfade, set->parentKey, users[key].size());
            size_t shown = 0;
            for (const std::string& user : users[key]) {
                if (shown++ == 3) break;
                std::printf(" [%s]", user.c_str());
            }

            std::printf("\n");
        }
    }

    return 0;
}

// --scan-limits: the play limits of every shipped set (the inherited me_PlayingLimitation and
// mu_PlayingMaxCount): the sets per limitation and maximum, and the ones SLib's admission (0x5C9030)
// can never start: a limitation 1..4 with a maximum of 0 (the count 0 is already "full", and no
// other instance of the set is there to steal from). The engine admits them (deviations.md T323)
int scanPlayLimits(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    std::map<std::pair<u32, bool>, size_t> counts;  // (limitation, maximum is 0) -> sets
    std::vector<u32> never;
    std::set<u32> seen;

    for (const auto& archive : lib.archives())
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            const std::string& n = entry.name;
            if (n.size() < 4 || n.compare(n.size() - 4, 4, ".set") != 0 || !seen.insert(entry.key).second) continue;
            const auto set = system.set(entry.key);
            if (!set) continue;
            counts[{set->playingLimitation, set->playingMax == 0}]++;
            if (set->playingLimitation >= 1 && set->playingLimitation <= 4 && set->playingMax == 0)
                never.push_back(entry.key);
        }
    for (const auto& [k, n] : counts)
        std::printf("limitation %u, maximum %s: %zu sets\n", k.first, k.second ? "0" : "above 0", n);
    for (u32 key : never) {
        const auto set = system.set(key);
        const auto parent = set->parentKey ? system.set(set->parentKey) : nullptr;
        std::printf("refused by the exe: %08X %s limitation %u, own tags: maximum %u limitation %u, parent %08X%s\n",
                    key, lib.nameOf(key).c_str(), set->playingLimitation, (set->overrideMask >> 16) & 1,
                    (set->overrideMask >> 17) & 1, set->parentKey,
                    parent
                        ? Gear::format(" (max %u limitation %u)", parent->playingMax, parent->playingLimitation).c_str()
                        : "");
    }

    return 0;
}

// --scan-voice-slots: the sets of play mode 7 (one file per audio language; SLib's DAT_00DA7650 picks the slot, 0x5C2D80,
// and slot 0 is English's, SA-030). The engine plays slot 0. Which of them have no slot-0 wave: the parents the dialogue
// banks inherit their inserts from (DIAL_*_Mod, no files at all) and any line that exists in other languages only
int scanVoiceSlots(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    size_t modeSeven = 0, withEnglish = 0;
    std::set<u32> seen;
    std::vector<u32> without;

    for (const auto& archive : lib.archives())
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            const std::string& n = entry.name;
            if (n.size() < 4 || n.compare(n.size() - 4, 4, ".set") != 0 || !seen.insert(entry.key).second) continue;
            const auto set = system.set(entry.key);
            if (!set || set->playMode != 7) continue;
            modeSeven++;
            if (!set->files.empty() && set->files[0])
                withEnglish++;
            else
                without.push_back(entry.key);
        }
    std::printf("play mode 7: %zu sets, %zu with a slot-0 (English) wave, %zu without\n", modeSeven, withEnglish,
                without.size());
    for (u32 key : without) {
        const auto set = system.set(key);
        std::string slots;
        for (size_t i = 0; i < set->files.size(); i++)
            if (set->files[i]) slots += Gear::format(" %zu", i);
        std::printf("no English: %s, files in slots:%s\n", lib.nameOf(key).c_str(),
                    slots.empty() ? " none" : slots.c_str());
    }

    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < 2) {
        std::fprintf(
            stderr,
            "usage: zd_sound <Data dir> [--wog <state>] [world keys] [--list] [--render out.wav] "
            "[--seconds N] [--camera x,y,z[,yaw]] [--path x,y,z;...] [--wave key out.wav]\n"
            "       zd_sound <Data dir> --kit <kit|bank> [--items] [--item N] [--switch var=value]... "
            "[--global n=v]... [--iparam n=v]... [--every S] [--stop-at S] [--move vx,vy,vz] [--render out.wav] [--seconds N]\n");

        return 2;
    }

    const std::string dataDir = argv[1];
    std::string wog, renderPath, cameraArg, pathArg, waveKey, wavePath, sourceSet, sourceArg, inspectSet, inspectMix;
    bool list = false, listVars = false, scanEnvironment = false, scanFields = false, scanLocalizers = false,
         probeFields = false, scanBinds = false, probeSources = false, sourceOnly = false;
    bool source2d = false;
    bool scanPan = false, probePropagation = false, music = false, probeReverb = false, scanModes = false,
         scanLimits = false, scanVoiceSlots_ = false, selfTest = false, selfTestEchoOnly = false, scanAux = false,
         scanCensus_ = false, selfTestMix = false, selfTestMixerFlag = false, scanMixTagsFlag = false,
         selfTestMic = false, selfTestEvents = false, selfTestKeyed = false, selfTestFollowers = false,
         selfTestVoicesFlag = false;
    std::string rngFile, kitFile;
    std::vector<std::string> snapshots;
    i32 scanUser = -1;
    f32 seconds = 10, stopSourceAt = -1;
    ItemOptions item;
    std::vector<u32> worlds;

    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];
        auto value = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--wog")
            wog = value();
        else if (a == "--list")
            list = true;
        else if (a == "--kit")
            item.kit = value();
        else if (a == "--items")
            item.listItems = true;
        else if (a == "--item")
            item.item = std::atoi(value().c_str());
        else if (a == "--switch")
            item.switches.push_back(value());
        else if (a == "--global")
            item.globals.push_back(value());
        else if (a == "--iparam")
            item.iparams.push_back(value());
        else if (a == "--every")
            item.every = std::strtof(value().c_str(), nullptr);
        else if (a == "--stop-at")
            item.stopAt = std::strtof(value().c_str(), nullptr);
        else if (a == "--move")
            item.move = value();
        else if (a == "--pause-at")
            item.pauseAt = std::strtof(value().c_str(), nullptr);
        else if (a == "--resume-at")
            item.resumeAt = std::strtof(value().c_str(), nullptr);
        else if (a == "--reinit-at")
            item.reinitAt = std::strtof(value().c_str(), nullptr);
        else if (a == "--vars")
            listVars = true;
        else if (a == "--render")
            renderPath = value();
        else if (a == "--seconds")
            seconds = std::strtof(value().c_str(), nullptr);
        else if (a == "--camera")
            cameraArg = value();
        else if (a == "--path")
            pathArg = value();
        else if (a == "--wave") {
            waveKey = value();
            wavePath = value();
        } else if (a == "--source-set")
            sourceSet = value();
        else if (a == "--source-2d")
            source2d = true;
        else if (a == "--source")
            sourceArg = value();
        else if (a == "--stop-source-at")
            stopSourceAt = std::strtof(value().c_str(), nullptr);
        else if (a == "--inspect-set")
            inspectSet = value();
        else if (a == "--scan-pan")
            scanPan = true;
        else if (a == "--scan-modes")
            scanModes = true;
        else if (a == "--scan-limits")
            scanLimits = true;
        else if (a == "--scan-voice-slots")
            scanVoiceSlots_ = true;
        else if (a == "--scan-aux")
            scanAux = true;
        else if (a == "--scan-census")
            scanCensus_ = true;
        else if (a == "--selftest-chain")
            selfTest = true;
        else if (a == "--selftest-echo")
            selfTestEchoOnly = true;
        else if (a == "--selftest-mix-state")
            selfTestMix = true;
        else if (a == "--selftest-mic-angle")
            selfTestMic = true;
        else if (a == "--selftest-object-events")
            selfTestEvents = true;
        else if (a == "--selftest-keyed-probes")
            selfTestKeyed = true;
        else if (a == "--selftest-propagation-followers")
            selfTestFollowers = true;
        else if (a == "--selftest-mixer")
            selfTestMixerFlag = true;
        else if (a == "--selftest-voices")
            selfTestVoicesFlag = true;
        else if (a == "--scan-mix-tags")
            scanMixTagsFlag = true;
        else if (a == "--rng-check")
            rngFile = value();
        else if (a == "--kit-check")
            kitFile = value();
        else if (a == "--probe-propagation")
            probePropagation = true;
        else if (a == "--probe-reverb")
            probeReverb = true;
        else if (a == "--snapshot")
            snapshots.push_back(value());
        else if (a == "--inspect-mix")
            inspectMix = value();
        else if (a == "--scan-environment")
            scanEnvironment = true;
        else if (a == "--scan-fields")
            scanFields = true;
        else if (a == "--scan-localizers")
            scanLocalizers = true;
        else if (a == "--scan-user")
            scanUser = i32(std::strtol(value().c_str(), nullptr, 0));
        else if (a == "--probe-fields")
            probeFields = true;
        else if (a == "--scan-binds")
            scanBinds = true;
        else if (a == "--probe-sources")
            probeSources = true;
        else if (a == "--source-only")
            sourceOnly = true;
        else if (a == "--music")
            music = true;
        else {
            worlds.push_back(u32(std::strtoul(a.c_str(), nullptr, 16)));
        }
    }

    if (selfTest) return selfTestChain();
    if (selfTestEchoOnly) return selfTestEcho();
    if (!rngFile.empty()) return rngCheck(rngFile);
    if (!kitFile.empty()) return kitCheck(kitFile);
    LyN::BigFile::Library lib(dataDir);
    LyN::Sound::System system(lib, dataDir, /*background=*/false);
    std::printf("scene mix: %zu groups\n", system.sceneMix().groups.size());
    if (selfTestMix) return selfTestMixState(lib, system);
    if (selfTestMic) return selfTestMicAngle(lib, system);
    if (selfTestEvents) return selfTestObjectEvents(lib, system);
    if (selfTestKeyed) return selfTestKeyedProbes(lib, system);
    if (selfTestFollowers) return selfTestPropagationFollowers(system);
    if (selfTestMixerFlag) return selfTestMixer(lib, system);
    if (selfTestVoicesFlag) return selfTestVoices(lib, system);
    if (scanMixTagsFlag) return scanMixTags(lib, system);
    if (music) return listMusic(lib, system);
    if (scanModes) return scanPlayModes(lib, system);
    if (scanLimits) return scanPlayLimits(lib, system);
    if (scanVoiceSlots_) return scanVoiceSlots(lib, system);

    if (scanAux) return scanAuxSends(lib, system);
    if (scanCensus_) return scanCensus(lib, system);
    if (scanPan) {
        std::map<u32, u32> insertFlags, channelFlags;
        u32 panSets = 0, stereoSets = 0, printed = 0, randomPrinted = 0, monoPrinted = 0;
        for (const auto& archive : lib.archives())
            for (const LyN::BigFile::Entry& entry : archive->entries()) {
                if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".set") continue;
                auto set = system.set(entry.key);
                if (!set) continue;
                const LyN::Sound::Insert* pan = set->insert(LyN::Sound::Insert::kPan);
                if (!pan) continue;
                panSets++;
                insertFlags[pan->flags]++;
                for (u32 flags : pan->pan.channelFlags) channelFlags[flags]++;
                const bool stereo = std::any_of(set->files.begin(), set->files.end(), [&](u32 key) {
                    const auto* format = system.waveFormat(key);
                    return format && format->channels > 1;
                });

                if (stereo) {
                    stereoSets++;
                    if (printed < 12 && (pan->flags & 0x10000u)) {
                        std::printf("stereo dynamic %08X %s flags %08X\n", entry.key, entry.name.c_str(), pan->flags);
                        printed++;
                    }
                }

                if ((pan->flags & 0x100000u) && randomPrinted++ < 4)
                    std::printf("random spread %08X %s flags %08X\n", entry.key, entry.name.c_str(), pan->flags);
                if (!stereo && std::fabs(pan->pan.positions[0][0]) > 0.05f && monoPrinted++ < 4)
                    std::printf("mono fixed %08X %s position %.3f\n", entry.key, entry.name.c_str(),
                                pan->pan.positions[0][0]);
            }
        std::printf("pan sets %u, with stereo waves %u\n", panSets, stereoSets);
        for (auto [flags, count] : insertFlags) std::printf("insert flags %08X: %u\n", flags, count);
        for (auto [flags, count] : channelFlags) std::printf("channel flags %08X: %u\n", flags, count);

        return 0;
    }

    if (list) {
        for (const LyN::Sound::SceneMix::Group& g : system.sceneMix().groups) {
            if (!g.defined) continue;
            std::printf("  bus %2u %-24s -> %-10s %5d mB (chain %5d mB)\n", g.id, g.name.c_str(),
                        g.output >= 0x80000000u ? "device" : std::to_string(g.output).c_str(), g.level,
                        system.sceneMix().chainLevel(g.id));
        }
    }

    if (listVars) {
        for (const auto& v : system.switchVariables().variables) {
            std::printf("variable %2u %-22s %s:", v.id, v.name.c_str(), v.global ? "global   " : "per owner");
            for (size_t i = 0; i < v.values.size(); i++) std::printf(" %u %s,", v.values[i], v.valueNames[i].c_str());
            std::printf("\n");
        }
    }

    if (!item.kit.empty()) {
        item.renderPath = renderPath;
        item.seconds = seconds;
        return playItem(lib, system, item);
    }

    auto setKey = [&](const std::string& name) {
        char* end = nullptr;
        const u32 numeric = u32(std::strtoul(name.c_str(), &end, 16));
        return end && *end == 0 && lib.find(numeric) ? numeric : findByName(lib, name, ".set");
    };

    if (!inspectSet.empty()) {
        const u32 key = setKey(inspectSet);
        const auto set = key ? system.set(key) : nullptr;
        if (!set) {
            std::fprintf(stderr, "no set %s\n", inspectSet.c_str());
            return 2;
        }

        std::printf("set %08X %s, group %u, priority %u, max %u, limitation %u, category %08X\n", key,
                    lib.nameOf(key).c_str(), set->group, set->priority, set->playingMax, set->playingLimitation,
                    set->category);
        if (Gear::switchGet("ZD_INSPECT_SET_PLAY"))  // the play mode and loop region (an endless sequence, a chain...)
            std::printf("  play mode %u, mode flags %X, loop files %u..%u x %d, volume %d mB, %zu files\n",
                        unsigned(set->playMode), set->modeFlags, set->loopBegin, set->loopEnd, set->loopCount,
                        set->volume, set->files.size());
        for (size_t j = 0; j < set->files.size(); j++) {
            const u32 wave = set->files[j];
            if (const auto* format = system.waveFormat(wave))
                std::printf("  wave %08X %s: %.2f s, delay %.2f s, flags %u\n", wave, lib.nameOf(wave).c_str(),
                            format->sampleRate ? double(format->frames()) / format->sampleRate : 0.0,
                            j < set->fileDescs.size() ? set->fileDescs[j].delay : 0.0f,
                            j < set->fileDescs.size() ? set->fileDescs[j].flags : 0);
        }

        for (const LyN::Sound::Insert& in : set->inserts) {
            if (in.type == LyN::Sound::Insert::kPitch)
                std::printf("  pitch: ratio %.6f, random %.6f..%.6f\n", in.pitchRatio, in.pitchMin, in.pitchMax);
            if (in.isUser())
                std::printf("  user: source %u target %u flags %08X insertMask %08X curve %08X smooth %.3f\n",
                            in.userSource(), in.userTarget(), in.flags, in.insertFlag, in.curveKey, in.smooth);
            if (in.type == LyN::Sound::Insert::kPan) {
                std::printf("  pan: version %04X flags %08X spread %.3f/%.3f/%.3f/%.3f\n", in.version, in.flags,
                            in.pan.spread[0], in.pan.spread[1], in.pan.spread[2], in.pan.spread[3]);
                for (int side = 0; side < 2; side++) {
                    std::printf("    side %d positions", side);
                    for (f32 value : in.pan.positions[side]) std::printf(" %.3f", value);
                    std::printf(" bounds");
                    for (f32 value : in.pan.bounds[side]) std::printf(" %.3f", value);
                    std::printf("\n");
                }

                std::printf("    channels");
                for (u32 value : in.pan.channelFlags) std::printf(" %08X", value);
                std::printf("\n");
            }

            if (in.type == LyN::Sound::Insert::kVolume3d) {
                const LyN::Sound::Volume3d& v = in.volume3d;
                std::printf("  3D volume: flags %X box size %.3f\n", v.flags, v.boxSize);
                for (int axis = 0; axis < 3; axis++)
                    std::printf(
                        "    axis %d near/mid/far %.3f/%.3f/%.3f rolloff %.3f slope %.5f gain at mid %.5f curve %08X\n",
                        axis, v.range[axis][0], v.range[axis][1], v.range[axis][2], v.rolloff[axis], v.slope[axis],
                        v.gainMid[axis], v.curves[axis]);
            }

            if (in.type == LyN::Sound::Insert::kFilter)
                std::printf(
                    "  filter: version %u low %u Hz, words %u/%u/%u, curves %08X/%08X, flags %08X, occlusion floor %u Hz\n",
                    in.version, in.lowFrequencyCut, in.filterFrequencies[0], in.filterFrequencies[1],
                    in.filterFrequencies[2], in.curveKey, in.highCurveKey, in.insertFlag, in.occlusionFrequency);
        }

        for (size_t i = 0; i < set->auxSends.size(); i++) {
            const auto& send = set->auxSends[i];
            if (send.present)
                std::printf("  aux %zu: flags %08X, level %d mB, curve %08X\n", i, send.flags, send.level,
                            send.curveKey);
        }
    }

    if (!inspectMix.empty()) {
        const u32 key = findByName(lib, inspectMix, ".smx");
        const auto mix = key ? system.sceneMixResource(key) : nullptr;
        if (!mix) {
            std::fprintf(stderr, "no scene mix %s\n", inspectMix.c_str());
            return 2;
        }

        std::printf("mix %08X %s: priority %u, complete %d\n", key, lib.nameOf(key).c_str(), mix->priority,
                    mix->complete);
        for (const auto& group : mix->groups) {
            if (!group.defined) continue;
            std::printf("  bus %u: %d mB, flags %08X, inserts %zu\n", group.id, group.level, group.flags,
                        group.inserts.size());
            for (const auto& in : group.inserts) {
                std::printf("    insert %u v%u:", in.type, in.version);
                for (u32 word : in.data) std::printf(" %08X", word);
                std::printf("\n");
            }
        }

        for (size_t i = 0; i < mix->reverb.size(); i++) {
            const auto& p = mix->reverb[i];
            if (p.defined && p.type == 3)
                std::printf("  aux %zu: class 3, no effect (the aux voice is silent)\n", i);
            else if (p.defined && p.type == 0)
                std::printf("  aux %zu echo: level %d mB, delay %.3f s, feedback %.3f\n", i, p.echoLevel(),
                            p.echoDelay(), p.echoFeedback());
            else if (p.defined)
                std::printf("  aux %zu reverb: wet %d mB, reflection %u ms, late %u ms, "
                            "room %.0f Hz %.1f/%.1f dB, decay %.2f s, density %.1f, size %.1f\n",
                            i, p.wetLevel(), p.reflectionsDelay(), p.words[2] & 0xff, p.roomFilterFreq(),
                            p.roomFilterMain(), p.roomFilterHF(), p.decayTime(), p.density(), p.roomSize());
        }

        for (const auto& g : mix->groups) {
            if (!g.defined) continue;
            for (size_t i = 0; i < g.auxSends.size(); i++) {
                const auto& send = g.auxSends[i];
                if (send.present)
                    std::printf("  bus %u aux %zu: flags %08X, level %d mB, curve %08X\n", g.id, i, send.flags,
                                send.level, send.curveKey);
            }
        }
    }

    if (scanUser >= 0) {
        // Every set's user inserts (types 8..23) on that source: the target (1 volume, 2 pitch,
        // 3 / 4 the child filters, 5..8 the sends, 9 / 0x11 the high / low-pass frequencies) and
        // the curve's ends
        size_t count = 0;
        for (const auto& archive : lib.archives()) {
            for (const LyN::BigFile::Entry& e : archive->entries()) {
                if (e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".set") continue;
                auto set = system.set(e.key);
                if (!set) continue;
                for (const LyN::Sound::Insert& in : set->inserts) {
                    if (in.type < 8 || in.type >= 24 || in.userSource() != u32(scanUser)) continue;
                    count++;
                    const auto c = system.curve(in.curveKey);
                    std::printf("%08X %s: type %u target %u flags %08X insert flag %08X curve %08X", e.key,
                                e.name.c_str(), in.type, in.userTarget(), in.flags, in.insertFlag, in.curveKey);
                    if (c)
                        std::printf(" x %.3f..%.3f y %.3f..%.3f", c->minX, c->maxX, c->evaluate(c->minX),
                                    c->evaluate(c->maxX));
                    if (const LyN::Sound::Insert* f = set->insert(LyN::Sound::Insert::kFilter))
                        std::printf(", filter mode %u", f->version >= 4 ? f->filterFrequencies[0] : 0);
                    else
                        std::printf(", no filter");
                    std::printf("\n");
                }
            }
        }

        std::printf("%zu user inserts on source %d\n", count, scanUser);
        return 0;
    }

    if (scanEnvironment) {
        size_t filters = 0, fieldFilters = 0, sends = 0, mixSends = 0;
        size_t filterModes[4] = {}, lowCurves = 0, highCurves = 0;
        size_t volumes3d = 0, spherical = 0, perAxis = 0, busLowpasses = 0, overriding = 0;
        f32 nearest = 1e30f, farthest = 0;

        for (const auto& archive : lib.archives()) {
            for (const LyN::BigFile::Entry& e : archive->entries()) {
                if (e.name.size() >= 4 && e.name.substr(e.name.size() - 4) == ".smx") {
                    auto mix = system.sceneMixResource(e.key);
                    if (mix)
                        for (const auto& group : mix->groups) {
                            if (!group.defined) continue;
                            if (group.flags & 1) overriding++;
                            for (const auto& in : group.inserts)
                                if (in.type == 1) busLowpasses++;
                            for (const auto& send : group.auxSends)
                                if (send.present) {
                                    mixSends++;
                                    std::printf("mix send %08X %s: bus %u level %d mB flags %08X\n", e.key,
                                                e.name.c_str(), group.id, send.level, send.flags);
                                }
                        }
                }

                if (e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".set") continue;
                auto set = system.set(e.key);
                if (!set) continue;
                const LyN::Sound::Insert* filter = set->insert(LyN::Sound::Insert::kFilter);
                if (const LyN::Sound::Insert* v3 = set->insert(LyN::Sound::Insert::kVolume3d)) {
                    volumes3d++;
                    spherical += (v3->volume3d.flags & 1) != 0;
                    perAxis += (v3->volume3d.flags & 0xE) != 0;
                    for (int axis = 0; axis < 3; axis++) {
                        if (!(v3->volume3d.flags & 1) && !(v3->volume3d.flags & (2u << axis))) continue;
                        if ((v3->volume3d.flags & 1) && axis != 0) continue;
                        nearest = std::min(nearest, v3->volume3d.range[axis][0]);
                        farthest = std::max(farthest, v3->volume3d.range[axis][2]);
                    }
                }

                const bool hasSend = std::any_of(set->auxSends.begin(), set->auxSends.end(),
                                                 [](const auto& send) { return send.present; });
                if (filter) {
                    filters++;
                    if (filter->filterFrequencies[0] < 4) filterModes[filter->filterFrequencies[0]]++;
                    if (filter->curveKey) {
                        lowCurves++;
                        if (lowCurves <= 5)
                            std::printf("distance-filter example %08X %s: curve %08X, type %u\n", e.key, e.name.c_str(),
                                        filter->curveKey, filter->filterFrequencies[0]);
                    }

                    if (filter->highCurveKey) highCurves++;
                }

                if (filter && (filter->insertFlag & 0x80000000u)) fieldFilters++;
                if (hasSend) sends++;
                if (set->group == 30 && !set->loops()) std::printf("masking one-shot %08X %s\n", e.key, e.name.c_str());
                if ((filter && ((filter->insertFlag & 0x80000000u) || filter->lowFrequencyCut != 20000 ||
                                filter->filterFrequencies[2] != 50)) ||
                    hasSend)
                    std::printf("environment %08X %s: filter %u/%u Hz flags %08X, aux0 %d mB\n", e.key, e.name.c_str(),
                                filter ? filter->lowFrequencyCut : 20000, filter ? filter->filterFrequencies[2] : 50,
                                filter ? filter->insertFlag : 0,
                                set->auxSends[0].present ? set->auxSends[0].level : -10000);
            }
        }

        std::printf("environment totals: %zu filters, %zu field filters, %zu set sends, %zu mix sends\n", filters,
                    fieldFilters, sends, mixSends);
        std::printf("filter modes: %zu/%zu/%zu/%zu; curves low/high %zu/%zu\n", filterModes[0], filterModes[1],
                    filterModes[2], filterModes[3], lowCurves, highCurves);
        std::printf(
            "distance: %zu volume inserts (%zu spherical, %zu per-axis), near minimum %.2f m, far maximum %.2f m; "
            "%zu group low-passes, %zu overriding group definitions\n",
            volumes3d, spherical, perAxis, nearest, farthest, busLowpasses, overriding);

        return 0;
    }

    if (scanLocalizers) {
        // The kits' localizers (mu_LocalizerMode, 0x80B8B0): which kits are not placed at their object
        std::map<u32, std::set<u32>> kitsByMode;
        std::map<u32, std::map<u32, size_t>> zoneRanges;  // +0x40 by mode
        for (const auto& archive : lib.archives())
            for (const LyN::BigFile::Entry& e : archive->entries()) {
                if (e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".skm") continue;
                if (auto bytes = lib.read(e.key)) {
                    try {
                        const LyN::Sound::SoundKit k =
                            LyN::Sound::parseSoundKit(LyN::Resource::Resource(std::move(*bytes)));
                        if (k.mode() == LyN::Sound::SoundKit::kNone && !k.complete) continue;
                        kitsByMode[k.localizerMode].insert(e.key);
                        if (k.localizerMode == 1 && k.localizerZone != 0xFFFFFFFFu)
                            std::printf("kit %08X %s: mode 1 with the zone %u\n", e.key, e.name.c_str(),
                                        k.localizerZone);
                        if (k.localizerMode == 2 || k.localizerMode == 1)
                            zoneRanges[k.localizerMode][k.localizerRange]++;
                        if (k.localizerMode >= 3)
                            std::printf(
                                "kit %08X %s: localizer mode %u flag %u, %u localizers (%zu, %zu per channel), play mode %u\n",
                                e.key, e.name.c_str(), k.localizerMode, k.localizerFlag, k.localizerCount,
                                k.localizers.size(), k.channelLocalizers.size(), k.mode());
                    } catch (const std::exception& ex) {
                        std::fprintf(stderr, "kit %08X: %s\n", e.key, ex.what());
                    }
                }
            }
        for (const auto& [mode, keys] : kitsByMode) std::printf("localizer mode %u: %zu kits\n", mode, keys.size());
        for (const auto& [mode, ranges] : zoneRanges)
            for (const auto& [range, count] : ranges)
                std::printf("mode %u: +0x40 = %u in %zu kits\n", mode, range, count);

        return 0;
    }

    if (scanFields) {
        for (const auto& archive : lib.archives())
            for (const LyN::BigFile::Entry& e : archive->entries()) {
                if (e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".snf") continue;
                if (auto bytes = lib.read(e.key)) {
                    try {
                        const LyN::Sound::SoundField field =
                            LyN::Sound::parseSoundField(LyN::Resource::Resource(std::move(*bytes)));
                        std::printf("field %08X %s: flags %u, layer areas %zu/%zu\n", e.key, e.name.c_str(),
                                    field.flags, field.layers[0].areas.size(), field.layers[1].areas.size());

                        // the binds' shape classes (m_loadedBindType, 0x835C40); -1: a shared slot, no shape of its own
                        for (int l = 0; l < 2; l++) {
                            std::map<u32, u32> types;
                            for (const LyN::Sound::SoundField::Bind& b : field.layers[l].binds)
                                types[b.hasShape ? b.type : 0xFFFFu]++;
                            for (const auto& [type, count] : types)
                                std::printf("  layer %d: %u binds of shape type %d\n", l, count,
                                            type == 0xFFFFu ? -1 : int(type));
                        }
                    } catch (const std::exception& ex) {
                        std::fprintf(stderr, "field %08X: %s\n", e.key, ex.what());
                    }
                }
            }

        return 0;
    }

    if (!waveKey.empty()) {
        const u32 key = u32(std::strtoul(waveKey.c_str(), nullptr, 16));
        const LyN::Sound::WaveFormat* f = system.waveFormat(key);
        auto bytes = lib.read(key);

        if (!f || !bytes) {
            std::fprintf(stderr, "no wave %08X\n", key);
            return 1;
        }

        std::printf("%08X %s: format %u, %u ch, %u Hz, %u frames (%.2f s), LySE %#x, %zu cues\n", key,
                    lib.nameOf(key).c_str(), f->formatTag, f->channels, f->sampleRate, f->frames(),
                    f->sampleRate ? f->frames() / f64(f->sampleRate) : 0.0, f->lyseValue, f->cues.size());
        std::vector<i16> pcm(f->dataSize / 2);
        std::memcpy(pcm.data(), bytes->data() + f->dataOffset, pcm.size() * 2);
        writeWav(wavePath, pcm, f->channels, f->sampleRate);

        return 0;
    }

    if (!wog.empty()) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(wog.c_str(), &end, 16));
        if (!(end && *end == 0 && lib.find(key))) key = findByName(lib, wog, ".wog");
        if (!key) {
            std::fprintf(stderr, "no world group %s\n", wog.c_str());
            return 2;
        }

        auto found = LyN::World::worldsToLoad(lib, key);
        worlds.insert(worlds.end(), found.begin(), found.end());
    }

    // The world-render probe can use the same SLib globals as --kit. WeatherManager
    // writes 0x9B/0x9C (global parameters 5/6) each frame (DLL 0x102BB140).
    for (const std::string& a : item.globals) {
        u32 n = 0;
        f32 v = 0;
        if (!parsePair(a, n, v) || !system.setParam(0, LyN::Sound::System::kGlobalParamId + n, v)) {
            std::fprintf(stderr, "bad --global %s\n", a.c_str());
            return 2;
        }

        std::printf("global %u = %g\n", n, v);
    }

    LyN::K3D::Assets assets(lib);
    LyN::K3D::Scene scene = LyN::K3D::buildScene(assets, worlds);
    std::printf("%zu objects, %zu with sound components\n", scene.objectCount, scene.soundObjects.size());
    LyN::Sound::SoundWorld world(system, scene);
    world.setSourceOnly(sourceOnly);

    // Diagnostic snapshots use the same instance/fade path as sound-field room mixes.
    for (const std::string& entry : snapshots) {
        const auto comma = entry.find_last_of(',');
        const std::string name = entry.substr(0, comma);
        const f32 weight = comma == std::string::npos ? 1.0f : std::strtof(entry.c_str() + comma + 1, nullptr);
        const u32 key = findByName(lib, name, ".smx");

        if (!key) {
            std::fprintf(stderr, "no snapshot %s\n", name.c_str());
            return 2;
        }

        LyN::Sound::PlayParams params;
        params.volume = LyN::Sound::linearToMb(weight);
        system.play(key, u32(LyN::Sound::SlibType::SceneMix), params);
    }

    if (list) world.list();
    if (scanBinds) {
        world.scanBinds();
        return 0;
    }

    if (probeFields) {
        for (const Gear::Vec3& p : parsePath(pathArg)) {
            LyN::Sound::Listener probe;
            probe.position = p;
            world.update(1.0f / 60.0f, probe);
            std::printf("probe %.2f,%.2f,%.2f: %s\n", p.x, p.y, p.z, world.status().c_str());
            for (const auto& r : world.report()) {
                if (r.state == 0) continue;
                if (r.state == 1)
                    std::printf("  %s L%u state 1: %s\n", r.field.c_str(), r.layer, r.area.c_str());
                else
                    std::printf(
                        "  %s L%u state %d: bind %s, %s / %s, progression %.4f, open %.2f, volumes %d / %d mB\n",
                        r.field.c_str(), r.layer, r.state, r.bind.c_str(), r.side0.c_str(), r.side1.c_str(),
                        r.progression, r.open, r.volume0, r.volume1);
            }

            for (const std::string& line : world.candidates()) std::printf("  candidate %s\n", line.c_str());
            for (const std::string& line : world.activeSources()) std::printf("  source %s\n", line.c_str());
        }

        return 0;
    }

    if (renderPath.empty()) return 0;
    LyN::Sound::PropagationWorld propagationWorld(lib, scene, worlds);
    system.setPropagationInterfaces(&propagationWorld.physics(), &propagationWorld.navigation());

    LyN::Sound::Listener listener;
    listener.position = scene.focus;
    f32 yaw = 0;
    if (!cameraArg.empty()) {
        std::sscanf(cameraArg.c_str(), "%f,%f,%f,%f", &listener.position.x, &listener.position.y, &listener.position.z,
                    &yaw);
    }

    const std::vector<Gear::Vec3> path = parsePath(pathArg);
    const u32 rate = system.outputRate();
    const u32 block = rate / 60;  // one game frame
    const u32 blocks = u32(seconds * 60);
    std::vector<std::string> lastSources;
    std::vector<f32> mix(size_t(block) * 2);
    std::vector<i16> out;

    out.reserve(size_t(blocks) * block * 2);
    f64 sum2 = 0, peak = 0;
    LyN::Sound::System::InstanceId sourceId = 0;
    bool sourceCut = false;
    LyN::Sound::PlayParams sourceParams;

    if (!sourceSet.empty()) {
        const u32 key = setKey(sourceSet);
        sourceParams.positioned = !source2d;
        if ((!source2d && std::sscanf(sourceArg.c_str(), "%f,%f,%f", &sourceParams.position.x, &sourceParams.position.y,
                                      &sourceParams.position.z) != 3) ||
            !key) {
            std::fprintf(stderr, "--source-set requires a valid set and, unless --source-2d is used, --source x,y,z\n");
            return 2;
        }

        sourceId = system.play(key, u32(LyN::Sound::SlibType::Set), sourceParams);
        std::printf("source %08X %s at %.2f,%.2f,%.2f -> instance %u\n", key, lib.nameOf(key).c_str(),
                    sourceParams.position.x, sourceParams.position.y, sourceParams.position.z, sourceId);
    }

    for (u32 b = 0; b < blocks; b++) {
        if (sourceId && !sourceCut && stopSourceAt >= 0 && f32(b) / 60.0f >= stopSourceAt) {
            system.setVolume(sourceId, LyN::Sound::kSilence);  // isolate the room's decay from the source
            sourceCut = true;
        }

        if (path.size() >= 2) {
            const f32 t = f32(b) / f32(std::max(1u, blocks - 1)) * f32(path.size() - 1);
            const size_t i = std::min(size_t(t), path.size() - 2);
            const f32 u = t - f32(i);

            listener.position = path[i] + (path[i + 1] - path[i]) * u;
            const Gear::Vec3 d = path[i + 1] - path[i];
            if (Gear::length(d) > 1e-4f) yaw = std::atan2(d.y, d.x) * 180.0f / 3.14159265f;
        }

        const f32 yr = yaw * 3.14159265f / 180.0f;
        listener.forward = {std::cos(yr), std::sin(yr), 0};
        world.update(1.0f / 60.0f, listener);
        if (probeSources) {
            const auto now = world.activeSources();
            if (now != lastSources) {
                std::printf("t %.2f s  ambient sources %zu\n", (b + 1) / 60.0f, now.size());
                for (const std::string& s : now) std::printf("  ambient source %s\n", s.c_str());
                lastSources = now;
            }
        }

        system.render(mix.data(), block);
        for (f32 s : mix) {
            sum2 += f64(s) * s;
            peak = std::max(peak, f64(std::fabs(s)));
            out.push_back(i16(std::clamp(s, -1.0f, 1.0f) * 32767.0f));
        }

        const std::string st = world.status();
        if ((b + 1) % 15 == 0) {
            if (probeReverb) {
                const auto& p = system.reverbPreset();
                std::printf("  reverb: active %d wet %d reflection %u late %u decay %.4f\n", p.defined, p.wetLevel(),
                            p.reflectionsDelay(), p.words[2] & 255, p.decayTime());
                for (u32 bus : {2u, 16u, 30u, 35u}) {
                    const auto send = system.reverbSend(bus);
                    std::printf("  reverb bus %u: present %d flags %X level %d\n", bus, send.present, send.flags,
                                send.level);
                }
            }

            f64 rms = 0;
            for (f32 s : mix) rms += f64(s) * s;
            rms = std::sqrt(rms / mix.size());
            std::printf(
                "t %5.2f s  pos %7.2f %7.2f %6.2f  %2zu instances %2zu voices %zu streams  block rms %6.1f dB  %s\n",
                (b + 1) / 60.0, listener.position.x, listener.position.y, listener.position.z, system.instanceCount(),
                system.voiceCount(), system.streamCount(), rms > 0 ? 20 * std::log10(rms) : -999.0, st.c_str());
            if (sourceId)
                for (const auto& v : system.voices(sourceId)) {
                    std::printf("  source voice %s: level %d mB, bus %u", lib.nameOf(v.waveKey).c_str(), v.level,
                                v.bus);
                    if (probePropagation) std::printf(", low-pass %u Hz", v.lowpass);
                    std::printf("\n");
                }
        }
    }

    const f64 rms = std::sqrt(sum2 / std::max<size_t>(1, out.size()));
    std::printf("rendered %.1f s: rms %.1f dBFS, peak %.1f dBFS -> %s\n", seconds,
                rms > 0 ? 20 * std::log10(rms) : -999.0, peak > 0 ? 20 * std::log10(peak) : -999.0, renderPath.c_str());
    writeWav(renderPath, out, 2, rate);

    return 0;
}
