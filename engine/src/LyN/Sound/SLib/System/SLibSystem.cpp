#include "Sound/SLib/System/system.h"

#include <functional>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <cstring>
#include <sstream>

#include "Gear/Logging/Log.h"
#include "Sound/SLib/Mixer/attenuation.h"
#include "Sound/SLib/Resources/RandomDraws.h"
#include "Sound/SLib/System/SystemState.h"

namespace LyN::Sound {

namespace {

constexpr u32 kDefaultSceneMix = 0x87006F28;  // _Smx_Config.smx, if default.cfg can't be read
constexpr u32 kDefaultVariables = 0x87006F2A; // Variables_SWITCH.sva, likewise
constexpr u32 kDefaultCategories = 0x87006F2C; // Categories.sca, likewise
constexpr u32 kDefaultMicroConfig = 0x87006F29; // _Mic_Config.mic, likewise
constexpr u32 kDefaultPropagationConfig = 0x8B00EC7D; // Default_Propagation.spo
constexpr int kMaxDepth = 8;                   // nested multi-players

// FUN_005E6650: a fade curve over `duration` seconds at time t; `done` once past its end.
f32 fadeCurve(const LyN::K3D::Curve& c, f32 t, f32 duration, bool& done) {
    f32 x = t;
    if (std::fabs(duration) > 1e-7f) x = (c.maxX - c.minX) * t / duration + c.minX;
    done = c.maxX <= x;
    return c.evaluate(std::clamp(x, c.minX, c.maxX));
}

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

System::InstanceId System::play(u32 key, u32 type, const PlayParams& params) {
    auto inst = std::make_unique<Instance>();
    inst->key = key;
    inst->type = type;
    inst->params = params;
    addChild(*inst, key, type, 0);
    for (SetPlay& sp : inst->sets) createSet(*inst, sp);
    if (params.deferred) {
        // Play flag 0x20 (0x5C3860): the start waits for the next update (0x5C24E0)
        if (inst->sets.empty() && inst->snapshots.empty()) return 0;
        inst->pending = true;
    } else {
        startInstance(*inst);
    }

    // Preserve the flattened child slots: multi-player groups refer to their
    // ranges, including a first child that was refused or ended at start.
    if (std::none_of(inst->sets.begin(), inst->sets.end(), [](const SetPlay& sp) { return !sp.finished; }) &&
        inst->snapshots.empty())
        return 0;
    inst->id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;

    // 0x5C3860: started while a level is paused (+0x68), held at once (0x5D5470), unless exempt
    if (pausedLevels_) {
        for (SetPlay& sp : inst->sets) pauseFlagsSet(sp, pausedLevels_);
        for (Snapshot& s : inst->snapshots) s.pauseFlags |= pausedLevels_ & ~s.exempt;
    }

    applyGains(*inst);
    const InstanceId id = inst->id;
    instances_.push_back(std::move(inst));
    return id;
}

System::InstanceId System::playHole(f32 duration, bool loop, const PlayParams& params) {
    // 0x5C3860 with SLib's hole (DAT_00D9B79C, +0x10 its duration): the instance 0x5DB6E0 (vtable
    // 0xC8C750), its +0xC the loop flag; started at once or by the update (play flag 0x20)
    auto inst = std::make_unique<Instance>();
    inst->params = params;
    inst->hole.used = true;
    inst->hole.loop = loop;
    inst->hole.duration = duration;
    if (params.deferred)
        inst->pending = true;
    else
        startInstance(*inst);
    inst->id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;
    const InstanceId id = inst->id;
    instances_.push_back(std::move(inst));

    return id;
}

void System::destroy(InstanceId id) {
    // SLib vt+8 (0x5C1C20 -> the instance's vt+0x64; a set's 0x5C72B0 releases its tracks at once)
    Instance* inst = find(id);
    if (!inst || inst->ended) return;
    for (SetPlay& sp : inst->sets) {
        signalsEnd(sp);  // 0x5C72B0 releases the set (0x5C83C0) before its voices
        for (Track& t : sp.tracks) mixer_.stop(t.voice);
        sp.finished = true;
    }

    for (Snapshot& s : inst->snapshots) s.state = 0;
    inst->hole.playing = false;
    inst->pending = false;
    inst->ended = true;
}

void System::startDelaySet(InstanceId id, f32 seconds) {
    // 0x5D5820: within 1e-7 of 0 the delay (+0xD0) is cleared (and a waiting start requested again,
    // +0x14 = 1, unless the instance is over: a pending one here); else +0xD0 = the clock + seconds
    Instance* inst = find(id);
    if (!inst || inst->ended) return;
    inst->startDelay = std::fabs(seconds) <= 1e-7f ? 0.0f : seconds;
}

void System::volumeAdd(InstanceId id, Millibel volume) {
    if (Instance* inst = find(id)) inst->frameVolume += volume;
}

Millibel System::committedVolume(InstanceId id) const {
    const Instance* inst = find(id);
    return inst ? inst->committed : 0;
}

System::InstanceId System::playBankItem(u32 bankKey, u32 item, const PlayParams& params) {
    auto b = bank(bankKey);
    if (!b || item >= b->items.size()) return 0;
    const Bank::Item& it = b->items[item];
    return it.key ? play(it.key, it.type, params) : 0;
}

System::InstanceId System::playKitItem(const SoundKit& kit, u32 item, const PlayParams& params, u32 bankIndex) {
    if (!kit.useBank || bankIndex >= kit.banks.size()) return 0;
    return playBankItem(kit.banks[bankIndex], item, params);
}

void System::stop(InstanceId id) {
    Instance* inst = find(id);
    if (!inst || inst->stopping || inst->ended) return;
    inst->stopping = true;
    inst->pending = false;  // a deferred one's start request replaced by the stop's (0x5D5560(2))
    for (SetPlay& sp : inst->sets) {
        if (sp.finished) continue;

        // The set instance's stop (0x5C85F0) by its play mode: a sequence goes on to the file its stop
        // flags give (0x5E3E20 / 0x5E3CB0, 0x5E41B0 / 0x5E40D0), a chain to its tail (0x5E2790, 0x5E35B0);
        // the others' files are stopped
        modeStop(sp);
        updateUsers(*inst, sp, 2);  // stop (0x5CC320)
        if (!sp.set) continue;
        if (const Insert* fo = sp.set->insert(Insert::kFadeOut))
            inst->stopDuration = std::max(inst->stopDuration, fo->duration);
    }

    for (Snapshot& s : inst->snapshots) stopSnapshot(s);
    if (inst->stopDuration <= 0) {
        bool alive = false;
        for (SetPlay& sp : inst->sets) {
            if (sp.seqStopping && !sp.finished) {  // its outro plays on
                alive = true;
                continue;
            }

            for (Track& t : sp.tracks) mixer_.stop(t.voice);
            sp.finished = true;
        }

        if (!alive && !inst->snapshotsAlive()) inst->ended = true;
    }
}

void System::pause(InstanceId id) {
    // 0x5D5470(0x800)
    if (Instance* inst = find(id))
        for (SetPlay& sp : inst->sets) pauseFlagsSet(sp, 0x800);
}

void System::resume(InstanceId id) {
    // 0x5D5930(0x800)
    if (Instance* inst = find(id))
        for (SetPlay& sp : inst->sets) pauseFlagsClear(sp, 0x800);
}

void System::pauseFlagsSet(SetPlay& sp, u32 mask) {
    // 0x5D5470: the exempt levels' bits dropped (0x5D63E0's test); the voices held once a flag is set
    mask &= ~sp.exempt;
    if (sp.pauseFlags == 0 && mask != 0)
        for (Track& t : sp.tracks) mixer_.setPaused(t.voice, true);  // vt+0x58
    sp.pauseFlags |= mask & 0x10000FEFu;
}

void System::pauseFlagsClear(SetPlay& sp, u32 mask) {
    // 0x5D5930: the voices go on once no flag is left
    const u32 before = sp.pauseFlags;
    sp.pauseFlags &= ~(mask & 0x10000FEFu);
    if (before != 0 && sp.pauseFlags == 0)
        for (Track& t : sp.tracks) mixer_.setPaused(t.voice, false);  // vt+0x5C
}

template <class F>
void System::eachPausable(F&& f) {
    // SLib's four instance lists (+0xA4, +0xBBC, +0xAB4, +0x8AC); the instances flagged 0x4000000
    // ([I] none here) left out
    for (auto& ip : instances_) {
        if (ip->ended) continue;
        for (SetPlay& sp : ip->sets) f(sp.levelBits, sp.pauseFlags, sp.exempt, &sp, nullptr);
        for (Snapshot& s : ip->snapshots) f(s.levelBits, s.pauseFlags, s.exempt, nullptr, &s);
    }
}

void System::worldPause(u32 code) {
    // 0xC31AA0's cases 0..3
    switch (code) {
        case 0:
            pauseLevel(0);
            break;
        case 1:
            resumeLevel(0);
            break;
        case 2:
            pauseLevel(1);
            break;
        case 3:
            resumeLevel(1);
            break;
        default:
            break;
    }
}

void System::pauseLevel(u32 l) {
    // 0x5C4070: the time on the fade-out curve where it meets the level's current fade (both integers
    // in mB: CVTTSS2SI stores the level, 0x5C4440), the level fading out, and every instance not
    // exempt from it taking its fade
    PauseLevel& L = pauseLevels_[l];
    L.t = 0;
    if (const auto c = curve(config_.pauseFadeOut[l])) {
        auto at = [&](f32 t) {
            const f32 y = c->evaluate(t) * 100.0f;
            return i32(y <= 0 ? y - 0.5f : y + 0.5f);
        };

        const i32 level = L.level;
        if (level < at(0)) do {
                L.t += 0.016f;
                if (c->maxX <= L.t && L.t != c->maxX) break;
            } while (level < at(L.t));
    }

    L.fade = 1;
    eachPausable([&](u32& levelBits, u32&, u32 exempt, SetPlay*, Snapshot*) {
        if (!(exempt & (4u << l))) levelBits |= 4u << l;
    });
}

void System::resumeLevel(u32 l) {
    // 0x5C4230: the time on the fade-in curve where it meets the fade, the level fading in, unpaused
    // (+0x68), and every instance released (0x5D5930)
    PauseLevel& L = pauseLevels_[l];
    L.t = 0;
    if (const auto c = curve(config_.pauseFadeIn[l])) {
        auto at = [&](f32 t) {
            const f32 y = c->evaluate(t) * 100.0f;
            return i32(y <= 0 ? y - 0.5f : y + 0.5f);
        };

        const i32 level = L.level;
        if (at(0) < level) do {
                L.t += 0.016f;
                if (c->maxX <= L.t && L.t != c->maxX) break;
            } while (at(L.t) < level);
    }

    L.fade = 2;
    pausedLevels_ &= ~(4u << l);
    eachPausable([&](u32&, u32& pauseFlags, u32, SetPlay* sp, Snapshot*) {
        if (sp)
            pauseFlagsClear(*sp, 4u << l);
        else
            pauseFlags &= ~(4u << l);
    });
}

void System::pauseStep(f32 dt) {
    // 0x5C4440, per level: fading out, the time advances over the fade-out curve; at its end (at once
    // without one) the level is paused (+0x68) and every instance not exempt held (0x5C3A00...); fading
    // in, over the fade-in curve, at its end the instances' fade dropped. The level's fade is
    // round(curve(t) x 100), an integer
    for (u32 l = 0; l < 3; ++l) {
        PauseLevel& L = pauseLevels_[l];
        if (L.fade == 0) continue;
        auto round100 = [](f32 y) {
            y *= 100.0f;
            return i32(y <= 0 ? y - 0.5f : y + 0.5f);
        };

        if (L.fade == 1) {
            const auto c = curve(config_.pauseFadeOut[l]);
            L.t += dt;
            if (!c || c->maxX <= L.t) {
                L.t = c ? c->maxX : 1.0f;
                pausedLevels_ |= 4u << l;
                eachPausable([&](u32&, u32& pauseFlags, u32 exempt, SetPlay* sp, Snapshot*) {
                    if (sp)
                        pauseFlagsSet(*sp, 4u << l);
                    else
                        pauseFlags |= (4u << l) & ~exempt;
                });

                L.fade = 0;
            }

            L.level = c ? round100(c->evaluate(L.t)) : -10000;  // 0x5C455F: no curve, the floor
        } else {
            const auto c = curve(config_.pauseFadeIn[l]);
            L.t += dt;
            if (!c || c->maxX <= L.t) {
                L.t = c ? c->maxX : 0.0f;
                eachPausable([&](u32& levelBits, u32&, u32, SetPlay*, Snapshot*) { levelBits &= ~(4u << l); });
                L.fade = 0;
            }

            L.level = c ? round100(c->evaluate(L.t)) : 0;
        }
    }
}

void System::worldReinit() {
    streamer_.levelChanged();  // (the resident waves the new state doesn't open again are let go later)

    // 0x5C0D60 (SLib's reset, unless SLib runs without its engine: the command line's soundnoengine,
    // flag 1 of DAT_00D9B7C0). 0x5C3E60: per level, a fade-in's instances lose its fade, the fades
    // stop and their levels are 0; the paused levels (+0x68 & 0xE) unpaused and every instance
    // released
    for (u32 l = 0; l < 3; ++l) {
        PauseLevel& L = pauseLevels_[l];
        if (L.fade == 2) eachPausable([&](u32& levelBits, u32&, u32, SetPlay*, Snapshot*) { levelBits &= ~(4u << l); });
        L.fade = 0;
        L.level = 0;
    }

    if (const u32 mask = pausedLevels_ & 0xEu) {
        pausedLevels_ &= ~mask;
        eachPausable([&](u32&, u32& pauseFlags, u32, SetPlay* sp, Snapshot*) {
            if (sp)
                pauseFlagsClear(*sp, mask);
            else
                pauseFlags &= ~mask;
        });
    }

    // 0x5C32E0: every instance of the four lists destroyed at once (0x5C3160, 0x5C31C0, 0x5C3280,
    // 0x5C3220: its vt+0x40, then 0x5D5380's vt+0x64 and its state 4), whoever started it: the
    // level's kits and fields start theirs again with their own reinit (Sound/SoundWorld.h), the gamecode
    // its own when it asks. So a dialogue's radio static, which the dialogues' end (0x10298CC0) leaves
    // playing, ends with the world's reinit at the front end's commit.
    for (const auto& ip : instances_)
        if (!ip->ended) destroy(ip->id);

    // 0x5CACD0 (0x5CAC40): the switch manager's values freed, its variables kept: every owner's value,
    // and the global ones (MC_State, Weapon_Level...), are back at their variable's first value
    switches_.clear();
    // The rest of 0x5C0D60 leaves nothing to see here: 0x5C73B0 frees the sequences' node pool (a free
    // list), 0x5C6350 the streams (the voices went with the instances), 0x5CB160 the lists of
    // instances following a switch variable (none shipped), 0x5C5630 the categories' counters (counted
    // from the live instances here)
}

size_t System::heldCount() const {
    size_t n = 0;
    for (const auto& ip : instances_) {
        if (ip->ended) continue;
        bool held = false;
        for (const SetPlay& sp : ip->sets) held |= (sp.pauseFlags & 0xCu) != 0;
        for (const Snapshot& s : ip->snapshots) held |= (s.pauseFlags & 0xCu) != 0;
        n += held;
    }

    return n;
}

Millibel System::pauseFade(u32 levelBits) const {
    // 0x5D59A0, each update of an instance (from 0x5E20C0, 0x5DBF40, 0x5DC530, and the multi-player's
    // vt+0x38): its +0x24 gets the integer +0x7C / +0x80 / +0x84 of each level whose bit (4 << l) it
    // carries, before 0x5D5390 commits +0x24 into the volume
    i64 mb = 0;
    for (u32 l = 0; l < 3; ++l)
        if (levelBits & (4u << l)) mb += pauseLevels_[l].level;

    return clampMb(mb);
}

f32 System::duration(u32 key, u32 type) {
    // the resource's wave (vt+0x14), at most a few levels down
    std::function<u32(u32, u32, int)> waveOf = [&](u32 k, u32 t, int depth) -> u32 {
        if (t == u32(SlibType::Wave)) return k;
        if (t != u32(SlibType::Set) || depth > 4) return 0;
        const std::shared_ptr<const SoundSet> s = set(k);
        if (!s) return 0;
        if (s->playMode == 7) return s->files.empty() ? 0 : waveOf(s->files[0], s->fileTypes[0], depth + 1);
        for (size_t i = 0; i < s->files.size(); i++)
            if (const u32 w = waveOf(s->files[i], s->fileTypes[i], depth + 1)) return w;
        return 0;
    };
    const u32 wave = waveOf(key, type, 0);
    const WaveFormat* f = wave ? waveFormat(wave) : nullptr;

    return f && f->sampleRate ? f32(f->frames()) / f32(f->sampleRate) : 0.0f;
}

bool System::playing(InstanceId id) const {
    const Instance* inst = find(id);
    return inst && !inst->ended;
}

bool System::pending(InstanceId id) const {
    const Instance* inst = find(id);
    return inst && !inst->ended && inst->pending;
}

std::optional<f32> System::playPosition(InstanceId id) const {
    // slib::ai vt+0x78 (0xC32E10) asks the instance's vt+0x18: a set forwards to its wave voice (0x5C8FC0, 1 without one),
    // a wave is 1 (0x5DA460), a multi-player and a scene mix are 0 (0x404A30): those have no clock. vt+0x7C (0xC32F30 ->
    // 0x5D6130) is the voice's position (vt+0x10: 0x5CA3F0 -> 0x5D4A20, the platform voice's samples played, 0x5E80E0)
    // over the wave's rate (the wave info's +0x30); a looping voice's channel 0 is held within the wave's length (0x5CA3F0).
    const Instance* inst = find(id);
    if (!outputPresent_ || !inst || inst->ended) return std::nullopt;
    if (inst->type != u32(SlibType::Set) && inst->type != u32(SlibType::Wave)) return std::nullopt;
    for (const SetPlay& sp : inst->sets) {
        for (const Track& t : sp.tracks) {
            if (!t.voice) continue;
            f64 frames = mixer_.playedFrames(t.voice);

            // [I] A voice that has played out and that SLib has not yet let go (the instance ends at the next update): its
            // samples played stay at the wave's length. The mixer drops the finished voice (playedFrames then reads 0), which
            // would put an event's sound track back to its start for the frame between the end and the update: the track
            // would play its whole cue again (Sondra's cinematic, swamp M09: the sound is 3.84 s, its cue 3.85 s; the event,
            // the dialogue line and the objective that waits on it all ran twice). docs/deviations.md (T332)
            if (frames == 0 && !t.loops && t.frames && !inst->stopping && !sp.finished && !mixer_.playing(t.voice))
                frames = f64(t.frames);
            if (t.loops && t.frames) frames = std::fmod(frames, f64(t.frames));

            return t.formatRate ? f32(frames / f64(t.formatRate)) : 0.0f;
        }
    }

    return 0.0f;
}

std::optional<Gear::Vec3> System::positionOf(InstanceId id) const {
    const Instance* inst = find(id);
    if (!inst || !inst->params.positioned) return std::nullopt;
    return inst->params.position;
}

std::vector<System::InstanceId> System::instances(u32 key) const {
    std::vector<InstanceId> ids;
    for (const auto& inst : instances_)
        if (inst->key == key && !inst->ended) ids.push_back(inst->id);
    return ids;
}

Owner System::owner(InstanceId id) const {
    const Instance* inst = find(id);
    return inst ? inst->params.owner : 0;
}

void System::setPosition(InstanceId id, Gear::Vec3 position) {
    Instance* inst = find(id);
    if (!inst) return;

    // 0x5C8370 (vt+0x1C) first lets go of the keyed probe the set shares (0x5D01C0 with no object: the set's own probe
    // runs again), then 0x5D58A0 stores the position and clears the position object (+0x9C = 0, bone 0xFF)
    if (inst->positionObject)
        for (SetPlay& sp : inst->sets)
            if (sp.probeListed) keyedFollow(sp, nullptr, 0xFF, nullptr);
    inst->positionObject = nullptr;
    inst->positionBone = 0xFF;
    inst->params.position = position;
}

void System::followPosition(InstanceId id, Gear::Vec3 position) {
    if (Instance* inst = find(id)) inst->params.position = position;
}

void System::setVolume(InstanceId id, Millibel volume) {
    if (Instance* inst = find(id)) inst->params.volume = volume;
}

bool System::setParam(InstanceId id, u32 paramId, f32 value) {
    if (paramId - kInstanceParamId < 16) {
        setInstanceParam(id, paramId - kInstanceParamId, value);
        return true;
    }

    if (paramId - kGlobalParamId < 32) {
        gameParams_[paramId - kGlobalParamId] = value;
        return true;
    }

    return false;
}

void System::setInstanceParam(InstanceId id, u32 index, f32 value) {
    Instance* inst = find(id);
    if (inst && index < 16) inst->instanceParams[index] = value;
}

f32 System::instanceParam(InstanceId id, u32 index) const {
    const Instance* inst = find(id);
    return inst && index < 16 ? inst->instanceParams[index] : 0.0f;
}

void System::activateInsert(InstanceId id, u32 index, bool on) {
    Instance* inst = find(id);
    if (!inst || index + 8 >= 24) return;
    for (SetPlay& sp : inst->sets) {
        for (UserState& u : sp.users) {
            if (u.in->type != index + 8) continue;
            if (on) {
                if (u.state == 0 || u.state == 2 || u.state == 3) u.state = 1;
            } else {
                u.state = 0;
                if (u.in->flags & Insert::kUserStopToMin) {
                    if (auto c = curve(u.in->curveKey)) {
                        u.x = c->minX;
                        u.y = c->evaluate(c->minX);
                    }
                }

                if (u.in->flags & Insert::kUserStopState4) u.state = 4;
            }

            break;  // 0x5C6E50 takes the first insert of that type
        }
    }
}

// ---- Inserts ----

// Fade in / out inserts (types 3 and 4): a curve over the insert's duration giving dB
// (In_FastExp.crv / Out_FastExp.crv: x 0..1, y -100..0 dB; 2 s), added as round(y * 100) mB.
// Without its curve a fade is linear in dB.
Millibel System::fade(const Instance& inst, const SetPlay& sp) const {
    if (!sp.set) return 0;
    i64 mb = 0;
    auto dbAt = [&](const Insert& in, f32 t, bool out) {
        t = std::clamp(t, 0.0f, 1.0f);
        auto it = curves_.find(in.curveKey);
        if (it == curves_.end() || !it->second) return out ? -100.0f * t : -100.0f * (1 - t);
        const LyN::K3D::Curve& c = *it->second;

        return c.evaluate(c.minX + (c.maxX - c.minX) * t);
    };

    if (const Insert* fi = sp.set->insert(Insert::kFadeIn); fi && fi->duration > 0 && inst.age < fi->duration) {
        mb += roundAway(dbAt(*fi, inst.age / fi->duration, false) * 100.0f);
    }

    if ((inst.stopping && inst.stopDuration > 0) || (sp.groupStopping && sp.groupStopDuration > 0)) {
        if (const Insert* fo = sp.set->insert(Insert::kFadeOut); fo && fo->duration > 0) {
            const f32 age = inst.stopping ? inst.stopAge : sp.groupStopAge;
            mb += roundAway(dbAt(*fo, age / fo->duration, true) * 100.0f);
        }
    }

    return clampMb(mb);
}

// User inserts (types 8..23, "RTPC"). The source's value (flags byte 0): 1 time since the
// start (accumulated per update), 2 the speed of the instance (|+0x78|, its position's change
// per second: an instance following the player moves with it), 0x33 the distance to the
// listener, 3..18 instance parameter 0..15 (+0xDC), 0x13..0x32 global parameter 0..31.
f32 System::userSource(const Instance& inst, const SetPlay& sp, const UserState& u) const {
    const u32 source = u.in->userSource();
    if (source == 2) return Gear::length(sp.velocity);
    if (source == 0x33)
        return inst.params.positioned ? Gear::length(soundPosition(inst, sp) - listener_.position) : 0.0f;
    if (source - 3 < 16) return inst.instanceParams[source - 3];
    if (source - 0x13 < 32) return gameParams_[source - 0x13];

    return 0.0f;
}

// 0x5CB710: the value onto its target. 1 volume (+0x24 += round(y * 100) mB), 2 pitch (+0x28
// *= y), 0x11 the low-pass frequency (+0x30 = the lower of it and round(y)), 9 the high-pass
// frequency (+0x34 = the higher; +0x30 no higher than 20 kHz). They also set the filter's mode
// (+0x2C, 0 low-pass or 1 high-pass) when no insert has yet: [I] not kept, the mixer runs both
// cutoffs (every one in the data is a zombie voice's low-pass: its set's filter insert, when it has
// one, a low-pass too; docs/deviations.md T66 (5)).
// 5..8 the four aux sends' levels (+0x150..+0x15C; round(y x 100) mB, added to the set's and its bus's send).
// Not applied: 3 / 4 (the two pan coordinates, 5E1DF0 / 5E1E20) and 0x12 (a crossfade of source channels 0 and 2).
void System::userApply(SetPlay& sp, const UserState& u) {
    switch (u.in->userTarget()) {
        case 1: {
            const Millibel change = roundAway(u.y * 100.0f);
            const u32 mask = u.in->insertFlag & 0x1FFu;

            // 0x5CB710: channel count >= 2 and a nonzero insert mask sends
            // the gain to 0x5E1B70 once per selected channel. The unmasked
            // branch adds to the set's common +0x24 instead.
            if (!sp.tracks.empty() && sp.tracks.front().channels >= 2 && mask) {
                for (u32 c = 0; c < sp.userChannelMb.size(); ++c)
                    if (mask & (1u << c)) sp.userChannelMb[c] += change;
            } else {
                sp.userMb += change;
            }

            break;
        }
        case 2:
            sp.pitch *= u.y;
            break;
        case 3: {
            // 0x5CB710: pan coordinate 0. Unmasked, every source channel's value (0x5E1DF0: clamped by the pan
            // code); with a mask on a multichannel source, the masked channels' own (0x5E1D30, clamped to -1..1)
            const u32 mask = u.in->insertFlag & 0x1FFu;
            if (!sp.tracks.empty() && sp.tracks.front().channels >= 2 && mask) {
                for (u32 c = 0; c < sp.userPanChannel.size(); ++c)
                    if (mask & (1u << c)) sp.userPanChannel[c] = std::clamp(u.y, -1.0f, 1.0f);
            } else {
                sp.userPanAll = u.y;
            }

            break;
        }
        case 5:
        case 6:
        case 7:
        case 8:
            // The four aux sends' levels (+0x150..+0x15C, round(y x 100) mB): only for an unmasked insert (or a
            // single channel); a masked one on several channels has no case for them in 0x5CB710
            if (!(sp.tracks.size() && sp.tracks.front().channels >= 2 && (u.in->insertFlag & 0x1FFu)))
                sp.userSendMb[u.in->userTarget() - 5] += roundAway(u.y * 100.0f);

            break;
        case 0x11:
            sp.userLowCut = std::min(sp.userLowCut, u32(i64(std::nearbyint(u.y))));
            break;
        case 9:
            sp.userLowCut = std::min(sp.userLowCut, 20000u);
            sp.userHighCut = std::max(sp.userHighCut, u32(i64(std::nearbyint(u.y))));
            break;
        default:
            break;
    }
}

// The insert's events (0x5CC0D0): 0 init (0x5CC160), 1 update, 2 stop (0x5CC320), 4 start
// (0x5CC2F0); then the state's step: 1 live (0x5CBF30), 2 moving (0x5CBED0), 3 held (apply
// only), 0 / 4 nothing.
void System::userEvent(Instance& inst, SetPlay& sp, UserState& u, int event) {
    const Insert& in = *u.in;
    auto cit = curves_.find(in.curveKey);
    if (cit == curves_.end() || !cit->second) return;
    const LyN::K3D::Curve& c = *cit->second;

    // 0x5CC650: y from v (smoothed) within the curve's x range; out of range by the flags.
    auto evaluate = [&](f32& v) {
        const f32 lo = c.minX, hi = c.maxX, span = hi - lo;
        if (v <= hi && lo <= v) {
            u.y = c.evaluate(v);
            return;
        }

        const f32 bound = v <= hi ? lo : hi;
        if (in.flags & Insert::kUserClamp) {
            v = bound;
            u.y = c.evaluate(v);
            return;
        }

        if ((in.flags & Insert::kUserWrap) && span > 0) {
            if (v < lo) {
                do v += span;
                while (v < lo);
            } else {
                do v -= span;
                while (v > hi);
            }

            u.y = c.evaluate(v);
            return;
        }

        if (in.flags & Insert::kUserHold) {
            v = bound;
            u.y = c.evaluate(v);
            u.state = 3;
            return;
        }

        if (!(in.flags & Insert::kUserMove)) {
            u.state = 0;
            return;
        }

        v = (in.goal - u.y) / in.rate;
        u.state = 2;
    };

    switch (event) {
        case 0: {  // init: the source's value, clamped to the curve, and its y
            const u32 source = in.userSource();
            u.x = source == 1 ? 0.0f : userSource(inst, sp, u);
            u.x = std::min(std::max(u.x, c.minX), c.maxX);
            u.y = c.evaluate(u.x);

            break;
        }
        case 2:  // stop
            if (in.flags & Insert::kUserStopReset) {
                u.state = 0;
                if (in.flags & Insert::kUserStopToMin) {
                    u.x = c.minX;
                    u.y = c.evaluate(c.minX);
                }

                if (in.flags & Insert::kUserStopState4) {
                    u.state = 4;
                    return;
                }
            } else if ((in.flags & Insert::kUserLiveOnStop) && (u.state == 0 || u.state == 2 || u.state == 3)) {
                u.state = 1;
            }

            break;
        case 4:  // start
            if ((in.flags & Insert::kUserLiveOnStart) && (u.state == 0 || u.state == 2 || u.state == 3)) u.state = 1;
            break;
        default:
            break;
    }

    switch (u.state) {
        case 1: {  // live (0x5CBF30)
            if (in.userSource() == 0x33) {
                // 0x5CC3A0: the distance to each micro, unsmoothed; one micro here.
                u.x = userSource(inst, sp, u);
                evaluate(u.x);
                userApply(sp, u);

                break;
            }

            u.x = in.userSource() == 1 ? u.x + dt_ : userSource(inst, sp, u);
            u.s += (u.x - u.s) * in.smooth;
            evaluate(u.s);
            if (u.state != 0) userApply(sp, u);

            break;
        }
        case 2:  // moving to the goal at `rate` per second (0x5CBED0)
            u.y += dt_ * in.rate;
            if ((in.rate > 0 && in.goal <= u.y) || (in.rate < 0 && u.y <= in.goal)) {
                u.state = 3;
                u.y = in.goal;
            }

            userApply(sp, u);
            break;
        case 3:
            userApply(sp, u);
            break;
        default:
            break;
    }
}

// 0x5F6C10 (random_draws.cpp): the last draw belongs to the resource, not to a playing voice
f32 System::resourcePitchDraw(const Insert& in) {
    f32& last = pitchLast_.try_emplace(&in, 1.0f).first->second;  // 0x5F6AD0
    const f32 value = pitchDraw(in, last, Gear::randomTable());
    last = value;
    return in.pitchRatio * value;
}

// 0x5F44E0 for the one micro: the instance's pitch moves by the Doppler factor of the micro's and the source's
// velocities along the line between them, and the relative speed may add a volume (a curve in dB).
//   d = source - micro; L = |d|; rel = micro velocity - source velocity; dot = rel . d
//   factor = clamp(F x dot / (300 L - micro velocity . d) x SND_Doppler + 1, min, max)
//   or, with the radial curve, factor = curve(dot / L)
//   volume += round(100 x curve(+-|rel|)) mB, the sign that of dot
void System::applyDoppler(Instance& inst, SetPlay& sp, const Insert& in) {
    // The exe takes the instance's +0x3C as the source whatever it is; an instance without a position (a sound of
    // the menus) is [I] taken to have none to move relative to
    if (!inst.params.positioned) return;
    const Gear::Vec3 d = soundPosition(inst, sp) - listener_.position;
    const f32 length = Gear::length(d);
    f32 factor = 1.0f;
    f32 speed = 0.0f;

    if (length >= 1e-5f) {
        const Gear::Vec3 rel = micVelocity_ - sp.velocity;
        const f32 along = Gear::dot(rel, d);
        speed = Gear::length(rel);
        if (along < 0.0f) speed = -speed;
        if (!in.dopplerCurve) {
            const f32 denominator = length * 300.0f - Gear::dot(micVelocity_, d);
            const f32 ratio = denominator != 0.0f ? along / denominator : 1.0f;
            factor = in.dopplerFactor * ratio * config_.doppler + 1.0f;
            if (factor < in.dopplerMin) factor = in.dopplerMin;
            if (in.dopplerMax < factor) factor = in.dopplerMax;
        } else if (const auto c = curve(in.dopplerCurve)) {
            factor = c->evaluate(along / length);
        }
    }

    sp.pitch = std::clamp(factor * sp.pitch, 0.001f, 20.0f);
    if (in.dopplerVolumeCurve) {
        if (const auto c = curve(in.dopplerVolumeCurve))
            sp.userMb += std::max<Millibel>(kSilence, roundAway(c->evaluate(speed) * 100.0f));
    }
}

// 0x5F5890 and 0x5F5AD0 for the one micro: the cone's axis is the insert's orientation in the emitter's rotation
// (normalised); the cosine of the angle between it and the direction to the micro goes through 0x5F5E30:
//   inside the inner cosine the curves' first values (0 mB, 20 kHz without curves), outside the outer one their last
//   (-10000 mB, 50 Hz), between them the curves at the fraction of the way out (-10000 t mB, (1 - t) x 20 kHz)
// The volume is added to the voice; a filter curve sets the low-pass (the lower wins).
void System::applyCone(Instance& inst, SetPlay& sp, const Insert& in) {
    if (!inst.params.positioned) return;  // [I] as applyDoppler
    const auto& axes = inst.params.axes;
    const Gear::Vec3 o{in.coneOrientation[0], in.coneOrientation[1], in.coneOrientation[2]};
    Gear::Vec3 axis = axes[0] * o.x + axes[1] * o.y + axes[2] * o.z;
    const f32 axisLength = Gear::length(axis);

    axis = axisLength != 0.0f ? axis * (1.0f / axisLength) : Gear::Vec3{};
    const Gear::Vec3 toMicro = listener_.position - soundPosition(inst, sp);
    const f32 length = Gear::length(toMicro);
    const f32 cosine = length > 1e-7f ? Gear::dot(axis, toMicro * (1.0f / length)) : 1.0f;
    const auto volumeCurve = in.coneVolumeCurve ? curve(in.coneVolumeCurve) : nullptr;
    const auto filterCurve = in.coneFilterCurve ? curve(in.coneFilterCurve) : nullptr;
    auto atMb = [](const LyN::K3D::Curve& c, f32 x) { return roundAway(c.evaluate(x) * 100.0f); };
    auto atHz = [](const LyN::K3D::Curve& c, f32 x) { return i32(std::nearbyint(c.evaluate(x))); };
    auto held = [](const LyN::K3D::Curve& c, f32 x) { return std::min(std::max(x, c.minX), c.maxX); };
    Millibel volume;
    i32 frequency;
    const f32 inside = cosine - in.coneInner;

    if (inside >= 0.0f) {
        volume = volumeCurve ? atMb(*volumeCurve, volumeCurve->minX) : 0;
        frequency = filterCurve ? atHz(*filterCurve, filterCurve->minX) : 20000;
    } else if (cosine < in.coneOuter) {
        volume = volumeCurve ? atMb(*volumeCurve, volumeCurve->maxX) : -10000;
        frequency = filterCurve ? atHz(*filterCurve, filterCurve->maxX) : 50;
    } else {
        const f32 t = inside / (in.coneOuter - in.coneInner);
        volume = volumeCurve ? atMb(*volumeCurve, held(*volumeCurve, t)) : roundAway(t * -10000.0f);
        frequency =
            filterCurve ? atHz(*filterCurve, held(*filterCurve, t)) : i32(std::nearbyint((1.0f - t) * 20000.0f));
    }

    sp.userMb += volume;
    if (filterCurve) sp.userLowCut = std::min(sp.userLowCut, u32(std::max(frequency, 0)));
}

void System::updateUsers(Instance& inst, SetPlay& sp, int event) {
    // +0x24 / +0x28 and the cutoffs +0x30 / +0x34 are rebuilt every update (0x5D5390 resets them to
    // 0, 1, 20 kHz and 50 Hz; the high-pass's 50 counts only in a high-pass mode, so 0 here)
    sp.userMb = 0;
    sp.userChannelMb.fill(0);
    sp.userSendMb.fill(0);
    sp.userPanAll.reset();
    sp.userPanChannel.fill(std::nullopt);
    sp.pitch = 1;
    sp.userLowCut = 20000;
    sp.userHighCut = 0;
    if (!sp.set) return;
    if (event == 0) sp.pitchDraws.clear();
    size_t userIndex = 0, pitchIndex = 0;

    for (const Insert& in : sp.set->inserts) {
        // 0x5C81A0 dispatches in resource order. Type 1 accepts only events 0/1
        // (0x5F6AA0 flags 3); 0x5F6B90 stores once, then multiplies and clamps.
        if (in.type == Insert::kPitch) {
            if (event == 0)
                sp.pitchDraws.push_back(resourcePitchDraw(in));
            else if (event == 1 && pitchIndex < sp.pitchDraws.size())
                sp.pitch = std::clamp(sp.pitch * sp.pitchDraws[pitchIndex], 0.001f, 20.0f);
            ++pitchIndex;
        } else if (in.type == Insert::kDoppler) {
            if (event == 1) applyDoppler(inst, sp, in);
        } else if (in.type == Insert::kCone) {
            if (event == 1) applyCone(inst, sp, in);
        } else if (in.type == Insert::kPan) {
            if (event == 0) panDraw(sp, in);
        } else if (userIndex < sp.users.size() && sp.users[userIndex].in == &in) {
            userEvent(inst, sp, sp.users[userIndex++], event);
        }
    }
}

void System::signalsStart(SetPlay& sp) {
    // 0x5F6DA0 event 4: each signal insert's id is raised on its mask's tracks
    if (!sp.set) return;
    for (size_t i = 0; i < sp.set->inserts.size(); ++i) {
        const Insert& in = sp.set->inserts[i];
        if (in.type == Insert::kSignal) signals_.add({&sp, i}, in.signalTracks, in.signalId);
    }

    sp.signalsRaised = true;
}

void System::signalsEnd(SetPlay& sp) {
    // 0x5F6DA0 event 5, sent by the set instance's release 0x5C83C0 (to the inserts whose flags take bit 5):
    // when the instance finishes (0x5C87A0 moves it to state 2), is destroyed (0x5C72B0), is stopped at once
    // (0x5C7900) or is started again (0x5C7980)
    if (!sp.signalsRaised || !sp.set) return;
    for (size_t i = 0; i < sp.set->inserts.size(); ++i) {
        const Insert& in = sp.set->inserts[i];
        if (in.type == Insert::kSignal) signals_.remove({&sp, i}, in.signalTracks, in.signalId);
    }

    sp.signalsRaised = false;
}

// ---- Scene-mix snapshots ----

// 0x5DBED0: fade out with the tag-5 curve over mf_OutTime, or end at once without one; the
// mf_Time timer is re-armed.
void System::stopSnapshot(Snapshot& s) {
    if (s.state == 0 || s.state == 3) return;
    if (!s.mix->fadeOutCurve) {
        s.state = 0;
        return;
    }

    s.state = 3;
    s.t = 0;
    s.timer = s.mix->time;
}

// 0x5DBF40 then 0x5DFB20 per group: the fade in / on / fade out state, a weight (the linear
// gain of the instance's volume plus the fade), and each group's level times the weight added
// to that bus. Overriding groups (0x5DF0B0), non-filter group inserts and per-file overrides
// aren't applied.
void System::updateSnapshot(Instance& inst, Snapshot& s, f32 dt) {
    if (s.state == 0) return;
    if (s.stopRequested) {
        // 0x5D5500, at the start of the instance's update: the stop the last update asked for
        s.stopRequested = false;
        stopSnapshot(s);
        if (s.state == 0) return;
    }

    if (s.timer != 0) {
        s.timer -= dt;
        if (s.timer <= 0) {
            s.timer = 0;
            s.stopRequested = true;  // FUN_005D5560(2) only asks: the stop runs at the next update (0x5D5500)
        }
    }

    const SceneMix& mix = *s.mix;
    bool done = false;
    auto curveMb = [&](u32 key, f32 duration) -> Millibel {
        auto it = curves_.find(key);
        if (!key || it == curves_.end() || !it->second) {
            done = true;
            return 0;
        }
        const f32 y = fadeCurve(*it->second, s.t, duration, done) * 100.0f;
        return 0.0f < y ? i32(y + 0.5f) : i32(y - 0.5f);
    };

    bool ending = false;
    switch (s.state) {
        case 1:
            s.fade = curveMb(mix.fadeInCurve, mix.inTime);
            s.t += dt;
            if (done) s.state = 2;
            break;
        case 2:
            s.t = 0;
            s.fade = 0;
            break;
        case 3:
            s.fade = curveMb(mix.fadeOutCurve, mix.outTime);
            s.t += dt;
            ending = done;
            break;
    }

    // 0x5DBF40: the weight is the linear gain of the instance's level register (+0x24: what the callers added to it
    // this update, a sound field's progression through its bind, 0x6DBDC0, among them) plus its volume (+0x1C), and
    // the fade is added to the register first
    i64 volume = i64(inst.params.volume) + inst.frameVolume + s.fade;
    if (mix.paramVolume.present) {
        // 0x5DBF40 -> 0x5EF6D0, before the weight is taken: tag 19's curve of a game value (mix_param_volume.h)
        const auto paramCurve = curve(mix.paramVolume.curveKey);
        volume +=
            stepParamVolume(s.paramVolume, mix.paramVolume, paramCurve.get(), {inst.instanceParams, gameParams_}, dt);
    }

    if (mix.nearFar) {
        // 0x5DBB80, called by 0x5DBF40 before its final weight: the loudest micro's
        // linear near/far distance ramp, converted to mB. There is one FPS micro here.
        const f32 distance = Gear::length(listener_.position - inst.params.position);
        if (distance > mix.near)
            volume += distance < mix.far ? linearToMb((mix.far - distance) / (mix.far - mix.near)) : kSilence;
    }

    s.weight = mbToLinear(clampMb(volume));
    s.weight = mixDucking_.cap(mix, s.weight);  // 0x5D68F0: the instances of one flagged mix weigh 1 at most
    for (const SceneMix::Group& g : mix.groups) {
        if (!g.defined) continue;
        if (mix.excludedFiles && mixFiles_.registerExcluded(mix)) {
            // 0x5DFB20: the snapshot that holds the excluded-file registry keeps its levels apart (+0x2014)
            if (!(g.flags & 1)) exclusionOffsets_[g.id] = clampMb(roundAway(f32(g.level) * s.weight));
        } else if (!(g.flags & 1)) {
            busOffsets_[g.id] += clampMb(roundAway(f32(g.level) * s.weight));
        }

        // 0x5DBF40 writes the snapshot weight into every group insert's +8 before
        // 0x5DFB20 registers it. A higher-priority insert of the same type replaces an
        // active one; an equal-priority insert leaves the first one in place.
        for (const SceneMix::GroupInsert& in : g.inserts) {
            if (in.type == 0 || in.type == 2) {
                groupInserts_.add(in.type, g.id, mix.priority, in.data, s.weight);  // 0x5DFB20
                continue;
            }

            if (in.type != 1 || in.data.empty()) continue;
            auto [it, added] = busLowpasses_.try_emplace(g.id);
            if (added || mix.priority > it->second.priority) it->second = {mix.priority, in.data[0], s.weight};
        }
    }

    if (mix.mixFiles) mixFiles_.add(mix, s.weight);  // 0x5E04B0, after the groups, with the capped weight
    if (ending) s.state = 0;  // FUN_005D5910: ended (its last levels still count this frame)
}

Millibel System::busOffset(u32 group) const {
    auto it = busOffsets_.find(group);
    return it == busOffsets_.end() ? 0 : clampMb(it->second);
}

Millibel System::busLevel(u32 group) const {
    i64 sum = 0;
    u32 id = group;
    for (int depth = 0; depth < 16; depth++) {  // the tree is shallow; guards against cycles
        const SceneMix::Group* g = sceneMix_.find(id);
        if (!g) break;
        sum += g->level;
        if (!busOffsets_.empty()) sum += busOffset(id);
        if (const auto it = exclusionOffsets_.find(id); it != exclusionOffsets_.end()) sum += it->second;
        if (g->output >= 0x80000000u || g->output == g->id) break;
        id = g->output;
    }

    return clampMb(sum);
}

Millibel System::setBusLevel(u32 group, u32 setKey) const {
    // 0x5E0190: a set the registered snapshot excludes reads the buses without that snapshot's levels
    // (the table 0x5DF210 commits at +0x2014); then its file's record from the snapshots' per-file levels
    Millibel base = busLevel(group);
    if (mixFiles_.excludes(setKey) && !exclusionOffsets_.empty()) {
        i64 sum = 0;
        u32 id = group;
        for (int depth = 0; depth < 16; depth++) {
            const SceneMix::Group* g = sceneMix_.find(id);
            if (!g) break;
            sum += g->level + busOffset(id);
            if (g->output >= 0x80000000u || g->output == g->id) break;
            id = g->output;
        }

        base = clampMb(sum);
    }

    return mixFiles_.level(setKey, base);
}

// ---- Per frame ----

void System::applyGains(Instance& inst) {
    for (SetPlay& sp : inst.sets) {
        // +0x3C: the probe's perceived point once it has one (0x5D5CE0)
        const Gear::Vec3 where = soundPosition(inst, sp);
        const Insert* v3 = sp.set ? sp.set->insert(Insert::kVolume3d) : nullptr;
        const Insert* panInsert = sp.set ? sp.set->insert(Insert::kPan) : nullptr;
        const Insert* filter = sp.set ? sp.set->insert(Insert::kFilter) : nullptr;
        const bool is3d = v3 && inst.params.positioned;
        i64 mb = i64(sp.volume) + inst.params.volume + inst.frameVolume + fade(inst, sp) +
                 clampMb(sp.userMb + sp.urgentMb) + pauseFade(sp.levelBits);

        if (sp.set) mb += setBusLevel(sp.set->group, sp.key);

        // 0x5CA040: a group send cannot introduce a slot absent from the set. Override replaces the set send;
        // otherwise their levels add in mB. Slot 0 feeds the room reverb, slot 1 the echo.
        auto auxSend = [&](u32 slot, const AuxBus& bus) -> f32 {
            if (!sp.set || !sp.set->auxSends[slot].present) return 0.0f;
            const auto group = bus.groupSend(sceneMix_, sp.set->group);
            const auto& source = sp.set->auxSends[slot];
            auto sendLevel = [&](const auto& send) {
                if (!(send.flags & 4) || !inst.params.positioned) return send.level;
                const auto c = curve(send.curveKey);
                if (!c) return send.level;
                // 0x5C9F10 / 0x5E10A0: loudest micro's distance curve, in dB.
                const f32 distance = Gear::length(where - listener_.position);
                return roundAway(c->evaluate(std::clamp(distance, c->minX, c->maxX)) * 100.0f);
            };
            const i64 level =
                (group.present && (group.flags & 1) ? sendLevel(group)
                                                    : i64(sendLevel(source)) + (group.present ? group.level : 0)) +
                sp.userSendMb[slot];
            return mbToLinear(clampMb(level));
        };

        const f32 wetSend = auxSend(0, reverbBus_);
        const f32 echoSend = auxSend(1, echoBus_);
        sp.wetSend = wetSend;
        sp.echoSend = echoSend;
        if (is3d) {
            // 0x5F3830: the per-axis curves of a version-3 insert (resource +0x14..), when its keys name one
            std::array<const LyN::K3D::Curve*, 3> axisCurves{};
            std::array<std::shared_ptr<const LyN::K3D::Curve>, 3> held;
            for (u32 axis = 0; axis < 3; axis++) {
                if (!v3->volume3d.curves[axis]) continue;
                held[axis] = curve(v3->volume3d.curves[axis]);
                axisCurves[axis] = held[axis].get();
            }

            // 0x5F3DC0: the set's bus's type-2 group insert scales the distances (0x5E0430 finds it)
            Volume3dScale scale;
            bool scaled = false;
            if (sp.set) {
                if (const ActiveGroupInsert* g = groupInserts_.resolve(2, sp.set->group, sceneMix_)) {
                    scale = {g->values[0], g->values[1], g->values[2], g->values[3], g->weight};
                    scaled = true;
                }
            }

            mb += attenuation(v3->volume3d, where, inst.params.axes, listener_.position, config_.rolloff, axisCurves,
                              scaled ? &scale : nullptr);
        }

        const bool matrixPan = panInsert != nullptr;

        // 0x5F26E0: the set's bus's type-0 group insert moves the pan bounds
        PanBoundsOverride panOverride;
        bool panOverridden = false;
        if (matrixPan && sp.set) {
            if (const ActiveGroupInsert* g = groupInserts_.resolve(0, sp.set->group, sceneMix_)) {
                panOverride = {g->values, g->weight};
                panOverridden = true;
            }
        }

        const auto positioned =
            matrixPan && inst.params.positioned
                ? positionedPan(panInsert->pan, panInsert->flags, where, listener_.position, listener_.forward,
                                listener_.up, panThresholds_, v3 ? &v3->volume3d : nullptr, inst.params.axes,
                                panOverridden ? &panOverride : nullptr)
                : std::array<PanPair, 8>{};
        u32 lowpass = 20000, highpass = 0;

        if (filter) {
            // 0x5F52A0: the nested filter's mode 0 uses the low cutoff, 1 the high
            // cutoff, 2 both. Curves are evaluated at source-micro distance; with our
            // single listener the executable's weighted mean over micros is that value.
            const u32 mode = filter->version >= 4 ? filter->filterFrequencies[0] : 0;
            auto cutoff = [&](u32 base, u32 curveKey) -> u32 {
                if (!curveKey || !inst.params.positioned) return base;
                const auto c = curve(curveKey);
                if (!c) return base;
                const f32 distance = std::max(0.01f, Gear::length(where - listener_.position));
                return u32(std::clamp(roundAway(c->evaluate(std::clamp(distance, c->minX, c->maxX))), 0, 20000));
            };
            if (mode == 0 || mode == 2) lowpass = cutoff(filter->lowFrequencyCut, filter->curveKey);
            if (mode == 1 || mode == 2) highpass = cutoff(filter->filterFrequencies[2], filter->highCurveKey);
        }

        if (filter && (filter->insertFlag & 0x80000000u) && inst.params.positioned && occlusion_) {
            if (const u32 fieldHz = occlusion_(where)) {
                // 0x5F52A0: the callback's value is clamped to the insert's floor and 20 kHz,
                // then the lowest of it and the set's own low-frequency cut wins.
                lowpass = std::min(lowpass, std::clamp(fieldHz, filter->occlusionFrequency, 20000u));
            }
        }

        if (filter && sp.propagationRegistered) {
            // 0x5F5250 opts this set into propagation; 0x5F52A0 -> 0x5CF1F0 reads its probe's +0x1D0,
            // 0 until the probe's first result (no limit then), clamped to the filter insert's floor,
            // then the lesser cutoff wins. The insert instance's +0xC (-10000 at the start, a quarter
            // each update once the cutoff exists, update()) goes into the level register all the while.
            if (sp.propagation.cutoff != 0)
                lowpass = std::min(lowpass, std::clamp(sp.propagation.cutoff, filter->occlusionFrequency, 20000u));
            mb += sp.propagationMb;
        }

        if (sp.set && sp.set->insert(Insert::kMicAngle)) {
            // The micros' angle insert (0x5F6450, its update event): a level on the micro and a cutoff
            Millibel angleLevel = 0;
            u32 angleCutoff = 0;
            if (microAngle(*sp.set, inst.params.positioned ? where : Gear::Vec3{}, angleLevel, angleCutoff)) {
                mb += angleLevel;
                lowpass = std::min(lowpass, angleCutoff);
            }
        }

        // The user inserts' cutoffs (0x5CB710 into +0x30 / +0x34): the lowest low-pass and the
        // highest high-pass win (0x5F52A0); a zombie's helmet (instance parameter 10) muffles its
        // voice this way (docs/formats/sound.md, User inserts)
        lowpass = std::min(lowpass, sp.userLowCut);
        highpass = std::max(highpass, sp.userHighCut);
        if (filter && sp.set) {
            // 0x5DF210 resolves a bus's active insert through its parent buses. The
            // type-1 insert is a low-pass target: 0x5F52A0 interpolates the set's
            // final cutoff toward that target using the snapshot's linear weight.
            u32 group = sp.set->group;
            sp.preBusLowpass = lowpass;
            sp.busInsertHz = 0;
            for (int depth = 0; depth < 16; depth++) {
                if (const auto it = busLowpasses_.find(group); it != busLowpasses_.end()) {
                    sp.busInsertHz = it->second.frequency;
                    sp.busInsertWeight = it->second.weight;
                    lowpass = u32(std::clamp(
                        roundAway(f32(lowpass) + (f32(it->second.frequency) - f32(lowpass)) * it->second.weight), 0,
                        20000));

                    break;
                }

                const SceneMix::Group* parent = sceneMix_.find(group);
                if (!parent || parent->output >= 0x80000000u || parent->output == group) break;
                group = parent->output;
            }
        }

        for (Track& t : sp.tracks) {
            const auto pan = !matrixPan ? std::array<PanPair, 8>{}
                             : inst.params.positioned
                                 ? positioned
                                 : unpositionedPan(panInsert->pan, panInsert->flags, t.channels, sp.panDraws);
            const Millibel common = clampMb(mb + t.fileVolume);
            t.level = kSilence;
            std::vector<f32> matrix(size_t(t.channels) * 2, 0.0f);
            for (u32 c = 0; c < t.channels; c++) {
                const Millibel channel = clampMb(common + (c < sp.userChannelMb.size() ? sp.userChannelMb[c] : 0));
                t.level = std::max(t.level, channel);
                const f32 g = sp.emulated ? 0.0f : mbToLinear(channel);

                // A user insert's pan coordinate (target 3) on a set with no pan insert: every shipped set that has
                // one is such a set (the pan insert's own values would win over it)
                const std::optional<f32> userPan =
                    c < sp.userPanChannel.size() && sp.userPanChannel[c] ? sp.userPanChannel[c] : sp.userPanAll;
                if (!panInsert && userPan) {
                    const PanPair pair = panFromCoordinate(*userPan);
                    matrix[size_t(c) * 2] = g * pair.left;
                    matrix[size_t(c) * 2 + 1] = g * pair.right;
                } else if (matrixPan && c < pan.size()) {
                    matrix[size_t(c) * 2] = g * pan[c].left;
                    matrix[size_t(c) * 2 + 1] = g * pan[c].right;
                } else if (t.channels == 1) {
                    matrix[0] = matrix[1] = g;
                } else {
                    matrix[size_t(c) * 2 + (c & 1)] = g;
                }
            }

            mixer_.setMatrix(t.voice, matrix);
            t.left = matrix.size() >= 2 ? matrix[0] : 0.0f;
            t.right = matrix.size() >= 2 ? matrix[1] : 0.0f;
            mixer_.setPitch(t.voice, sp.pitch);

            // 0x5D5390 writes the pitched integer frequency to the instance's +0x128,
            // which limitation 3 compares on the next admission (0x5C8F60).
            t.rate = u32(roundAway(f32(t.formatRate) * std::clamp(sp.pitch, 0.001f, 20.0f)));
            mixer_.setFilter(t.voice, f32(lowpass), f32(highpass), config_.filterResonanceFactor);
            t.lowpass = lowpass;
            t.highpass = highpass;
            mixer_.setReverbSend(t.voice, mbToLinear(t.level) * wetSend);
            mixer_.setEchoSend(t.voice, mbToLinear(t.level) * echoSend);
        }
    }
}

void System::update(f32 dt, f32 wallDt) {
    dt_ = dt;
    wallDt_ = wallDt < 0 ? dt : wallDt;

    // 0x5E0880: the micro's velocity from its position, held to SND_MicAccMax per second of change
    {
        const f32 limit = dt * config_.micAccMax;
        const f32 inverse = dt > 0 ? 1.0f / dt : 0.0f;
        auto follow = [&](f32 position, f32 last, f32 velocity) {
            const f32 raw = (position - last) * inverse;
            return std::min(std::max(raw, velocity - limit), velocity + limit);
        };

        micVelocity_ = {follow(listener_.position.x, micLastPosition_.x, micVelocity_.x),
                        follow(listener_.position.y, micLastPosition_.y, micVelocity_.y),
                        follow(listener_.position.z, micLastPosition_.z, micVelocity_.z)};
        micLastPosition_ = listener_.position;
    }

    // 0x5C1EC0 runs the propagation update (0x5CD310: every probe takes its state) before the instances'
    // update (0x5C24E0), which starts a deferred instance and runs the filters (0x5F52A0): a voice's probe
    // has its first step on the update after the one its filter insert registered it in, and a voice
    // started by the gamecode before this call has it on this one
    propagationUpdate(dt);

    // 0x5C24E0's start requests: a deferred instance (play flag 0x20) starts on an update after its
    // play, the first its start delay (+0xD0) is over at; a held one (pause flags) waits
    for (auto& ip : instances_) {
        Instance& inst = *ip;
        if (!inst.pending || inst.ended) continue;
        const bool held =
            std::any_of(inst.sets.begin(), inst.sets.end(), [](const SetPlay& sp) { return sp.pauseFlags != 0; }) ||
            std::any_of(inst.snapshots.begin(), inst.snapshots.end(),
                        [](const Snapshot& s) { return s.pauseFlags != 0; });

        if (held) continue;
        if (inst.startDelay > 1e-7f) {
            inst.startDelay -= wallDt_;  // (a wall-clock time, 0x5D5820 against 0x462670)
            continue;
        }

        inst.startDelay = 0;
        startInstance(inst);
    }

    // Snapshots first, so every voice this frame hears the buses they set.
    busOffsets_.clear();
    exclusionOffsets_.clear();
    mixDucking_.begin();
    mixFiles_.begin();
    groupInserts_.begin();
    reverbBus_.begin(sceneMix_);
    echoBus_.begin(sceneMix_);
    busLowpasses_.clear();
    for (auto& ip : instances_) {
        if (ip->ended || ip->pending) continue;
        for (Snapshot& s : ip->snapshots) {
            if (s.pauseFlags) continue;  // held (0x5C24E0 skips it): no update, no contribution
            updateSnapshot(*ip, s, dt);
            if (!s.mix || s.state == 0 || s.weight <= 0) continue;
            reverbBus_.contribute(*s.mix, s.weight);
            echoBus_.contribute(*s.mix, s.weight);
        }
    }

    const auto auxCurve = [this](u32 key) { return key ? curve(key) : nullptr; };
    mixer_.setReverb(reverbBus_.update(dt, sceneMix_, auxCurve));
    echoBus_.update(dt, sceneMix_, auxCurve);
    mixer_.setEcho(echoBus_.echo());
    for (auto& ip : instances_) {
        Instance& inst = *ip;
        if (inst.ended) continue;
        if (inst.pending) {  // not started yet (its delay): nothing plays, and its +0x24 isn't kept
            inst.frameVolume = 0;
            continue;
        }

        // 0x5C24E0 updates only the instances without pause flags (+0x18): held, an instance whose
        // live sets and snapshots are all held isn't (one with none left still ends below)
        const bool anyHeld = std::any_of(inst.sets.begin(), inst.sets.end(),
                                         [](const SetPlay& sp) { return sp.pauseFlags != 0 && !sp.finished; }) ||
                             std::any_of(inst.snapshots.begin(), inst.snapshots.end(),
                                         [](const Snapshot& s) { return s.pauseFlags != 0 && s.state != 0; });
        const bool held = anyHeld &&
                          std::all_of(inst.sets.begin(), inst.sets.end(),
                                      [](const SetPlay& sp) { return sp.pauseFlags != 0 || sp.finished; }) &&
                          std::all_of(inst.snapshots.begin(), inst.snapshots.end(),
                                      [](const Snapshot& s) { return s.pauseFlags != 0 || s.state == 0; });

        if (held) {
            inst.frameVolume = 0;  // [I] SLib doesn't commit a held instance's +0x24 (its callers don't add then)
            continue;
        }

        inst.age += dt;
        if (inst.hole.playing) {
            // 0x5DB840: the hole's time by the frame time (+0x182C); without the loop flag it's over
            // at its duration
            inst.hole.t += dt;
            if (!inst.hole.loop && inst.hole.duration <= inst.hole.t) {
                inst.hole.t = inst.hole.duration;
                inst.hole.playing = false;
            }
        }

        // 0x5D5CE0 (SLib +0x1830 taken as 1 / frame time), per set instance, from the place it has (its probe's perceived
        // point once it has one).
        for (SetPlay& sp : inst.sets) {
            const Gear::Vec3 where = soundPosition(inst, sp);
            if (sp.hasLastPosition && dt > 0) {
                sp.velocity = (where - sp.lastPosition) * (1.0f / dt);
            } else {
                sp.velocity = {};
                sp.hasLastPosition = true;
            }

            sp.lastPosition = where;
        }

        if (inst.params.positioned)
            for (SetPlay& sp : inst.sets) {
                if (sp.finished || !sp.propagationRegistered) continue;

                // 0x5F52A0, once the probe has a cutoff (its step is above, 0x5CD310 runs first): the
                // insert instance's +0xC >>= 2 (an arithmetic shift: -10000, -2500, -625, -157, -40,
                // -10, -3, then -1 for good), then the level register adds it
                if (sp.propagation.cutoff != 0 && sp.propagationMb != 0) sp.propagationMb >>= 2;
            }
        if (inst.stopping && !inst.sets.empty()) {
            inst.stopAge += dt;
            if (inst.stopAge >= inst.stopDuration) {
                for (SetPlay& sp : inst.sets) {
                    // A sorted sequence's outro plays to its end without a fade-out; with one it ends
                    // with the fade (the insert's end, 0x5F4D00 -> 0x5C7900)
                    if (sp.seqStopping && inst.stopDuration <= 0) continue;
                    for (Track& t : sp.tracks) mixer_.stop(t.voice);
                    sp.finished = true;
                }
            }
        }

        bool any = false;
        for (SetPlay& sp : inst.sets) {
            if (sp.finished) continue;
            if (sp.pauseFlags) {  // held
                any = true;
                continue;
            }

            if (sp.set && sp.set->group < kGroupStates) ++groupCounts_[sp.set->group];  // 0x5C8A20's +0x2E94 count
            if (sp.groupStopping) {
                sp.groupStopAge += dt;
                if (sp.groupStopAge >= sp.groupStopDuration) {
                    for (const Track& t : sp.tracks) mixer_.stop(t.voice);
                    sp.finished = true;
                    continue;
                }
            }

            chainFeed(sp);  // a chain's queue, a few files ahead (0x5E2A90, 0x5E39B0)
            virtualise(sp);  // 0x5C8CC0, from the levels of the last update
            urgentUpdate(sp);  // 0x5C8A20's end
            if (sp.finished) continue;
            bool playing = false;
            for (const Track& t : sp.tracks) playing |= mixer_.playing(t.voice);
            if (!playing && sp.seqStopping && sp.sequence) {
                // A stopped sequence: its file over (0x5E3E60 / 0x5E41F0 in state 3 -> 0x5E3CB0 / 0x5E40D0)
                if (sp.wait > 0) {
                    sp.wait -= dt;
                } else if (!sequenceStopNext(sp)) {
                    sp.finished = true;
                }
            } else if (!playing) {
                if (sp.sequence && !inst.stopping && !sp.groupStopping) {
                    if (sp.wait > 0) {
                        sp.wait -= dt;
                    } else {
                        sequenceAdvance(sp);
                    }
                } else {
                    sp.finished = true;  // (a chain: its queue played to the end)
                }
            }

            if (!sp.finished) updateUsers(inst, sp, 1);
            any |= !sp.finished;
        }

        for (Instance::MultiGroup& group : inst.multiGroups) {
            if (group.stopSent) continue;
            bool firstAlive = false;
            for (size_t i = group.setBegin; i < group.firstSetEnd; ++i) firstAlive |= !inst.sets[i].finished;
            for (size_t i = group.snapshotBegin; i < group.firstSnapshotEnd; ++i)
                firstAlive |= inst.snapshots[i].state != 0;
            if (firstAlive) continue;
            group.stopSent = true;

            // 0x5DB2F0 calls 0x5D5560(2) on each child.  Sets receive
            // their stop inserts, while snapshots take 0x5DBED0's fade-out.
            for (size_t i = group.setBegin; i < group.setEnd; ++i) {
                SetPlay& sp = inst.sets[i];
                if (sp.finished || sp.groupStopping) continue;
                updateUsers(inst, sp, 2);
                const bool played = modeStop(sp);  // a sequence or a chain goes on by its stop (0x5C85F0)
                sp.groupStopping = true;
                if (sp.set) {
                    if (const Insert* fo = sp.set->insert(Insert::kFadeOut)) sp.groupStopDuration = fo->duration;
                }

                if (played && sp.groupStopDuration <= 0) {
                    sp.groupStopping = false;
                } else if (sp.groupStopDuration <= 0) {
                    for (const Track& t : sp.tracks) mixer_.stop(t.voice);
                    sp.finished = true;
                }
            }

            for (size_t i = group.snapshotBegin; i < group.snapshotEnd; ++i) stopSnapshot(inst.snapshots[i]);
        }

        any = std::any_of(inst.sets.begin(), inst.sets.end(), [](const SetPlay& sp) { return !sp.finished; });
        if (!any && !inst.snapshotsAlive() && !inst.hole.playing) {
            inst.ended = true;
            continue;
        }

        applyGains(inst);

        // 0x5D5390's commit: +0x128 = +0x1C + +0x24, then +0x24 cleared
        if (!inst.sets.empty())
            inst.committed = clampMb(i64(inst.sets.front().volume) + inst.params.volume + inst.frameVolume +
                                     clampMb(inst.sets.front().userMb + inst.sets.front().urgentMb));
        inst.frameVolume = 0;
    }

    for (auto& inst : instances_)
        for (SetPlay& sp : inst->sets)
            if (sp.finished || inst->ended) {
                signalsEnd(sp);

                // 0x5C72C9 / 0x5C74E8 -> 0x5D0630: the instance's probe goes, a keyed one is let go of
                probeRelease(sp);
            }
    instances_.erase(std::remove_if(instances_.begin(), instances_.end(), [](const auto& i) { return i->ended; }),
                     instances_.end());
    commitGroupStates();
    pauseStep(dt);  // 0x5C1EC0's 0x5C4440, after the lists' updates
}

// 0x5DF210's tail: each group's count is added to every group above it (the groups in the scene mix's order, so
// a parent listed after its child counts the child twice: only zero or not is read), then this update's counts
// become the committed ones the sound kits read and the next update's start from zero
void System::commitGroupStates() {
    for (const SceneMix::Group& g : sceneMix_.groups) {
        if (!g.defined || g.id >= kGroupStates || groupCounts_[g.id] == 0) continue;
        u32 parent = g.output;
        for (int depth = 0; parent < kGroupStates && depth < int(kGroupStates); depth++) {
            groupCounts_[parent] = u16(groupCounts_[parent] + groupCounts_[g.id]);
            const SceneMix::Group* above = sceneMix_.find(parent);
            if (!above) break;
            parent = above->output;
        }
    }

    groupState_ = groupCounts_;
    groupCounts_.fill(0);
}

bool System::customLimitHolds(u32 kitKey, u16 playCount, u16 playLimit) {
    u32 total = playCount;
    if (const auto it = customLimits_.find(kitKey); it != customLimits_.end()) total += it->second;  // 0x00B7E870

    // 0x6E1690's register
    customLimits_[kitKey] = total;
    return total <= playLimit;
}

void System::render(f32* out, u32 frames) {
    if (!background_) streamer_.flush();
    mixer_.render(out, frames);
}

std::string System::describe(InstanceId id) const {
    const Instance* inst = find(id);
    if (!inst) return "";
    std::string s;
    for (const SetPlay& sp : inst->sets) {
        if (!sp.admitted && !inst->pending) continue;  // (a deferred play names its sets before its start admits them)
        if (!s.empty()) s += ", ";
        s += lib_.nameOf(sp.key);
        if (sp.set) s += Gear::format(" (%d mB, bus %u)", sp.volume, sp.set->group);
    }

    for (const Snapshot& snap : inst->snapshots) {
        if (!s.empty()) s += ", ";
        s += "snapshot " + lib_.nameOf(snap.key);
    }

    return s;
}

std::vector<System::InstanceId> System::liveInstances() const {
    std::vector<InstanceId> out;
    for (const auto& ip : instances_)
        if (!ip->ended) out.push_back(ip->id);
    return out;
}

std::vector<System::VoiceInfo> System::voices(InstanceId id) const {
    std::vector<VoiceInfo> out;
    const Instance* inst = find(id);
    if (!inst) return out;

    for (const SetPlay& sp : inst->sets) {
        if (!sp.admitted) continue;
        for (const Track& t : sp.tracks) {
            VoiceInfo v;
            v.setKey = sp.key;
            v.waveKey = t.waveKey;
            v.bus = sp.set ? sp.set->group : 0;
            v.level = t.level;
            v.userVolume = clampMb(sp.userMb);
            v.pitch = sp.pitch;
            v.lowpass = t.lowpass;
            v.highpass = t.highpass;
            v.userLowCut = sp.userLowCut;
            v.left = t.left;
            v.right = t.right;
            v.wetSend = sp.wetSend;
            v.echoSend = sp.echoSend;
            if (sp.propagationRegistered) {
                v.probed = true;
                v.keyed = sp.propagation.keyObject != nullptr;
                v.blocked = sp.propagation.blocked;
                v.probeCutoff = sp.propagation.cutoff;
                v.probeState = sp.propagation.state;
                v.probeMute = sp.propagationMb;
                v.probeListener = sp.propagation.listener;
                v.probeSource = sp.propagation.source;
            }

            v.preBusLowpass = sp.preBusLowpass;
            v.busInsertHz = sp.busInsertHz;
            v.busInsertWeight = sp.busInsertWeight;
            out.push_back(v);
        }
    }

    for (const Snapshot& snap : inst->snapshots) {
        if (snap.state == 0) continue;
        VoiceInfo v;
        v.setKey = snap.key;
        v.snapshot = true;
        v.weight = snap.weight;
        v.level = snap.fade;
        out.push_back(v);
    }

    return out;
}

// ---- Gamecode helpers ----

bool playing(const System& system, const InstanceList& list) {
    return std::any_of(list.ids.begin(), list.ids.end(), [&](System::InstanceId id) { return system.playing(id); });
}

void stop(System& system, InstanceList& list) {
    for (System::InstanceId id : list.ids) {
        if (list.item != -1 && system.playing(id)) system.stop(id);
    }

    list.item = -1;
}

System::InstanceId ItemPlayer::play(InstanceList& list, const SoundKit& kit, u32 item, const PlayParams& params,
                                    i32 switchVariable, i32 switchValue, bool force) {
    // FUN_10039F00: no restart while the list's item still plays.
    if (!list.untracked && !list.ids.empty() && !force && LyN::Sound::playing(system_, list) &&
        list.item == i32(item)) {
        return list.ids.front();
    }

    // FUN_1003A1C0
    if (switchVariable >= 0 && switchValue >= 0) system_.setSwitch(params.owner, u32(switchVariable), u32(switchValue));
    System::InstanceId id = 0;
    if (list.untracked) {
        id = system_.playKitItem(kit, item, params);  // SND_Play
    } else {
        if (reset_) {
            LyN::Sound::stop(system_, list);  // FUN_1003A440
            list.ids.clear();
            list.item = i32(item);
            reset_ = false;
        }

        id = system_.playKitItem(kit, item, params);
        list.ids.push_back(id);
    }

    reset_ = true;
    return id;
}

}  // namespace LyN::Sound
