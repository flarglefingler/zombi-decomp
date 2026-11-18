// The sound tool's scans (zd_sound; main is in Sound.cpp): each walks every shipped resource of one kind and prints
// counts, so that a piece of SLib is either built or shown to be unused by the data.
//
//   --scan-census      scanCensus: how many shipped sets, scene mixes, multi-players and kits reach each piece of SLib
//                      the engine doesn't apply (insert types, user targets, play and stop modes, limit kinds).
//   --scan-aux         scanAuxSends: the aux sends the sets and scene mixes use, by slot and by effect class.
//   --scan-modes       scanPlayModes: the play modes of every set, and who names the chains and sequences.
//   --scan-limits      scanPlayLimits: the play limits of every set, and the sets SLib's admission can never start.
//   --scan-voice-slots scanVoiceSlots: the sets of play mode 7 that have no slot-0 (English) wave.
//
// Specified by docs/formats/sound.md (the censuses are quoted in its Not done and play-mode sections).
// Was: sound.cpp (the --scan-* parts of the old whole source).
#include "Tools/Sound/SoundCommon.h"

#include <cstdio>
#include <cstring>
#include <exception>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "Gear/Logging/Log.h"
#include "Sound/SLib/Mixer/AuxBus.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SnkKit.h"

namespace Host::Tools {

namespace {

constexpr size_t kExtensionLength = 4;  // ".set" / ".smx" / ".smp" / ".skm": the extension a resource's kind is told by
constexpr u32 kAuxSlotCount = 4;  // a set or a scene mix has four aux send slots
constexpr size_t kMaxSetExamples = 3;  // example names kept for each count
constexpr size_t kMaxKitExamples = 4;  // example kits kept for the kind 2 count

// The buckets of the census' example lists that are not an insert type (an insert type is a small number)
constexpr u32 kUserTargetExampleBase = 1000;  // 1000 + a user insert's target
constexpr u32 kCustomKindExamples = 2000;  // the kits with a player and limit kind 2
constexpr u32 kMixStateExamples = 2001;  // the kits with play mode 7 or stop mode 7
constexpr u32 kUserInsertBucket = 100;  // every user insert counts as one "insert type" of this number
constexpr u32 kUserTargetVolume = 1;  // the user targets the engine applies: the volume
constexpr u32 kUserTargetPitch = 2;  // and the pitch
constexpr u32 kGroupOverrideFlag = 1;  // a scene-mix group's flag bit 0: it overrides
constexpr u32 kLimitKindCustom = 2;  // a kit's limit kind 2: custom
constexpr u32 kStopLimitKindShift = 16;  // the stop mode's byte 2 is its limit kind
constexpr u32 kByteMask = 0xFF;

// Play modes of a set (docs/formats/sound.md, Play modes): 1 draws by weight, 2 and 3 are chains, 5 and 6 sequences,
// 7 holds one file per audio language, 9 is the cross-fading random sequence
constexpr u32 kPlayModeWeightedDraw = 1;
constexpr u32 kPlayModeChain = 2;
constexpr u32 kPlayModeRandomChain = 3;
constexpr u32 kPlayModeSortedSequence = 5;
constexpr u32 kPlayModeRandomSequence = 6;
constexpr u32 kPlayModeVoiceSlots = 7;
constexpr u32 kPlayModeCrossFadeSequence = 9;

constexpr u32 kModeFlagsTag = 11;  // the tag of a set's mode flags (a child takes its parent's without it)
constexpr u32 kModeFlagsConstructorBit = 0x80000000u;  // the set constructor's start value of the mode flags (0x5D64A0)
constexpr int kMaxParentDepth = 16;  // how far up a set's parents the walk for a tag goes
constexpr size_t kMaxUsersShown = 3;  // the resources shown for a set that plays
constexpr u32 kPlayingMaxOverrideShift = 16;  // overrideMask bit 16: the set's own tag for the maximum
constexpr u32 kPlayingLimitationOverrideShift = 17;  // overrideMask bit 17: the set's own tag for the limitation
constexpr u32 kFirstRefusedLimitation = 1;  // the limitations 1..4 count the instances against the maximum
constexpr u32 kLastRefusedLimitation = 4;

bool hasExtension(const std::string& name, const char* extension) {
    const size_t extensionLength = std::strlen(extension);
    return name.size() >= extensionLength &&
           name.compare(name.size() - extensionLength, extensionLength, extension) == 0;
}

}  // namespace

// --scan-census: how many shipped resources reach each piece of SLib the engine doesn't apply, so that each is
// either a piece to build or one nothing uses (the counts are in docs/formats/sound.md, Not done)
// Kept whole: its two halves (the walk over the archives, then the printing) share fourteen counters and eight maps,
// so a step would take them all as parameters (or turn them into the members of a struct, which is not the same code).
int scanCensus(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    std::map<u32, u32> insertTypes;
    std::map<u32, u32> userTargets;
    std::map<u32, u32> groupInsertTypes;
    std::map<u32, u32> histories;
    std::map<u32, u32> playModes;
    std::map<u32, u32> stopModes;
    std::map<u32, u32> playKinds;
    std::map<u32, u32> stopKinds;
    std::map<u32, std::set<std::string>> examples;
    std::set<u32> seen;

    u32 sets = 0;
    u32 mixes = 0;
    u32 multiPlayers = 0;
    u32 kits = 0;
    u32 groupOverrides = 0;
    u32 mixFiles = 0;
    u32 mixOverriding = 0;
    u32 ducking = 0;
    u32 historyDepth = 0;
    u32 kind2Play = 0;
    u32 kind2Stop = 0;
    u32 mode7Play = 0;
    u32 mode7Stop = 0;
    u32 kind2Negative = 0;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (!seen.insert(entry.key).second) continue;
            if (hasExtension(entry.name, ".set")) {
                const auto set = system.set(entry.key);
                if (!set) continue;
                sets++;
                std::set<u32> own;
                for (const LyN::Sound::Insert& insert : set->inserts) {
                    if (insert.isUser()) {
                        userTargets[insert.userTarget()]++;
                        if (insert.userTarget() != kUserTargetVolume && insert.userTarget() != kUserTargetPitch &&
                            examples[kUserTargetExampleBase + insert.userTarget()].size() < kMaxSetExamples) {
                            examples[kUserTargetExampleBase + insert.userTarget()].insert(entry.name);
                        }

                        own.insert(u32(kUserInsertBucket));
                    } else {
                        own.insert(insert.type);
                    }
                }

                for (u32 type : own) {
                    insertTypes[type]++;
                    if (examples[type].size() < kMaxSetExamples) examples[type].insert(entry.name);
                }
            } else if (hasExtension(entry.name, ".smx")) {
                const auto mix = system.sceneMixResource(entry.key);
                if (!mix) continue;
                mixes++;
                if (mix->mixFiles) mixFiles++;
                if (mix->overriding) mixOverriding++;
                if (mix->autoDucking) ducking++;
                for (const LyN::Sound::SceneMix::Group& group : mix->groups) {
                    if (!group.defined) continue;
                    if (group.flags & kGroupOverrideFlag) groupOverrides++;
                    for (const LyN::Sound::SceneMix::GroupInsert& insert : group.inserts) {
                        groupInsertTypes[insert.type]++;
                    }
                }
            } else if (hasExtension(entry.name, ".smp")) {
                const auto multiPlayer = system.multiPlayer(entry.key);

                if (!multiPlayer) continue;
                multiPlayers++;
                if (multiPlayer->mode == LyN::Sound::MultiPlayer::kRandom) histories[multiPlayer->history]++;
                if (multiPlayer->history) historyDepth++;
            } else if (hasExtension(entry.name, ".skm")) {
                try {
                    if (auto bytes = library.read(entry.key)) {
                        const LyN::Sound::SoundKit kit =
                            LyN::Sound::parseSoundKit(LyN::Resource::Resource(std::move(*bytes)));
                        kits++;
                        playModes[kit.mode()]++;
                        stopModes[kit.stopModeByte()]++;
                        playKinds[kit.limitKind()]++;
                        stopKinds[u8((kit.stopMode >> kStopLimitKindShift) & kByteMask)]++;
                        if (kit.mode() != 0 && kit.limitKind() == kLimitKindCustom) {
                            kind2Play++;
                            if (kit.playDelay < 0.0f) kind2Negative++;
                            if (examples[u32(kCustomKindExamples)].size() < kMaxKitExamples) {
                                examples[u32(kCustomKindExamples)].insert(entry.name);
                            }
                        }

                        if (kit.stopModeByte() != 0 &&
                            ((kit.stopMode >> kStopLimitKindShift) & kByteMask) == kLimitKindCustom) {
                            kind2Stop++;
                        }

                        if (kit.mode() == LyN::Sound::SoundKit::kMixState) {
                            mode7Play++;
                            examples[u32(kMixStateExamples)].insert(entry.name + " (play, group " +
                                                                    std::to_string(kit.playArg) + ")");
                        }

                        if (kit.stopModeByte() == LyN::Sound::SoundKit::kMixState) {
                            mode7Stop++;
                            examples[u32(kMixStateExamples)].insert(entry.name + " (stop)");
                        }
                    }
                } catch (const std::exception&) {}
            }
        }
    }

    std::printf("%u sets, %u scene mixes, %u multi-players, %u sound kits\n", sets, mixes, multiPlayers, kits);
    for (const auto& [type, count] : insertTypes) {
        std::printf("sets with an insert of type %u%s: %u", type, type == kUserInsertBucket ? " (user)" : "", count);
        for (const std::string& name : examples[type]) std::printf(" [%s]", name.c_str());
        std::printf("\n");
    }

    for (const auto& [target, count] : userTargets) std::printf("user inserts with target %u: %u\n", target, count);
    for (const auto& [target, count] : userTargets) {
        if (target == kUserTargetVolume || target == kUserTargetPitch) continue;
        std::printf("  target %u example sets:", target);
        for (const std::string& name : examples[kUserTargetExampleBase + target]) std::printf(" [%s]", name.c_str());
        std::printf("\n");
    }

    for (const auto& [type, count] : groupInsertTypes) {
        std::printf("scene-mix group inserts of type %u: %u\n", type, count);
    }

    std::printf("scene-mix groups with the override flag: %u; mixes with mixFiles: %u, mb_MixIsOverriding: %u, "
                "auto ducking: %u\n",
                groupOverrides, mixFiles, mixOverriding, ducking);
    for (const auto& [depth, count] : histories) {
        std::printf("random multi-players with history depth %u: %u\n", depth, count);
    }

    for (const auto& [mode, count] : playModes) std::printf("sound kits with play mode %u: %u\n", mode, count);
    for (const auto& [mode, count] : stopModes) std::printf("sound kits with stop mode %u: %u\n", mode, count);
    for (const auto& [kind, count] : playKinds) std::printf("sound kits with play limit kind %u: %u\n", kind, count);
    for (const auto& [kind, count] : stopKinds) std::printf("sound kits with stop limit kind %u: %u\n", kind, count);
    std::printf("kits with a player and limit kind 2 (custom): %u play, %u stop (%u with a negative play delay)",
                kind2Play, kind2Stop, kind2Negative);
    for (const std::string& name : examples[u32(kCustomKindExamples)]) std::printf(" [%s]", name.c_str());
    std::printf("\nkits with play mode 7 (scene-mix group state): %u, with stop mode 7: %u", mode7Play, mode7Stop);
    for (const std::string& name : examples[u32(kMixStateExamples)]) std::printf(" [%s]", name.c_str());
    std::printf("\n");

    return 0;
}

