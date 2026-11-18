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

// The tool's main and the commands that print from one pass over the archives or the world: --scan-pan,
// --inspect-set, --inspect-mix, --scan-user, --scan-environment, --scan-localizers, --scan-fields, --wave (a decoded
// wave) and the world render (--render with its probes). The commands that live in their own files are declared in
// SoundCommon.h. Specified in docs/formats/sound.md (the verification tools at its end).
// Was: sound.cpp (the whole tool, before it was split by command).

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

namespace {

// ---- --scan-pan: pan insert flags (docs/formats/sound.md, Panning)

// A pan channel's coordinate follows the source's direction (the dynamic case of 0x5F2EA0; the tool prints these sets
// as "stereo dynamic")
constexpr u32 kPanFlagDynamicPosition = 0x10000u;

// 2D source: the two draws from the spread ranges (0x5F2980)
constexpr u32 kPanFlagRandomSpread = 0x100000u;

// How many example sets each category prints [I]: the tool's own limits
constexpr u32 kStereoDynamicExampleLimit = 12;
constexpr u32 kRandomSpreadExampleLimit = 4;
constexpr u32 kMonoFixedExampleLimit = 4;

// A mono set whose first fixed position is further than this from the centre is printed as "mono fixed" [I]
constexpr f32 kMonoFixedPositionThreshold = 0.05f;

// ---- --list: the scene mix groups

// A group's mu_OutputId at or above this is the device, not a parent group (Smx.h)
constexpr u32 kDeviceOutputMinimum = 0x80000000u;

// ---- --inspect-mix: the aux slot's effect class (Smx.h ReverbPreset::type)

constexpr u32 kAuxClassEcho = 0;  // type 0: the echo
constexpr u32 kAuxClassNoEffect = 3;  // class 3: no effect, the aux voice is silent (AuxBus.h)

// ---- --scan-user, --scan-environment: set inserts and scene mix group data

// The scene mix group insert type that moves a bus's low-pass (docs/formats/sound.md, group inserts)
constexpr u16 kGroupInsertLowPass = 1;

// A scene mix group's flags, bit 0: the level overrides (0x5DF0B0, Smx.h)
constexpr u32 kGroupFlagOverridesLevel = 1;

// The 3D volume insert's flags: bit 0 spherical, bits 1..3 a per-axis (box) falloff on that axis (Set.h Volume3d)
constexpr u32 kVolume3dSpherical = 1;
constexpr u32 kVolume3dPerAxisMask = 0xE;
constexpr u32 kVolume3dFirstAxisBit = 2u;

// The nearest distance starts here so that any shipped range is smaller [I]
constexpr f32 kNoNearestDistanceYet = 1e30f;

// The filter insert (type 24): the modes the tool counts (the first of the three words), and the examples it prints
constexpr u32 kFilterModeCount = 4;
constexpr size_t kDistanceFilterExampleLimit = 5;

// A filter insert flag, the top bit of mu_InsertFlag: it asks the sound-field callback for a cutoff (0x6DE130,
// docs/formats/sound.md, Field cutoff and propagation)
constexpr u32 kFilterFlagFieldCutoff = 0x80000000u;

// The filter's third word when the data holds the default [I]: with the default low-frequency cut it marks a filter
// with nothing to report
constexpr u32 kFilterDefaultThirdWord = 50;

// The sound category (set->group) whose one-shots the tool lists as "masking one-shot" [I]
constexpr u32 kMaskingSetGroup = 30;

// ---- --scan-localizers: mu_LocalizerMode values below the ones SoundKit names (SnkKit.h)

constexpr int kLocalizerModeStaticWithZone = 1;  // static at the object, with the zone's random offset (+0x3C)
constexpr int kLocalizerModeFollow = 2;  // following the object (+0x40 is the follow's bone argument)

// ---- --scan-fields: the sound field's two layers and the bind shape type of a shared slot

constexpr int kFieldLayerCount = 2;

// m_loadedBindType of a bind that has no shape of its own (a shared slot, printed as -1; 0x835C40)
constexpr u32 kSharedBindSlot = 0xFFFFu;

// ---- the world render

// One block is one game frame: 60 per second
constexpr u32 kBlocksPerSecond = 60;
constexpr f32 kBlockSeconds = 1.0f / 60.0f;

// The status line is printed every 15 blocks (a quarter of a second)
constexpr u32 kBlocksPerStatusLine = 15;

constexpr f32 kPi = 3.14159265f;
constexpr f32 kHalfTurnDegrees = 180.0f;

// The listener only turns to the walking direction when the segment is longer than this (metres) [I]
constexpr f32 kMinimumPathDirectionLength = 1e-4f;

// A float sample in -1..1 to a signed 16-bit sample
constexpr f32 kPcmFullScale = 32767.0f;

// What a level of silence prints as (dB)
constexpr f64 kSilenceDecibels = -999.0;

// The mix buses --probe-reverb prints the reverb send of [I]: the tool's own choice of buses
constexpr u32 kProbedReverbBuses[] = {2u, 16u, 30u, 35u};

// Everything the world render and the probes read from the command line
struct WorldRenderOptions {
    std::string renderPath;
    std::string cameraArg;
    std::string pathArg;
    std::string sourceSet;
    std::string sourceArg;
    bool source2d = false;
    bool sourceOnly = false;
    bool probeSources = false;
    bool probePropagation = false;
    bool probeReverb = false;
    f32 seconds = 10;
    f32 stopSourceAt = -1;
};

// A set named by its key in hexadecimal, or by its name (with or without its .set extension)
u32 resolveSetKey(const LyN::BigFile::Library& library, const std::string& name) {
    char* end = nullptr;
    const u32 numeric = u32(std::strtoul(name.c_str(), &end, 16));

    return end && *end == 0 && library.find(numeric) ? numeric : Host::Tools::findByName(library, name, ".set");
}

// --scan-pan: counts the shipped sets with a pan insert, their flags, and prints a few examples of each kind
int scanPan(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    std::map<u32, u32> insertFlags;
    std::map<u32, u32> channelFlags;
    u32 panSets = 0;
    u32 stereoSets = 0;
    u32 printed = 0;
    u32 randomPrinted = 0;
    u32 monoPrinted = 0;

    for (const auto& archive : library.archives())
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".set") continue;
            auto set = system.set(entry.key);
            if (!set) continue;
            const LyN::Sound::Insert* pan = set->insert(LyN::Sound::Insert::kPan);
            if (!pan) continue;
            panSets++;
            insertFlags[pan->flags]++;
            for (u32 flags : pan->pan.channelFlags) channelFlags[flags]++;
            const bool stereo = std::any_of(set->files.begin(), set->files.end(), [&](u32 waveKey) {
                const auto* format = system.waveFormat(waveKey);
                return format && format->channels > 1;
            });

