#include "snd/slib/system.h"

#include <functional>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <cstring>
#include <sstream>

#include "core/log.h"
#include "snd/slib/attenuation.h"

namespace snd {

namespace {

constexpr u32 kDefaultSceneMix = 0x87006F28;  // _Smx_Config.smx, if default.cfg can't be read
constexpr u32 kDefaultVariables = 0x87006F2A; // Variables_SWITCH.sva, likewise
constexpr u32 kDefaultCategories = 0x87006F2C; // Categories.sca, likewise
constexpr u32 kDefaultMicroConfig = 0x87006F29; // _Mic_Config.mic, likewise
constexpr u32 kDefaultPropagationConfig = 0x8B00EC7D; // Default_Propagation.spo
constexpr int kMaxDepth = 8;                   // nested multi-players

// FUN_005CA5E0: an index drawn with probability weights[i] / sum; -1 when the weights sum to
// (about) nothing.
int pickWeighted(const std::vector<f32>& weights, f32 r) {
    f32 sum = 0;
    for (f32 w : weights) sum += w;
    if (std::fabs(sum) <= 0.1f) return -1;
    f32 x = r * sum;
    for (size_t i = 0; i < weights.size(); i++) {
        if (x < weights[i]) return int(i);
        x -= weights[i];
    }
    for (size_t i = weights.size(); i-- > 0;) {
        if (weights[i] > 0) return int(i);
    }
    return -1;
}

bool isSequence(u32 mode) { return mode == 2 || mode == 3 || mode == 5 || mode == 6 || mode == 9; }
bool isRandomSequence(u32 mode) { return mode == 3 || mode == 6 || mode == 9; }

// FUN_005E6650: a fade curve over `duration` seconds at time t; `done` once past its end.
f32 fadeCurve(const k3d::Curve& c, f32 t, f32 duration, bool& done) {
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
        if (key == "SND_SceneMix") c.sceneMix = u32(v);
        else if (key == "SND_PropagationConfigFile") c.propagationConfig = u32(v);
        else if (key == "SND_SoundVariablesFile") c.variables = u32(v);
        else if (key == "SND_Category") c.categories = u32(v);
        else if (key == "SND_MicroConfig") c.microConfig = u32(v);
        else if (key == "SND_EmulationThreshold") c.emulationThreshold = Millibel(v);
        else if (key == "SND_MaxStream[PC]") c.maxStreams = u32(v);
        else if (key == "SND_Rolloff") c.rolloff = std::strtof(value.c_str(), nullptr);
        else if (key == "SND_OcclusionInitFreq") c.occlusionInitFreq = std::clamp<u32>(u32(v), 50, 20000);
        else if (key == "SND_FilterResonanceFactor")
            c.filterResonanceFactor = std::clamp(f32(v) * 0.01f, 0.7f, 10.0f);
        else
            for (u32 l = 0; l < 3; ++l) {
                if (key == core::format("SND_FadeInCurve[Pauselevel%u]", l)) c.pauseFadeIn[l] = u32(v);
                if (key == core::format("SND_FadeOutCurve[Pauselevel%u]", l)) c.pauseFadeOut[l] = u32(v);
            }
    }
    return c;
}

struct System::Cursor {
    u32 current = 0;            // +0x34: the slot the next play uses
    std::vector<f32> weights;   // +0x3C: remaining weights for the no-repeat random mode
};

struct System::Track {
    Mixer::VoiceId voice = 0;
    u32 slot = 0;
    u32 waveKey = 0;
    Millibel fileVolume = 0;
    u32 channels = 1;
    u32 formatRate = 48000; // first wave's decoded sample rate (0x5C9260)
    u32 rate = 48000; // +0x128: current voice frequency; 0x5C9260 defaults to 48 kHz
    Millibel level = kSilence;  // last applied total, for tools
    u32 lowpass = 20000, highpass = 0;  // last applied cutoffs, for tools
};

// A user insert's runtime state (the insert instance, 0x5CB570; events 0x5CC0D0).
struct System::UserState {
    const Insert* in = nullptr;
    int state = 0;   // +0x08: 0 inactive, 1 live, 2 moving to the goal, 3 held, 4 parked
    f32 x = 0;       // +0x10: the source's value
    f32 s = 0;       // +0x14: smoothed
    f32 y = 0;       // +0x18: the curve's value, what the target gets
};

struct System::SetPlay {
    u32 key = 0;
    Propagation::Probe propagation;  // 0x5CFBA0: belongs to the requesting set, including SMP children
    // The world pause: the levels whose fade it takes (+4's 4 << l, set by a level's pause, 0x5C4070),
    // its pause flags (+0x18: 4 << l a level's hold, 0x800 SND_InstancePause; it isn't updated while
    // any is set, 0x5C24E0) and the levels it's exempt from (its resource's flags +0xA: 0x8 level 0,
    // 0x10 level 1, as the instance's +4 & 1 / & 0x100000, 0x5D6050)
    u32 levelBits = 0, pauseFlags = 0, exempt = 0;
    std::shared_ptr<const SoundSet> set;  // null for a bare wave
    Millibel volume = 0;                  // mi_Volume + random (the instance's +0x1C)
    std::array<f32, 16> panDraws{};        // 0x5F2980's two spread draws per source channel
    u32 panDrawChannels = 0;
    std::vector<Track> tracks;
    std::vector<UserState> users;         // the set's user inserts
    std::vector<f32> pitchDraws;          // type-1 instances +0xC, in resource insert order
    bool admitted = false;                // 0x5C9030 has accepted this set instance
    u64 startOrder = 0;                   // +0x290 (start time), ordered within one frame
    Millibel userMb = 0;                  // this update's user-insert volume (+0x24)
    std::array<Millibel, 8> userChannelMb{};  // 0x5CB710 -> 0x5E1B70, mask +8 on a multichannel source
    f32 pitch = 1;                        // this update's pitch factor (+0x28, x the base +0x20 = 1)
    // This update's cutoffs from the user inserts (+0x30 the low-pass, +0x34 the high-pass; the
    // filter insert takes the lowest and the highest with its own, 0x5F52A0)
    u32 userLowCut = 20000, userHighCut = 0;
    bool sequence = false;                // modes 2, 3, 5, 6, 9
    u32 slot = 0;                         // sequences: the current slot
    i32 loopsDone = 0;
    u32 played = 0;
    f32 wait = 0;                         // sequences: blank time before the next slot
    // A sorted sequence's (mode 5) part (0x5E3C50): +0x29C, 1 the files before the loop region, 2 in
    // it, 3 after it (0 without a loop count); and its stop (the set instance's state 3, +0x10)
    u16 seqState = 0;
    bool seqStopping = false;
    bool finished = false;
    bool groupStopping = false;           // the enclosing all-children multi-player stopped it
    f32 groupStopAge = 0;
    f32 groupStopDuration = 0;
};

// A scene-mix instance (0x5DB9C0; update 0x5DBF40, stop 0x5DBED0).
struct System::Snapshot {
    u32 key = 0;
    u32 levelBits = 0, pauseFlags = 0, exempt = 0;  // as SetPlay's
    std::shared_ptr<const SceneMix> mix;
    int state = 1;      // +0x150: 1 fading in, 2 on, 3 fading out; 0 ended
    f32 t = 0;          // +0x154
    f32 timer = 0;      // +0x164: mf_Time, then a stop
    Millibel fade = 0;  // +0x158 (in) or +0x15C (out)
    f32 weight = 0;     // the linear gain its levels are scaled by
};

struct System::Instance {
    struct MultiGroup {
        // 0x5DB380 tests the first child and, unless resource flag 0x80 is set,
        // 0x5DB2F0 sends stop state 2 to every child when that first child ends.
        // The ranges are stable because finished set slots stay in this instance.
        size_t firstSetEnd = 0, firstSnapshotEnd = 0;
        size_t setBegin = 0, snapshotBegin = 0;
        size_t setEnd = 0, snapshotEnd = 0;
        bool stopSent = false;
    };
    InstanceId id = 0;
    u32 key = 0;  // the resource it plays (+8)
    PlayParams params;
    std::vector<SetPlay> sets;
    std::vector<Snapshot> snapshots;
    std::vector<MultiGroup> multiGroups;
    f32 instanceParams[16] = {};  // +0xDC (a multi-player copies them to its children, 0x5DAD30)
    // 0x5D5CE0, each update: +0x78 = (position - last position) / frame time, 0 on the first
    // update (flag 0x2000000); +0x6C the last position.
    core::Vec3 velocity, lastPosition;
    bool hasLastPosition = false;
    f32 age = 0;
    bool stopping = false;
    f32 stopAge = 0;
    f32 stopDuration = 0;
    bool ended = false;
    // A deferred play (flag 0x20): its start request (+0x14) waits for an update, and for its delay
    // (+0xD0, startDelaySet)
    bool pending = false;
    f32 startDelay = 0;
    Millibel frameVolume = 0;  // +0x24 from volumeAdd, this update's
    Millibel committed = 0;    // +0x128, the last update's commit
    // A hole (SLib_hole_instance, 0x5DB6E0): +0x200 its duration, +0x204 its time, +0x208 playing
    // (its start 0x5DB770 sets it, its update 0x5DB840 clears it at the duration without the loop)
    struct Hole {
        bool used = false, loop = false, playing = false;
        f32 duration = 0, t = 0;
    } hole;

