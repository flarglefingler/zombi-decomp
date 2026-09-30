#include "snd/system.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

#include "core/log.h"
#include "snd/attenuation.h"

namespace snd {

namespace {

constexpr u32 kDefaultSceneMix = 0x87006F28;  // _Smx_Config.smx, if default.cfg can't be read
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
        else if (key == "SND_EmulationThreshold") c.emulationThreshold = Millibel(v);
        else if (key == "SND_MaxStream[PC]") c.maxStreams = u32(v);
        else if (key == "SND_Rolloff") c.rolloff = std::strtof(value.c_str(), nullptr);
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
    Millibel fileVolume = 0;
    u32 channels = 1;
};

struct System::SetPlay {
    u32 key = 0;
    std::shared_ptr<const SoundSet> set;  // null for a bare wave
    Millibel volume = 0;                  // mi_Volume + random (the instance's +0x1C)
    std::vector<Track> tracks;
    bool sequence = false;                // modes 2, 3, 5, 6, 9
    u32 slot = 0;                         // sequences: the current slot
    i32 loopsDone = 0;
    u32 played = 0;
    f32 wait = 0;                         // sequences: blank time before the next slot
    bool finished = false;
};

struct System::Instance {
    InstanceId id = 0;
    PlayParams params;
    std::vector<SetPlay> sets;
    f32 age = 0;
    bool stopping = false;
    f32 stopAge = 0;
    f32 stopDuration = 0;
    bool ended = false;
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
    try {
        auto bytes = lib_.read(config_.sceneMix);
        if (!bytes) throw core::LoadError("not in any archive");
        sceneMix_ = parseSceneMix(res::Resource(std::move(*bytes)));
    } catch (const std::exception& e) {
        LOG_WARN("scene mix %08X: %s; buses at 0 mB", config_.sceneMix, e.what());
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

void System::addSet(Instance& inst, u32 key, int depth) {
    auto s = set(key);
    if (!s) return;
    for (const Insert& in : s->inserts) {  // curves the per-frame update reads
        if (in.type == Insert::kFadeIn || in.type == Insert::kFadeOut || in.isUser()) curve(in.curveKey);
    }
    SetPlay sp;
    sp.key = key;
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
                // No game sets the switch variables here: the default value picks the child.
                size_t pick = 0;
                for (size_t i = 0; i < m->switchValues.size() && i < m->children.size(); i++) {
                    if (m->switchValues[i] == m->defaultValue) {
                        pick = i;
                        break;
                    }
                }
                addChild(inst, m->children[pick].key, m->children[pick].type, depth + 1);
            } else {
                for (const auto& c : m->children) addChild(inst, c.key, c.type, depth + 1);
            }
            break;
        }
        case SlibType::Wave: {
            SetPlay sp;
            sp.key = key;
            inst.sets.push_back(std::move(sp));
            break;
        }
        default:  // scene mixes and micro configs are states, not sounds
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
    t.channels = format->channels;
    t.voice = mixer_.play(std::move(source), 0, 0, delay);
    // The file volume is added for every mode except the chains (0x5C6EB0).
    if (sp.set && sp.set->playMode != 2 && sp.set->playMode != 3) t.fileVolume = roundAway(fd.volume * 100.0f);
    if (!t.voice) return false;
    sp.tracks.push_back(t);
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
    }
    sp.slot = next;
    if (!startTrack(sp, next, s.playMode >= 5) && next < s.fileDescs.size()) sp.wait = s.fileDescs[next].blankDuration;
}

System::InstanceId System::play(u32 key, u32 type, const PlayParams& params) {
    auto inst = std::make_unique<Instance>();
    inst->params = params;
    addChild(*inst, key, type, 0);
    for (SetPlay& sp : inst->sets) startSet(sp);
    inst->sets.erase(std::remove_if(inst->sets.begin(), inst->sets.end(), [](const SetPlay& sp) { return sp.finished; }),
                     inst->sets.end());
    if (inst->sets.empty()) return 0;
    inst->id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;
    applyGains(*inst);
    const InstanceId id = inst->id;
    instances_.push_back(std::move(inst));
    return id;
}

void System::stop(InstanceId id) {
    for (auto& inst : instances_) {
        if (inst->id != id || inst->stopping) continue;
        inst->stopping = true;
        for (const SetPlay& sp : inst->sets) {
            if (!sp.set) continue;
            if (const Insert* fo = sp.set->insert(Insert::kFadeOut)) inst->stopDuration = std::max(inst->stopDuration, fo->duration);
        }
        if (inst->stopDuration <= 0) {
            for (SetPlay& sp : inst->sets) {
                for (Track& t : sp.tracks) mixer_.stop(t.voice);
            }
            inst->ended = true;
        }
    }
}

bool System::playing(InstanceId id) const {
    for (const auto& inst : instances_) {
        if (inst->id == id) return !inst->ended;
    }
    return false;
}

void System::setPosition(InstanceId id, core::Vec3 position) {
    for (auto& inst : instances_) {
        if (inst->id == id) inst->params.position = position;
    }
}

void System::setVolume(InstanceId id, Millibel volume) {
    for (auto& inst : instances_) {
        if (inst->id == id) inst->params.volume = volume;
    }
}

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
    if (inst.stopping && inst.stopDuration > 0) {
        if (const Insert* fo = sp.set->insert(Insert::kFadeOut); fo && fo->duration > 0) {
            mb += roundAway(dbAt(*fo, inst.stopAge / fo->duration, true) * 100.0f);
        }
    }
    return clampMb(mb);
}

