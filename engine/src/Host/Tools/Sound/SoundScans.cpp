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

}  // namespace Host::Tools
