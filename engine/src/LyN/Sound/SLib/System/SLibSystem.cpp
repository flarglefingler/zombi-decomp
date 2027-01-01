#include "Sound/SLib/System/SLibSystem.h"

#include <functional>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <cstring>
#include <sstream>

#include "Gear/Core/Portable.h"
#include "Gear/Logging/Log.h"
#include "Sound/SLib/Mixer/Positioning.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SLib/System/SystemState.h"

// SLibSystem (source): the sound system's setup and the machinery that turns a play request into running sets.
//  - parseConfig: the project config text (default.cfg, the SND_* keys) into a Config.
//  - the System constructor: finds default.cfg, reads the propagation, micro, scene mix, switch variable and category
//    resources the config names, and the wave header index.
//  - the resource caches (set, multiPlayer, bank, sceneMixResource, curve, waveFormat), the shared random table and
//    the instance lookup.
//  - the switch variables (setSwitch, switchValue).
//  - building an instance: addSet and addChild (a set, a multi-player's children, a scene-mix snapshot, a wave).
//  - starting it: startTrack (one file's voice), admitSet (the playing limits), urgentStop and urgentUpdate (a stolen
//    set fading out), virtualise, voiceChannelsInUse, startSet (the file choice by play mode), cursor, createSet,
//    panDraw, startInstance and registerPropagation.
// Was: system.cpp (the old snd::System source, split by what the member functions do in wave 5.5b):
// lines 1 to 837 of the old file.

