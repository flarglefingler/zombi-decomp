// The sound tool's two listing/playing commands (zd_sound; main is in Sound.cpp).
//
//   --kit     playItem: plays one item of a sound kit, bank or set through SLib with the given switches and
//             parameters, prints what plays and, with a render path, mixes the output block by block (one game frame
//             each) to a WAV file. A set by itself is played the way SLib plays a type-3 resource (0x5C7980).
//   --music   listMusic: ZombiU_Musics.sld through snd::SnlLink, each entry's sound described from its set (bus,
//             volume, files, inserts) and each transition between entries.
//
// Specified by docs/formats/sound.md.
// Was: sound.cpp (the --kit and --music parts of the old whole source).
#include "Tools/Sound/SoundCommon.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Gear/Logging/Log.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SnkKit.h"
#include "Sound/SnlModifier.h"

namespace Host::Tools {

namespace {

constexpr int kHexadecimalBase = 16;      // the base of a kit key given as hex text
constexpr size_t kExtensionLength = 4;    // ".set" / ".snk": the extension the kind of a resource is told by
constexpr u32 kSetItemType = 3;           // a bank item of type 3 is a set (SlibType::Set)
constexpr u32 kOutputChannels = 2;        // the render is stereo
constexpr u32 kFramesPerSecond = 60;      // the game's frame rate: one render block is one game frame
constexpr f32 kFrameTime = 1.0f / 60.0f;  // the length of one game frame, s
constexpr u32 kFramesPerQuarterSecond = 15;
constexpr f32 kPcmFullScale = 32767.0f;   // a sample of 1.0 in 16-bit PCM
constexpr u32 kLowCutOpenHz = 20000;      // a user low-pass at 20000 Hz or more is open (no filtering)
constexpr f32 kMovingSpeedEpsilon = 1e-4f;  // below this speed the listener keeps its facing
constexpr f32 kListenerHeight = 1.66f;      // the listener (the camera, at the eye) above the owner (at the feet), m
constexpr int kDecibelFactor = 20;          // 20 * log10 of an amplitude
constexpr f64 kSilenceDecibels = -999.0;    // printed for a silent block

// The world's pause and resume (level 0): SLib's 0xC31AA0 codes 0 and 1
constexpr u32 kWorldPauseCode = 0;
constexpr u32 kWorldResumeCode = 1;

// The buses a scene-mix snapshot moves
void printBusSnapshots(LyN::Sound::System& system) {
    for (const LyN::Sound::SceneMix::Group& group : system.sceneMix().groups) {
        if (group.defined && system.busOffset(group.id)) {
            std::printf("      bus %u %s: snapshot %+d mB -> chain %d mB\n", group.id, group.name.c_str(),
                        system.busOffset(group.id), system.busLevel(group.id));
        }
    }
}

}  // namespace

// --kit mode: plays one bank item with switches and parameters and prints what plays.
// Kept whole (about 230 lines): the steps (the set's listing, the bank's items, the voices' text, the world's pause
// events, the owner's movement, the key lookup, the render summary) were cut out and compared one by one; only the
// buses' printing (printBusSnapshots) compiles to the same instructions as the whole, every other cut changes the
// registers or the branch layout of this function, so they stay inline.
int playItem(const LyN::BigFile::Library& library, LyN::Sound::System& system, const ItemOptions& options) {
    char* parseEnd = nullptr;
    u32 key = u32(std::strtoul(options.kit.c_str(), &parseEnd, kHexadecimalBase));
    if (!(parseEnd && *parseEnd == 0 && library.find(key))) key = findByName(library, options.kit, ".skm");
    if (!key) key = findByName(library, options.kit, ".snk");
    if (!key) key = findByName(library, options.kit, ".set");
    if (!key) {
        std::fprintf(stderr, "no kit, bank or set %s\n", options.kit.c_str());
        return 2;
    }

    LyN::Sound::SoundKit kit;
    const std::string name = library.nameOf(key);
    const bool playsSet = name.size() > kExtensionLength && name.substr(name.size() - kExtensionLength) == ".set";

    if (playsSet) {
        // A set by itself (SLib's play of a type-3 resource: the play modes' files, 0x5C7980)
        if (const auto set = system.set(key)) {
            std::printf("set %08X %s: mode %u, %u files, loop %u..%u x%d, flags %02X\n", key, name.c_str(),
                        set->playMode, set->fileCount, set->loopBegin, set->loopEnd, set->loopCount, set->modeFlags);
            for (u32 i = 0; i < set->fileCount && i < set->files.size(); i++) {
                const LyN::Sound::WaveFormat* format =
                    set->fileTypes[i] == u32(LyN::Sound::SlibType::Wave) ? system.waveFormat(set->files[i]) : nullptr;
                std::printf("  file %u: %s, %u frames at %u Hz, delay %.2f s, chance %.0f\n", i,
                            format ? library.nameOf(set->files[i]).c_str() : "(none)", format ? format->frames() : 0,
                            format ? format->sampleRate : 0, i < set->fileDescs.size() ? set->fileDescs[i].delay : 0.0f,
                            i < set->fileDescs.size() ? set->fileDescs[i].chance : 0.0f);
            }
        }
    } else if (name.size() > kExtensionLength && name.substr(name.size() - kExtensionLength) == ".snk") {
        kit.useBank = true;
        kit.banks.push_back(key);
    } else {
        auto bytes = library.read(key);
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
                    library.nameOf(kit.banks[0]).c_str(), bank->items.size());
    }