// --scan-aux: the aux sends the shipped sets and scene mixes use, by slot and by effect class (SLib's
// 0x5EBE20 makes the effect of a slot's preset by its type; the engine routes slot 0's type 1 to its reverb)
int scanAuxSends(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    std::map<u32, u32> setSlots;  // slot -> sets that send on it
    std::map<u32, u32> groupSlots;  // slot -> (mix, group) pairs that send on it
    std::map<std::pair<u32, u32>, u32> presets;  // (slot, type + 1) -> mixes
    std::map<std::pair<u32, u32>, std::set<std::string>> examples;
    std::set<u32> seen;

    u32 sets = 0;
    u32 mixes = 0;
    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (!seen.insert(entry.key).second) continue;
            if (hasExtension(entry.name, ".set")) {
                const auto set = system.set(entry.key);
                if (!set) continue;
                sets++;
                for (u32 slot = 0; slot < kAuxSlotCount; slot++) {
                    if (!set->auxSends[slot].present) continue;
                    setSlots[slot]++;
                    if (slot != 0 && examples[{slot, 0}].size() < kMaxSetExamples) {
                        examples[{slot, 0}].insert(entry.name);
                    }
                }
            } else if (hasExtension(entry.name, ".smx")) {
                const auto mix = system.sceneMixResource(entry.key);
                if (!mix) continue;
                mixes++;
                for (u32 slot = 0; slot < kAuxSlotCount; slot++) {
                    if (mix->auxTypes[slot]) {
                        presets[{slot, mix->auxTypes[slot]}]++;
                        if (examples[{slot, mix->auxTypes[slot]}].size() < kMaxSetExamples) {
                            examples[{slot, mix->auxTypes[slot]}].insert(entry.name);
                        }
                    }

                    for (const LyN::Sound::SceneMix::Group& group : mix->groups) {
                        if (group.defined && group.auxSends[slot].present) groupSlots[slot]++;
                    }
                }
            }
        }
    }

    std::printf("%u sets, %u scene mixes\n", sets, mixes);
    for (const auto& [slot, count] : setSlots) std::printf("sets with a send on slot %u: %u\n", slot, count);
    for (const auto& [slot, count] : groupSlots) std::printf("mix groups with a send on slot %u: %u\n", slot, count);
    for (const auto& [key, count] : presets) {
        std::printf("mixes with a preset of effect type %u on slot %u: %u", key.second - 1, key.first, count);
        for (const std::string& example : examples[key]) std::printf(" [%s]", example.c_str());
        std::printf("\n");
    }

    for (const auto& [key, names] : examples) {
        if (key.second != 0 || names.empty()) continue;
        std::printf("sets sending on slot %u, for example:", key.first);
        for (const std::string& example : names) std::printf(" [%s]", example.c_str());
        std::printf("\n");
    }

    return 0;
}

