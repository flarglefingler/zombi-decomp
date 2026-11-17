#include "Sound/SLib/System/SLibSystem.h"

#include <functional>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <cstring>
#include <sstream>

#include "Gear/Logging/Log.h"
#include "Sound/SLib/Mixer/Positioning.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SLib/System/SystemState.h"

// SLibSystem (source): the sound system's configuration, resource caches, switch variables and the set and track machinery (sets, children, tracks, admission, voices, instance start).
// Was: system.cpp (the old snd::System source, split by what the member functions do in wave 5.5b):
// lines 1 to 837 of the old file.

namespace LyN::Sound {

namespace {

constexpr u32 kDefaultSceneMix = 0x87006F28;  // _Smx_Config.smx, if default.cfg can't be read
constexpr u32 kDefaultVariables = 0x87006F2A; // Variables_SWITCH.sva, likewise
constexpr u32 kDefaultCategories = 0x87006F2C; // Categories.sca, likewise
constexpr u32 kDefaultMicroConfig = 0x87006F29; // _Mic_Config.mic, likewise
constexpr u32 kDefaultPropagationConfig = 0x8B00EC7D; // Default_Propagation.spo
constexpr int kMaxDepth = 8;                   // nested multi-players

}  // namespace

Config parseConfig(const std::string& text) {
    Config c;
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

        const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        const long long v = std::strtoll(value.c_str(), nullptr, 0);

        // (the integers the exe reads with 0x460A90: hundredths for the scaled ones)
        const f32 hundredths = f32(v) * 0.01f;
        if (key == "SND_SceneMix")
            c.sceneMix = u32(v);
        else if (key == "SND_PropagationConfigFile")
            c.propagationConfig = u32(v);
        else if (key == "SND_SoundVariablesFile")
            c.variables = u32(v);
        else if (key == "SND_Category")
            c.categories = u32(v);
        else if (key == "SND_MicroConfig")
            c.microConfig = u32(v);
        else if (key == "SND_EmulationThreshold")
            c.emulationThreshold = Millibel(v);
        else if (key == "SND_VirtualizationTime")
            c.virtualizationTime = hundredths;
        else if (key == "SND_ProjectOptions")
            c.projectOptions = u32(v);
        else if (key == "SND_UrgentFadeOutFrames")
            c.urgentFadeOutFrames = u32(v);
        else if (key == "SND_PolyphonyThreshold[PC]")
            c.polyphonyThreshold = u32(v);
        else if (key == "SND_MaxStream[PC]")
            c.maxStreams = u32(v);
        else if (key == "SND_MemorySize[Total][PC]")
            c.memorySizeTotal = u32(v);
        else if (key == "SND_MemorySize[Prefetch][PC]")
            c.memorySizePrefetch = u32(v);
        else if (key == "SND_Rolloff")
            c.rolloff = hundredths;
        else if (key == "SND_Doppler")
            c.doppler = hundredths;
        else if (key == "SND_Surround")
            c.surround = hundredths;
        else if (key == "SND_MicAccMax")
            c.micAccMax = hundredths;
        else if (key == "SND_OcclusionInitFreq")
            c.occlusionInitFreq = std::clamp<u32>(u32(v), 50, 20000);
        else if (key == "SND_OcclusionInitUpdatePeriod")
            c.occlusionInitUpdatePeriod = u32(v);
        else if (key == "SND_AutoSwitchCurveKey")
            c.autoSwitchCurveKey = u32(v);
        else if (key == "SND_FilterResonanceFactor")
            c.filterResonanceFactor = std::clamp(hundredths, 0.7f, 10.0f);
        else
            for (u32 l = 0; l < 3; ++l) {
                if (key == Gear::format("SND_FadeInCurve[Pauselevel%u]", l)) c.pauseFadeIn[l] = u32(v);
                if (key == Gear::format("SND_FadeOutCurve[Pauselevel%u]", l)) c.pauseFadeOut[l] = u32(v);
            }
    }

    return c;
}