    if (options.listItems && bank) {
        for (size_t i = 0; i < bank->items.size(); i++) {
            if (bank->items[i].key) {
                // A set's (type 3) priority, playing limit and category, with its parents' fields
                std::string limits;
                if (bank->items[i].type == kSetItemType) {
                    if (auto set = system.set(bank->items[i].key)) {
                        limits = Gear::format(" (priority %u, max %u, limitation %u, category %08X)", set->priority,
                                              set->playingMax, set->playingLimitation, set->category);
                    }
                }

                std::printf("  %3zu %08X type %u %s%s\n", i, bank->items[i].key, bank->items[i].type,
                            library.nameOf(bank->items[i].key).c_str(), limits.c_str());
            }
        }
    }

    if (playsSet) const_cast<ItemOptions&>(options).item = 0;
    if (options.item < 0) return 0;
    if (bank && size_t(options.item) >= bank->items.size()) {
        std::fprintf(stderr, "item %d out of range\n", options.item);
        return 2;
    }

    const LyN::Sound::Owner owner = key;  // the kit's key stands for the kit component
    for (const std::string& argument : options.switches) {
        u32 variable = 0;
        u32 value = 0;
        if (!parseSwitch(system.switchVariables(), argument, variable, value)) {
            std::fprintf(stderr, "bad --switch %s\n", argument.c_str());
            return 2;
        }

        system.setSwitch(owner, variable, value);
        std::printf("switch %u = %u (reads %u)\n", variable, value, system.switchValue(owner, variable));
    }

    for (const std::string& argument : options.globals) {
        u32 index = 0;
        f32 value = 0;
        if (!parsePair(argument, index, value) ||
            !system.setParam(0, LyN::Sound::System::kGlobalParamId + index, value)) {
            std::fprintf(stderr, "bad --global %s\n", argument.c_str());
            return 2;
        }

        std::printf("global %u = %g\n", index, value);
    }

    if (bank) {
        const LyN::Sound::Bank::Item& item = bank->items[options.item];
        std::printf("item %d: %08X %s (type %u)\n", options.item, item.key, library.nameOf(item.key).c_str(),
                    item.type);
    }

    LyN::Sound::PlayParams params;
    params.owner = owner;
    Gear::Vec3 velocity;
    if (!options.move.empty()) {
        // The owner (the puppet, at the feet) moves at that velocity and the listener (the
        // camera, at the eye) moves with it, like the player.
        std::sscanf(options.move.c_str(), "%f,%f,%f", &velocity.x, &velocity.y, &velocity.z);
        params.positioned = true;
    }

    LyN::Sound::InstanceList list;
    LyN::Sound::ItemPlayer player(system);
    auto start = [&] {
        const LyN::Sound::System::InstanceId id = playsSet ? system.play(key, u32(LyN::Sound::SlibType::Set), params)
                                                           : player.play(list, kit, u32(options.item), params);
        if (playsSet && id) list.ids = {id};
        for (const std::string& argument : options.iparams) {
            u32 index = 0;
            f32 value = 0;
            if (parsePair(argument, index, value)) {
                system.setParam(id, LyN::Sound::System::kInstanceParamId + index, value);
            }
        }

        std::printf("play -> instance %u: %s\n", id, id ? system.describe(id).c_str() : "nothing plays");
        return id;
    };

    LyN::Sound::System::InstanceId id = start();
    if (options.renderPath.empty()) return 0;

    const u32 rate = system.outputRate();
    const u32 block = rate / kFramesPerSecond;  // one game frame
    const u32 blocks = u32(options.seconds * kFramesPerSecond);
    std::vector<f32> mix(size_t(block) * kOutputChannels);
    std::vector<i16> out;
    f64 totalSquares = 0;
    f64 peak = 0;
    f32 sinceStart = 0;
    bool stopped = false;
    std::string lastVoices;
    f32 pauseAt = options.pauseAt;
    f32 resumeAt = options.resumeAt;
    f32 reinitAt = options.reinitAt;