namespace LyN::Sound {

namespace {

// The resources the engine falls back on when default.cfg can't be read or names none
constexpr u32 kDefaultSceneMix = 0x87006F28;           // _Smx_Config.smx, if default.cfg can't be read
constexpr u32 kDefaultVariables = 0x87006F2A;          // Variables_SWITCH.sva, likewise
constexpr u32 kDefaultCategories = 0x87006F2C;         // Categories.sca, likewise
constexpr u32 kDefaultMicroConfig = 0x87006F29;        // _Mic_Config.mic, likewise
constexpr u32 kDefaultPropagationConfig = 0x8B00EC7D;  // Default_Propagation.spo

// The config parser (the integers the exe reads with 0x460A90)
constexpr f32 kHundredth = 0.01f;           // the scaled keys are hundredths in the file
constexpr u32 kOcclusionFreqMin = 50;       // SND_OcclusionInitFreq is clamped to 50..20000 (0x6DE7F0)
constexpr u32 kOcclusionFreqMax = 20000;  // ... the upper end
constexpr f32 kFilterResonanceMin = 0.7f;   // SND_FilterResonanceFactor is clamped to 0.7..10
constexpr f32 kFilterResonanceMax = 10.0f;  // ... the upper end
constexpr u32 kPauseLevelCount = 3;         // the world pause's levels (SND_FadeInCurve[Pauselevel<l>])

// The micro config's header (MIC_ v0x1008), read for the pan thresholds (0x5F3310 reads them at +0x10 / +0x18 of the
// active micro)
constexpr size_t kMicFileMinSize = 0x44;        // the header holds the thresholds up to file +0x40
constexpr int kMicTagOffset = 0x14;             // "MIC_"
constexpr int kMicVersionLowOffset = 0x22;      // the version's two bytes: 0x1008
constexpr int kMicVersionHighOffset = 0x23;  // ... and its high byte
constexpr u8 kMicVersionLow = 8;  // the version's low byte, 0x08
constexpr u8 kMicVersionHigh = 0x10;  // the version's high byte, 0x10
constexpr int kMicInnerThresholdOffset = 0x34;  // the inner angle of the first micro's side 0, then side 1 ...
constexpr int kMicOuterThresholdOffset = 0x38;  // ... and the outer one
constexpr int kMicThresholdStride = 8;          // one inner + outer pair per listener axis
constexpr int kMicCurveCount = 4;  // the angle insert's four curves (volume, filter; angle, distance)

// The wave header read for a file the header index doesn't list
constexpr int kWaveHeaderBytes = 1024;

// How deep a multi-player may nest its children (addChild)
constexpr int kMaxMultiPlayerDepth = 8;

// Flags of a set resource (+0xA) and of a scene mix: the levels of the world pause the instance is exempt from, and
// the bit each level has in an instance's pause levels (4 << level). 0x5D6050, 0x5D63E0
constexpr u32 kFlagExemptPauseLevel0 = 0x8;  // not paused by the world pause's level 0
constexpr u32 kFlagExemptPauseLevel1 = 0x10;  // not paused by level 1
constexpr u32 kPauseLevel0Bit = 4;  // level 0's bit in the pause levels
constexpr u32 kPauseLevel1Bit = 8;  // level 1's bit

// Switch variables: ids from this value on are no variable (0x5CAD00)
constexpr u32 kSwitchVariableLimit = 0xFF;

// A multi-player's flags: with this bit clear 0x5DB380 watches child zero (0x5EB350 masks the file's flags with 0x3F9C)
constexpr u16 kMultiPlayerFlagNoGroupWatch = 0x80;

// The play modes of a set (me_PlayMode)
constexpr u32 kPlayModeSorted = 0;  // plays the current slot, then advances with wrap-around
constexpr u32 kPlayModeWeightedRandom = 1;  // plays the current slot, then draws the next (0x5CA5E0)
constexpr u32 kPlayModeChainA = 2;  // chains (0x5E2250, 0x5E2BC0)
constexpr u32 kPlayModeChainB = 3;  // chains, the second kind
constexpr u32 kPlayModeMulti = 4;  // every file whose chance passes plays at once
constexpr u32 kPlayModeSequenceA = 5;  // sequences (0x5E3C50, 0x5E3FE0)
constexpr u32 kPlayModeSequenceB = 6;  // sequences, the second kind
constexpr u32 kPlayModeLanguage = 7;  // one slot per audio language (DAT_00DA7650, 0x5C2D80)
constexpr u32 kPlayModeSequenceC = 9;  // sequences, the third kind

// The set's mode flags the weighted random draw reads (the loader's bits, 0x5E9560).
// [I] untraced: named by what the draw does with them
constexpr u32 kModeFlagsDropPlayed = 6;  // [I] a slot's weight is zeroed once it has played
constexpr u32 kModeFlagRestoreWeight = 2;  // [I] the played slot's weight is given back after the draw

// The playing limitations of a set (me_PlayingLimitation, 0x5C9030)
constexpr u32 kLimitationNone = 0;  // no limit
constexpr u32 kLimitationRefuse = 1;  // a full set refuses the new instance
constexpr u32 kLimitationStealOldest = 2;  // the oldest instance is cut (0x5C6C40)
constexpr u32 kLimitationStealLowestPriority = 4;  // the lowest priority is cut (0x5C6AA0)
constexpr u32 kLimitationCategory = 5;  // the category's maximum counts it (0x5CB0E0)

// The limit's rates and priority (0x5C6B70 / 0x5C8F60, 0x5C9260)
constexpr u32 kDefaultTrackRate = 48000;  // a set with no track yet counts as 48 kHz
constexpr u16 kMaxPriority = 255;  // 0x5C9260 clamps the resource's u16 priority into [0, 255]

// The urgent fade (0x5C8500, 0x5C8A20)
constexpr u32 kShiftCountMask = 31;  // the exe's int shift
constexpr i32 kUrgentStepGuard = -(1 << 24);  // the step doubles on until here (the exe's int would overflow)

// The emulation (virtualise, 0x5C8CC0)
constexpr u32 kProjectOptionEmulation = 1;  // SND_ProjectOptions bit 0
constexpr u32 kFlagNoEmulation = 0x2000;  // a set whose flags have it is never emulated

// Files and their draws
constexpr f32 kMillibelsPerDecibel = 100.0f;  // f_Volume is dB, added as round(v * 100) mB (0x5C6EB0)
constexpr f32 kPercent = 100.0f;  // f_Chance of a multi-mode file is a percentage
constexpr u32 kPanFlagRandomSpread = 0x100000u;  // the pan insert's flag: this channel's spread is drawn (0x5F2980)
constexpr u32 kMaxPanChannels = 8;  // the pan insert has the channels' flags for 8

// The propagation probes the exe lets live at once (+0xAC, 0x5F5250)
constexpr size_t kMaxLiveProbes = 0x40;

}  // namespace

Config parseConfig(const std::string& text) {
    Config config;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        auto trim = [](std::string s) {
            s.erase(0, s.find_first_not_of(" \t\r"));
            s.erase(s.find_last_not_of(" \t\r") + 1);
            return s;
        };

        const std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));
        const long long number = std::strtoll(value.c_str(), nullptr, 0);

        // (the integers the exe reads with 0x460A90: hundredths for the scaled ones)
        const f32 hundredths = f32(number) * kHundredth;
        if (key == "SND_SceneMix")
            config.sceneMix = u32(number);
        else if (key == "SND_PropagationConfigFile")
            config.propagationConfig = u32(number);
        else if (key == "SND_SoundVariablesFile")
            config.variables = u32(number);
        else if (key == "SND_Category")
            config.categories = u32(number);
        else if (key == "SND_MicroConfig")
            config.microConfig = u32(number);
        else if (key == "SND_EmulationThreshold")
            config.emulationThreshold = Millibel(number);
        else if (key == "SND_VirtualizationTime")
            config.virtualizationTime = hundredths;
        else if (key == "SND_ProjectOptions")
            config.projectOptions = u32(number);
        else if (key == "SND_UrgentFadeOutFrames")
            config.urgentFadeOutFrames = u32(number);
        else if (key == "SND_PolyphonyThreshold[PC]")
            config.polyphonyThreshold = u32(number);
        else if (key == "SND_MaxStream[PC]")
            config.maxStreams = u32(number);
        else if (key == "SND_MemorySize[Total][PC]")
            config.memorySizeTotal = u32(number);
        else if (key == "SND_MemorySize[Prefetch][PC]")
            config.memorySizePrefetch = u32(number);
        else if (key == "SND_Rolloff")
            config.rolloff = hundredths;
        else if (key == "SND_Doppler")
            config.doppler = hundredths;
        else if (key == "SND_Surround")
            config.surround = hundredths;
        else if (key == "SND_MicAccMax")
            config.micAccMax = hundredths;
        else if (key == "SND_OcclusionInitFreq")
            config.occlusionInitFreq = std::clamp<u32>(u32(number), kOcclusionFreqMin, kOcclusionFreqMax);
        else if (key == "SND_OcclusionInitUpdatePeriod")
            config.occlusionInitUpdatePeriod = u32(number);
        else if (key == "SND_AutoSwitchCurveKey")
            config.autoSwitchCurveKey = u32(number);
        else if (key == "SND_FilterResonanceFactor")
            config.filterResonanceFactor = std::clamp(hundredths, kFilterResonanceMin, kFilterResonanceMax);
        else {
            for (u32 level = 0; level < kPauseLevelCount; ++level) {
                if (key == Gear::format("SND_FadeInCurve[Pauselevel%u]", level))
                    config.pauseFadeIn[level] = u32(number);
                if (key == Gear::format("SND_FadeOutCurve[Pauselevel%u]", level))
                    config.pauseFadeOut[level] = u32(number);
            }
        }
    }

    return config;
}