            if (stereo) {
                stereoSets++;
                if (printed < kStereoDynamicExampleLimit && (pan->flags & kPanFlagDynamicPosition)) {
                    std::printf("stereo dynamic %08X %s flags %08X\n", entry.key, entry.name.c_str(), pan->flags);
                    printed++;
                }
            }

            if ((pan->flags & kPanFlagRandomSpread) && randomPrinted++ < kRandomSpreadExampleLimit)
                std::printf("random spread %08X %s flags %08X\n", entry.key, entry.name.c_str(), pan->flags);
            if (!stereo && std::fabs(pan->pan.positions[0][0]) > kMonoFixedPositionThreshold &&
                monoPrinted++ < kMonoFixedExampleLimit)
                std::printf("mono fixed %08X %s position %.3f\n", entry.key, entry.name.c_str(),
                            pan->pan.positions[0][0]);
        }
    std::printf("pan sets %u, with stereo waves %u\n", panSets, stereoSets);
    for (auto [flags, count] : insertFlags) std::printf("insert flags %08X: %u\n", flags, count);
    for (auto [flags, count] : channelFlags) std::printf("channel flags %08X: %u\n", flags, count);

    return 0;
}

// --inspect-set: a set's group, limits, waves, inserts and aux sends. False when the key names no set.
bool inspectSet(const LyN::BigFile::Library& library, LyN::Sound::System& system, u32 key, const std::string& setArg) {
    const auto set = key ? system.set(key) : nullptr;
    if (!set) {
        std::fprintf(stderr, "no set %s\n", setArg.c_str());
        return false;
    }

    std::printf("set %08X %s, group %u, priority %u, max %u, limitation %u, category %08X\n", key,
                library.nameOf(key).c_str(), set->group, set->priority, set->playingMax, set->playingLimitation,
                set->category);
    if (Gear::switchGet("ZD_INSPECT_SET_PLAY"))  // the play mode and loop region (an endless sequence, a chain...)
        std::printf("  play mode %u, mode flags %X, loop files %u..%u x %d, volume %d mB, %zu files\n",
                    unsigned(set->playMode), set->modeFlags, set->loopBegin, set->loopEnd, set->loopCount, set->volume,
                    set->files.size());
    for (size_t j = 0; j < set->files.size(); j++) {
        const u32 wave = set->files[j];
        if (const auto* format = system.waveFormat(wave))
            std::printf("  wave %08X %s: %.2f s, delay %.2f s, flags %u\n", wave, library.nameOf(wave).c_str(),
                        format->sampleRate ? double(format->frames()) / format->sampleRate : 0.0,
                        j < set->fileDescs.size() ? set->fileDescs[j].delay : 0.0f,
                        j < set->fileDescs.size() ? set->fileDescs[j].flags : 0);
    }

    for (const LyN::Sound::Insert& insert : set->inserts) {
        if (insert.type == LyN::Sound::Insert::kPitch)
            std::printf("  pitch: ratio %.6f, random %.6f..%.6f\n", insert.pitchRatio, insert.pitchMin,
                        insert.pitchMax);
        if (insert.isUser())
            std::printf("  user: source %u target %u flags %08X insertMask %08X curve %08X smooth %.3f\n",
                        insert.userSource(), insert.userTarget(), insert.flags, insert.insertFlag, insert.curveKey,
                        insert.smooth);
        if (insert.type == LyN::Sound::Insert::kPan) {
            std::printf("  pan: version %04X flags %08X spread %.3f/%.3f/%.3f/%.3f\n", insert.version, insert.flags,
                        insert.pan.spread[0], insert.pan.spread[1], insert.pan.spread[2], insert.pan.spread[3]);
            for (int side = 0; side < 2; side++) {
                std::printf("    side %d positions", side);
                for (f32 value : insert.pan.positions[side]) std::printf(" %.3f", value);
                std::printf(" bounds");
                for (f32 value : insert.pan.bounds[side]) std::printf(" %.3f", value);
                std::printf("\n");
            }

            std::printf("    channels");
            for (u32 value : insert.pan.channelFlags) std::printf(" %08X", value);
            std::printf("\n");
        }

        if (insert.type == LyN::Sound::Insert::kVolume3d) {
            const LyN::Sound::Volume3d& volume = insert.volume3d;
            std::printf("  3D volume: flags %X box size %.3f\n", volume.flags, volume.boxSize);
            for (int axis = 0; axis < 3; axis++)
                std::printf("    axis %d near/mid/far %.3f/%.3f/%.3f rolloff %.3f slope %.5f gain at mid %.5f curve "
                            "%08X\n",
                            axis, volume.range[axis][0], volume.range[axis][1], volume.range[axis][2],
                            volume.rolloff[axis], volume.slope[axis], volume.gainMid[axis], volume.curves[axis]);
        }

        if (insert.type == LyN::Sound::Insert::kFilter)
            std::printf("  filter: version %u low %u Hz, words %u/%u/%u, curves %08X/%08X, flags %08X, occlusion "
                        "floor %u Hz\n",
                        insert.version, insert.lowFrequencyCut, insert.filterFrequencies[0],
                        insert.filterFrequencies[1], insert.filterFrequencies[2], insert.curveKey, insert.highCurveKey,
                        insert.insertFlag, insert.occlusionFrequency);
    }

    for (size_t i = 0; i < set->auxSends.size(); i++) {
        const auto& send = set->auxSends[i];
        if (send.present)
            std::printf("  aux %zu: flags %08X, level %d mB, curve %08X\n", i, send.flags, send.level, send.curveKey);
    }

    return true;
}