    for (u32 blockIndex = 0; blockIndex < blocks; blockIndex++) {
        const f32 time = blockIndex / f32(kFramesPerSecond);
        if (options.every > 0 && sinceStart >= options.every) {
            id = start();
            sinceStart = 0;
        }

        if (options.stopAt > 0 && !stopped && time >= options.stopAt) {
            system.stop(id);
            stopped = true;
            std::printf("t %5.2f s  stop\n", time);
        }

        // The world's pause and resume (level 0, SLib's 0xC31AA0 codes 0 / 1) and its reinit (0x5C0D60)
        if (pauseAt >= 0 && time >= pauseAt) {
            system.worldPause(kWorldPauseCode);
            std::printf("t %5.2f s  world pause\n", time);
            pauseAt = -1;
        }

        if (resumeAt >= 0 && time >= resumeAt) {
            system.worldPause(kWorldResumeCode);
            std::printf("t %5.2f s  world resume\n", time);
            resumeAt = -1;
        }

        if (reinitAt >= 0 && time >= reinitAt) {
            system.worldReinit();
            std::printf("t %5.2f s  world reinit: %zu instances", time, system.instanceCount());
            for (const std::string& argument : options.switches) {
                u32 variable = 0;
                u32 value = 0;
                if (parseSwitch(system.switchVariables(), argument, variable, value)) {
                    std::printf(", switch %u reads %u", variable, system.switchValue(owner, variable));
                }
            }

            std::printf("\n");
            reinitAt = -1;
        }

        if (!options.move.empty()) {  // the instances follow their owner (slib::ai +0x90)
            params.position = params.position + velocity * kFrameTime;
            for (LyN::Sound::System::InstanceId instance : list.ids) system.setPosition(instance, params.position);
            LyN::Sound::Listener listener;
            listener.position = params.position + Gear::Vec3{0, 0, kListenerHeight};
            if (Gear::length(velocity) > kMovingSpeedEpsilon) listener.forward = Gear::normalize(velocity);
            system.setListener(listener);
        }

        system.update(kFrameTime);
        sinceStart += kFrameTime;
        system.render(mix.data(), block);
        f64 blockRms = 0;
        for (f32 sample : mix) {
            totalSquares += f64(sample) * sample;
            blockRms += f64(sample) * sample;
            peak = std::max(peak, f64(std::fabs(sample)));
            out.push_back(i16(std::clamp(sample, -1.0f, 1.0f) * kPcmFullScale));
        }

        blockRms = std::sqrt(blockRms / mix.size());

        // A line whenever what plays changes, and every quarter second while something does.
        std::string currentVoices;
        for (const auto& voice : system.voices(id)) {
            if (voice.snapshot) {
                currentVoices += Gear::format("\n      snapshot %s: weight %.3f (fade %d mB)",
                                              library.nameOf(voice.setKey).c_str(), voice.weight, voice.level);
            } else {
                currentVoices +=
                    Gear::format("\n      %s / %s: bus %u, level %d mB (user inserts %d mB), pitch x%.4f",
                                 library.nameOf(voice.setKey).c_str(), library.nameOf(voice.waveKey).c_str(), voice.bus,
                                 voice.level, voice.userVolume, voice.pitch);
                if (voice.userLowCut < kLowCutOpenHz) {
                    currentVoices += Gear::format(", user low-pass %u Hz", voice.userLowCut);
                }
            }
        }

        if (currentVoices != lastVoices ||
            (!currentVoices.empty() && blockIndex % kFramesPerQuarterSecond == kFramesPerQuarterSecond - 1)) {
            std::printf("t %5.2f s  %zu instances %zu voices  block rms %6.1f dB%s\n",
                        (blockIndex + 1) / f64(kFramesPerSecond), system.instanceCount(), system.voiceCount(),
                        blockRms > 0 ? kDecibelFactor * std::log10(blockRms) : kSilenceDecibels, currentVoices.c_str());
            printBusSnapshots(system);

            lastVoices = currentVoices;
        }
    }

    const f64 totalRms = std::sqrt(totalSquares / std::max<size_t>(1, out.size()));
    std::printf("rendered %.1f s: rms %.1f dBFS, peak %.1f dBFS -> %s\n", options.seconds,
                totalRms > 0 ? kDecibelFactor * std::log10(totalRms) : kSilenceDecibels,
                peak > 0 ? kDecibelFactor * std::log10(peak) : kSilenceDecibels, options.renderPath.c_str());
    writeWav(options.renderPath, out, kOutputChannels, rate);

    return 0;
}