System::System(const LyN::BigFile::Library& library, const std::filesystem::path& dataDir, bool background)
    : lib_(library), streamer_(library, background), background_(background) {
    // default.cfg isn't referenced by key anywhere; find it by name.
    for (const auto& archive : lib_.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name != "default.cfg") continue;

            if (auto bytes = lib_.read(entry.key)) {
                try {
                    LyN::Resource::Resource resource(std::move(*bytes));
                    auto text = resource.data();
                    config_ = parseConfig(std::string(reinterpret_cast<const char*>(text.data()), text.size()));
                } catch (const std::exception& ex) {
                    Gear::logCoded("Sound", Gear::Severity::Warning, 9006, "default.cfg: %s", ex.what());
                }
            }

            break;
        }

        if (config_.sceneMix) break;
    }

    if (!config_.sceneMix) config_.sceneMix = kDefaultSceneMix;
    if (!config_.variables) config_.variables = kDefaultVariables;
    if (!config_.categories) config_.categories = kDefaultCategories;
    if (!config_.microConfig) config_.microConfig = kDefaultMicroConfig;
    if (!config_.propagationConfig) config_.propagationConfig = kDefaultPropagationConfig;

    if (auto bytes = lib_.read(config_.propagationConfig)) {
        try {
            LyN::Resource::Resource resource(std::move(*bytes));
            resource.expectTag("SPO_");
            propagation_ = Propagation(Propagation::parse(resource.data()));
        } catch (const std::exception& ex) {
            Gear::logCoded("Sound", Gear::Severity::Warning, 9007, "propagation config: %s", ex.what());
        }
    }

    // The first (FPS A) micro in the shipped MIC_ v0x1008 has two pairs of
    // angular thresholds at file +0x34..+0x40. 0x5F3310 reads these from the
    // active micro at +0x10/+0x18 for the two listener axes.
    if (auto bytes = lib_.read(config_.microConfig); bytes && bytes->size() >= kMicFileMinSize) {
        const u8* file = bytes->data();
        if (std::memcmp(file + kMicTagOffset, "MIC_", 4) == 0 && file[kMicVersionLowOffset] == kMicVersionLow &&
            file[kMicVersionHighOffset] == kMicVersionHigh) {
            for (int side = 0; side < 2; side++) {
                std::memcpy(&panThresholds_.inner[side], file + kMicInnerThresholdOffset + side * kMicThresholdStride,
                            4);
                std::memcpy(&panThresholds_.outer[side], file + kMicOuterThresholdOffset + side * kMicThresholdStride,
                            4);
            }
        }
    }

    try {
        // The micros' definitions and the curves of the first one's angle insert (the sets' insert type 27)
        if (auto bytes = lib_.read(config_.microConfig)) {
            microConfig_ = parseMicroConfig(LyN::Resource::Resource(std::move(*bytes)));
            if (!microConfig_.micros.empty() && microConfig_.micros[0].hasAngleInsert) {
                const MicroDef::AngleInsert& insert = microConfig_.micros[0].angleInsert;
                const u32 keys[kMicCurveCount] = {insert.volumeAngle, insert.filterAngle, insert.volumeDistance,
                                                  insert.filterDistance};

                for (int i = 0; i < kMicCurveCount; i++) micCurves_[i] = keys[i] ? curve(keys[i]) : nullptr;
            }
        }
    } catch (const std::exception& e) {
        Gear::logCoded("Sound", Gear::Severity::Warning, 9008, "micro config $k%08X: %s; no angle insert",
                       config_.microConfig, e.what());
    }

    try {
        auto bytes = lib_.read(config_.sceneMix);
        if (!bytes) throw Gear::LoadError("not in any archive");
        sceneMix_ = parseSceneMix(LyN::Resource::Resource(std::move(*bytes)));
    } catch (const std::exception& e) {
        Gear::logCoded("Sound", Gear::Severity::Warning, 9009, "scene mix $k%08X: %s; buses at 0 mB", config_.sceneMix,
                       e.what());
    }

    try {
        auto bytes = lib_.read(config_.variables);
        if (!bytes) throw Gear::LoadError("not in any archive");
        variables_ = parseSwitchVariables(LyN::Resource::Resource(std::move(*bytes)));
    } catch (const std::exception& e) {
        Gear::logCoded("Sound", Gear::Severity::Warning, 9010, "switch variables $k%08X: %s; switches read 0",
                       config_.variables, e.what());
    }

    try {
        auto bytes = lib_.read(config_.categories);
        if (!bytes) throw Gear::LoadError("not in any archive");
        categories_ = parseCategories(LyN::Resource::Resource(std::move(*bytes)));
    } catch (const std::exception& e) {
        Gear::logCoded("Sound", Gear::Severity::Warning, 9011, "categories $k%08X: %s; playing limits unavailable",
                       config_.categories, e.what());
    }

    if (!headers_.load(dataDir / "SoundHeaders.bin")) {
        Gear::logCoded("Sound", Gear::Severity::Warning, 9012,
                       "no SoundHeaders.bin in %s; wave headers are read from the archives",
                       Gear::printable(dataDir).c_str());
    }
}

System::~System() = default;

template <class T, class Parse>
std::shared_ptr<const T> System::cached(std::unordered_map<u32, std::shared_ptr<const T>>& cache, u32 key,
                                        const char* what, Parse parse) {
    if (auto it = cache.find(key); it != cache.end()) return it->second;
    if (failed_.count(key)) return nullptr;

    try {
        auto bytes = lib_.read(key);
        if (!bytes) throw Gear::LoadError("not in any archive");
        auto value = std::make_shared<const T>(parse(LyN::Resource::Resource(std::move(*bytes))));
        cache.emplace(key, value);

        return value;
    } catch (const std::exception& e) {
        failed_.insert(key);
        Gear::logCoded("Sound", Gear::Severity::Warning, 9013, "%s $k%08X (%s): %s", what, key,
                       lib_.nameOf(key).c_str(), e.what());
        return nullptr;
    }
}

std::shared_ptr<const SoundSet> System::set(u32 key) {
    if (auto it = sets_.find(key); it != sets_.end()) return it->second;

    auto parsed = cached<SoundSet>(sets_, key, "sound set", parseSet);
    if (!parsed || !parsed->parentKey) return parsed;

    // Inherit from the parent (resolved first, so chains work). A missing parent leaves the
    // set's own fields.
    SoundSet resolved = *parsed;
    sets_[key] = parsed;  // guards against a parent cycle
    if (auto parent = set(resolved.parentKey)) inheritSet(resolved, *parent);

    auto inherited = std::make_shared<const SoundSet>(std::move(resolved));
    sets_[key] = inherited;

    return inherited;
}

std::shared_ptr<const MultiPlayer> System::multiPlayer(u32 key) {
    return cached<MultiPlayer>(multiPlayers_, key, "multi-player", parseMultiPlayer);
}

std::shared_ptr<const Bank> System::bank(u32 key) { return cached<Bank>(banks_, key, "sound bank", parseBank); }