// --inspect-mix: a scene mix's groups with their inserts, its aux slots' presets and the groups' aux sends. False when
// no scene mix has the name.
bool inspectMix(const LyN::BigFile::Library& library, LyN::Sound::System& system, const std::string& mixArg) {
    const u32 key = Host::Tools::findByName(library, mixArg, ".smx");
    const auto mix = key ? system.sceneMixResource(key) : nullptr;
    if (!mix) {
        std::fprintf(stderr, "no scene mix %s\n", mixArg.c_str());
        return false;
    }

    std::printf("mix %08X %s: priority %u, complete %d\n", key, library.nameOf(key).c_str(), mix->priority,
                mix->complete);
    for (const auto& group : mix->groups) {
        if (!group.defined) continue;
        std::printf("  bus %u: %d mB, flags %08X, inserts %zu\n", group.id, group.level, group.flags,
                    group.inserts.size());
        for (const auto& insert : group.inserts) {
            std::printf("    insert %u v%u:", insert.type, insert.version);
            for (u32 word : insert.data) std::printf(" %08X", word);
            std::printf("\n");
        }
    }

    for (size_t i = 0; i < mix->reverb.size(); i++) {
        const auto& preset = mix->reverb[i];
        if (preset.defined && preset.type == kAuxClassNoEffect)
            std::printf("  aux %zu: class 3, no effect (the aux voice is silent)\n", i);
        else if (preset.defined && preset.type == kAuxClassEcho)
            std::printf("  aux %zu echo: level %d mB, delay %.3f s, feedback %.3f\n", i, preset.echoLevel(),
                        preset.echoDelay(), preset.echoFeedback());
        else if (preset.defined)
            std::printf("  aux %zu reverb: wet %d mB, reflection %u ms, late %u ms, "
                        "room %.0f Hz %.1f/%.1f dB, decay %.2f s, density %.1f, size %.1f\n",
                        i, preset.wetLevel(), preset.reflectionsDelay(), preset.words[2] & 0xff,
                        preset.roomFilterFreq(), preset.roomFilterMain(), preset.roomFilterHF(), preset.decayTime(),
                        preset.density(), preset.roomSize());
    }

    for (const auto& group : mix->groups) {
        if (!group.defined) continue;
        for (size_t i = 0; i < group.auxSends.size(); i++) {
            const auto& send = group.auxSends[i];
            if (send.present)
                std::printf("  bus %u aux %zu: flags %08X, level %d mB, curve %08X\n", group.id, i, send.flags,
                            send.level, send.curveKey);
        }
    }

    return true;
}

// --scan-user N: every set's user inserts that read source N, with their target and the curve's ends
int scanUserInserts(const LyN::BigFile::Library& library, LyN::Sound::System& system, i32 source) {
    // Every set's user inserts (types 8..23) on that source: the target (1 volume, 2 pitch,
    // 3 / 4 the child filters, 5..8 the sends, 9 / 0x11 the high / low-pass frequencies) and
    // the curve's ends
    size_t count = 0;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".set") continue;
            auto set = system.set(entry.key);
            if (!set) continue;
            for (const LyN::Sound::Insert& insert : set->inserts) {
                if (insert.type < LyN::Sound::Insert::kFirstUserType ||
                    insert.type >= LyN::Sound::Insert::kEndUserType || insert.userSource() != u32(source))
                    continue;
                count++;
                const auto curve = system.curve(insert.curveKey);
                std::printf("%08X %s: type %u target %u flags %08X insert flag %08X curve %08X", entry.key,
                            entry.name.c_str(), insert.type, insert.userTarget(), insert.flags, insert.insertFlag,
                            insert.curveKey);
                if (curve)
                    std::printf(" x %.3f..%.3f y %.3f..%.3f", curve->minX, curve->maxX, curve->evaluate(curve->minX),
                                curve->evaluate(curve->maxX));
                if (const LyN::Sound::Insert* filter = set->insert(LyN::Sound::Insert::kFilter))
                    std::printf(", filter mode %u", filter->version >= 4 ? filter->filterFrequencies[0] : 0);
                else
                    std::printf(", no filter");
                std::printf("\n");
            }
        }
    }

    std::printf("%zu user inserts on source %d\n", count, source);

    return 0;
}