    bool snapshotsAlive() const {
        return std::any_of(snapshots.begin(), snapshots.end(), [](const Snapshot& s) { return s.state != 0; });
    }
};

System::System(const big::Library& library, const std::filesystem::path& dataDir, bool background)
    : lib_(library), streamer_(library, background), background_(background) {
    // default.cfg isn't referenced by key anywhere; find it by name.
    for (const auto& archive : lib_.archives()) {
        for (const big::Entry& e : archive->entries()) {
            if (e.name != "default.cfg") continue;
            if (auto bytes = lib_.read(e.key)) {
                try {
                    res::Resource r(std::move(*bytes));
                    auto d = r.data();
                    config_ = parseConfig(std::string(reinterpret_cast<const char*>(d.data()), d.size()));
                } catch (const std::exception& ex) {
                    LOG_WARN("default.cfg: %s", ex.what());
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
            res::Resource resource(std::move(*bytes));
            resource.expectTag("SPO_");
            propagation_ = Propagation(Propagation::parse(resource.data()));
        } catch (const std::exception& ex) {
            LOG_WARN("propagation config: %s", ex.what());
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
        auto bytes = lib_.read(config_.sceneMix);
        if (!bytes) throw core::LoadError("not in any archive");
        sceneMix_ = parseSceneMix(res::Resource(std::move(*bytes)));
    } catch (const std::exception& e) {
        LOG_WARN("scene mix %08X: %s; buses at 0 mB", config_.sceneMix, e.what());
    }
    try {
        auto bytes = lib_.read(config_.variables);
        if (!bytes) throw core::LoadError("not in any archive");
        variables_ = parseSwitchVariables(res::Resource(std::move(*bytes)));
    } catch (const std::exception& e) {
        LOG_WARN("switch variables %08X: %s; switches read 0", config_.variables, e.what());
    }
    try {
        auto bytes = lib_.read(config_.categories);
        if (!bytes) throw core::LoadError("not in any archive");
        categories_ = parseCategories(res::Resource(std::move(*bytes)));
    } catch (const std::exception& e) {
        LOG_WARN("categories %08X: %s; playing limits unavailable", config_.categories, e.what());
    }
    if (!headers_.load(dataDir / "SoundHeaders.bin")) {
        LOG_WARN("no SoundHeaders.bin in %s; wave headers are read from the archives", dataDir.c_str());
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
        if (!bytes) throw core::LoadError("not in any archive");
        auto value = std::make_shared<const T>(parse(res::Resource(std::move(*bytes))));
        cache.emplace(key, value);
        return value;
    } catch (const std::exception& e) {
        failed_.insert(key);
        LOG_WARN("%s %08X (%s): %s", what, key, lib_.nameOf(key).c_str(), e.what());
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

std::shared_ptr<const k3d::Curve> System::curve(u32 key) {
    if (!key) return nullptr;
    return cached<k3d::Curve>(curves_, key, "curve", k3d::parseCurve);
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
        } catch (const std::exception&) {
        }
    }
    failed_.insert(key);
    return nullptr;
}

f32 System::random() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return f32(rng_ >> 8) * (1.0f / 16777216.0f);
}

System::Instance* System::find(InstanceId id) {
    if (!id) return nullptr;
    for (auto& inst : instances_) {
        if (inst->id == id) return inst.get();
    }
    return nullptr;
}

const System::Instance* System::find(InstanceId id) const {
    return const_cast<System*>(this)->find(id);
}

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
            if (m->mode == MultiPlayer::Random) {
                std::vector<f32> w;
                for (size_t i = 0; i < m->children.size(); i++) w.push_back(i < m->chances.size() ? m->chances[i] : 1.0f);
                const int i = pickWeighted(w, random());
                if (i >= 0) addChild(inst, m->children[i].key, m->children[i].type, depth + 1);
            } else if (m->mode == MultiPlayer::Switch) {
                // 0x5DB050: the child whose value is the variable's for this instance's owner.
                // A value no slot has plays nothing (Material 50 NONE on the walk switches).
                const int i = m->switchChild(switchValue(inst.params.owner, m->variable));
                if (i >= 0 && size_t(i) < m->children.size()) addChild(inst, m->children[i].key, m->children[i].type, depth + 1);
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
                if (!(m->flags & 0x80) &&
                    (firstSetEnd != setBegin || firstSnapshotEnd != snapshotBegin)) {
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
    auto source = streamer_.open(waveKey, *format, fd.loop());
    if (!source) return false;
    // Start delay (0x5C9510): f_Delay +- f_DeltaDelay, at least 0.
    f32 delay = 0;
    if (withDelay) delay = std::max(0.0f, (2 * fd.deltaDelay) * random() - fd.deltaDelay + fd.delay);
    Track t;
    t.slot = slot;
    t.waveKey = waveKey;
    t.channels = format->channels;
    t.formatRate = format->sampleRate;
    t.rate = format->sampleRate;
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
    auto category = [&](u32 id) -> const Category* {
        for (const Category& c : categories_) if (c.id == id) return &c;
        return nullptr;
    };
    struct Candidate { Instance* instance; SetPlay* set; };
    std::vector<Candidate> active;
    auto collect = [&](Instance& owner) {
        for (SetPlay& other : owner.sets)
            if (&other != &sp && other.admitted && !other.finished && other.set) active.push_back({&owner, &other});
    };
    for (auto& other : instances_) if (!other->ended) collect(*other);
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
                    if (p->id == c->id) { ++count; break; }
                }
            }
            if (count >= c->maximum) { full = c; break; }
            if (!c->parent) break;
        }
        if (!full) return true;
        for (const Candidate& a : active) {
            if (a.set->set->playingLimitation != 5 || a.set->set->category != set.category) continue;
            // 0x5C90D0 treats a zero owner as an unfiltered candidate search.
            if (full->perOwner && inst.params.owner && a.instance->params.owner != inst.params.owner) continue;
            const u16 p = priority(*a.set);
            if (!victim.set || p < priority(*victim.set) ||
                (p == priority(*victim.set) && a.set->startOrder < victim.set->startOrder)) victim = a;
        }
        if (!victim.set || priority(*victim.set) > priority(sp) ||
            (priority(*victim.set) == priority(sp) && !full->stealEqual)) return false;
    } else {
        u32 count = 0;
        for (const Candidate& a : active) {
            if (a.set->key != sp.key) continue;
            ++count;
            if (set.playingLimitation == 2) {
                if (!victim.set || a.set->startOrder < victim.set->startOrder) victim = a; // 0x5C6C40
            } else if (set.playingLimitation == 4) {
                if (!victim.set || priority(*a.set) < priority(*victim.set) ||
                    (priority(*a.set) == priority(*victim.set) && a.set->startOrder < victim.set->startOrder))
                    victim = a; // 0x5C6AA0
            } else {
                // 0x5C6B70 / 0x5C8F60: lowest current frequency, then priority, then age.
                const u32 rate = a.set->tracks.empty() ? 48000 : a.set->tracks.front().rate;
                const u32 victimRate = victim.set && !victim.set->tracks.empty() ? victim.set->tracks.front().rate : 48000;
                if (!victim.set || rate < victimRate ||
                    (rate == victimRate && (priority(*a.set) < priority(*victim.set) ||
                     (priority(*a.set) == priority(*victim.set) && a.set->startOrder < victim.set->startOrder))))
                    victim = a;
            }
        }
        if (count < set.playingMax) return true;
        if (set.playingLimitation == 1 || !victim.set) return false;
    }
    // 0x5C8500 stops the chosen set and releases its playing count. Its urgent fade still uses
    // the mixer's short stop ramp here (T40); the choice and admission above follow the exe.
    for (Track& track : victim.set->tracks) mixer_.stop(track.voice);
    victim.set->finished = true;
    return true;
}