std::shared_ptr<const SceneMix> System::sceneMixResource(u32 key) {
    return cached<SceneMix>(sceneMixes_, key, "scene mix", parseSceneMix);
}

std::shared_ptr<const LyN::K3D::Curve> System::curve(u32 key) {
    if (!key) return nullptr;
    return cached<LyN::K3D::Curve>(curves_, key, "curve", LyN::K3D::parseCurve);
}

const WaveFormat* System::waveFormat(u32 key) {
    if (const WaveFormat* indexed = headers_.find(key)) return indexed;
    if (auto it = waveFormats_.find(key); it != waveFormats_.end()) return &it->second;
    if (failed_.count(key)) return nullptr;

    // Not indexed: read the start of the file for its header.
    if (auto location = lib_.find(key)) {
        try {
            auto head = location->archive->read(*location->entry, 0, kWaveHeaderBytes);
            if (auto parsed = parseWaveHeader(head)) {
                return &waveFormats_.emplace(key, std::move(*parsed)).first->second;
            }
        } catch (const std::exception&) {}
    }

    failed_.insert(key);
    return nullptr;
}

// The engine's shared table and its one cursor (DAT_00DB9360, DAT_00DBB360), as every SLib draw reads
// them (random_draws.h)
f32 System::random() { return Gear::randomTable().next(); }

System::Instance* System::find(InstanceId id) {
    if (!id) return nullptr;

    for (auto& instance : instances_) {
        if (instance->id == id) return instance.get();
    }

    return nullptr;
}

const System::Instance* System::find(InstanceId id) const { return const_cast<System*>(this)->find(id); }

// ---- Switch variables ----

// 0x5CAD00 (through slib::ai +0x4C, 0xC32510): find or create the (owner, variable) entry
// (0x5CAE10: a global variable's entry is stored with owner 0 and matches any owner), then set
// the value (0x5E5F10): a value the variable doesn't list becomes its first value. A change
// would notify the multi-player instances following the variable (0x5E5FE0); none in the
// shipped data follows (MultiPlayer::follow).
void System::setSwitch(Owner owner, u32 variable, u32 value) {
    const SwitchVariables::Variable* known = variables_.find(variable);
    if (!known || known->values.empty() || variable >= kSwitchVariableLimit) return;

    u8 byteValue = u8(value);  // 0x5E5F10 takes a byte
    if (std::find(known->values.begin(), known->values.end(), byteValue) == known->values.end()) {
        byteValue = known->values[0];
    }

    for (SwitchEntry& entry : switches_) {
        if (entry.variable == known->id && (known->global || entry.owner == owner)) {
            entry.value = byteValue;
            return;
        }
    }

    switches_.push_back({known->id, known->global ? 0 : owner, byteValue});
}

// 0x5CAEC0: the owner's value (any owner's for a global variable), else the variable's first
// value; 0 for an unknown variable.
u8 System::switchValue(Owner owner, u32 variable) const {
    const SwitchVariables::Variable* known = variables_.find(variable);
    if (!known) return 0;

    for (const SwitchEntry& entry : switches_) {
        if (entry.variable == known->id && (known->global || entry.owner == owner)) return entry.value;
    }

    return known->values.empty() ? 0 : known->values[0];
}

// ---- Instances ----

void System::addSet(Instance& instance, u32 key, int depth) {
    auto soundSet = set(key);
    if (!soundSet) return;

    SetPlay setPlay;
    for (const Insert& insert : soundSet->inserts) {  // curves the per-frame update reads
        if (insert.type == Insert::kFadeIn || insert.type == Insert::kFadeOut || insert.isUser())
            curve(insert.curveKey);
        if (insert.isUser() && curve(insert.curveKey)) setPlay.users.push_back({&insert});  // 0x5CC0D0 needs its curve
    }

    setPlay.key = key;

    // The pause levels the set is exempt from, as bits of the instance's pause levels (0x5D6050, 0x5D63E0)
    setPlay.exempt = ((soundSet->flags & kFlagExemptPauseLevel0) ? kPauseLevel0Bit : 0u) |
                     ((soundSet->flags & kFlagExemptPauseLevel1) ? kPauseLevel1Bit : 0u);
    setPlay.set = std::move(soundSet);
    instance.sets.push_back(std::move(setPlay));
}