// --scan-environment: the shipped filter, send and distance data, with a few examples, for trace checks
int scanEnvironment(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    size_t filters = 0;
    size_t fieldFilters = 0;
    size_t sends = 0;
    size_t mixSends = 0;
    size_t filterModes[kFilterModeCount] = {};
    size_t lowCurves = 0;
    size_t highCurves = 0;
    size_t volumes3d = 0;
    size_t spherical = 0;
    size_t perAxis = 0;
    size_t busLowpasses = 0;
    size_t overriding = 0;
    f32 nearest = kNoNearestDistanceYet;
    f32 farthest = 0;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() >= 4 && entry.name.substr(entry.name.size() - 4) == ".smx") {
                auto mix = system.sceneMixResource(entry.key);
                if (mix)
                    for (const auto& group : mix->groups) {
                        if (!group.defined) continue;
                        if (group.flags & kGroupFlagOverridesLevel) overriding++;
                        for (const auto& insert : group.inserts)
                            if (insert.type == kGroupInsertLowPass) busLowpasses++;
                        for (const auto& send : group.auxSends)
                            if (send.present) {
                                mixSends++;
                                std::printf("mix send %08X %s: bus %u level %d mB flags %08X\n", entry.key,
                                            entry.name.c_str(), group.id, send.level, send.flags);
                            }
                    }
            }

            if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".set") continue;
            auto set = system.set(entry.key);
            if (!set) continue;
            const LyN::Sound::Insert* filter = set->insert(LyN::Sound::Insert::kFilter);
            if (const LyN::Sound::Insert* volume3dInsert = set->insert(LyN::Sound::Insert::kVolume3d)) {
                const LyN::Sound::Volume3d& volume3d = volume3dInsert->volume3d;
                volumes3d++;
                spherical += (volume3d.flags & kVolume3dSpherical) != 0;
                perAxis += (volume3d.flags & kVolume3dPerAxisMask) != 0;
                for (int axis = 0; axis < 3; axis++) {
                    if (!(volume3d.flags & kVolume3dSpherical) && !(volume3d.flags & (kVolume3dFirstAxisBit << axis)))
                        continue;
                    if ((volume3d.flags & kVolume3dSpherical) && axis != 0) continue;
                    nearest = std::min(nearest, volume3d.range[axis][0]);
                    farthest = std::max(farthest, volume3d.range[axis][2]);
                }
            }

            const bool hasSend =
                std::any_of(set->auxSends.begin(), set->auxSends.end(), [](const auto& send) { return send.present; });
            if (filter) {
                filters++;
                if (filter->filterFrequencies[0] < kFilterModeCount) filterModes[filter->filterFrequencies[0]]++;
                if (filter->curveKey) {
                    lowCurves++;
                    if (lowCurves <= kDistanceFilterExampleLimit)
                        std::printf("distance-filter example %08X %s: curve %08X, type %u\n", entry.key,
                                    entry.name.c_str(), filter->curveKey, filter->filterFrequencies[0]);
                }

                if (filter->highCurveKey) highCurves++;
            }

            if (filter && (filter->insertFlag & kFilterFlagFieldCutoff)) fieldFilters++;
            if (hasSend) sends++;
            if (set->group == kMaskingSetGroup && !set->loops())
                std::printf("masking one-shot %08X %s\n", entry.key, entry.name.c_str());
            if ((filter && ((filter->insertFlag & kFilterFlagFieldCutoff) ||
                            filter->lowFrequencyCut != LyN::Sound::Insert::kDefaultLowFrequencyCut ||
                            filter->filterFrequencies[2] != kFilterDefaultThirdWord)) ||
                hasSend)
                std::printf(
                    "environment %08X %s: filter %u/%u Hz flags %08X, aux0 %d mB\n", entry.key, entry.name.c_str(),
                    filter ? filter->lowFrequencyCut : LyN::Sound::Insert::kDefaultLowFrequencyCut,
                    filter ? filter->filterFrequencies[2] : kFilterDefaultThirdWord, filter ? filter->insertFlag : 0,
                    set->auxSends[0].present ? set->auxSends[0].level : LyN::Sound::kSilence);
        }
    }

    std::printf("environment totals: %zu filters, %zu field filters, %zu set sends, %zu mix sends\n", filters,
                fieldFilters, sends, mixSends);
    std::printf("filter modes: %zu/%zu/%zu/%zu; curves low/high %zu/%zu\n", filterModes[0], filterModes[1],
                filterModes[2], filterModes[3], lowCurves, highCurves);
    std::printf("distance: %zu volume inserts (%zu spherical, %zu per-axis), near minimum %.2f m, far maximum %.2f m; "
                "%zu group low-passes, %zu overriding group definitions\n",
                volumes3d, spherical, perAxis, nearest, farthest, busLowpasses, overriding);

    return 0;
}

// --scan-localizers: the kits whose sound is not placed at its object
int scanLocalizers(const LyN::BigFile::Library& library) {
    // The kits' localizers (mu_LocalizerMode, 0x80B8B0): which kits are not placed at their object
    std::map<u32, std::set<u32>> kitsByMode;
    std::map<u32, std::map<u32, size_t>> zoneRanges;  // +0x40 by mode

    for (const auto& archive : library.archives())
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".skm") continue;
            if (auto bytes = library.read(entry.key)) {
                try {
                    const LyN::Sound::SoundKit kit =
                        LyN::Sound::parseSoundKit(LyN::Resource::Resource(std::move(*bytes)));
                    if (kit.mode() == LyN::Sound::SoundKit::kNone && !kit.complete) continue;
                    kitsByMode[kit.localizerMode].insert(entry.key);
                    if (kit.localizerMode == kLocalizerModeStaticWithZone &&
                        kit.localizerZone != LyN::Sound::SoundKit::kLocalizerZoneNone)
                        std::printf("kit %08X %s: mode 1 with the zone %u\n", entry.key, entry.name.c_str(),
                                    kit.localizerZone);
                    if (kit.localizerMode == kLocalizerModeFollow || kit.localizerMode == kLocalizerModeStaticWithZone)
                        zoneRanges[kit.localizerMode][kit.localizerRange]++;
                    if (kit.localizerMode >= LyN::Sound::SoundKit::kLocalizerWeightedCentre)
                        std::printf("kit %08X %s: localizer mode %u flag %u, %u localizers (%zu, %zu per channel), "
                                    "play mode %u\n",
                                    entry.key, entry.name.c_str(), kit.localizerMode, kit.localizerFlag,
                                    kit.localizerCount, kit.localizers.size(), kit.channelLocalizers.size(),
                                    kit.mode());
                } catch (const std::exception& error) {
                    std::fprintf(stderr, "kit %08X: %s\n", entry.key, error.what());
                }
            }
        }

    for (const auto& [mode, keys] : kitsByMode) std::printf("localizer mode %u: %zu kits\n", mode, keys.size());
    for (const auto& [mode, ranges] : zoneRanges)
        for (const auto& [range, count] : ranges) std::printf("mode %u: +0x40 = %u in %zu kits\n", mode, range, count);

    return 0;
}