// Set instance start (0x5C7980): the volume, then the file(s) by play mode.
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
    sp.volume = s.volume + roundAway(f32(s.volRandomMax + 1 - s.volRandomMin) * random() + f32(s.volRandomMin));
    auto& cp = cursors_[sp.key];
    if (!cp) cp = std::make_unique<Cursor>();
    Cursor& c = *cp;
    auto chance = [&](u32 i) { return i < s.fileDescs.size() ? s.fileDescs[i].chance : 0.0f; };
    switch (s.playMode) {
        case 0: {  // sorted: play the current slot, then advance with wrap-around
            const u32 slot = c.current;
            if (++c.current >= s.fileCount) c.current = 0;
            startTrack(sp, slot, true);
            break;
        }
        case 1: {  // weighted random: play the current slot, then draw the next (FUN_005CA5E0)
            const u32 slot = c.current;
            if (c.weights.size() != s.fileCount) c.weights.assign(s.fileCount, 0.0f);
            if (s.modeFlags & 6) c.weights[c.current] = 0;
            int next = pickWeighted(c.weights, random());
            if (next == -1) {
                for (u32 i = 0; i < s.fileCount; i++) c.weights[i] = chance(i);
                if (s.modeFlags & 6) c.weights[c.current] = 0;
                next = pickWeighted(c.weights, random());
            }
            if (s.modeFlags & 2) c.weights[c.current] = chance(c.current);
            c.current = next < 0 ? 0 : u32(next);
            startTrack(sp, slot, true);
            break;
        }
        case 4:  // multi: every file whose chance passes plays at once
            for (u32 i = 0; i < s.fileCount; i++) {
                if (random() * 100.0f <= chance(i)) startTrack(sp, i, true);
            }
            break;
        case 7:  // one slot per audio language (DAT_00DA7650); English assumed to be 0 (UNVERIFIED)
            startTrack(sp, 0, true);
            break;
        default:
            if (isSequence(s.playMode)) {
                // Chains and sequences (0x5E2250, 0x5E2BC0, 0x5E3C50, 0x5E3FE0, 0x5E47B0) are
                // approximated: one file after another (sorted or random), with the loop
                // region, and each file's delay for the sequence modes. The original's
                // gapless chaining and cross-fades aren't reproduced.
                sp.sequence = true;
                if (isRandomSequence(s.playMode)) {
                    std::vector<f32> w;
                    for (u32 i = 0; i < s.fileCount; i++) w.push_back(chance(i));
                    const int i = pickWeighted(w, random());
                    sp.slot = i < 0 ? 0 : u32(i);
                } else {
                    sp.slot = 0;
                }
                // 0x5E3C50 (mode 5): the state, 1 or 2 with a loop count (2 when the loop region
                // starts at the first file)
                sp.seqState = s.loopCount != 0 ? (s.loopBegin == 0 ? 2 : 1) : 0;
                if (!startTrack(sp, sp.slot, s.playMode >= 5) && sp.slot < s.fileDescs.size()) {
                    sp.wait = s.fileDescs[sp.slot].blankDuration;
                }
            }
            break;
    }
    if (sp.tracks.empty() && !sp.sequence) sp.finished = true;
}