void System::addChild(Instance& instance, u32 key, u32 type, int depth) {
    if (depth > kMaxMultiPlayerDepth || !key) return;

    switch (SlibType(type)) {
        case SlibType::Set:
            addSet(instance, key, depth);
            break;

        case SlibType::MultiPlayer: {
            auto player = multiPlayer(key);
            if (!player || player->children.empty()) return;

            if (player->mode == MultiPlayer::kRandom) {
                // 0x5DAED0 -> 0x5EB790 -> 0x5EB6F0: the chances are the file's u16 totals, one draw (history
                // depth 0 in every shipped file; the history modes of 0x5EB790 are not built, B)
                const int pick = multiPlayerPick(player->chances, Gear::randomTable());
                if (pick >= 0 && size_t(pick) < player->children.size()) {
                    addChild(instance, player->children[pick].key, player->children[pick].type, depth + 1);
                }
            } else if (player->mode == MultiPlayer::kSwitch) {
                // 0x5DB050: the child whose value is the variable's for this instance's owner.
                // A value no slot has plays nothing (Material 50 NONE on the walk switches).
                const int pick = player->switchChild(switchValue(instance.params.owner, player->variable));
                if (pick >= 0 && size_t(pick) < player->children.size()) {
                    addChild(instance, player->children[pick].key, player->children[pick].type, depth + 1);
                }
            } else {
                const size_t setBegin = instance.sets.size();
                const size_t snapshotBegin = instance.snapshots.size();
                size_t firstSetEnd = setBegin;
                size_t firstSnapshotEnd = snapshotBegin;

                for (size_t i = 0; i < player->children.size(); ++i) {
                    const auto& child = player->children[i];
                    addChild(instance, child.key, child.type, depth + 1);
                    if (i == 0) {
                        firstSetEnd = instance.sets.size();
                        firstSnapshotEnd = instance.snapshots.size();
                    }
                }

                // 0x5EB350 masks the serialized flags with 0x3F9C.  With bit
                // 0x80 clear, 0x5DB380 watches child zero; 0x5DB2F0 stops all
                // children after it ends.  A nested group is inserted first,
                // so it can settle before its enclosing group checks the child.
                if (!(player->flags & kMultiPlayerFlagNoGroupWatch) &&
                    (firstSetEnd != setBegin || firstSnapshotEnd != snapshotBegin)) {
                    instance.multiGroups.push_back({firstSetEnd, firstSnapshotEnd, setBegin, snapshotBegin,
                                                    instance.sets.size(), instance.snapshots.size()});
                }
            }

            break;
        }

        case SlibType::SceneMix: {
            // A snapshot (0x5DB9C0): its init (0x5DC280) arms mf_Time, its start (0x5DBEA0) fades in.
            auto mix = sceneMixResource(key);
            if (!mix) return;

            Snapshot snapshot;
            snapshot.key = key;
            snapshot.exempt = ((mix->flags & kFlagExemptPauseLevel0) ? kPauseLevel0Bit : 0u) |
                              ((mix->flags & kFlagExemptPauseLevel1) ? kPauseLevel1Bit : 0u);
            snapshot.mix = std::move(mix);
            snapshot.timer = snapshot.mix->time;
            curve(snapshot.mix->fadeInCurve);
            curve(snapshot.mix->fadeOutCurve);

            if (snapshot.mix->paramVolume.present) {  // 0x5DC280 -> 0x5EF9F0: tag 19's state, at the curve's start
                const auto paramCurve = curve(snapshot.mix->paramVolume.curveKey);
                snapshot.paramVolume = startParamVolume(paramCurve.get());
            }

            instance.snapshots.push_back(std::move(snapshot));
            break;
        }

        case SlibType::Wave: {
            SetPlay setPlay;
            setPlay.key = key;
            instance.sets.push_back(std::move(setPlay));
            break;
        }

        default:  // micro configs are states, not sounds
            break;
    }
}

bool System::startTrack(SetPlay& setPlay, u32 slot, bool withDelay) {
    u32 waveKey = setPlay.key;
    FileDesc fileDesc;
    fileDesc.flags = 0;

    if (setPlay.set) {
        const SoundSet& soundSet = *setPlay.set;
        if (slot >= soundSet.fileCount || slot >= soundSet.files.size()) return false;
        if (soundSet.fileTypes[slot] != u32(SlibType::Wave)) return false;

        waveKey = soundSet.files[slot];
        if (slot < soundSet.fileDescs.size()) fileDesc = soundSet.fileDescs[slot];
    }

    const WaveFormat* format = waveFormat(waveKey);
    if (!format) return false;  // cut content: the key isn't in the data

    // 0x5E7AE0 -> 0x5D18B0: the wave's channels are added to the platform voices' budget (SND_PolyphonyThreshold[PC]). Past it
    // the exe looks for sets to cut (0x5D18E0), but a voice made by a set carries the priority 0 (0x5C3860's fifth argument), no
    // set is lower, and the new voice is refused: the set plays nothing of this file
    if (voiceChannelsInUse() + format->channels > config_.polyphonyThreshold) return false;

    auto source = streamer_.open(waveKey, *format, fileDesc.loop());
    if (!source) return false;

    // Start delay (0x5C9510): f_Delay +- f_DeltaDelay, at least 0.
    f32 delay = 0;
    if (withDelay) delay = startDelayDraw(fileDesc, Gear::randomTable());

    Track track;
    track.slot = slot;
    track.waveKey = waveKey;
    track.channels = format->channels;
    track.formatRate = format->sampleRate;
    track.rate = format->sampleRate;
    track.frames = format->frames();
    track.loops = fileDesc.loop();
    track.voice = mixer_.play(std::move(source), 0, 0, delay);

    // The file volume is added for every mode except the chains (0x5C6EB0).
    if (setPlay.set && setPlay.set->playMode != kPlayModeChainA && setPlay.set->playMode != kPlayModeChainB) {
        track.fileVolume = roundAway(fileDesc.volume * kMillibelsPerDecibel);
    }

    if (!track.voice) return false;
    setPlay.tracks.push_back(track);

    return true;
}