System::System(const LyN::BigFile::Library& library, const std::filesystem::path& dataDir, bool background)
    : lib_(library), streamer_(library, background), background_(background) {
    // default.cfg isn't referenced by key anywhere; find it by name.
    for (const auto& archive : lib_.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name != "default.cfg") continue;
            if (auto bytes = lib_.read(e.key)) {
                try {
                    LyN::Resource::Resource r(std::move(*bytes));
                    auto d = r.data();
                    config_ = parseConfig(std::string(reinterpret_cast<const char*>(d.data()), d.size()));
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
    if (auto bytes = lib_.read(config_.microConfig); bytes && bytes->size() >= 0x44) {
        const u8* p = bytes->data();
        if (std::memcmp(p + 0x14, "MIC_", 4) == 0 && p[0x22] == 8 && p[0x23] == 0x10) {
            for (int side = 0; side < 2; side++) {
                std::memcpy(&panThresholds_.inner[side], p + 0x34 + side * 8, 4);
                std::memcpy(&panThresholds_.outer[side], p + 0x38 + side * 8, 4);
            }
        }
    }

    try {
        // The micros' definitions and the curves of the first one's angle insert (the sets' insert type 27)
        if (auto bytes = lib_.read(config_.microConfig)) {
            microConfig_ = parseMicroConfig(LyN::Resource::Resource(std::move(*bytes)));
            if (!microConfig_.micros.empty() && microConfig_.micros[0].hasAngleInsert) {
                const MicroDef::AngleInsert& insert = microConfig_.micros[0].angleInsert;
                const u32 keys[4] = {insert.volumeAngle, insert.filterAngle, insert.volumeDistance,
                                     insert.filterDistance};

                for (int i = 0; i < 4; i++) micCurves_[i] = keys[i] ? curve(keys[i]) : nullptr;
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
                       "no SoundHeaders.bin in %s; wave headers are read from the archives", dataDir.c_str());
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
    auto out = std::make_shared<const SoundSet>(std::move(resolved));
    sets_[key] = out;

    return out;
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
    if (const WaveFormat* f = headers_.find(key)) return f;
    if (auto it = waveFormats_.find(key); it != waveFormats_.end()) return &it->second;
    if (failed_.count(key)) return nullptr;

    // Not indexed: read the start of the file for its header.
    if (auto loc = lib_.find(key)) {
        try {
            auto head = loc->archive->read(*loc->entry, 0, 1024);
            if (auto f = parseWaveHeader(head)) return &waveFormats_.emplace(key, std::move(*f)).first->second;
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
    for (auto& inst : instances_) {
        if (inst->id == id) return inst.get();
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
    const SwitchVariables::Variable* var = variables_.find(variable);
    if (!var || var->values.empty() || variable >= 0xFF) return;
    u8 v = u8(value);  // 0x5E5F10 takes a byte
    if (std::find(var->values.begin(), var->values.end(), v) == var->values.end()) v = var->values[0];
    for (SwitchEntry& e : switches_) {
        if (e.variable == var->id && (var->global || e.owner == owner)) {
            e.value = v;
            return;
        }
    }

    switches_.push_back({var->id, var->global ? 0 : owner, v});
}

// 0x5CAEC0: the owner's value (any owner's for a global variable), else the variable's first
// value; 0 for an unknown variable.
u8 System::switchValue(Owner owner, u32 variable) const {
    const SwitchVariables::Variable* var = variables_.find(variable);
    if (!var) return 0;
    for (const SwitchEntry& e : switches_) {
        if (e.variable == var->id && (var->global || e.owner == owner)) return e.value;
    }

    return var->values.empty() ? 0 : var->values[0];
}

// ---- Instances ----

void System::addSet(Instance& inst, u32 key, int depth) {
    auto s = set(key);
    if (!s) return;
    SetPlay sp;
    for (const Insert& in : s->inserts) {  // curves the per-frame update reads
        if (in.type == Insert::kFadeIn || in.type == Insert::kFadeOut || in.isUser()) curve(in.curveKey);
        if (in.isUser() && curve(in.curveKey)) sp.users.push_back({&in});  // 0x5CC0D0 needs its curve
    }

    sp.key = key;
    sp.exempt = ((s->flags & 0x8) ? 4u : 0u) | ((s->flags & 0x10) ? 8u : 0u);  // 0x5D6050, 0x5D63E0
    sp.set = std::move(s);
    inst.sets.push_back(std::move(sp));
}

void System::addChild(Instance& inst, u32 key, u32 type, int depth) {
    if (depth > kMaxDepth || !key) return;
    switch (SlibType(type)) {
        case SlibType::Set:
            addSet(inst, key, depth);
            break;
        case SlibType::MultiPlayer: {
            auto m = multiPlayer(key);
            if (!m || m->children.empty()) return;
            if (m->mode == MultiPlayer::kRandom) {
                // 0x5DAED0 -> 0x5EB790 -> 0x5EB6F0: the chances are the file's u16 totals, one draw (history
                // depth 0 in every shipped file; the history modes of 0x5EB790 are not built, B)
                const int i = multiPlayerPick(m->chances, Gear::randomTable());
                if (i >= 0 && size_t(i) < m->children.size())
                    addChild(inst, m->children[i].key, m->children[i].type, depth + 1);
            } else if (m->mode == MultiPlayer::kSwitch) {
                // 0x5DB050: the child whose value is the variable's for this instance's owner.
                // A value no slot has plays nothing (Material 50 NONE on the walk switches).
                const int i = m->switchChild(switchValue(inst.params.owner, m->variable));
                if (i >= 0 && size_t(i) < m->children.size())
                    addChild(inst, m->children[i].key, m->children[i].type, depth + 1);
            } else {
                const size_t setBegin = inst.sets.size(), snapshotBegin = inst.snapshots.size();
                size_t firstSetEnd = setBegin, firstSnapshotEnd = snapshotBegin;
                for (size_t i = 0; i < m->children.size(); ++i) {
                    const auto& c = m->children[i];
                    addChild(inst, c.key, c.type, depth + 1);
                    if (i == 0) {
                        firstSetEnd = inst.sets.size();
                        firstSnapshotEnd = inst.snapshots.size();
                    }
                }

                // 0x5EB350 masks the serialized flags with 0x3F9C.  With bit
                // 0x80 clear, 0x5DB380 watches child zero; 0x5DB2F0 stops all
                // children after it ends.  A nested group is inserted first,
                // so it can settle before its enclosing group checks the child.
                if (!(m->flags & 0x80) && (firstSetEnd != setBegin || firstSnapshotEnd != snapshotBegin)) {
                    inst.multiGroups.push_back({firstSetEnd, firstSnapshotEnd, setBegin, snapshotBegin,
                                                inst.sets.size(), inst.snapshots.size()});
                }
            }

            break;
        }
        case SlibType::SceneMix: {
            // A snapshot (0x5DB9C0): its init (0x5DC280) arms mf_Time, its start (0x5DBEA0) fades in.
            auto mix = sceneMixResource(key);
            if (!mix) return;
            Snapshot s;
            s.key = key;
            s.exempt = ((mix->flags & 0x8) ? 4u : 0u) | ((mix->flags & 0x10) ? 8u : 0u);
            s.mix = std::move(mix);
            s.timer = s.mix->time;
            curve(s.mix->fadeInCurve);
            curve(s.mix->fadeOutCurve);
            if (s.mix->paramVolume.present) {  // 0x5DC280 -> 0x5EF9F0: tag 19's state, at the curve's start
                const auto paramCurve = curve(s.mix->paramVolume.curveKey);
                s.paramVolume = startParamVolume(paramCurve.get());
            }

            inst.snapshots.push_back(std::move(s));
            break;
        }
        case SlibType::Wave: {
            SetPlay sp;
            sp.key = key;
            inst.sets.push_back(std::move(sp));
            break;
        }
        default:  // micro configs are states, not sounds
            break;
    }
}

bool System::startTrack(SetPlay& sp, u32 slot, bool withDelay) {
    u32 waveKey = sp.key;
    FileDesc fd;
    fd.flags = 0;
    if (sp.set) {
        const SoundSet& s = *sp.set;
        if (slot >= s.fileCount || slot >= s.files.size()) return false;
        if (s.fileTypes[slot] != u32(SlibType::Wave)) return false;
        waveKey = s.files[slot];
        if (slot < s.fileDescs.size()) fd = s.fileDescs[slot];
    }

    const WaveFormat* format = waveFormat(waveKey);
    if (!format) return false;  // cut content: the key isn't in the data

    // 0x5E7AE0 -> 0x5D18B0: the wave's channels are added to the platform voices' budget (SND_PolyphonyThreshold[PC]). Past it
    // the exe looks for sets to cut (0x5D18E0), but a voice made by a set carries the priority 0 (0x5C3860's fifth argument), no
    // set is lower, and the new voice is refused: the set plays nothing of this file
    if (voiceChannelsInUse() + format->channels > config_.polyphonyThreshold) return false;
    auto source = streamer_.open(waveKey, *format, fd.loop());
    if (!source) return false;

    // Start delay (0x5C9510): f_Delay +- f_DeltaDelay, at least 0.
    f32 delay = 0;
    if (withDelay) delay = startDelayDraw(fd, Gear::randomTable());
    Track t;
    t.slot = slot;
    t.waveKey = waveKey;
    t.channels = format->channels;
    t.formatRate = format->sampleRate;
    t.rate = format->sampleRate;
    t.frames = format->frames();
    t.loops = fd.loop();
    t.voice = mixer_.play(std::move(source), 0, 0, delay);

    // The file volume is added for every mode except the chains (0x5C6EB0).
    if (sp.set && sp.set->playMode != 2 && sp.set->playMode != 3) t.fileVolume = roundAway(fd.volume * 100.0f);
    if (!t.voice) return false;
    sp.tracks.push_back(t);

    return true;
}

// 0x5C9030 / 0x5C90D0 / 0x5CB200. A refused set does not draw random volume or choose a
// file. Category maxima count a leaf against its parents, with per-owner counts where the
// category's flag bit 0 is set. The set's own modes count only that set resource's instances.
bool System::admitSet(Instance& inst, SetPlay& sp) {
    if (!sp.set || sp.set->playingLimitation == 0) return true;
    const SoundSet& set = *sp.set;

    // Deviation T323 [I]: a limitation of 1 to 4 with a maximum of 0 is admitted. The exe refuses it
    // (0x5C9030: the count 0 is already "full" and there is nothing to steal from), but the only such set
    // in the data is the armored zombie's helmet pop (Zmb_Armo_Sfx_Hit_Helmet_Explo.set, which 0x1008CA20
    // plays on purpose) and the original is heard to play it (the user, 2026-11-11).
    if (set.playingLimitation != 5 && set.playingMax == 0) return true;
    auto category = [&](u32 id) -> const Category* {
        for (const Category& c : categories_)
            if (c.id == id) return &c;
        return nullptr;
    };
    struct Candidate {
        Instance* instance;
        SetPlay* set;
    };

    std::vector<Candidate> active;
    auto collect = [&](Instance& owner) {
        for (SetPlay& other : owner.sets)
            if (&other != &sp && other.admitted && !other.finished && !other.urgent && other.set)
                active.push_back({&owner, &other});
    };

    for (auto& other : instances_)
        if (!other->ended) collect(*other);
    collect(inst);
    Candidate victim{};

    // 0x5C9260 clamps the resource's u16 priority into [0, 255] on the instance.
    auto priority = [](const SetPlay& play) -> u16 { return std::min<u16>(play.set->priority, 255); };
    if (set.playingLimitation == 5) {
        if (!set.category || categories_.empty()) return true;
        const Category* full = nullptr;
        for (const Category* c = category(set.category); c; c = category(c->parent)) {
            u32 count = 0;
            for (const Candidate& a : active) {
                // 0x5C7980 calls 0x5CB0E0(1, category, owner, instance) only for limitation 5.
                // Sets with another limitation may carry a category ID in their resource, but
                // never enter its counter (e.g. Safe House radio VO versus Pc_Onos).
                if (a.set->set->playingLimitation != 5) continue;
                if (c->perOwner && a.instance->params.owner != inst.params.owner) continue;
                for (const Category* p = category(a.set->set->category); p; p = category(p->parent)) {
                    if (p->id == c->id) {
                        ++count;
                        break;
                    }
                }
            }

            if (count >= c->maximum) {
                full = c;
                break;
            }

            if (!c->parent) break;
        }

        if (!full) return true;
        for (const Candidate& a : active) {
            if (a.set->set->playingLimitation != 5 || a.set->set->category != set.category) continue;

            // 0x5C90D0 treats a zero owner as an unfiltered candidate search.
            if (full->perOwner && inst.params.owner && a.instance->params.owner != inst.params.owner) continue;
            const u16 p = priority(*a.set);
            if (!victim.set || p < priority(*victim.set) ||
                (p == priority(*victim.set) && a.set->startOrder < victim.set->startOrder))
                victim = a;
        }

        if (!victim.set || priority(*victim.set) > priority(sp) ||
            (priority(*victim.set) == priority(sp) && !full->stealEqual))
            return false;
    } else {
        u32 count = 0;
        for (const Candidate& a : active) {
            if (a.set->key != sp.key) continue;
            ++count;
            if (set.playingLimitation == 2) {
                if (!victim.set || a.set->startOrder < victim.set->startOrder) victim = a;  // 0x5C6C40
            } else if (set.playingLimitation == 4) {
                if (!victim.set || priority(*a.set) < priority(*victim.set) ||
                    (priority(*a.set) == priority(*victim.set) && a.set->startOrder < victim.set->startOrder))
                    victim = a;  // 0x5C6AA0
            } else {
                // 0x5C6B70 / 0x5C8F60: lowest current frequency, then priority, then age.
                const u32 rate = a.set->tracks.empty() ? 48000 : a.set->tracks.front().rate;
                const u32 victimRate =
                    victim.set && !victim.set->tracks.empty() ? victim.set->tracks.front().rate : 48000;

                if (!victim.set || rate < victimRate ||
                    (rate == victimRate &&
                     (priority(*a.set) < priority(*victim.set) ||
                      (priority(*a.set) == priority(*victim.set) && a.set->startOrder < victim.set->startOrder))))
                    victim = a;
            }
        }

        if (count < set.playingMax) return true;
        if (set.playingLimitation == 1 || !victim.set) return false;
    }

    urgentStop(*victim.set);  // 0x5C8500: the chosen set stops counting and fades out
    return true;
}

// 0x5C8500: with SND_UrgentFadeOutFrames n (not 0) and the set's level (the instance volume +0x1C and the register +0x24)
// above -10000, the set is not cut: its count is released at once (+0x290, the resource's +0xEE) and its register takes a
// step each update, a 2^n-th of the way from here to -10000 (kept within -10000..-1), doubled every update
// (0x5C8A20's end), until the register is below -10000 and the set is destroyed. Without n, or with the set already
// silent, it is destroyed (0x5D5560(2), vt+8, 0x5C7900).
void System::urgentStop(SetPlay& sp) {
    const i32 level = i32(sp.volume) + sp.userMb;
    const u32 frames = config_.urgentFadeOutFrames;
    if (frames != 0 && -10000 < level) {
        i32 step = (-10000 - level) / (1 << (frames & 31));
        step = std::max(step, -10000);
        step = std::min(step, -1);
        sp.urgentStep = step;
        sp.urgent = true;

        return;
    }

    for (Track& track : sp.tracks) mixer_.stop(track.voice);
    sp.finished = true;
}

void System::urgentUpdate(SetPlay& sp) {
    if (sp.urgentStep == 0) {
        sp.urgentMb = 0;
        return;
    }

    sp.urgentMb = sp.urgentStep;
    if (sp.urgentStep > -(1 << 24)) sp.urgentStep *= 2;  // (the exe's int doubles on; past -10000 the set is gone)
    if (i64(sp.userMb) + sp.urgentMb < -10000) {
        for (Track& track : sp.tracks) mixer_.stop(track.voice);
        sp.finished = true;
    }
}

// 0x5C8CC0, each update of a set (SND_ProjectOptions bit 0 on; not a chain, not a set whose flags have 0x2000): the
// loudest channel of its voices (0x5CA0D0) against SND_EmulationThreshold. Quieter for the whole SND_VirtualizationTime and the set is
// emulated: its platform voices are released (they stop counting for the polyphony budget) and its time goes on; louder
// again and it takes them back. The mixer keeps the voice and silences it, which is what emulating one comes to
void System::virtualise(SetPlay& sp) {
    if (!(config_.projectOptions & 1) || !sp.set || sp.tracks.empty()) return;
    if (sp.set->playMode == 2 || sp.set->playMode == 3 || (sp.set->flags & 0x2000)) return;
    Millibel loudest = kSilence;
    for (const Track& t : sp.tracks) loudest = std::max(loudest, t.level);
    if (sp.emulated) {
        if (config_.emulationThreshold <= loudest) sp.emulated = false;
        return;
    }

    if (loudest < config_.emulationThreshold) {
        if (!sp.virtualCounting) {
            sp.virtualCounting = true;
            sp.virtualTimer = config_.virtualizationTime;
        } else if ((sp.virtualTimer -= wallDt_) <= 0.0f) {
            sp.emulated = true;
            sp.virtualCounting = false;
        }
    } else {
        sp.virtualCounting = false;
    }
}

// 0x5D18B0: the wave voices' channels in use. The platform voices of a set that is emulated or being cut are released
u32 System::voiceChannelsInUse() const {
    u32 used = 0;
    for (const auto& ip : instances_) {
        if (ip->ended) continue;
        for (const SetPlay& sp : ip->sets) {
            if (sp.finished || sp.emulated || sp.urgent) continue;
            for (const Track& t : sp.tracks)
                if (t.voice && mixer_.playing(t.voice)) used += t.channels;
        }
    }

    return used;
}

// Set instance start (0x5C7980): the volume, then the file(s) by play mode. The order of the draws is the
// exe's: the volume, then for each voice its start delay (0x5CA2F0 -> 0x5C9510) before the draw of the
// slot that comes next (0x5CA5E0).
void System::startSet(SetPlay& sp) {
    if (!sp.set) {  // a bare wave
        if (!startTrack(sp, 0, false)) sp.finished = true;
        return;
    }

    const SoundSet& s = *sp.set;
    if (s.fileCount == 0) {
        sp.finished = true;
        return;
    }

    sp.volume = volumeDraw(s, Gear::randomTable());
    Cursor& c = cursor(s, sp.key);
    auto chance = [&](u32 i) { return i < s.fileDescs.size() ? s.fileDescs[i].chance : 0.0f; };
    switch (s.playMode) {
        case 0: {  // sorted: play the current slot, then advance with wrap-around
            const u32 slot = c.current;
            if (++c.current >= s.fileCount) c.current = 0;
            startTrack(sp, slot, true);
            break;
        }
        case 1: {  // weighted random: play the current slot, then draw the next (0x5CA5E0)
            const u32 slot = c.current;
            if (slot >= s.fileCount) break;  // 0x5CA2F0 finds no file past the count (the draw found none)
            startTrack(sp, slot, true);
            if (s.modeFlags & 6) c.weights[c.current] = 0;
            i32 next = weightedDraw(c.weights, 0, s.fileCount, Gear::randomTable());
            if (next == -1) {
                for (u32 i = 0; i < s.fileCount; i++) c.weights[i] = chance(i);
                if (s.modeFlags & 6) c.weights[c.current] = 0;
                next = weightedDraw(c.weights, 0, s.fileCount, Gear::randomTable());
            }

            if (s.modeFlags & 2) c.weights[c.current] = chance(c.current);
            c.current = u32(next);
            break;
        }
        case 4:  // multi: every file whose chance passes plays at once
            for (u32 i = 0; i < s.fileCount; i++) {
                if (random() * 100.0f <= chance(i)) startTrack(sp, i, true);
            }

            break;
        case 7:  // one slot per audio language (DAT_00DA7650, 0x5C2D80); slot 0 is English's (T36)
            startTrack(sp, 0, true);
            break;
        case 2:  // chains and sequences (play_modes.cpp: 0x5E2250, 0x5E2BC0, 0x5E3C50, 0x5E3FE0)
        case 3:
            chainStart(sp);
            break;
        case 5:
        case 6:
        case 9:
            sequenceStart(sp);
            break;
        default:
            break;
    }

    if (sp.tracks.empty() && !sp.sequence) sp.finished = true;
}

// The set resource's file selection state (+0x34 the current slot, +0x3C the weights, made from the files'
// f_Chance by the loader 0x5E9560), made on first use. Its mode flags start with the top bit the
// constructor sets (0x5D64A0) and the data usually keeps (1,511 of the 1,693 random sets): the first
// instance made of a random set draws its current slot and clears the bit (0x5C9260), so the first play of
// such a set isn't always its slot 0.
System::Cursor& System::cursor(const SoundSet& s, u32 key) {
    auto& cp = cursors_[key];
    if (!cp) {
        cp = std::make_unique<Cursor>();
        cp->weights.resize(s.fileCount);
        for (u32 i = 0; i < s.fileCount; i++) cp->weights[i] = i < s.fileDescs.size() ? s.fileDescs[i].chance : 0.0f;
        cp->drawsCurrent = (s.modeFlags & kModeFlagUninitialised) != 0;
    }

    return *cp;
}

// A set instance's creation (0x5C9260, the instance's vt+0x60, which the play runs: 0x5C3860 -> 0x5D6050),
// before its start (0x5C7980, at the next update for a deferred play). Its draws: a random set's first
// instance draws the resource's current slot, then each insert's init (event 0) in resource order: the
// pitch inserts' value (0x5F6B90 -> 0x5F6C10), the pan insert's spread (0x5F2950 -> 0x5F2980), the user
// inserts' first value (0x5CC160). [I] A multi-player's children are made here with the play, where SLib
// makes them when the multi-player starts (0x5DAED0 -> 0x5DB5A0), so the draws of a deferred multi-player
// come before the update's start draws of the plays made first (T66, OT-0223).
void System::createSet(Instance& inst, SetPlay& sp) {
    if (!sp.set) return;
    const SoundSet& s = *sp.set;
    Cursor& c = cursor(s, sp.key);
    if (c.drawsCurrent) {
        c.drawsCurrent = false;  // 0x5C9260 clears the top bit (flags &= 0x7FFFFFFF)
        if (s.playMode == 1) c.current = u32(weightedDraw(c.weights, 0, s.fileCount, Gear::randomTable()));
    }

    sp.sourceChannels = 1;  // +0x124: the first file with a wave's channels, else 1 (and 48 kHz)
    for (u32 slot = 0; slot < s.fileCount && slot < s.files.size() && slot < s.fileTypes.size(); slot++) {
        if (s.fileTypes[slot] != u32(SlibType::Wave)) continue;
        if (const WaveFormat* format = waveFormat(s.files[slot])) {
            sp.sourceChannels = format->channels;
            break;
        }
    }

    updateUsers(inst, sp, 0);  // init (0x5CC160)
}

// 0x5F2980 (the pan insert's event 0): the spread draws of the channels the insert randomises
// (flag 0x100000: the insert's for a source of one channel, else that channel's), two table draws each
void System::panDraw(SetPlay& sp, const Insert& pan) {
    sp.panDraws.fill(0);
    if (sp.sourceChannels < 2) {
        if (pan.flags & 0x100000u) {
            sp.panDraws[0] = random();
            sp.panDraws[1] = random();
        }

        return;
    }

    for (u32 c = 0; c < std::min(sp.sourceChannels, 8u); c++) {
        if (pan.pan.channelFlags[c] & 0x100000u) {
            sp.panDraws[c * 2] = random();
            sp.panDraws[c * 2 + 1] = random();
        }
    }
}

void System::startInstance(Instance& inst) {
    // The start (0x5D5500 with request 1 -> the instance's vt+4): each set admitted and started
    // (0x5C7980), a hole playing (0x5DB770)
    inst.pending = false;
    for (SetPlay& sp : inst.sets) {
        if (!admitSet(inst, sp)) {
            sp.finished = true;
            continue;
        }

        sp.admitted = true;
        sp.startOrder = nextSetOrder_++;
        startSet(sp);
        if (!sp.finished) {
            updateUsers(inst, sp, 4);  // start (sent by 0x5C7980 to the inserts with flag 0x10)
            signalsStart(sp);  // and to the signal inserts (flag 0x30: events 4 and 5)
            registerPropagation(inst, sp);
        }
    }

    if (inst.hole.used) inst.hole.playing = true;
}

void System::registerPropagation(const Instance& inst, SetPlay& sp) {
    // The filter insert's event 0 (0x5F5250): a set whose insert flags have 0x40000000 asks the
    // propagation object for a probe (0x5CFBA0). It is refused while 0x40 are live (+0xAC); the set
    // then has no probe, no cutoff and no mute.
    const Insert* filter = sp.set ? sp.set->insert(Insert::kFilter) : nullptr;
    if (!filter || !(filter->insertFlag & Insert::kFilterPropagation) || !inst.params.positioned) return;
    constexpr size_t kMaxProbes = 0x40;
    size_t live = 0;
    auto count = [&](const Instance& other) {
        if (other.ended) return;
        for (const SetPlay& s : other.sets)
            if (s.propagationRegistered && !s.finished) ++live;
    };

    for (const auto& other : instances_)
        if (other.get() != &inst) count(*other);
    count(inst);
    if (live >= kMaxProbes) return;
    sp.propagationRegistered = true;
    sp.propagation = Propagation::Probe{};  // the probe's reset, 0x5E7860: state 1, no cutoff yet

    // 0x5CFBA0: the probe stands at the instance's place (its +0x3C) and is put on the list of those that step
    sp.propagation.source = sp.propagation.perceived = inst.params.position;
    sp.probeListed = true;
    ++instanceProbes_;
    probes_.push_back(&sp.propagation);

    // 0x5F5250 then writes 0xFFFFD8F0 (-10000 mB) to the insert instance's +0xC: until the probe
    // has its first cutoff the voice is silent
    sp.propagationMb = -10000;
}

}  // namespace LyN::Sound