void System::advanceSequence(SetPlay& sp) {
    const SoundSet& s = *sp.set;
    sp.played++;
    sp.tracks.clear();
    u32 next = 0;
    if (isRandomSequence(s.playMode)) {
        if (s.loopCount >= 0 && sp.played >= s.fileCount * u32(s.loopCount + 1)) {
            sp.finished = true;
            return;
        }
        std::vector<f32> w;
        for (u32 i = 0; i < s.fileCount; i++) w.push_back(i < s.fileDescs.size() ? s.fileDescs[i].chance : 0.0f);
        const int i = pickWeighted(w, random());
        next = i < 0 ? 0 : u32(i);
    } else {
        next = sp.slot + 1;
        if (s.loopCount != 0 && sp.slot == s.loopEnd && (s.loopCount < 0 || sp.loopsDone < s.loopCount)) {
            next = s.loopBegin;
            sp.loopsDone++;
        }
        if (next >= s.fileCount) {
            sp.finished = true;
            return;
        }
        // 0x5E3E60's states (a sorted sequence's stop reads them): in the loop region once a file
        // at or past its start plays, after it once past its end
        if (s.loopCount != 0) {
            if (sp.seqState == 1 && s.loopBegin <= next) sp.seqState = 2;
            if (sp.seqState == 2 && s.loopEnd < next) sp.seqState = 3;
        }
    }
    sp.slot = next;
    if (!startTrack(sp, next, s.playMode >= 5) && next < s.fileDescs.size()) sp.wait = s.fileDescs[next].blankDuration;
}

void System::startInstance(Instance& inst) {
    // The start (0x5D5500 with request 1 -> the instance's vt+4): each set admitted and started
    // (0x5C7980), a hole playing (0x5DB770)
    inst.pending = false;
    for (SetPlay& sp : inst.sets) {
        if (!admitSet(inst, sp)) { sp.finished = true; continue; }
        sp.admitted = true;
        sp.startOrder = nextSetOrder_++;
        startSet(sp);
        if (!sp.finished) {
            updateUsers(inst, sp, 0);  // init (0x5CC160)
            updateUsers(inst, sp, 4);  // start (sent by 0x5C7980 to the inserts with flag 0x10)
        }
    }
    if (inst.hole.used) inst.hole.playing = true;
}

System::InstanceId System::play(u32 key, u32 type, const PlayParams& params) {
    auto inst = std::make_unique<Instance>();
    inst->key = key;
    inst->params = params;
    addChild(*inst, key, type, 0);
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
        inst->snapshots.empty()) return 0;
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
    if (params.deferred) inst->pending = true;
    else startInstance(*inst);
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
        // The set instance's stop (0x5C85F0) by its play mode: a sorted sequence goes on to the
        // file its stop flags give (0x5E3E20 / 0x5E3CB0); the others' files are stopped
        if (sp.sequence && sp.set && sp.set->playMode == 5) stopSortedSequence(sp);
        updateUsers(*inst, sp, 2);  // stop (0x5CC320)
        if (!sp.set) continue;
        if (const Insert* fo = sp.set->insert(Insert::kFadeOut)) inst->stopDuration = std::max(inst->stopDuration, fo->duration);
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

void System::stopSortedSequence(SetPlay& sp) {
    // 0x5C85F0's mode 5: the set instance's state 3; with the mode flag 0x100 the file playing ends
    // first (0x5E3CB0 acts once nothing plays), else it's stopped at once and released (0x5E3E20:
    // its vt+8), then the next file (0x5E3CB0)
    sp.seqStopping = true;
    if (!(sp.set->modeFlags & 0x100)) {
        for (Track& t : sp.tracks) mixer_.stop(t.voice);
        sp.tracks.clear();
        sp.wait = 0;
    }
    bool playing = false;
    for (const Track& t : sp.tracks) playing |= mixer_.playing(t.voice);
    if (!playing && sp.wait <= 0 && !sortedSequenceStopNext(sp)) sp.finished = true;
}

bool System::sortedSequenceStopNext(SetPlay& sp) {
    // 0x5E3CB0: the next file of a stopped sorted sequence by its state and its mode flags (+0x2C):
    // before the loop region 0x10 goes on there, else 0x20 jumps to the region's start (then in it),
    // else 0x40 to the file after it; in the region 0x10 / 0x20 go on to its end, else 0x40 past it;
    // after it 0x10 / 0x40 go on to the last file. None: the set is over
    const SoundSet& s = *sp.set;
    const u32 prev = sp.slot;
    i64 next = -1;
    if (sp.seqState == 1) {
        if ((s.modeFlags & 0x10) && prev + 1 < s.loopBegin) next = prev + 1;
        if (next == -1 && (s.modeFlags & 0x20)) {
            next = s.loopBegin;
            sp.seqState = 2;
        }
        if (next == -1 && (s.modeFlags & 0x40)) {
            next = i64(s.loopEnd) + 1;
            sp.seqState = 3;
            if (s.fileCount <= u32(next)) next = -1;
        }
    } else if (sp.seqState == 2) {
        if ((s.modeFlags & 0x30) && prev + 1 <= s.loopEnd) next = prev + 1;
        if (next == -1 && (s.modeFlags & 0x40)) {
            next = i64(s.loopEnd) + 1;
            sp.seqState = 3;
            if (s.fileCount <= u32(next)) next = -1;
        }
    } else if (sp.seqState == 3 && (s.modeFlags & 0x50) && prev + 1 < s.fileCount) {
        next = prev + 1;
    }
    if (next == -1) return false;
    // 0x5CA2F0 and its start (0x5C77D0): the file (an empty slot a blank of its length), its delay
    sp.slot = u32(next);
    sp.tracks.clear();
    if (!startTrack(sp, sp.slot, true) && sp.slot < s.fileDescs.size()) sp.wait = s.fileDescs[sp.slot].blankDuration;
    return true;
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
        case 0: pauseLevel(0); break;
        case 1: resumeLevel(0); break;
        case 2: pauseLevel(1); break;
        case 3: resumeLevel(1); break;
        default: break;
    }
}