// User inserts (types 8..23, "RTPC"; 0x5CC160, applied by 0x5CB710). Flags: byte 0 is the
// source (1 time since start, 2 the length of the instance's vector at +0x78, probably its
// velocity, 0x33 distance to the listener, 3..18 instance parameter
// 0..15, 0x13..0x32 global game parameter 0..31), byte 1 the target, byte 2 how x leaves the
// curve's domain (0x10 wrap, 0x80 clamp). Only the volume target (byte 1 = 1: += round(y * 100)
// mB) is applied; pitch (2), filters (3, 4, 9..) and sends (5, 6) aren't. Parameters nobody
// sets stay 0, like the exe's tables without gamecode.
Millibel System::userVolume(const Instance& inst, const SetPlay& sp) const {
    if (!sp.set) return 0;
    i64 mb = 0;
    for (const Insert& in : sp.set->inserts) {
        if (!in.isUser() || ((in.flags >> 8) & 0xFF) != 1) continue;
        auto it = curves_.find(in.curveKey);
        if (it == curves_.end() || !it->second) continue;
        const k3d::Curve& c = *it->second;
        const u32 source = in.flags & 0xFF;
        f32 x = 0;
        if (source == 1) {
            x = inst.age;
        } else if (source == 2) {
            x = 0;  // |instance +0x78| (0x5CC160), not the distance: no sound moves yet
        } else if (source == 0x33) {
            x = inst.params.positioned ? core::length(inst.params.position - listener_.position) : 0.0f;
        } else if (source >= 0x13 && source < 0x33) {
            x = gameParams_[source - 0x13];
        }
        const f32 span = c.maxX - c.minX;
        if ((in.flags & 0x100000) && span > 0) {
            x = c.minX + std::fmod(std::fmod(x - c.minX, span) + span, span);
        } else {
            x = std::clamp(x, std::min(c.minX, c.maxX), std::max(c.minX, c.maxX));
        }
        mb += roundAway(c.evaluate(x) * 100.0f);
    }
    return clampMb(mb);
}

void System::applyGains(Instance& inst) {
    const core::Vec3 right = core::normalize(core::cross(listener_.forward, listener_.up));
    for (SetPlay& sp : inst.sets) {
        const Insert* v3 = sp.set ? sp.set->insert(Insert::kVolume3d) : nullptr;
        const bool is3d = v3 && inst.params.positioned;
        i64 mb = i64(sp.volume) + inst.params.volume + fade(inst, sp) + userVolume(inst, sp);
        if (sp.set) mb += sceneMix_.chainLevel(sp.set->group);
        f32 pan[2] = {1, 1};
        if (is3d) {
            mb += attenuation(v3->volume3d, inst.params.position, inst.params.axes, listener_.position, config_.rolloff);
            // Simple equal-power pan from the direction in the listener's frame (SLib's pan
            // insert tables aren't decoded): centre (1, 1), hard left (1.41, 0).
            const core::Vec3 d = inst.params.position - listener_.position;
            const f32 len = core::length(d);
            const f32 p = len > 1e-4f ? std::clamp(core::dot(d, right) / len, -1.0f, 1.0f) : 0.0f;
            const f32 theta = (p + 1) * 0.25f * 3.14159265f;
            pan[0] = 1.41421356f * std::cos(theta);
            pan[1] = 1.41421356f * std::sin(theta);
        }
        for (Track& t : sp.tracks) {
            const Millibel total = clampMb(mb + t.fileVolume);
            const f32 g = total < config_.emulationThreshold ? 0.0f : mbToLinear(total);
            f32 l = g * pan[0], r = g * pan[1];
            if (is3d && t.channels > 1) {
                // A stereo emitter keeps its image: its far side is attenuated, not boosted.
                l = g * std::min(1.0f, pan[0]);
                r = g * std::min(1.0f, pan[1]);
            }
            mixer_.setGain(t.voice, l, r);
        }
    }
}

void System::update(f32 dt) {
    for (auto& ip : instances_) {
        Instance& inst = *ip;
        if (inst.ended) continue;
        inst.age += dt;
        if (inst.stopping) {
            inst.stopAge += dt;
            if (inst.stopAge >= inst.stopDuration) {
                for (SetPlay& sp : inst.sets) {
                    for (Track& t : sp.tracks) mixer_.stop(t.voice);
                }
                inst.ended = true;
                continue;
            }
        }
        bool any = false;
        for (SetPlay& sp : inst.sets) {
            if (sp.finished) continue;
            bool playing = false;
            for (const Track& t : sp.tracks) playing |= mixer_.playing(t.voice);
            if (!playing) {
                if (sp.sequence && !inst.stopping) {
                    if (sp.wait > 0) {
                        sp.wait -= dt;
                    } else {
                        advanceSequence(sp);
                    }
                } else {
                    sp.finished = true;
                }
            }
            any |= !sp.finished;
        }
        if (!any) {
            inst.ended = true;
            continue;
        }
        applyGains(inst);
    }
    instances_.erase(std::remove_if(instances_.begin(), instances_.end(), [](const auto& i) { return i->ended; }),
                     instances_.end());
}

void System::render(f32* out, u32 frames) {
    if (!background_) streamer_.flush();
    mixer_.render(out, frames);
}

std::string System::describe(InstanceId id) const {
    for (const auto& inst : instances_) {
        if (inst->id != id) continue;
        std::string s;
        for (const SetPlay& sp : inst->sets) {
            if (!s.empty()) s += ", ";
            s += lib_.nameOf(sp.key);
            if (sp.set) s += core::format(" (%d mB, bus %u)", sp.volume, sp.set->group);
        }
        return s;
    }
    return "";
}

}  // namespace snd