// 0x5C9030 / 0x5C90D0 / 0x5CB200. A refused set does not draw random volume or choose a
// file. Category maxima count a leaf against its parents, with per-owner counts where the
// category's flag bit 0 is set. The set's own modes count only that set resource's instances.
//
// A long routine of the exe (the limit check, the victim choice, the steal); kept whole.
bool System::admitSet(Instance& instance, SetPlay& setPlay) {
    if (!setPlay.set || setPlay.set->playingLimitation == kLimitationNone) return true;

    const SoundSet& soundSet = *setPlay.set;

    // Deviation T323 [I]: a limitation of 1 to 4 with a maximum of 0 is admitted. The exe refuses it
    // (0x5C9030: the count 0 is already "full" and there is nothing to steal from), but the only such set
    // in the data is the armored zombie's helmet pop (Zmb_Armo_Sfx_Hit_Helmet_Explo.set, which 0x1008CA20
    // plays on purpose) and the original is heard to play it (the maintainer, 2026-11-11).
    if (soundSet.playingLimitation != kLimitationCategory && soundSet.playingMax == 0) return true;

    auto categoryOf = [&](u32 id) -> const Category* {
        for (const Category& category : categories_)
            if (category.id == id) return &category;
        return nullptr;
    };

    struct Candidate {
        Instance* instance;
        SetPlay* setPlay;
    };

    // The sets that count against the limit: admitted, running and not being cut
    std::vector<Candidate> active;
    auto collect = [&](Instance& owner) {
        for (SetPlay& other : owner.sets)
            if (&other != &setPlay && other.admitted && !other.finished && !other.urgent && other.set)
                active.push_back({&owner, &other});
    };

    for (auto& other : instances_)
        if (!other->ended) collect(*other);
    collect(instance);

    Candidate victim{};

    // 0x5C9260 clamps the resource's u16 priority into [0, 255] on the instance.
    auto priorityOf = [](const SetPlay& play) -> u16 { return std::min<u16>(play.set->priority, kMaxPriority); };

    if (soundSet.playingLimitation == kLimitationCategory) {
        if (!soundSet.category || categories_.empty()) return true;

        // Walk the set's category and its parents: the first whose maximum is reached is the full one
        const Category* full = nullptr;
        for (const Category* category = categoryOf(soundSet.category); category;
             category = categoryOf(category->parent)) {
            u32 count = 0;
            for (const Candidate& candidate : active) {
                // 0x5C7980 calls 0x5CB0E0(1, category, owner, instance) only for limitation 5.
                // Sets with another limitation may carry a category ID in their resource, but
                // never enter its counter (e.g. Safe House radio VO versus Pc_Onos).
                if (candidate.setPlay->set->playingLimitation != kLimitationCategory) continue;
                if (category->perOwner && candidate.instance->params.owner != instance.params.owner) continue;

                for (const Category* parent = categoryOf(candidate.setPlay->set->category); parent;
                     parent = categoryOf(parent->parent)) {
                    if (parent->id == category->id) {
                        ++count;
                        break;
                    }
                }
            }

            if (count >= category->maximum) {
                full = category;
                break;
            }

            if (!category->parent) break;
        }

        if (!full) return true;

        // The victim: the lowest priority in the set's category, the oldest among equals
        for (const Candidate& candidate : active) {
            if (candidate.setPlay->set->playingLimitation != kLimitationCategory ||
                candidate.setPlay->set->category != soundSet.category)
                continue;

            // 0x5C90D0 treats a zero owner as an unfiltered candidate search.
            if (full->perOwner && instance.params.owner && candidate.instance->params.owner != instance.params.owner)
                continue;

            const u16 priority = priorityOf(*candidate.setPlay);
            if (!victim.setPlay || priority < priorityOf(*victim.setPlay) ||
                (priority == priorityOf(*victim.setPlay) && candidate.setPlay->startOrder < victim.setPlay->startOrder))
                victim = candidate;
        }

        if (!victim.setPlay || priorityOf(*victim.setPlay) > priorityOf(setPlay) ||
            (priorityOf(*victim.setPlay) == priorityOf(setPlay) && !full->stealEqual))
            return false;
    } else {
        // The set's own modes: count this set resource's running instances and pick the one to cut
        u32 count = 0;
        for (const Candidate& candidate : active) {
            if (candidate.setPlay->key != setPlay.key) continue;

            ++count;
            if (soundSet.playingLimitation == kLimitationStealOldest) {
                if (!victim.setPlay || candidate.setPlay->startOrder < victim.setPlay->startOrder)
                    victim = candidate;  // 0x5C6C40
            } else if (soundSet.playingLimitation == kLimitationStealLowestPriority) {
                if (!victim.setPlay || priorityOf(*candidate.setPlay) < priorityOf(*victim.setPlay) ||
                    (priorityOf(*candidate.setPlay) == priorityOf(*victim.setPlay) &&
                     candidate.setPlay->startOrder < victim.setPlay->startOrder))
                    victim = candidate;  // 0x5C6AA0
            } else {
                // 0x5C6B70 / 0x5C8F60: lowest current frequency, then priority, then age.
                const u32 rate =
                    candidate.setPlay->tracks.empty() ? kDefaultTrackRate : candidate.setPlay->tracks.front().rate;
                const u32 victimRate = victim.setPlay && !victim.setPlay->tracks.empty()
                                           ? victim.setPlay->tracks.front().rate
                                           : kDefaultTrackRate;

                if (!victim.setPlay || rate < victimRate ||
                    (rate == victimRate && (priorityOf(*candidate.setPlay) < priorityOf(*victim.setPlay) ||
                                            (priorityOf(*candidate.setPlay) == priorityOf(*victim.setPlay) &&
                                             candidate.setPlay->startOrder < victim.setPlay->startOrder))))
                    victim = candidate;
            }
        }

        if (count < soundSet.playingMax) return true;
        if (soundSet.playingLimitation == kLimitationRefuse || !victim.setPlay) return false;
    }

    urgentStop(*victim.setPlay);  // 0x5C8500: the chosen set stops counting and fades out
    return true;
}

// 0x5C8500: with SND_UrgentFadeOutFrames n (not 0) and the set's level (the instance volume +0x1C and the register +0x24)
// above -10000, the set is not cut: its count is released at once (+0x290, the resource's +0xEE) and its register takes a
// step each update, a 2^n-th of the way from here to -10000 (kept within -10000..-1), doubled every update
// (0x5C8A20's end), until the register is below -10000 and the set is destroyed. Without n, or with the set already
// silent, it is destroyed (0x5D5560(2), vt+8, 0x5C7900).
void System::urgentStop(SetPlay& setPlay) {
    const i32 level = i32(setPlay.volume) + setPlay.userMb;
    const u32 frames = config_.urgentFadeOutFrames;
    if (frames != 0 && kSilence < level) {
        i32 step = (kSilence - level) / (1 << (frames & kShiftCountMask));
        step = std::max(step, kSilence);
        step = std::min(step, -1);
        setPlay.urgentStep = step;
        setPlay.urgent = true;

        return;
    }

    for (Track& track : setPlay.tracks) mixer_.stop(track.voice);
    setPlay.finished = true;
}

void System::urgentUpdate(SetPlay& setPlay) {
    if (setPlay.urgentStep == 0) {
        setPlay.urgentMb = 0;
        return;
    }

    setPlay.urgentMb = setPlay.urgentStep;
    if (setPlay.urgentStep > kUrgentStepGuard)
        setPlay.urgentStep *= 2;  // (the exe's int doubles on; past -10000 the set is gone)

    if (i64(setPlay.userMb) + setPlay.urgentMb < kSilence) {
        for (Track& track : setPlay.tracks) mixer_.stop(track.voice);
        setPlay.finished = true;
    }
}