// --scan-modes: the play modes of every shipped set (the inherited me_PlayMode), and for the chains and
// sequences which banks, multi-players and kits name them
int scanPlayModes(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    std::map<u32, std::vector<u32>> byMode;  // mode -> unique set keys
    std::map<u32, std::set<std::string>> users;  // set key -> the resources that play it
    std::set<u32> seen;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (hasExtension(entry.name, ".set") && seen.insert(entry.key).second) {
                if (auto set = system.set(entry.key)) byMode[set->playMode].push_back(entry.key);
            } else if (hasExtension(entry.name, ".snk")) {
                if (auto bank = system.bank(entry.key)) {
                    for (const LyN::Sound::Bank::Item& item : bank->items) {
                        if (item.key) users[item.key].insert("bank " + entry.name);
                    }
                }
            } else if (hasExtension(entry.name, ".smp")) {
                if (auto multiPlayer = system.multiPlayer(entry.key)) {
                    for (const LyN::Sound::MultiPlayer::Child& child : multiPlayer->children) {
                        if (child.key) users[child.key].insert("smp " + entry.name);
                    }
                }
            } else if (hasExtension(entry.name, ".skm")) {
                try {
                    if (auto bytes = library.read(entry.key)) {
                        const LyN::Sound::SoundKit kit =
                            LyN::Sound::parseSoundKit(LyN::Resource::Resource(std::move(*bytes)));
                        if (!kit.useBank && kit.soundKey) users[kit.soundKey].insert("kit " + entry.name);
                    }
                } catch (const std::exception&) {}
            }
        }
    }

    for (const auto& [mode, keys] : byMode) std::printf("play mode %u: %zu sets\n", mode, keys.size());

    // The random mode's first-play draw (0x5C9260): a set's mode flags start as 0x80000000 (constructor 0x5D64A0)
    // and its tag 11 or its parent's replaces them, so the top bit survives only for a set whose chain has no
    // tag 11, and that set's first instance draws its current slot (and clears the bit)
    if (const auto weightedDraw = byMode.find(kPlayModeWeightedDraw); weightedDraw != byMode.end()) {
        size_t withTag = 0;
        size_t noTag = 0;
        size_t topBitInData = 0;

        for (u32 key : weightedDraw->second) {
            auto chain = system.set(key);
            for (int depth = 0; chain && !chain->has(kModeFlagsTag) && chain->parentKey && depth < kMaxParentDepth;
                 depth++) {
                chain = system.set(chain->parentKey);
            }

            if (chain && chain->has(kModeFlagsTag)) {
                withTag++;
                if (chain->modeFlags & kModeFlagsConstructorBit) topBitInData++;
            } else {
                noTag++;
            }
        }

        std::printf("play mode 1 mode flags: %zu sets with a tag 11 in their chain (%zu with the top bit), %zu without"
                    " (top bit from the constructor)\n",
                    withTag, topBitInData, noTag);
    }

    // The chains (2, 3), the sequences (5, 6) and the cross-fading sequence (9)
    for (u32 mode : {kPlayModeChain, kPlayModeRandomChain, kPlayModeSortedSequence, kPlayModeRandomSequence,
                     kPlayModeCrossFadeSequence}) {
        const auto modeSets = byMode.find(mode);
        if (modeSets == byMode.end()) continue;
        std::printf("--- mode %u\n", mode);
        for (u32 key : modeSets->second) {
            const auto set = system.set(key);
            std::printf(
                "%08X %-48s files %u loop %u..%u x%d flags %02X volume %d xfade %08X/%08X parent %08X users %zu", key,
                library.nameOf(key).c_str(), set->fileCount, set->loopBegin, set->loopEnd, set->loopCount,
                set->modeFlags, set->volume, set->curveKey, set->xfade, set->parentKey, users[key].size());
            size_t shown = 0;
            for (const std::string& user : users[key]) {
                if (shown++ == kMaxUsersShown) break;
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
int scanPlayLimits(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    std::map<std::pair<u32, bool>, size_t> counts;  // (limitation, maximum is 0) -> sets
    std::vector<u32> never;
    std::set<u32> seen;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            const std::string& name = entry.name;
            if (name.size() < kExtensionLength ||
                name.compare(name.size() - kExtensionLength, kExtensionLength, ".set") != 0 ||
                !seen.insert(entry.key).second) {
                continue;
            }

            const auto set = system.set(entry.key);
            if (!set) continue;
            counts[{set->playingLimitation, set->playingMax == 0}]++;
            if (set->playingLimitation >= kFirstRefusedLimitation && set->playingLimitation <= kLastRefusedLimitation &&
                set->playingMax == 0) {
                never.push_back(entry.key);
            }
        }
    }

    for (const auto& [limitationAndZero, count] : counts) {
        std::printf("limitation %u, maximum %s: %zu sets\n", limitationAndZero.first,
                    limitationAndZero.second ? "0" : "above 0", count);
    }

    for (u32 key : never) {
        const auto set = system.set(key);
        const auto parent = set->parentKey ? system.set(set->parentKey) : nullptr;
        std::printf(
            "refused by the exe: %08X %s limitation %u, own tags: maximum %u limitation %u, parent %08X%s\n", key,
            library.nameOf(key).c_str(), set->playingLimitation, (set->overrideMask >> kPlayingMaxOverrideShift) & 1,
            (set->overrideMask >> kPlayingLimitationOverrideShift) & 1, set->parentKey,
            parent ? Gear::format(" (max %u limitation %u)", parent->playingMax, parent->playingLimitation).c_str()
                   : "");
    }

    return 0;
}

// --scan-voice-slots: the sets of play mode 7 (one file per audio language; SLib's DAT_00DA7650 picks the slot, 0x5C2D80,
// and slot 0 is English's, SA-030). The engine plays slot 0. Which of them have no slot-0 wave: the parents the dialogue
// banks inherit their inserts from (DIAL_*_Mod, no files at all) and any line that exists in other languages only
int scanVoiceSlots(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    size_t modeSeven = 0;
    size_t withEnglish = 0;
    std::set<u32> seen;
    std::vector<u32> without;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            const std::string& name = entry.name;
            if (name.size() < kExtensionLength ||
                name.compare(name.size() - kExtensionLength, kExtensionLength, ".set") != 0 ||
                !seen.insert(entry.key).second) {
                continue;
            }

            const auto set = system.set(entry.key);
            if (!set || set->playMode != kPlayModeVoiceSlots) continue;
            modeSeven++;
            if (!set->files.empty() && set->files[0])
                withEnglish++;
            else
                without.push_back(entry.key);
        }
    }

    std::printf("play mode 7: %zu sets, %zu with a slot-0 (English) wave, %zu without\n", modeSeven, withEnglish,
                without.size());
    for (u32 key : without) {
        const auto set = system.set(key);
        std::string slots;
        for (size_t i = 0; i < set->files.size(); i++) {
            if (set->files[i]) slots += Gear::format(" %zu", i);
        }

        std::printf("no English: %s, files in slots:%s\n", library.nameOf(key).c_str(),
                    slots.empty() ? " none" : slots.c_str());
    }

    return 0;
}

}  // namespace Host::Tools