void System::pauseLevel(u32 l) {
    // 0x5C4070: the time on the fade-out curve where it meets the level's current fade (a float's
    // bits compared as an integer, known-bugs #131), the level fading out, and every instance not
    // exempt from it taking its fade
    PauseLevel& L = pauseLevels_[l];
    L.t = 0;
    if (const auto c = curve(config_.pauseFadeOut[l])) {
        auto at = [&](f32 t) { const f32 y = c->evaluate(t) * 100.0f; return i32(y <= 0 ? y - 0.5f : y + 0.5f); };
        const i32 level = std::bit_cast<i32>(L.level);
        if (level < at(0))
            do {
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
        auto at = [&](f32 t) { const f32 y = c->evaluate(t) * 100.0f; return i32(y <= 0 ? y - 0.5f : y + 0.5f); };
        const i32 level = std::bit_cast<i32>(L.level);
        if (at(0) < level)
            do {
                L.t += 0.016f;
                if (c->maxX <= L.t && L.t != c->maxX) break;
            } while (at(L.t) < level);
    }
    L.fade = 2;
    pausedLevels_ &= ~(4u << l);
    eachPausable([&](u32&, u32& pauseFlags, u32, SetPlay* sp, Snapshot*) {
        if (sp) pauseFlagsClear(*sp, 4u << l);
        else pauseFlags &= ~(4u << l);
    });
}

void System::pauseStep(f32 dt) {
    // 0x5C4440, per level: fading out, the time advances over the fade-out curve; at its end (at once
    // without one) the level is paused (+0x68) and every instance not exempt held (0x5C3A00...); fading
    // in, over the fade-in curve, at its end the instances' fade dropped. The level's fade is
    // round(curve(t) x 100)
    for (u32 l = 0; l < 3; ++l) {
        PauseLevel& L = pauseLevels_[l];
        if (L.fade == 0) continue;
        auto round100 = [](f32 y) { y *= 100.0f; return f32(i32(y <= 0 ? y - 0.5f : y + 0.5f)); };
        if (L.fade == 1) {
            const auto c = curve(config_.pauseFadeOut[l]);
            L.t += dt;
            if (!c || c->maxX <= L.t) {
                L.t = c ? c->maxX : 1.0f;
                pausedLevels_ |= 4u << l;
                eachPausable([&](u32&, u32& pauseFlags, u32 exempt, SetPlay* sp, Snapshot*) {
                    if (sp) pauseFlagsSet(*sp, 4u << l);
                    else pauseFlags |= (4u << l) & ~exempt;
                });
                L.fade = 0;
            }
            L.level = c ? round100(c->evaluate(L.t)) : -std::numeric_limits<f32>::quiet_NaN();
        } else {
            const auto c = curve(config_.pauseFadeIn[l]);
            L.t += dt;
            if (!c || c->maxX <= L.t) {
                L.t = c ? c->maxX : 0.0f;
                eachPausable([&](u32& levelBits, u32&, u32, SetPlay*, Snapshot*) { levelBits &= ~(4u << l); });
                L.fade = 0;
            }
            L.level = c ? round100(c->evaluate(L.t)) : 0.0f;
        }
    }
}

void System::worldReinit() {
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
            if (sp) pauseFlagsClear(*sp, mask);
            else pauseFlags &= ~mask;
        });
    }
    // 0x5C32E0: every instance of the four lists destroyed at once (0x5C3160, 0x5C31C0, 0x5C3280,
    // 0x5C3220: its vt+0x40, then 0x5D5380's vt+0x64 and its state 4), whoever started it: the
    // level's kits and fields start theirs again with their own reinit (snd/world.h), the gamecode
    // its own when it asks. So a dialogue's radio static, which the dialogues' end (0x10298CC0) leaves
    // playing, ends with the world's reinit at the front end's commit. [I] The rest of 0x5C0D60
    // (0x5C73B0, 0x5C6350's streams, 0x5CB160 and 0x5CACD0's tables, 0x5C5630) isn't mirrored
    for (const auto& ip : instances_)
        if (!ip->ended) destroy(ip->id);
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
    // [I] Where SLib applies a level's fade (+0x7C) to the instances that carry its bit isn't traced
    // (T127): here added to their volume, as the fades' other curves are
    i64 mb = 0;
    for (u32 l = 0; l < 3; ++l)
        if ((levelBits & (4u << l)) && std::isfinite(pauseLevels_[l].level)) mb += i64(pauseLevels_[l].level);
    return clampMb(mb);
}