// 0x5C8CC0, each update of a set (SND_ProjectOptions bit 0 on; not a chain, not a set whose flags have 0x2000): the
// loudest channel of its voices (0x5CA0D0) against SND_EmulationThreshold. Quieter for the whole SND_VirtualizationTime and the set is
// emulated: its platform voices are released (they stop counting for the polyphony budget) and its time goes on; louder
// again and it takes them back. The mixer keeps the voice and silences it, which is what emulating one comes to
void System::virtualise(SetPlay& setPlay) {
    if (!(config_.projectOptions & kProjectOptionEmulation) || !setPlay.set || setPlay.tracks.empty()) return;
    if (setPlay.set->playMode == kPlayModeChainA || setPlay.set->playMode == kPlayModeChainB ||
        (setPlay.set->flags & kFlagNoEmulation))
        return;

    Millibel loudest = kSilence;
    for (const Track& track : setPlay.tracks) loudest = std::max(loudest, track.level);

    if (setPlay.emulated) {
        if (config_.emulationThreshold <= loudest) setPlay.emulated = false;
        return;
    }

    if (loudest < config_.emulationThreshold) {
        if (!setPlay.virtualCounting) {
            setPlay.virtualCounting = true;
            setPlay.virtualTimer = config_.virtualizationTime;
        } else if ((setPlay.virtualTimer -= wallDt_) <= 0.0f) {
            setPlay.emulated = true;
            setPlay.virtualCounting = false;
        }
    } else {
        setPlay.virtualCounting = false;
    }
}

// 0x5D18B0: the wave voices' channels in use. The platform voices of a set that is emulated or being cut are released
u32 System::voiceChannelsInUse() const {
    u32 used = 0;
    for (const auto& instance : instances_) {
        if (instance->ended) continue;

        for (const SetPlay& setPlay : instance->sets) {
            if (setPlay.finished || setPlay.emulated || setPlay.urgent) continue;

            for (const Track& track : setPlay.tracks)
                if (track.voice && mixer_.playing(track.voice)) used += track.channels;
        }
    }

    return used;
}

// Set instance start (0x5C7980): the volume, then the file(s) by play mode. The order of the draws is the
// exe's: the volume, then for each voice its start delay (0x5CA2F0 -> 0x5C9510) before the draw of the
// slot that comes next (0x5CA5E0).
void System::startSet(SetPlay& setPlay) {
    if (!setPlay.set) {  // a bare wave
        if (!startTrack(setPlay, 0, false)) setPlay.finished = true;
        return;
    }

    const SoundSet& soundSet = *setPlay.set;
    if (soundSet.fileCount == 0) {
        setPlay.finished = true;
        return;
    }

    setPlay.volume = volumeDraw(soundSet, Gear::randomTable());

    Cursor& fileCursor = cursor(soundSet, setPlay.key);
    auto chance = [&](u32 slot) { return slot < soundSet.fileDescs.size() ? soundSet.fileDescs[slot].chance : 0.0f; };

    switch (soundSet.playMode) {
        case kPlayModeSorted: {  // sorted: play the current slot, then advance with wrap-around
            const u32 slot = fileCursor.current;
            if (++fileCursor.current >= soundSet.fileCount) fileCursor.current = 0;
            startTrack(setPlay, slot, true);
            break;
        }

        case kPlayModeWeightedRandom: {  // weighted random: play the current slot, then draw the next (0x5CA5E0)
            const u32 slot = fileCursor.current;
            if (slot >= soundSet.fileCount) break;  // 0x5CA2F0 finds no file past the count (the draw found none)

            startTrack(setPlay, slot, true);
            if (soundSet.modeFlags & kModeFlagsDropPlayed) fileCursor.weights[fileCursor.current] = 0;

            i32 next = weightedDraw(fileCursor.weights, 0, soundSet.fileCount, Gear::randomTable());
            if (next == -1) {
                for (u32 i = 0; i < soundSet.fileCount; i++) fileCursor.weights[i] = chance(i);
                if (soundSet.modeFlags & kModeFlagsDropPlayed) fileCursor.weights[fileCursor.current] = 0;
                next = weightedDraw(fileCursor.weights, 0, soundSet.fileCount, Gear::randomTable());
            }

            if (soundSet.modeFlags & kModeFlagRestoreWeight) {
                fileCursor.weights[fileCursor.current] = chance(fileCursor.current);
            }

            fileCursor.current = u32(next);
            break;
        }

        case kPlayModeMulti:  // multi: every file whose chance passes plays at once
            for (u32 i = 0; i < soundSet.fileCount; i++) {
                if (random() * kPercent <= chance(i)) startTrack(setPlay, i, true);
            }

            break;

        case kPlayModeLanguage:  // one slot per audio language (DAT_00DA7650, 0x5C2D80); slot 0 is English's (T36)
            startTrack(setPlay, 0, true);
            break;

        case kPlayModeChainA:  // chains and sequences (play_modes.cpp: 0x5E2250, 0x5E2BC0, 0x5E3C50, 0x5E3FE0)
        case kPlayModeChainB:
            chainStart(setPlay);
            break;

        case kPlayModeSequenceA:
        case kPlayModeSequenceB:
        case kPlayModeSequenceC:
            sequenceStart(setPlay);
            break;

        default:
            break;
    }

    if (setPlay.tracks.empty() && !setPlay.sequence) setPlay.finished = true;
}

// The set resource's file selection state (+0x34 the current slot, +0x3C the weights, made from the files'
// f_Chance by the loader 0x5E9560), made on first use. Its mode flags start with the top bit the
// constructor sets (0x5D64A0) and the data usually keeps (1,511 of the 1,693 random sets): the first
// instance made of a random set draws its current slot and clears the bit (0x5C9260), so the first play of
// such a set isn't always its slot 0.
System::Cursor& System::cursor(const SoundSet& soundSet, u32 key) {
    auto& slot = cursors_[key];
    if (!slot) {
        slot = std::make_unique<Cursor>();
        slot->weights.resize(soundSet.fileCount);

        for (u32 i = 0; i < soundSet.fileCount; i++) {
            slot->weights[i] = i < soundSet.fileDescs.size() ? soundSet.fileDescs[i].chance : 0.0f;
        }

        slot->drawsCurrent = (soundSet.modeFlags & kModeFlagUninitialised) != 0;
    }

    return *slot;
}

