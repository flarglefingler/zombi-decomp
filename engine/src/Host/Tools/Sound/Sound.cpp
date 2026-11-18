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
    Host::Tools::ItemOptions item;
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

    if (selfTest) return Host::Tools::selfTestChain();
    if (selfTestEchoOnly) return Host::Tools::selfTestEcho();
    if (!rngFile.empty()) return Host::Tools::rngCheck(rngFile);
    if (!kitFile.empty()) return Host::Tools::kitCheck(kitFile);
    LyN::BigFile::Library lib(dataDir);
    LyN::Sound::System system(lib, dataDir, /*background=*/false);
    std::printf("scene mix: %zu groups\n", system.sceneMix().groups.size());
    if (selfTestMix) return Host::Tools::selfTestMixState(lib, system);
    if (selfTestMic) return Host::Tools::selfTestMicAngle(lib, system);
    if (selfTestEvents) return Host::Tools::selfTestObjectEvents(lib, system);
    if (selfTestKeyed) return Host::Tools::selfTestKeyedProbes(lib, system);
    if (selfTestFollowers) return Host::Tools::selfTestPropagationFollowers(system);
    if (selfTestMixerFlag) return selfTestMixer(lib, system);
    if (selfTestVoicesFlag) return selfTestVoices(lib, system);
    if (scanMixTagsFlag) return scanMixTags(lib, system);
    if (music) return Host::Tools::listMusic(lib, system);
    if (scanModes) return Host::Tools::scanPlayModes(lib, system);
    if (scanLimits) return Host::Tools::scanPlayLimits(lib, system);
    if (scanVoiceSlots_) return Host::Tools::scanVoiceSlots(lib, system);

    if (scanAux) return Host::Tools::scanAuxSends(lib, system);
    if (scanCensus_) return Host::Tools::scanCensus(lib, system);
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
        return Host::Tools::playItem(lib, system, item);
    }

    auto setKey = [&](const std::string& name) {
        char* end = nullptr;
        const u32 numeric = u32(std::strtoul(name.c_str(), &end, 16));
        return end && *end == 0 && lib.find(numeric) ? numeric : Host::Tools::findByName(lib, name, ".set");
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
        const u32 key = Host::Tools::findByName(lib, inspectMix, ".smx");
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
        Host::Tools::writeWav(wavePath, pcm, f->channels, f->sampleRate);

        return 0;
    }

    if (!wog.empty()) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(wog.c_str(), &end, 16));
        if (!(end && *end == 0 && lib.find(key))) key = Host::Tools::findByName(lib, wog, ".wog");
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
        if (!Host::Tools::parsePair(a, n, v) || !system.setParam(0, LyN::Sound::System::kGlobalParamId + n, v)) {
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
        const u32 key = Host::Tools::findByName(lib, name, ".smx");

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
        for (const Gear::Vec3& p : Host::Tools::parsePath(pathArg)) {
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

    const std::vector<Gear::Vec3> path = Host::Tools::parsePath(pathArg);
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
    Host::Tools::writeWav(renderPath, out, 2, rate);

    return 0;
}