// --scan-fields: the shipped sound fields with their flags, areas and the bind shape classes of each layer
int scanFields(const LyN::BigFile::Library& library) {
    for (const auto& archive : library.archives())
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < 4 || entry.name.substr(entry.name.size() - 4) != ".snf") continue;
            if (auto bytes = library.read(entry.key)) {
                try {
                    const LyN::Sound::SoundField field =
                        LyN::Sound::parseSoundField(LyN::Resource::Resource(std::move(*bytes)));
                    std::printf("field %08X %s: flags %u, layer areas %zu/%zu\n", entry.key, entry.name.c_str(),
                                field.flags, field.layers[0].areas.size(), field.layers[1].areas.size());

                    // the binds' shape classes (m_loadedBindType, 0x835C40); -1: a shared slot, no shape of its own
                    for (int layer = 0; layer < kFieldLayerCount; layer++) {
                        std::map<u32, u32> types;
                        for (const LyN::Sound::SoundField::Bind& bind : field.layers[layer].binds)
                            types[bind.hasShape ? bind.type : kSharedBindSlot]++;
                        for (const auto& [type, count] : types)
                            std::printf("  layer %d: %u binds of shape type %d\n", layer, count,
                                        type == kSharedBindSlot ? -1 : int(type));
                    }
                } catch (const std::exception& error) {
                    std::fprintf(stderr, "field %08X: %s\n", entry.key, error.what());
                }
            }
        }

    return 0;
}

// --wave <key hex> out.wav: decodes one .son to a plain WAV. Returns 1 when the key names no wave.
int decodeWave(const LyN::BigFile::Library& library, LyN::Sound::System& system, const std::string& waveKeyArg,
               const std::string& wavePath) {
    const u32 key = u32(std::strtoul(waveKeyArg.c_str(), nullptr, 16));
    const LyN::Sound::WaveFormat* format = system.waveFormat(key);
    auto bytes = library.read(key);

    if (!format || !bytes) {
        std::fprintf(stderr, "no wave %08X\n", key);
        return 1;
    }

    std::printf("%08X %s: format %u, %u ch, %u Hz, %u frames (%.2f s), LySE %#x, %zu cues\n", key,
                library.nameOf(key).c_str(), format->formatTag, format->channels, format->sampleRate, format->frames(),
                format->sampleRate ? format->frames() / f64(format->sampleRate) : 0.0, format->lyseValue,
                format->cues.size());
    std::vector<i16> pcm(format->dataSize / 2);
    std::memcpy(pcm.data(), bytes->data() + format->dataOffset, pcm.size() * 2);
    Host::Tools::writeWav(wavePath, pcm, format->channels, format->sampleRate);

    return 0;
}

// --probe-fields --path x,y,z;...: the sound field areas, layer states, candidates and active sources at each point
void probeFieldsAlongPath(LyN::Sound::SoundWorld& world, const std::string& pathArg) {
    for (const Gear::Vec3& point : Host::Tools::parsePath(pathArg)) {
        LyN::Sound::Listener probe;
        probe.position = point;
        world.update(kBlockSeconds, probe);
        std::printf("probe %.2f,%.2f,%.2f: %s\n", point.x, point.y, point.z, world.status().c_str());
        for (const auto& layer : world.report()) {
            if (layer.state == 0) continue;
            if (layer.state == 1)
                std::printf("  %s L%u state 1: %s\n", layer.field.c_str(), layer.layer, layer.area.c_str());
            else
                std::printf("  %s L%u state %d: bind %s, %s / %s, progression %.4f, open %.2f, volumes %d / %d mB\n",
                            layer.field.c_str(), layer.layer, layer.state, layer.bind.c_str(), layer.side0.c_str(),
                            layer.side1.c_str(), layer.progression, layer.open, layer.volume0, layer.volume1);
        }

        for (const std::string& line : world.candidates()) std::printf("  candidate %s\n", line.c_str());
        for (const std::string& line : world.activeSources()) std::printf("  source %s\n", line.c_str());
    }
}