// A set instance's creation (0x5C9260, the instance's vt+0x60, which the play runs: 0x5C3860 -> 0x5D6050),
// before its start (0x5C7980, at the next update for a deferred play). Its draws: a random set's first
// instance draws the resource's current slot, then each insert's init (event 0) in resource order: the
// pitch inserts' value (0x5F6B90 -> 0x5F6C10), the pan insert's spread (0x5F2950 -> 0x5F2980), the user
// inserts' first value (0x5CC160). A multi-player's children are made as it starts (0x5DAED0 -> 0x5DB5A0: a
// deferred one's at the update, System::startInstance), a set's own at its play.
void System::createSet(Instance& instance, SetPlay& setPlay) {
    if (!setPlay.set) return;

    const SoundSet& soundSet = *setPlay.set;
    Cursor& fileCursor = cursor(soundSet, setPlay.key);
    if (fileCursor.drawsCurrent) {
        fileCursor.drawsCurrent = false;  // 0x5C9260 clears the top bit (flags &= 0x7FFFFFFF)
        if (soundSet.playMode == kPlayModeWeightedRandom) {
            fileCursor.current = u32(weightedDraw(fileCursor.weights, 0, soundSet.fileCount, Gear::randomTable()));
        }
    }

    setPlay.sourceChannels = 1;  // +0x124: the first file with a wave's channels, else 1 (and 48 kHz)
    for (u32 slot = 0; slot < soundSet.fileCount && slot < soundSet.files.size() && slot < soundSet.fileTypes.size();
         slot++) {
        if (soundSet.fileTypes[slot] != u32(SlibType::Wave)) continue;

        if (const WaveFormat* format = waveFormat(soundSet.files[slot])) {
            setPlay.sourceChannels = format->channels;
            break;
        }
    }

    updateUsers(instance, setPlay, 0);  // init (0x5CC160)
}

// 0x5F2980 (the pan insert's event 0): the spread draws of the channels the insert randomises
// (flag 0x100000: the insert's for a source of one channel, else that channel's), two table draws each
void System::panDraw(SetPlay& setPlay, const Insert& pan) {
    setPlay.panDraws.fill(0);

    if (setPlay.sourceChannels < 2) {
        if (pan.flags & kPanFlagRandomSpread) {
            setPlay.panDraws[0] = random();
            setPlay.panDraws[1] = random();
        }

        return;
    }

    for (u32 channel = 0; channel < std::min(setPlay.sourceChannels, kMaxPanChannels); channel++) {
        if (pan.pan.channelFlags[channel] & kPanFlagRandomSpread) {
            setPlay.panDraws[channel * 2] = random();
            setPlay.panDraws[channel * 2 + 1] = random();
        }
    }
}

void System::startInstance(Instance& instance) {
    // The start (0x5D5500 with request 1 -> the instance's vt+4): each set admitted and started
    // (0x5C7980), a hole playing (0x5DB770)
    instance.pending = false;

    bool makeSets = false;
    if (instance.childrenPending) {
        // 0x5DAED0 -> 0x5DB5A0: the multi-player's children are made as it starts (a level paused since the play holds
        // them at once, as 0x5C3860 holds the instance)
        instance.childrenPending = false;
        makeSets = true;
        addChild(instance, instance.key, instance.type, 0);

        if (pausedLevels_) {
            for (SetPlay& setPlay : instance.sets) pauseFlagsSet(setPlay, pausedLevels_);
            for (Snapshot& snapshot : instance.snapshots) snapshot.pauseFlags |= pausedLevels_ & ~snapshot.exempt;
        }
    }

    for (SetPlay& setPlay : instance.sets) {
        if (makeSets) createSet(instance, setPlay);  // (a child is made, then started, one after the other: 0x5DB5A0)

        if (!admitSet(instance, setPlay)) {
            setPlay.finished = true;
            continue;
        }

        setPlay.admitted = true;
        setPlay.startOrder = nextSetOrder_++;
        startSet(setPlay);

        if (!setPlay.finished) {
            updateUsers(instance, setPlay, 4);  // start (sent by 0x5C7980 to the inserts with flag 0x10)
            signalsStart(setPlay);  // and to the signal inserts (flag 0x30: events 4 and 5)
            registerPropagation(instance, setPlay);
        }
    }

    if (instance.hole.used) instance.hole.playing = true;
}

void System::registerPropagation(const Instance& instance, SetPlay& setPlay) {
    // The filter insert's event 0 (0x5F5250): a set whose insert flags have 0x40000000 asks the
    // propagation object for a probe (0x5CFBA0). It is refused while 0x40 are live (+0xAC); the set
    // then has no probe, no cutoff and no mute.
    const Insert* filter = setPlay.set ? setPlay.set->insert(Insert::kFilter) : nullptr;
    if (!filter || !(filter->insertFlag & Insert::kFilterPropagation) || !instance.params.positioned) return;

    size_t live = 0;
    auto count = [&](const Instance& other) {
        if (other.ended) return;

        for (const SetPlay& otherSet : other.sets)
            if (otherSet.propagationRegistered && !otherSet.finished) ++live;
    };

    for (const auto& other : instances_)
        if (other.get() != &instance) count(*other);
    count(instance);

    if (live >= kMaxLiveProbes) return;

    setPlay.propagationRegistered = true;
    setPlay.propagation = Propagation::Probe{};  // the probe's reset, 0x5E7860: state 1, no cutoff yet

    // 0x5CFBA0: the probe stands at the instance's place (its +0x3C) and is put on the list of those that step
    setPlay.propagation.source = setPlay.propagation.perceived = instance.params.position;
    setPlay.probeListed = true;
    ++instanceProbes_;
    probes_.push_back(&setPlay.propagation);

    // 0x5F5250 then writes 0xFFFFD8F0 (-10000 mB) to the insert instance's +0xC: until the probe
    // has its first cutoff the voice is silent
    setPlay.propagationMb = kSilence;
}

}  // namespace LyN::Sound