f32 System::duration(u32 key, u32 type) {
    // the resource's wave (vt+0x14), at most a few levels down
    std::function<u32(u32, u32, int)> waveOf = [&](u32 k, u32 t, int depth) -> u32 {
        if (t == u32(SlibType::Wave)) return k;
        if (t != u32(SlibType::Set) || depth > 4) return 0;
        const std::shared_ptr<const SoundSet> s = set(k);
        if (!s) return 0;
        if (s->playMode == 7)
            return s->files.empty() ? 0 : waveOf(s->files[0], s->fileTypes[0], depth + 1);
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

std::optional<core::Vec3> System::positionOf(InstanceId id) const {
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

void System::setPosition(InstanceId id, core::Vec3 position) {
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
        const k3d::Curve& c = *it->second;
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
f32 System::userSource(const Instance& inst, const UserState& u) const {
    const u32 source = u.in->userSource();
    if (source == 2) return core::length(inst.velocity);
    if (source == 0x33) return inst.params.positioned ? core::length(inst.params.position - listener_.position) : 0.0f;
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
// The others aren't applied: 3 / 4 the child filters, 5..8 the four send levels (mB), 0x12
// per-voice. The per-channel form (with a mu_InsertFlag mask on a multichannel instance) isn't
// used by the data seen.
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
        case 2: sp.pitch *= u.y; break;
        case 0x11: sp.userLowCut = std::min(sp.userLowCut, u32(i64(std::nearbyint(u.y)))); break;
        case 9:
            sp.userLowCut = std::min(sp.userLowCut, 20000u);
            sp.userHighCut = std::max(sp.userHighCut, u32(i64(std::nearbyint(u.y))));
            break;
        default: break;
    }
}

// The insert's events (0x5CC0D0): 0 init (0x5CC160), 1 update, 2 stop (0x5CC320), 4 start
// (0x5CC2F0); then the state's step: 1 live (0x5CBF30), 2 moving (0x5CBED0), 3 held (apply
// only), 0 / 4 nothing.
void System::userEvent(Instance& inst, SetPlay& sp, UserState& u, int event) {
    const Insert& in = *u.in;
    auto cit = curves_.find(in.curveKey);
    if (cit == curves_.end() || !cit->second) return;
    const k3d::Curve& c = *cit->second;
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
                do v += span; while (v < lo);
            } else {
                do v -= span; while (v > hi);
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
            u.x = source == 1 ? 0.0f : userSource(inst, u);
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
                u.x = userSource(inst, u);
                evaluate(u.x);
                userApply(sp, u);
                break;
            }
            u.x = in.userSource() == 1 ? u.x + dt_ : userSource(inst, u);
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

// 0x5F6C10: two attempts to avoid the preceding draw, then an offset on either side.
// The last draw belongs to the resource, not to a playing voice. [I] System::random uses
// the host generator instead of DAT_00DB9360's shared table (deviations.md T66).
f32 System::zd_PitchDraw(const Insert& in) {
    f32& last = pitchLast_.try_emplace(&in, 1.0f).first->second;  // 0x5F6AD0
    const f32 span = in.pitchMax - in.pitchMin;
    const f32 separation = std::min(span * 0.5f, 0.03f);
    f32 value = in.pitchMin + span * random();
    if (std::fabs(last - value) <= separation) {
        value = in.pitchMin + span * random();
        if (std::fabs(last - value) <= separation) {
            value = last + separation;
            if (value > in.pitchMax) value = last - separation;
        }
    }
    last = value;
    return in.pitchRatio * value;
}

void System::updateUsers(Instance& inst, SetPlay& sp, int event) {
    // +0x24 / +0x28 and the cutoffs +0x30 / +0x34 are rebuilt every update (0x5D5390 resets them to
    // 0, 1, 20 kHz and 50 Hz; the high-pass's 50 counts only in a high-pass mode, so 0 here)
    sp.userMb = 0;
    sp.userChannelMb.fill(0);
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
            if (event == 0) sp.pitchDraws.push_back(zd_PitchDraw(in));
            else if (event == 1 && pitchIndex < sp.pitchDraws.size())
                sp.pitch = std::clamp(sp.pitch * sp.pitchDraws[pitchIndex], 0.001f, 20.0f);
            ++pitchIndex;
        } else if (userIndex < sp.users.size() && sp.users[userIndex].in == &in) {
            userEvent(inst, sp, sp.users[userIndex++], event);
        }
    }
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
    if (s.timer != 0) {
        s.timer -= dt;
        if (s.timer <= 0) {
            s.timer = 0;
            stopSnapshot(s);  // FUN_005D5560(2): the stop request
            if (s.state == 0) return;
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
    i64 volume = i64(inst.params.volume) + s.fade;
    if (mix.nearFar) {
        // 0x5DBB80, called by 0x5DBF40 before its final weight: the loudest micro's
        // linear near/far distance ramp, converted to mB. There is one FPS micro here.
        const f32 distance = core::length(listener_.position - inst.params.position);
        if (distance > mix.near)
            volume += distance < mix.far ? linearToMb((mix.far - distance) / (mix.far - mix.near))
                                        : kSilence;
    }
    s.weight = mbToLinear(clampMb(volume));
    for (const SceneMix::Group& g : mix.groups) {
        if (!g.defined) continue;
        if (!(g.flags & 1)) busOffsets_[g.id] += clampMb(roundAway(f32(g.level) * s.weight));
        // 0x5DBF40 writes the snapshot weight into every group insert's +8 before
        // 0x5DFB20 registers it. A higher-priority insert of the same type replaces an
        // active one; an equal-priority insert leaves the first one in place.
        for (const SceneMix::GroupInsert& in : g.inserts) {
            if (in.type != 1 || in.data.empty()) continue;
            auto [it, added] = busLowpasses_.try_emplace(g.id);
            if (added || mix.priority > it->second.priority)
                it->second = {mix.priority, in.data[0], s.weight};
        }
    }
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
        if (g->output >= 0x80000000u || g->output == g->id) break;
        id = g->output;
    }
    return clampMb(sum);
}

// ---- Per frame ----

void System::applyGains(Instance& inst) {
    for (SetPlay& sp : inst.sets) {
        const Insert* v3 = sp.set ? sp.set->insert(Insert::kVolume3d) : nullptr;
        const Insert* panInsert = sp.set ? sp.set->insert(Insert::kPan) : nullptr;
        const Insert* filter = sp.set ? sp.set->insert(Insert::kFilter) : nullptr;
        const bool is3d = v3 && inst.params.positioned;
        i64 mb = i64(sp.volume) + inst.params.volume + inst.frameVolume + fade(inst, sp) + clampMb(sp.userMb) + pauseFade(sp.levelBits);
        if (sp.set) mb += busLevel(sp.set->group);
        f32 wetSend = 0;
        if (sp.set) {
            if (sp.set->auxSends[0].present) wetSend += mbToLinear(sp.set->auxSends[0].level);
            u32 group = sp.set->group;
            for (int depth = 0; depth < 16; depth++) {
                if (const auto it = busReverbSends_.find(group); it != busReverbSends_.end())
                    wetSend += it->second.gain;
                const SceneMix::Group* g = sceneMix_.find(group);
                if (!g || g->output >= 0x80000000u || g->output == group) break;
                group = g->output;
            }
        }
        if (is3d) {
            mb += attenuation(v3->volume3d, inst.params.position, inst.params.axes, listener_.position, config_.rolloff);
        }
        const bool matrixPan = panInsert != nullptr;
        const auto positioned = matrixPan && inst.params.positioned ?
            positionedPan(panInsert->pan, panInsert->flags, inst.params.position,
            listener_.position, listener_.forward, listener_.up, panThresholds_,
            v3 ? &v3->volume3d : nullptr, inst.params.axes) : std::array<PanPair, 8>{};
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
                const f32 distance = std::max(0.01f, core::length(inst.params.position - listener_.position));
                return u32(std::clamp(roundAway(c->evaluate(std::clamp(distance, c->minX, c->maxX))), 0, 20000));
            };
            if (mode == 0 || mode == 2)
                lowpass = cutoff(filter->lowFrequencyCut, filter->curveKey);
            if (mode == 1 || mode == 2)
                highpass = cutoff(filter->filterFrequencies[2], filter->highCurveKey);
        }
        if (filter && (filter->insertFlag & 0x80000000u) && inst.params.positioned && occlusion_) {
            if (const u32 fieldHz = occlusion_(inst.params.position)) {
                // 0x5F52A0: the callback's value is clamped to the insert's floor and 20 kHz,
                // then the lowest of it and the set's own low-frequency cut wins.
                lowpass = std::min(lowpass, std::clamp(fieldHz, filter->occlusionFrequency, 20000u));
            }
        }
        if (filter && (filter->insertFlag & Insert::kFilterPropagation) && inst.params.positioned) {
            // 0x5F5250 opts this set into propagation; 0x5F5612 -> 0x5CF1F0
            // reads its probe's +0x1D0, clamped to the
            // filter insert's floor, then the lesser cutoff wins (0x5F52A0).
            lowpass = std::min(lowpass, std::clamp(sp.propagation.cutoff,
                                                   filter->occlusionFrequency, 20000u));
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
            for (int depth = 0; depth < 16; depth++) {
                if (const auto it = busLowpasses_.find(group); it != busLowpasses_.end()) {
                    lowpass = u32(std::clamp(roundAway(f32(lowpass) +
                        (f32(it->second.frequency) - f32(lowpass)) * it->second.weight), 0, 20000));
                    break;
                }
                const SceneMix::Group* parent = sceneMix_.find(group);
                if (!parent || parent->output >= 0x80000000u || parent->output == group) break;
                group = parent->output;
            }
        }
        for (Track& t : sp.tracks) {
            if (matrixPan && !inst.params.positioned) {
                // 0x5F2980 takes two consecutive table draws (both pan axes) for
                // each random channel. Cache them with the set instance so a
                // steady 2D source does not redraw on every mix update.
                for (u32 c = sp.panDrawChannels; c < std::min(t.channels, 8u); c++) {
                    const u32 mode = t.channels < 2 ? panInsert->flags : panInsert->pan.channelFlags[c];
                    if (mode & 0x100000u) {
                        sp.panDraws[c * 2] = random();
                        sp.panDraws[c * 2 + 1] = random();
                    }
                }
                sp.panDrawChannels = std::max(sp.panDrawChannels, std::min(t.channels, 8u));
            }
            const auto pan = !matrixPan ? std::array<PanPair, 8>{} : inst.params.positioned ?
                positioned : unpositionedPan(panInsert->pan, panInsert->flags, t.channels, sp.panDraws);
            const Millibel common = clampMb(mb + t.fileVolume);
            t.level = kSilence;
            std::vector<f32> matrix(size_t(t.channels) * 2, 0.0f);
            for (u32 c = 0; c < t.channels; c++) {
                const Millibel channel = clampMb(common + (c < sp.userChannelMb.size() ? sp.userChannelMb[c] : 0));
                t.level = std::max(t.level, channel);
                const f32 g = channel < config_.emulationThreshold ? 0.0f : mbToLinear(channel);
                if (matrixPan && c < pan.size()) {
                    matrix[size_t(c) * 2] = g * pan[c].left;
                    matrix[size_t(c) * 2 + 1] = g * pan[c].right;
                } else if (t.channels == 1) {
                    matrix[0] = matrix[1] = g;
                } else {
                    matrix[size_t(c) * 2 + (c & 1)] = g;
                }
            }
            mixer_.setMatrix(t.voice, matrix);
            mixer_.setPitch(t.voice, sp.pitch);
            // 0x5D5390 writes the pitched integer frequency to the instance's +0x128,
            // which limitation 3 compares on the next admission (0x5C8F60).
            t.rate = u32(roundAway(f32(t.formatRate) * std::clamp(sp.pitch, 0.001f, 20.0f)));
            mixer_.setFilter(t.voice, f32(lowpass), f32(highpass), config_.filterResonanceFactor);
            t.lowpass = lowpass;
            t.highpass = highpass;
            mixer_.setReverbSend(t.voice, mbToLinear(t.level) * wetSend);
        }
    }
}