// --music: ZombiU_Musics.sld through snd::SnlLink, each entry's sound described from the set
int listMusic(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    const u32 key = findByName(library, "ZombiU_Musics", ".sld");
    const auto bytes = key ? library.read(key) : std::nullopt;
    if (!bytes) {
        std::fprintf(stderr, "no ZombiU_Musics.sld\n");
        return 2;
    }

    const LyN::Sound::SnlLink link = LyN::Sound::SnlLink::parse(LyN::Resource::Resource(*bytes));
    std::printf("music %08X %s: version %u, %zu entries, %zu transitions\n", key, library.nameOf(key).c_str(),
                link.version, link.entries.size(), link.transitions.size());
    auto nameOrDash = [&](u32 resourceKey) { return resourceKey ? library.nameOf(resourceKey) : std::string("-"); };
    for (size_t i = 0; i < link.entries.size(); i++) {
        const LyN::Sound::SnlLink::Entry& entry = link.entries[i];
        std::printf("entry %3zu name %3u type %u %s%s%s\n", i, entry.name, entry.soundType,
                    entry.sound ? nameOrDash(entry.sound).c_str() : "(hole)", entry.mix ? " mix " : "",
                    entry.mix ? nameOrDash(entry.mix).c_str() : "");
        const auto set =
            (entry.sound && entry.soundType == u32(LyN::Sound::SlibType::Set)) ? system.set(entry.sound) : nullptr;
        if (!set) continue;
        std::printf("    bus %u volume %d mB (random %d..%d) flags %04X mode %u files %u", set->group, set->volume,
                    set->volRandomMin, set->volRandomMax, set->flags, set->playMode, set->fileCount);
        for (size_t j = 0; j < set->files.size(); j++) {
            const auto* format = system.waveFormat(set->files[j]);
            if (!format) continue;
            std::printf(" | %s %u ch %.2f s%s", nameOrDash(set->files[j]).c_str(), format->channels,
                        format->sampleRate ? double(format->frames()) / format->sampleRate : 0.0,
                        j < set->fileDescs.size() && set->fileDescs[j].loop() ? " loop" : "");
        }

        std::printf("\n");
        for (const LyN::Sound::Insert& insert : set->inserts) {
            if (insert.type == LyN::Sound::Insert::kPitch) {
                std::printf("  pitch: ratio %.6f, random %.6f..%.6f\n", insert.pitchRatio, insert.pitchMin,
                            insert.pitchMax);
            }

            if (insert.isUser()) {
                std::printf("    user source %u target %u flags %08X mask %X curve %s\n", insert.userSource(),
                            insert.userTarget(), insert.flags, insert.insertFlag, nameOrDash(insert.curveKey).c_str());
            } else if (insert.type == LyN::Sound::Insert::kPan) {
                std::printf("    pan flags %08X channel flags %08X\n", insert.flags, insert.pan.channelFlags[0]);
            } else if (insert.type == LyN::Sound::Insert::kVolume3d) {
                std::printf("    3d volume\n");
            } else if (insert.type == LyN::Sound::Insert::kFadeIn || insert.type == LyN::Sound::Insert::kFadeOut) {
                std::printf("    fade %s %s %.2f s\n", insert.type == LyN::Sound::Insert::kFadeIn ? "in" : "out",
                            nameOrDash(insert.curveKey).c_str(), insert.duration);
            } else {
                std::printf("    insert %u\n", insert.type);
            }
        }
    }

    for (size_t transitionIndex = 0; transitionIndex < link.transitions.size(); transitionIndex++) {
        const LyN::Sound::SnlLink::Transition& transition = link.transitions[transitionIndex];
        std::printf(
            "transition %2zu users %u mode %u stop %u: out %s scale %g delay %g, in %s scale %g delay %g, back %g/%g, "
            "aux %s, stinger %s delay %g\n",
            transitionIndex, transition.userCount, transition.transitionMode, transition.modeStop,
            nameOrDash(transition.fadeOutCurve).c_str(), transition.fadeOutScale, transition.fadeOutDelay,
            nameOrDash(transition.fadeInCurve).c_str(), transition.fadeInScale, transition.fadeInDelay,
            transition.backInDelay, transition.backOutDelay, nameOrDash(transition.auxPunchCurve).c_str(),
            nameOrDash(transition.xtraSound).c_str(), transition.xtraSoundDelay);
        if (transitionIndex == 0) continue;  // the default, every pair without its own
        std::printf("   ");
        for (size_t from = 0; from < link.entries.size(); from++) {
            for (size_t to = 0; to < link.entries.size(); to++) {
                if (from != to && link.entries[from].transitionIdx[to] == transitionIndex) {
                    std::printf(" %u->%u", link.entries[from].name, link.entries[to].name);
                }
            }
        }

        std::printf("\n");
    }

    return 0;
}

}  // namespace Host::Tools