// --render out.wav: walks the listener through the world for --seconds, a block per game frame, prints a status line
// every quarter second and writes the mix to the WAV
int renderWorld(const LyN::BigFile::Library& library, LyN::Sound::System& system, const LyN::K3D::Scene& scene,
                const std::vector<u32>& worlds, LyN::Sound::SoundWorld& world, const WorldRenderOptions& options) {
    LyN::Sound::PropagationWorld propagationWorld(library, scene, worlds);
    system.setPropagationInterfaces(&propagationWorld.physics(), &propagationWorld.navigation());

    LyN::Sound::Listener listener;
    listener.position = scene.focus;
    f32 yaw = 0;
    if (!options.cameraArg.empty()) {
        std::sscanf(options.cameraArg.c_str(), "%f,%f,%f,%f", &listener.position.x, &listener.position.y,
                    &listener.position.z, &yaw);
    }

    const std::vector<Gear::Vec3> path = Host::Tools::parsePath(options.pathArg);
    const u32 rate = system.outputRate();
    const u32 blockFrames = rate / kBlocksPerSecond;  // one game frame
    const u32 blockCount = u32(options.seconds * kBlocksPerSecond);
    std::vector<std::string> lastSources;
    std::vector<f32> mixBuffer(size_t(blockFrames) * 2);
    std::vector<i16> pcmOut;

    pcmOut.reserve(size_t(blockCount) * blockFrames * 2);
    f64 sumOfSquares = 0;
    f64 peak = 0;
    LyN::Sound::System::InstanceId sourceId = 0;
    bool sourceCut = false;
    LyN::Sound::PlayParams sourceParams;

    if (!options.sourceSet.empty()) {
        const u32 key = resolveSetKey(library, options.sourceSet);
        sourceParams.positioned = !options.source2d;
        if ((!options.source2d && std::sscanf(options.sourceArg.c_str(), "%f,%f,%f", &sourceParams.position.x,
                                              &sourceParams.position.y, &sourceParams.position.z) != 3) ||
            !key) {
            std::fprintf(stderr, "--source-set requires a valid set and, unless --source-2d is used, --source x,y,z\n");
            return 2;
        }

        sourceId = system.play(key, u32(LyN::Sound::SlibType::Set), sourceParams);
        std::printf("source %08X %s at %.2f,%.2f,%.2f -> instance %u\n", key, library.nameOf(key).c_str(),
                    sourceParams.position.x, sourceParams.position.y, sourceParams.position.z, sourceId);
    }

    for (u32 blockIndex = 0; blockIndex < blockCount; blockIndex++) {
        if (sourceId && !sourceCut && options.stopSourceAt >= 0 &&
            f32(blockIndex) / f32(kBlocksPerSecond) >= options.stopSourceAt) {
            system.setVolume(sourceId, LyN::Sound::kSilence);  // isolate the room's decay from the source
            sourceCut = true;
        }

        if (path.size() >= 2) {
            const f32 pathPosition = f32(blockIndex) / f32(std::max(1u, blockCount - 1)) * f32(path.size() - 1);
            const size_t segment = std::min(size_t(pathPosition), path.size() - 2);
            const f32 fraction = pathPosition - f32(segment);

            listener.position = path[segment] + (path[segment + 1] - path[segment]) * fraction;
            const Gear::Vec3 direction = path[segment + 1] - path[segment];
            if (Gear::length(direction) > kMinimumPathDirectionLength)
                yaw = std::atan2(direction.y, direction.x) * kHalfTurnDegrees / kPi;
        }

        const f32 yawRadians = yaw * kPi / kHalfTurnDegrees;
        listener.forward = {std::cos(yawRadians), std::sin(yawRadians), 0};
        world.update(kBlockSeconds, listener);
        if (options.probeSources) {
            const auto now = world.activeSources();
            if (now != lastSources) {
                std::printf("t %.2f s  ambient sources %zu\n", (blockIndex + 1) / f32(kBlocksPerSecond), now.size());
                for (const std::string& source : now) std::printf("  ambient source %s\n", source.c_str());
                lastSources = now;
            }
        }

        system.render(mixBuffer.data(), blockFrames);
        for (f32 sample : mixBuffer) {
            sumOfSquares += f64(sample) * sample;
            peak = std::max(peak, f64(std::fabs(sample)));
            pcmOut.push_back(i16(std::clamp(sample, -1.0f, 1.0f) * kPcmFullScale));
        }

        const std::string status = world.status();
        if ((blockIndex + 1) % kBlocksPerStatusLine == 0) {
            if (options.probeReverb) {
                const auto& preset = system.reverbPreset();
                std::printf("  reverb: active %d wet %d reflection %u late %u decay %.4f\n", preset.defined,
                            preset.wetLevel(), preset.reflectionsDelay(), preset.words[2] & 255, preset.decayTime());
                for (u32 bus : kProbedReverbBuses) {
                    const auto send = system.reverbSend(bus);
                    std::printf("  reverb bus %u: present %d flags %X level %d\n", bus, send.present, send.flags,
                                send.level);
                }
            }

            f64 rms = 0;
            for (f32 sample : mixBuffer) rms += f64(sample) * sample;
            rms = std::sqrt(rms / mixBuffer.size());
            std::printf(
                "t %5.2f s  pos %7.2f %7.2f %6.2f  %2zu instances %2zu voices %zu streams  block rms %6.1f dB  %s\n",
                (blockIndex + 1) / f64(kBlocksPerSecond), listener.position.x, listener.position.y, listener.position.z,
                system.instanceCount(), system.voiceCount(), system.streamCount(),
                rms > 0 ? 20 * std::log10(rms) : kSilenceDecibels, status.c_str());
            if (sourceId)
                for (const auto& voice : system.voices(sourceId)) {
                    std::printf("  source voice %s: level %d mB, bus %u", library.nameOf(voice.waveKey).c_str(),
                                voice.level, voice.bus);
                    if (options.probePropagation) std::printf(", low-pass %u Hz", voice.lowpass);
                    std::printf("\n");
                }
        }
    }

    const f64 rms = std::sqrt(sumOfSquares / std::max<size_t>(1, pcmOut.size()));
    std::printf("rendered %.1f s: rms %.1f dBFS, peak %.1f dBFS -> %s\n", options.seconds,
                rms > 0 ? 20 * std::log10(rms) : kSilenceDecibels, peak > 0 ? 20 * std::log10(peak) : kSilenceDecibels,
                options.renderPath.c_str());
    Host::Tools::writeWav(options.renderPath, pcmOut, 2, rate);

    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < 2) {
        std::fprintf(stderr, "usage: zd_sound <Data dir> [--wog <state>] [world keys] [--list] [--render out.wav] "
                             "[--seconds N] [--camera x,y,z[,yaw]] [--path x,y,z;...] [--wave key out.wav]\n"
                             "       zd_sound <Data dir> --kit <kit|bank> [--items] [--item N] [--switch var=value]... "
                             "[--global n=v]... [--iparam n=v]... [--every S] [--stop-at S] [--move vx,vy,vz] "
                             "[--render out.wav] [--seconds N]\n");

        return 2;
    }

    const std::string dataDir = argv[1];
    std::string worldGroupArg;
    std::string waveKeyArg;
    std::string wavePath;
    std::string inspectSetArg;
    std::string inspectMixArg;
    bool list = false;
    bool listVars = false;
    bool scanEnvironmentFlag = false;
    bool scanFieldsFlag = false;
    bool scanLocalizersFlag = false;
    bool probeFields = false;
    bool scanBinds = false;
    bool scanPanFlag = false;
    bool music = false;
    bool scanModes = false;
    bool scanLimits = false;
    bool scanVoiceSlotsFlag = false;
    bool selfTestChainFlag = false;
    bool selfTestEchoFlag = false;
    bool scanAux = false;
    bool scanCensusFlag = false;
    bool selfTestMixStateFlag = false;
    bool selfTestMixerFlag = false;
    bool scanMixTagsFlag = false;
    bool selfTestMicAngleFlag = false;
    bool selfTestObjectEventsFlag = false;
    bool selfTestKeyedProbesFlag = false;
    bool selfTestFollowersFlag = false;
    bool selfTestVoicesFlag = false;
    std::string rngFile;
    std::string kitFile;
    std::vector<std::string> snapshotArgs;
    i32 scanUser = -1;
    WorldRenderOptions render;
    Host::Tools::ItemOptions item;
    std::vector<u32> worlds;

    for (int i = 2; i < argc; i++) {
        std::string option = argv[i];
        auto nextValue = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (option == "--wog")
            worldGroupArg = nextValue();
        else if (option == "--list")
            list = true;
        else if (option == "--kit")
            item.kit = nextValue();
        else if (option == "--items")
            item.listItems = true;
        else if (option == "--item")
            item.item = std::atoi(nextValue().c_str());
        else if (option == "--switch")
            item.switches.push_back(nextValue());
        else if (option == "--global")
            item.globals.push_back(nextValue());
        else if (option == "--iparam")
            item.iparams.push_back(nextValue());
        else if (option == "--every")
            item.every = std::strtof(nextValue().c_str(), nullptr);
        else if (option == "--stop-at")
            item.stopAt = std::strtof(nextValue().c_str(), nullptr);
        else if (option == "--move")
            item.move = nextValue();
        else if (option == "--pause-at")
            item.pauseAt = std::strtof(nextValue().c_str(), nullptr);
        else if (option == "--resume-at")
            item.resumeAt = std::strtof(nextValue().c_str(), nullptr);
        else if (option == "--reinit-at")
            item.reinitAt = std::strtof(nextValue().c_str(), nullptr);
        else if (option == "--vars")
            listVars = true;
        else if (option == "--render")
            render.renderPath = nextValue();
        else if (option == "--seconds")
            render.seconds = std::strtof(nextValue().c_str(), nullptr);
        else if (option == "--camera")
            render.cameraArg = nextValue();
        else if (option == "--path")
            render.pathArg = nextValue();
        else if (option == "--wave") {
            waveKeyArg = nextValue();
            wavePath = nextValue();
        } else if (option == "--source-set")
            render.sourceSet = nextValue();
        else if (option == "--source-2d")
            render.source2d = true;
        else if (option == "--source")
            render.sourceArg = nextValue();
        else if (option == "--stop-source-at")
            render.stopSourceAt = std::strtof(nextValue().c_str(), nullptr);
        else if (option == "--inspect-set")
            inspectSetArg = nextValue();
        else if (option == "--scan-pan")
            scanPanFlag = true;
        else if (option == "--scan-modes")
            scanModes = true;
        else if (option == "--scan-limits")
            scanLimits = true;
        else if (option == "--scan-voice-slots")
            scanVoiceSlotsFlag = true;
        else if (option == "--scan-aux")
            scanAux = true;
        else if (option == "--scan-census")
            scanCensusFlag = true;
        else if (option == "--selftest-chain")
            selfTestChainFlag = true;
        else if (option == "--selftest-echo")
            selfTestEchoFlag = true;
        else if (option == "--selftest-mix-state")
            selfTestMixStateFlag = true;
        else if (option == "--selftest-mic-angle")
            selfTestMicAngleFlag = true;
        else if (option == "--selftest-object-events")
            selfTestObjectEventsFlag = true;
        else if (option == "--selftest-keyed-probes")
            selfTestKeyedProbesFlag = true;
        else if (option == "--selftest-propagation-followers")
            selfTestFollowersFlag = true;
        else if (option == "--selftest-mixer")
            selfTestMixerFlag = true;
        else if (option == "--selftest-voices")
            selfTestVoicesFlag = true;
        else if (option == "--scan-mix-tags")
            scanMixTagsFlag = true;
        else if (option == "--rng-check")
            rngFile = nextValue();
        else if (option == "--kit-check")
            kitFile = nextValue();
        else if (option == "--probe-propagation")
            render.probePropagation = true;
        else if (option == "--probe-reverb")
            render.probeReverb = true;
        else if (option == "--snapshot")
            snapshotArgs.push_back(nextValue());
        else if (option == "--inspect-mix")
            inspectMixArg = nextValue();
        else if (option == "--scan-environment")
            scanEnvironmentFlag = true;
        else if (option == "--scan-fields")
            scanFieldsFlag = true;
        else if (option == "--scan-localizers")
            scanLocalizersFlag = true;
        else if (option == "--scan-user")
            scanUser = i32(std::strtol(nextValue().c_str(), nullptr, 0));
        else if (option == "--probe-fields")
            probeFields = true;
        else if (option == "--scan-binds")
            scanBinds = true;
        else if (option == "--probe-sources")
            render.probeSources = true;
        else if (option == "--source-only")
            render.sourceOnly = true;
        else if (option == "--music")
            music = true;
        else {
            worlds.push_back(u32(std::strtoul(option.c_str(), nullptr, 16)));
        }
    }

    // The commands that need no data
    if (selfTestChainFlag) return Host::Tools::selfTestChain();
    if (selfTestEchoFlag) return Host::Tools::selfTestEcho();
    if (!rngFile.empty()) return Host::Tools::rngCheck(rngFile);
    if (!kitFile.empty()) return Host::Tools::kitCheck(kitFile);

    // The commands that read the sound system and the archives
    LyN::BigFile::Library library(dataDir);
    LyN::Sound::System system(library, dataDir, /*background=*/false);
    std::printf("scene mix: %zu groups\n", system.sceneMix().groups.size());
    if (selfTestMixStateFlag) return Host::Tools::selfTestMixState(library, system);
    if (selfTestMicAngleFlag) return Host::Tools::selfTestMicAngle(library, system);
    if (selfTestObjectEventsFlag) return Host::Tools::selfTestObjectEvents(library, system);
    if (selfTestKeyedProbesFlag) return Host::Tools::selfTestKeyedProbes(library, system);
    if (selfTestFollowersFlag) return Host::Tools::selfTestPropagationFollowers(system);
    if (selfTestMixerFlag) return selfTestMixer(library, system);
    if (selfTestVoicesFlag) return selfTestVoices(library, system);
    if (scanMixTagsFlag) return scanMixTags(library, system);
    if (music) return Host::Tools::listMusic(library, system);
    if (scanModes) return Host::Tools::scanPlayModes(library, system);
    if (scanLimits) return Host::Tools::scanPlayLimits(library, system);
    if (scanVoiceSlotsFlag) return Host::Tools::scanVoiceSlots(library, system);

    if (scanAux) return Host::Tools::scanAuxSends(library, system);
    if (scanCensusFlag) return Host::Tools::scanCensus(library, system);
    if (scanPanFlag) return scanPan(library, system);

    if (list) {
        for (const LyN::Sound::SceneMix::Group& group : system.sceneMix().groups) {
            if (!group.defined) continue;
            std::printf("  bus %2u %-24s -> %-10s %5d mB (chain %5d mB)\n", group.id, group.name.c_str(),
                        group.output >= kDeviceOutputMinimum ? "device" : std::to_string(group.output).c_str(),
                        group.level, system.sceneMix().chainLevel(group.id));
        }
    }

    if (listVars) {
        for (const auto& variable : system.switchVariables().variables) {
            std::printf("variable %2u %-22s %s:", variable.id, variable.name.c_str(),
                        variable.global ? "global   " : "per owner");
            for (size_t i = 0; i < variable.values.size(); i++)
                std::printf(" %u %s,", variable.values[i], variable.valueNames[i].c_str());
            std::printf("\n");
        }
    }

    if (!item.kit.empty()) {
        item.renderPath = render.renderPath;
        item.seconds = render.seconds;
        return Host::Tools::playItem(library, system, item);
    }

    if (!inspectSetArg.empty()) {
        if (!inspectSet(library, system, resolveSetKey(library, inspectSetArg), inspectSetArg)) return 2;
    }

    if (!inspectMixArg.empty()) {
        if (!inspectMix(library, system, inspectMixArg)) return 2;
    }

    if (scanUser >= 0) return scanUserInserts(library, system, scanUser);
    if (scanEnvironmentFlag) return scanEnvironment(library, system);
    if (scanLocalizersFlag) return scanLocalizers(library);
    if (scanFieldsFlag) return scanFields(library);
    if (!waveKeyArg.empty()) return decodeWave(library, system, waveKeyArg, wavePath);

    if (!worldGroupArg.empty()) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(worldGroupArg.c_str(), &end, 16));
        if (!(end && *end == 0 && library.find(key))) key = Host::Tools::findByName(library, worldGroupArg, ".wog");
        if (!key) {
            std::fprintf(stderr, "no world group %s\n", worldGroupArg.c_str());
            return 2;
        }

        auto found = LyN::World::worldsToLoad(library, key);
        worlds.insert(worlds.end(), found.begin(), found.end());
    }

    // The world-render probe can use the same SLib globals as --kit. WeatherManager
    // writes 0x9B/0x9C (global parameters 5/6) each frame (DLL 0x102BB140).
    for (const std::string& globalArg : item.globals) {
        u32 parameter = 0;
        f32 value = 0;
        if (!Host::Tools::parsePair(globalArg, parameter, value) ||
            !system.setParam(0, LyN::Sound::System::kGlobalParamId + parameter, value)) {
            std::fprintf(stderr, "bad --global %s\n", globalArg.c_str());
            return 2;
        }

        std::printf("global %u = %g\n", parameter, value);
    }

    LyN::K3D::Assets assets(library);
    LyN::K3D::Scene scene = LyN::K3D::buildScene(assets, worlds);
    std::printf("%zu objects, %zu with sound components\n", scene.objectCount, scene.soundObjects.size());
    LyN::Sound::SoundWorld world(system, scene);
    world.setSourceOnly(render.sourceOnly);

    // Diagnostic snapshots use the same instance/fade path as sound-field room mixes.
    for (const std::string& entry : snapshotArgs) {
        const auto comma = entry.find_last_of(',');
        const std::string name = entry.substr(0, comma);
        const f32 weight = comma == std::string::npos ? 1.0f : std::strtof(entry.c_str() + comma + 1, nullptr);
        const u32 key = Host::Tools::findByName(library, name, ".smx");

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
        probeFieldsAlongPath(world, render.pathArg);

        return 0;
    }

    if (render.renderPath.empty()) return 0;

    return renderWorld(library, system, scene, worlds, world, render);
}