void System::update(f32 dt) {
    dt_ = dt;
    // 0x5C24E0's start requests: a deferred instance (play flag 0x20) starts on an update after its
    // play, the first its start delay (+0xD0) is over at; a held one (pause flags) waits
    for (auto& ip : instances_) {
        Instance& inst = *ip;
        if (!inst.pending || inst.ended) continue;
        const bool held = std::any_of(inst.sets.begin(), inst.sets.end(), [](const SetPlay& sp) { return sp.pauseFlags != 0; }) ||
                          std::any_of(inst.snapshots.begin(), inst.snapshots.end(), [](const Snapshot& s) { return s.pauseFlags != 0; });
        if (held) continue;
        if (inst.startDelay > 1e-7f) {
            inst.startDelay -= dt;
            continue;
        }
        inst.startDelay = 0;
        startInstance(inst);
    }
    // Snapshots first, so every voice this frame hears the buses they set.
    busOffsets_.clear();
    busReverbSends_.clear();
    busLowpasses_.clear();
    for (auto& ip : instances_) {
        if (ip->ended || ip->pending) continue;
        for (Snapshot& s : ip->snapshots) {
            if (s.pauseFlags) continue;  // held (0x5C24E0 skips it): no update, no contribution
            updateSnapshot(*ip, s, dt);
            if (!s.mix || s.state == 0 || s.weight <= 0) continue;
            // 0x5DFB20 registers each group send with the snapshot's priority. [I] Equal
            // priority room sends are summed with their fade weights during a doorway blend.
            for (const SceneMix::Group& g : s.mix->groups) {
                if (!g.defined || !g.auxSends[0].present) continue;
                ActiveAuxSend& active = busReverbSends_[g.id];
                if (s.mix->priority < active.priority) continue;
                if (s.mix->priority > active.priority) active.gain = 0;
                active.priority = s.mix->priority;
                active.gain += s.weight * mbToLinear(g.auxSends[0].level);
            }
        }
    }
    // 0x5DDF90 chooses a scene-mix aux preset by priority, blending two room presets of
    // the same type as their sound-field snapshot weights crossfade. Slot 0 is reverb.
    ReverbSettings room;
    room.roomFilterHz = room.decaySec = room.density = room.roomSize = 0;
    u32 priority = 0;
    f32 totalWeight = 0;
    f32 delayWeighted = 0;
    for (const auto& ip : instances_) {
        if (ip->ended) continue;
        for (const Snapshot& s : ip->snapshots) {
            if (s.pauseFlags || !s.mix || !s.mix->reverb[0].defined || s.state == 0 || s.weight <= 0) continue;
            const u32 p = s.mix->priority;
            if (room.enabled && p < priority) continue;
            if (!room.enabled || p > priority) {
                room = {};
                room.roomFilterHz = room.decaySec = room.density = room.roomSize = 0;
                priority = p;
                totalWeight = 0;
                delayWeighted = 0;
            }
            const SceneMix::ReverbPreset& preset = s.mix->reverb[0];
            const f32 w = s.weight;
            room.enabled = true;
            totalWeight += w;
            room.wetGain += w * mbToLinear(preset.wetLevel());
            room.reflectionsDelayMs += u32(w * preset.reflectionsDelay());
            delayWeighted += w * f32(preset.words[2] & 0xff);
            room.roomFilterHz += w * preset.roomFilterFreq();
            room.roomMainDb += w * preset.roomFilterMain();
            room.roomHFDb += w * preset.roomFilterHF();
            room.reflectionsDb += w * preset.reflectionsGain();
            room.reverbDb += w * preset.reverbGain();
            room.decaySec += w * preset.decayTime();
            room.density += w * preset.density();
            room.roomSize += w * preset.roomSize();
        }
    }
    if (room.enabled && totalWeight > 0) {
        const f32 inv = 1.0f / totalWeight;
        room.reflectionsDelayMs = u32(f32(room.reflectionsDelayMs) * inv);
        room.reverbDelayMs = u8(std::clamp(roundAway(delayWeighted * inv), 0, 85));
        room.roomFilterHz *= inv;
        room.roomMainDb *= inv;
        room.roomHFDb *= inv;
        room.reflectionsDb *= inv;
        room.reverbDb *= inv;
        room.decaySec *= inv;
        room.density *= inv;
        room.roomSize *= inv;
    }
    mixer_.setReverb(room);
    for (auto& ip : instances_) {
        Instance& inst = *ip;
        if (inst.ended) continue;
        if (inst.pending) {  // not started yet (its delay): nothing plays, and its +0x24 isn't kept
            inst.frameVolume = 0;
            continue;
        }
        // 0x5C24E0 updates only the instances without pause flags (+0x18): held, an instance whose
        // live sets and snapshots are all held isn't (one with none left still ends below)
        const bool anyHeld =
            std::any_of(inst.sets.begin(), inst.sets.end(), [](const SetPlay& sp) { return sp.pauseFlags != 0 && !sp.finished; }) ||
            std::any_of(inst.snapshots.begin(), inst.snapshots.end(), [](const Snapshot& s) { return s.pauseFlags != 0 && s.state != 0; });
        const bool held =
            anyHeld &&
            std::all_of(inst.sets.begin(), inst.sets.end(), [](const SetPlay& sp) { return sp.pauseFlags != 0 || sp.finished; }) &&
            std::all_of(inst.snapshots.begin(), inst.snapshots.end(), [](const Snapshot& s) { return s.pauseFlags != 0 || s.state == 0; });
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
        // 0x5D5CE0 (SLib +0x1830 taken as 1 / frame time).
        if (inst.hasLastPosition && dt > 0) {
            inst.velocity = (inst.params.position - inst.lastPosition) * (1.0f / dt);
        } else {
            inst.velocity = {};
            inst.hasLastPosition = true;
        }
        inst.lastPosition = inst.params.position;
        if (inst.params.positioned)
            for (SetPlay& sp : inst.sets) {
                const Insert* filter = sp.set ? sp.set->insert(Insert::kFilter) : nullptr;
                if (!sp.finished && filter && (filter->insertFlag & Insert::kFilterPropagation))
                    propagation_.step(sp.propagation, listener_.position, inst.params.position, dt);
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
            if (sp.groupStopping) {
                sp.groupStopAge += dt;
                if (sp.groupStopAge >= sp.groupStopDuration) {
                    for (const Track& t : sp.tracks) mixer_.stop(t.voice);
                    sp.finished = true;
                    continue;
                }
            }
            bool playing = false;
            for (const Track& t : sp.tracks) playing |= mixer_.playing(t.voice);
            if (!playing && sp.seqStopping) {
                // A stopped sorted sequence: its file over (0x5E3E60 in state 3 -> 0x5E3CB0)
                if (sp.wait > 0) {
                    sp.wait -= dt;
                } else if (!sortedSequenceStopNext(sp)) {
                    sp.finished = true;
                }
            } else if (!playing) {
                if (sp.sequence && !inst.stopping && !sp.groupStopping) {
                    if (sp.wait > 0) {
                        sp.wait -= dt;
                    } else {
                        advanceSequence(sp);
                    }
                } else {
                    sp.finished = true;
                }
            }
            if (!sp.finished) updateUsers(inst, sp, 1);
            any |= !sp.finished;
        }
        for (Instance::MultiGroup& group : inst.multiGroups) {
            if (group.stopSent) continue;
            bool firstAlive = false;
            for (size_t i = group.setBegin; i < group.firstSetEnd; ++i)
                firstAlive |= !inst.sets[i].finished;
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
                sp.groupStopping = true;
                if (sp.set) {
                    if (const Insert* fo = sp.set->insert(Insert::kFadeOut)) sp.groupStopDuration = fo->duration;
                }
                if (sp.groupStopDuration <= 0) {
                    for (const Track& t : sp.tracks) mixer_.stop(t.voice);
                    sp.finished = true;
                }
            }
            for (size_t i = group.snapshotBegin; i < group.snapshotEnd; ++i)
                stopSnapshot(inst.snapshots[i]);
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
                                     clampMb(inst.sets.front().userMb));
        inst.frameVolume = 0;
    }
    instances_.erase(std::remove_if(instances_.begin(), instances_.end(), [](const auto& i) { return i->ended; }),
                     instances_.end());
    pauseStep(dt);  // 0x5C1EC0's 0x5C4440, after the lists' updates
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
        if (!sp.admitted) continue;
        if (!s.empty()) s += ", ";
        s += lib_.nameOf(sp.key);
        if (sp.set) s += core::format(" (%d mB, bus %u)", sp.volume, sp.set->group);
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
    if (!list.untracked && !list.ids.empty() && !force && snd::playing(system_, list) && list.item == i32(item)) {
        return list.ids.front();
    }
    // FUN_1003A1C0
    if (switchVariable >= 0 && switchValue >= 0) system_.setSwitch(params.owner, u32(switchVariable), u32(switchValue));
    System::InstanceId id = 0;
    if (list.untracked) {
        id = system_.playKitItem(kit, item, params);  // SND_Play
    } else {
        if (reset_) {
            snd::stop(system_, list);  // FUN_1003A440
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

}  // namespace snd
