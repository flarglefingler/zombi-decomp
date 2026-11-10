#include "snd/world.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ai/class_registrator.h"
#include "core/log.h"
#include "obj/game_object.h"
#include "wor/objects.h"
#include "k3d/visual/visual.h"
#include "snd/snf/bind_shape.h"

namespace snd {

namespace {

SoundWorld* gActiveSoundWorld = nullptr;

constexpr u32 kControlApplyAtLoad = 0x4;  // mu32_ControlFlags: Apply (0x8) set at load (0x632287)
constexpr f32 kSideProbeHeight = 1.0f;    // side probes start this far above the door's floor

const char* modeName(u8 mode) {
    switch (mode) {
        case SoundKit::None: return "script";
        case SoundKit::Zone: return "zone";
        case SoundKit::Condition: return "condition";
        case SoundKit::OnceAtStart: return "once";
        case SoundKit::Always: return "always";
        case SoundKit::ActivatedWithControl: return "activation(ctl)";
        case SoundKit::Activated: return "activation";
        case SoundKit::MixState: return "mix-state";
        default: return "?";
    }
}

core::Vec3 axisOf(const core::Mat4& m, int i) { return core::normalize({m.m[i * 4], m.m[i * 4 + 1], m.m[i * 4 + 2]}); }

}  // namespace

// A sound kit on its object, with the player's state (the player data at SNK +0x48).
struct SoundWorld::Emitter {
    u32 objectKey = 0;
    u32 componentKey = 0;
    std::string name;
    SoundKit kit;
    std::unique_ptr<reflx::zd_TriggerStock> triggers[SoundKit::TriggerCount];
    core::Mat4 transform;
    core::Vec3 position;
    core::Vec3 axes[3];
    bool applied = false;             // active at load: the player runs
    std::vector<zde::Zone> zones;     // the object's event zones, in component order
    int state = 0;                    // +0x64
    f32 playTimer = 0;                // +0x68
    f32 stopTimer = 0;                // +0x6C
    u16 playCount = 0;                // +0x70
    u16 stopCount = 0;                // +0x72
    u32 signals = 0;                  // +0x54: 1/4 activation, 2/8 deactivation
    std::vector<System::InstanceId> instances;  // +0x5C list
};

// A sound field on its object: the parsed field, its area mesh and the per-layer state.
struct SoundWorld::Field {
    u32 objectKey = 0;
    u32 componentKey = 0;
    std::string name;
    SoundField field;
    std::unique_ptr<AreaMesh> mesh;
    core::Mat4 transform, toLocal;
    std::shared_ptr<const Bank> banks[2];
    // For each layer and bind: the areas on its two sides (0x6DD9A0 casts the area ray from
    // points beyond each face), -1 when the probe finds none.
    std::vector<std::pair<int, int>> sides[2];
    struct Slot {
        int area = -1;
        System::InstanceId instance = 0;
    };
    struct LayerState {
        int state = 0;       // 0 none, 1 one area, 2 inside a bind
        int area = -1;       // state 1
        int bind = -1;       // state 2 (the index; +0x48 holds its UID)
        f32 weight = 0;      // state 2: progression from side 0 to side 1 (+0x58)
        Millibel volume[2] = {0, 0};  // the two sides' bed levels the last update set
        Slot slots[4];
    } layers[2];
    // The open level of each bind shape a door set (+0x60 of the shape, 1 from 0x779210): by the
    // bind that carries the shape, which a layer-0 bind borrows through its slot tag
    std::map<const SoundField::Bind*, f32> open;
    f32 openOf(const SoundField::Bind* shape) const {
        const auto it = open.find(shape);
        return it == open.end() ? 1.0f : it->second;
    }
};

SoundWorld::SoundWorld(System& system, const k3d::Scene& scene) : system_(system) {
    const big::Library& lib = system.library();
    for (const k3d::SceneSoundObject& so : scene.soundObjects) {
        const std::string objName = lib.nameOf(so.objectKey);
        std::vector<zde::Zone> zones;
        for (const res::Ref& ref : so.refs) {
            if (ref.role != zde::kComponent || !ref.resolvedByLoader()) continue;
            try {
                auto bytes = lib.read(ref.key);
                if (!bytes) throw core::LoadError("not in any archive");
                zones.push_back(zde::parse(res::Resource(std::move(*bytes))));
            } catch (const std::exception& e) {
                LOG_WARN("zone %08X (%s): %s", ref.key, lib.nameOf(ref.key).c_str(), e.what());
                zones.push_back({});
            }
        }
        for (const res::Ref& ref : so.refs) {
            if (!ref.resolvedByLoader()) continue;
            try {
                if (ref.role == kComponentSoundKit) {
                    auto bytes = lib.read(ref.key);
                    if (!bytes) throw core::LoadError("not in any archive");
                    auto e = std::make_unique<Emitter>();
                    e->objectKey = so.objectKey;
                    e->componentKey = ref.key;
                    e->name = objName;
                    e->kit = parseSoundKit(res::Resource(std::move(*bytes)));
                    e->transform = so.transform;
                    e->position = {so.transform.m[12], so.transform.m[13], so.transform.m[14]};
                    for (int i = 0; i < 3; i++) e->axes[i] = axisOf(so.transform, i);
                    // 0x63EBC0 copies the MDF header's bit 0 to its apply flag;
                    // 0x632287 applies the owner from its control flags.
                    e->applied = (so.controlFlags & kControlApplyAtLoad) && (e->kit.modifierFlags & 1);
                    e->zones = zones;
                    e->signals = 1 | 4;  // FUN_00813BE0: the player's reset sets the activation bits
                    emitters_.push_back(std::move(e));
                } else if (ref.role == kComponentSoundField && (so.controlFlags & kControlApplyAtLoad)) {
                    // (All 53 sound-field objects in the game are applied at load.)
                    auto bytes = lib.read(ref.key);
                    if (!bytes) throw core::LoadError("not in any archive");
                    auto f = std::make_unique<Field>();
                    f->objectKey = so.objectKey;
                    f->componentKey = ref.key;
                    f->name = objName;
                    f->field = parseSoundField(res::Resource(std::move(*bytes)));
                    // The local frame: 0x6DF590 takes points into the owner object's space.
                    f->transform = so.transform;
                    f->toLocal = so.transform.inverse();
                    auto geo = lib.read(f->field.meshKey);
                    if (!geo) throw core::LoadError(core::format("area mesh %08X missing", f->field.meshKey));
                    k3d::Visual visual = k3d::parseVisual(res::Resource(std::move(*geo)));
                    f->mesh = std::make_unique<AreaMesh>(visual.mesh);
                    for (int l = 0; l < 2; l++) {
                        if (f->field.banks[l]) f->banks[l] = system_.bank(f->field.banks[l]);
                    }
                    // Each bind's two sides: probes beyond each face of the door quad, at the
                    // far end of its transition zone (the shape's virtual +0xC, 0x853210).
                    for (int l = 0; l < 2; l++) {
                        for (const SoundField::Bind& b : f->field.layers[l].binds) {
                            std::pair<int, int> side{-1, -1};
                            const SoundField::Bind* s = f->field.shapeOf(u32(l), b);
                            if (s && s->vects.size() >= 4) {
                                const core::Vec3 mA = (s->vects[0] + s->vects[1]) * 0.5f;
                                const core::Vec3 mB = (s->vects[2] + s->vects[3]) * 0.5f;
                                core::Vec3 n{mB.x - mA.x, mB.y - mA.y, 0};
                                if (core::length(n) < 1e-3f) n = {-(s->vects[1].y - s->vects[0].y), s->vects[1].x - s->vects[0].x, 0};
                                n = core::normalize(n);
                                auto depth = [&](size_t i) { return i < s->depths.size() ? s->depths[i] : 2.0f; };
                                const f32 dA = 0.5f * (depth(0) + depth(1)), dB = 0.5f * (depth(2) + depth(3));
                                const core::Vec3 up{0, 0, kSideProbeHeight};
                                const f32 reach = f->field.rayDepth + kSideProbeHeight;
                                if (auto h = f->mesh->below(mA - n * dA + up, reach)) side.first = h->area[l];
                                if (auto h = f->mesh->below(mB + n * dB + up, reach)) side.second = h->area[l];
                            }
                            f->sides[l].push_back(side);
                        }
                    }
                    fields_.push_back(std::move(f));
                }
            } catch (const std::exception& e) {
                LOG_WARN("sound component %08X (%s) on %s: %s", ref.key, lib.nameOf(ref.key).c_str(), objName.c_str(),
                         e.what());
            }
        }
    }
    LOG_INFO("sound: %zu emitters (%zu start on their own), %zu sound fields", emitters_.size(), autoEmitters(),
             fields_.size());
    activate();
}

void SoundWorld::activate() {
    gActiveSoundWorld = this;
    system_.setOcclusionEvaluator([this](core::Vec3 source) { return occlusionFrequency(source); });
}

SoundWorld* SoundWorld::active() { return gActiveSoundWorld; }

void SoundWorld::kitApplyChanged(u32 objectKey, u32 componentKey, bool applies, bool flag) {
    for (auto& ptr : emitters_) {
        Emitter& e = *ptr;
        if (e.objectKey != objectKey || e.componentKey != componentKey) continue;
        if (applies) {
            // 0x75EFC0: the control and ordinary activation bits of the kit player.
            if (flag) e.signals |= 1;
            e.signals |= 4;
            e.applied = true;
        } else {
            // 0x75EFC0 reads player +0x20, the stop mode, not the play mode.
            // Stop modes 5/6 step their 0x6E0240 state machine
            // through the stop signal before the component stops updating.
            if (flag) e.signals = 2;
            e.signals = 8;
            if (e.kit.stopModeByte() == SoundKit::ActivatedWithControl ||
                e.kit.stopModeByte() == SoundKit::Activated) {
                for (int i = 0; i < 10; ++i) {
                    updateEmitter(e, 0);
                    if (e.state == 7 || e.state == 4 || e.state == 0 || e.state == 1) break;
                }
                // 0x813BE0 if ten updates cannot settle the player
                if (e.state != 7 && e.state != 4 && e.state != 0 && e.state != 1) playerReset(e);
            }
            e.signals &= ~0xAu;
            e.applied = false;
        }
    }
}

void SoundWorld::playerReset(Emitter& e) {
    // 0x813BE0
    e.signals |= 5;
    for (System::InstanceId id : e.instances) system_.destroy(id);  // SLib vt+8 (DAT_00D9B7A4)
    e.instances.clear();
    if (e.kit.limitKind() == 3 || e.state != 7) e.state = 0;
    e.playTimer = 0;
    e.stopTimer = 0;
    if (e.kit.limitKind() == 0 || e.kit.limitKind() == 3) e.playCount = 0;
    if ((e.kit.stopMode & 0xFF0000) == 0 || (e.kit.stopMode & 0xFF0000) == 0x30000) e.stopCount = 0;
    for (auto& trigger : e.triggers)
        if (trigger) trigger->reset();  // 0x7AC660 / 0x7AC8F0
}

void SoundWorld::reinit() {
    for (auto& ptr : emitters_) {
        Emitter& e = *ptr;
        // 0x75F340: the player reset (0x813BE0), then a once-at-start kit with a negative delay
        // (+0x10) waits at state 1, or ends (7) once its limit is reached (kinds 1 and 3; the
        // custom kind 2's test, 0x6E1690, needs a condition graph: [I] taken as passing)
        playerReset(e);
        const SoundKit& k = e.kit;
        if (e.state == 0 && k.mode() == SoundKit::OnceAtStart && k.playDelay <= 0.0f && k.playDelay != 0.0f) {
            e.state = 1;
            if ((k.limitKind() == 1 || k.limitKind() == 3) && k.playLimit <= e.playCount) e.state = 7;
        }
    }
    for (auto& ptr : fields_)
        for (Field::LayerState& st : ptr->layers) {
            // 0x738D50, per layer: no area (+0x44 0, +0x48 −1, +0x4C..+0x54 0), the four slots'
            // instances destroyed (SLib vt+8) and emptied
            for (Field::Slot& slot : st.slots)
                if (slot.instance) system_.destroy(slot.instance);
            st = Field::LayerState{};
        }
}

void SoundWorld::takeRetainedFrom(SoundWorld& previous) {
    // 0x610FD0 / 0x60EC90 discard only objects in worlds absent from the next
    // state's slots. A kept object's component player, and therefore its
    // sound instance, does not restart on a DynLoading or SynchroLoading commit.
    for (auto& current : emitters_)
        for (auto& old : previous.emitters_)
            if (current->objectKey == old->objectKey && current->componentKey == old->componentKey) {
                current.swap(old);
                break;
            }
    for (auto& current : fields_)
        for (auto& old : previous.fields_)
            if (current->objectKey == old->objectKey && current->componentKey == old->componentKey) {
                current.swap(old);
                break;
            }
}

SoundWorld::~SoundWorld() {
    if (gActiveSoundWorld == this) gActiveSoundWorld = nullptr;
    system_.setOcclusionEvaluator({});
    for (auto& e : emitters_) stopKit(*e);
    for (auto& f : fields_) {
        for (auto& layer : f->layers) {
            for (auto& slot : layer.slots) system_.stop(slot.instance);
        }
    }
}

std::vector<std::string> SoundWorld::activeSources() const {
    std::vector<std::string> out;
    auto label = [&](System::InstanceId id) {
        std::string s = system_.describe(id);
        if (const size_t at = s.find(" ("); at != std::string::npos) s.resize(at);
        return s;
    };
    for (const auto& f : fields_)
        for (u32 l = 0; l < 2; l++)
            for (const Field::Slot& slot : f->layers[l].slots)
                if (slot.instance && system_.playing(slot.instance))
                    out.push_back("field " + f->name + " L" + std::to_string(l) + " " + label(slot.instance));
    for (const auto& e : emitters_)
        for (System::InstanceId id : e->instances)
            if (system_.playing(id)) out.push_back("kit " + e->name + " " + label(id));
    std::sort(out.begin(), out.end());
    return out;
}

// SNF callback 0x6DE130, invoked by a type-24 filter insert with bit 31 set at 0x5F52A0.
// It probes down from the source to find its sound-field area, then compares it with the
// listener's area. [I] In a bind, either side's frequency rises toward 20 kHz with its
// share of the door progression; overlap priority remains untraced (deviations.md T66).
// The executable uses field flags 4 for layer 0, otherwise 8 for 1.
u32 SoundWorld::occlusionFrequency(core::Vec3 source) const {
    const Field* chosen = nullptr;
    int area = -1, layer = 0;
    f32 highest = -1e30f;
    for (const auto& fp : fields_) {
        const Field& f = *fp;
        if (!(f.field.flags & 12)) continue;
        const int l = (f.field.flags & 4) ? 0 : 1;
        const auto hit = f.mesh->below(f.toLocal.transformPoint(source), f.field.rayDepth);
        if (!hit || hit->z < highest) continue;
        chosen = &f;
        highest = hit->z;
        area = hit->area[l];
        layer = l;
    }
    if (!chosen || area < 0) return 0;
    const Field::LayerState& st = chosen->layers[layer];
    const u32 closed = system_.config().occlusionInitFreq;
    if (st.state == 1) return st.area == area ? 0 : closed;
    if (st.state != 2 || st.bind < 0 || size_t(st.bind) >= chosen->sides[layer].size()) return 0;
    const auto [side0, side1] = chosen->sides[layer][st.bind];
    const f32 open = area == side0 ? 1.0f - st.weight : area == side1 ? st.weight : 0.0f;
    return u32(roundAway(f32(closed) + std::clamp(open, 0.0f, 1.0f) * f32(20000 - closed)));
}

size_t SoundWorld::autoEmitters() const {
    return size_t(std::count_if(emitters_.begin(), emitters_.end(), [](const auto& e) {
        const u8 m = e->kit.mode();
        return e->applied && e->kit.complete && m >= SoundKit::OnceAtStart && m <= SoundKit::Activated;
    }));
}

i32 SoundWorld::runTrigger(Emitter& e, SoundKit::TriggerSlot slot) const {
    if (!objects_) return -2;
    auto& trigger = e.triggers[slot];
    if (!trigger) {
        const SoundKit::TriggerStock& stock = e.kit.triggers[slot];
        if (stock.bytes.empty()) return -2;
        const reflx::zd_Resource resource{stock.bytes.data(), stock.bytes.size(), stock.refs.data(), stock.refs.size()};
        trigger = objects_->classes().triggerStock(resource);
        if (!trigger) return -2;
    }
    return trigger->run(objects_->loadedObject(e.objectKey));
}

// Play conditions (0x6E1770).
bool SoundWorld::playCondition(Emitter& e) const {
    const SoundKit& k = e.kit;
    bool c = false;
    switch (k.mode()) {
        case SoundKit::Always: return true;
        case SoundKit::ActivatedWithControl: return (e.signals & 1) != 0;
        case SoundKit::Activated: return (e.signals & 4) != 0;
        case SoundKit::OnceAtStart: return e.playCount == 0;
        case SoundKit::Condition: {
            const i32 result = runTrigger(e, SoundKit::PlayTest);
            return result >= 0 && ((result != 0) != k.inverted());
        }
        case SoundKit::Zone:
            // The activator (the player, or a micro) stands in for the listener here.
            if (k.playZone >= e.zones.size()) return false;
            c = e.zones[k.playZone].contains(e.transform, listener_.position);
            return k.inverted() ? !c : c;
        case SoundKit::MixState:  // no scene-mix group is ever active without gamecode
            return k.inverted();
        default: return false;
    }
}

// Stop conditions (0x6E19C0): the mirror, with the deactivation bits.
bool SoundWorld::stopCondition(Emitter& e) const {
    const SoundKit& k = e.kit;
    const bool inverted = (k.stopMode & 0xFF00) == 0x100;
    switch (k.stopModeByte()) {
        case SoundKit::Always: return true;
        case SoundKit::ActivatedWithControl: return (e.signals & 2) != 0;
        case SoundKit::Activated: return (e.signals & 8) != 0;
        case SoundKit::OnceAtStart: return e.stopCount == 0;
        case SoundKit::Zone: {
            if (k.stopZone >= e.zones.size()) return false;
            const bool c = e.zones[k.stopZone].contains(e.transform, listener_.position);
            return inverted ? !c : c;
        }
        case SoundKit::Condition: {
            const i32 result = runTrigger(e, SoundKit::StopTest);
            return result >= 0 && ((result != 0) != inverted);
        }
        case SoundKit::MixState: return inverted;
        default: return false;
    }
}

// FUN_006E0C20: plays the kit's sound (or every item of its first bank) while under
// mu_MaxInstance; the localizer (mode 0: static at the object) places it.
void SoundWorld::playKit(Emitter& e) {
    e.instances.erase(std::remove_if(e.instances.begin(), e.instances.end(),
                                     [&](System::InstanceId id) { return !system_.playing(id); }),
                      e.instances.end());
    if (e.instances.size() >= e.kit.maxInstance) return;
    runTrigger(e, SoundKit::PlayExec);  // 0x6E0C20: before starting the sound, result ignored
    PlayParams p;
    p.positioned = true;
    p.position = e.position;
    for (int i = 0; i < 3; i++) p.axes[i] = e.axes[i];
    p.owner = Owner(reinterpret_cast<uintptr_t>(&e));  // the kit is its instances' switch owner
    auto start = [&](u32 key, u32 type) {
        if (System::InstanceId id = system_.play(key, type, p)) {
            e.instances.push_back(id);
            if (std::getenv("ZD_SND_LOG")) LOG_INFO("sound: %s plays %s", e.name.c_str(), system_.describe(id).c_str());
        }
    };
    if (!e.kit.useBank) {
        start(e.kit.soundKey, e.kit.soundType);
    } else if (!e.kit.banks.empty()) {
        if (auto bank = system_.bank(e.kit.banks[0])) {
            for (const Bank::Item& item : bank->items) start(item.key, item.type);
        }
    }
}

void SoundWorld::stopKit(Emitter& e) {
    for (System::InstanceId id : e.instances) system_.stop(id);
    e.instances.clear();
}

// The player's state machine (0x6E0240).
void SoundWorld::updateEmitter(Emitter& e, f32 dt) {
    if (!e.applied || !e.kit.complete) return;  // components of objects that aren't applied don't update
    const SoundKit& k = e.kit;
    const int entry = e.state;
    auto isPlaying = [&] {  // FUN_006E1C10
        for (System::InstanceId id : e.instances) {
            if (system_.playing(id)) return true;
        }
        return false;
    };
    auto limitReached = [&] {
        const u8 kind = k.limitKind();
        return (kind == 1 || kind == 3) && k.playLimit <= e.playCount;  // kind 2 (custom) isn't traced
    };
    auto retriggerPlay = [&] {
        if (playCondition(e)) {
            e.playTimer += dt;
            if (k.playDelay <= e.playTimer) playKit(e);
        } else {
            e.playTimer = 0;
        }
    };
    auto checkStop = [&] {
        if (stopCondition(e)) {
            e.stopTimer += dt;
            if (k.stopDelay <= e.stopTimer) {
                runTrigger(e, SoundKit::StopExec);  // 0x6E15C0, result ignored
                stopKit(e);
                e.stopCount++;
                e.state = 5;
            }
        } else {
            e.stopTimer = 0;
        }
    };
    switch (e.state) {
        case 0:
            if (k.mode() == SoundKit::None) {
                e.state = 4;
            } else {
                e.state = 1;
                if (limitReached()) e.state = 7;
            }
            break;
        case 1:
            if (playCondition(e)) {
                e.playTimer += dt;
                if (k.playDelay <= e.playTimer) {
                    playKit(e);
                    e.playCount++;
                    e.state = k.stopModeByte() == 0 ? 2 : 3;
                    e.stopTimer = 0;
                }
            } else {
                e.playTimer = 0;
            }
            break;
        case 2:
            if (k.retrigger()) {
                retriggerPlay();
                if (!playCondition(e) && !isPlaying()) e.state = 5;
            } else if (!isPlaying()) {
                e.state = 5;
            }
            break;
        case 3:
            if (k.retrigger()) {
                retriggerPlay();
                checkStop();
            } else if (!isPlaying()) {
                e.state = 5;
            } else {
                checkStop();
            }
            break;
        case 5:
            switch (k.mode()) {
                case SoundKit::Zone:
                case SoundKit::Condition:
                case SoundKit::Always:
                case SoundKit::ActivatedWithControl:
                case SoundKit::Activated:
                case SoundKit::MixState:
                    e.state = limitReached() ? 7 : 6;
                    break;
                default:
                    e.state = 4;
                    break;
            }
            break;
        case 6:  // re-arm on the falling edge; "always" re-arms at once
            if (k.mode() == SoundKit::Always || !playCondition(e)) e.state = 1;
            break;
        case 4:
        case 7:
            stopKit(e);
            break;
    }
    if (entry != 0) e.signals &= ~5u;
}

// Area lookup (0x6DF5F0) and the per-layer update (0x6DE8F0 / 0x6DBDC0) for both the
// ambience and room-mix layers. The executable starts the bank item for either layer through
// the same 0x6DF3A0 path; the bank item in layer 1 is a scene-mix snapshot.
void SoundWorld::updateField(Field& f) {
    const core::Vec3 p = f.toLocal.transformPoint(listener_.position);
    const auto hit = f.mesh->below(p, f.field.rayDepth);
    for (int l = 0; l < 2; l++) {
        Field::LayerState& st = f.layers[l];
        const SoundField::Layer& layer = f.field.layers[l];
        // A bind whose shape holds the listener (0x6DDF80: its box, inclusive, from the floor up,
        // then the shape's own test) wins over the area under it when the floor hit is below the
        // bind's top (or there's no hit).
        int bind = -1;
        for (u32 idx : layer.sortedBinds) {
            const SoundField::Bind* s = f.field.shapeOf(u32(l), layer.binds[idx]);
            if (!s) continue;
            if (!bindShapeHolds(*s, p)) continue;
            if (hit && hit->z >= s->boxMax.z) break;
            bind = int(idx);
            break;
        }
        int want[2] = {-1, -1};
        Millibel volume[2] = {0, 0};
        // A side the probe finds no area for stays silent (its slot is empty), so a door to
        // the outside of the mesh fades the bed out.
        const std::pair<int, int> sides = bind >= 0 ? f.sides[l][bind] : std::pair<int, int>{-1, -1};
        if (bind >= 0 && (sides.first >= 0 || sides.second >= 0) && sides.first != sides.second) {
            // Progression through the door (the shape's virtual +8, 0x84CBC0, reconstructed):
            // 0.5 inside the quad, towards 0 / 1 across the transition zone on each side.
            const SoundField::Bind& s = *f.field.shapeOf(u32(l), layer.binds[bind]);
            const core::Vec3 mA = (s.vects[0] + s.vects[1]) * 0.5f, mB = (s.vects[2] + s.vects[3]) * 0.5f;
            core::Vec3 n{mB.x - mA.x, mB.y - mA.y, 0};
            const f32 thick = core::length(n);
            if (thick < 1e-3f) n = {-(s.vects[1].y - s.vects[0].y), s.vects[1].x - s.vects[0].x, 0};
            n = core::normalize(n);
            auto depth = [&](size_t i) { return i < s.depths.size() ? s.depths[i] : 2.0f; };
            const f32 dA = std::max(0.01f, 0.5f * (depth(0) + depth(1)));
            const f32 dB = std::max(0.01f, 0.5f * (depth(2) + depth(3)));
            const f32 d = core::dot(core::Vec3{p.x - mA.x, p.y - mA.y, 0}, n);
            f32 w = 0.5f;
            if (d < 0) w = 0.5f - 0.5f * std::min(1.0f, -d / dA);
            else if (d > thick) w = 0.5f + 0.5f * std::min(1.0f, (d - thick) / dB);
            // Every shape's progression ends with its open level (0x84C080): a shut door steps
            // from one side to the other at the quad
            w = bindShapeOpenProgression(w, f.openOf(&s));
            st.state = 2;
            st.bind = bind;
            st.weight = w;
            want[0] = sides.first;
            want[1] = sides.second;
            // FUN_006DD4F0: lin -> mB, or the bind's curve (x100) when it has one.
            auto sideVolume = [&](int side, f32 x) {
                const u32 key = size_t(side) < s.curves.size() ? s.curves[side] : 0;
                if (auto c = key ? system_.curve(key) : nullptr) return clampMb(roundAway(c->evaluate(x) * 100.0f));
                return linearToMb(x);
            };
            volume[0] = sideVolume(0, 1 - w);
            volume[1] = sideVolume(1, w);
        } else if (bind >= 0 || hit) {
            // One area: the bind's only side, or the area under the listener.
            int area = -1;
            if (bind >= 0) area = sides.first;
            if (area < 0 && hit) area = int(hit->area[l]);
            st.state = 1;
            st.area = area;
            want[0] = area;
        } else {
            st.state = 0;
            if (!(f.field.flags & 2)) continue;  // outside every area: the last bed keeps playing
        }
        st.volume[0] = volume[0];
        st.volume[1] = volume[1];
        // Keep the instances of areas still wanted, stop the others, start the new ones.
        Field::Slot next[4];
        for (int i = 0; i < 2; i++) {
            if (want[i] < 0) continue;
            for (Field::Slot& s : st.slots) {
                if (s.instance && s.area == want[i]) {
                    next[i] = s;
                    s = {};
                    break;
                }
            }
        }
        for (Field::Slot& s : st.slots) {
            if (s.instance) system_.stop(s.instance);
        }
        for (int i = 0; i < 2; i++) {
            if (want[i] < 0) continue;
            if (!next[i].instance && (!sourceOnly_ || l == 1) && f.banks[l] && size_t(want[i]) < f.banks[l]->items.size()) {
                // FUN_006DF3A0: the bank item, played in 2D.
                const Bank::Item& item = f.banks[l]->items[want[i]];
                PlayParams params;
                params.volume = volume[i];
                next[i].instance = system_.play(item.key, item.type, params);
                if (std::getenv("ZD_SND_LOG")) {
                    LOG_INFO("sound: area %d plays %s", want[i], system_.describe(next[i].instance).c_str());
                }
            }
            next[i].area = want[i];
            if (next[i].instance) system_.setVolume(next[i].instance, volume[i]);
        }
        for (int i = 0; i < 4; i++) st.slots[i] = next[i];
    }
}

void SoundWorld::update(f32 dt, const Listener& listener) {
    listener_ = listener;
    system_.setListener(listener);
    for (auto& f : fields_) updateField(*f);
    if (!sourceOnly_) for (auto& e : emitters_) updateEmitter(*e, dt);
    system_.update(dt);
}

SoundWorld::Field* SoundWorld::field(u32 objectKey) const {
    for (const auto& f : fields_)
        if (f->objectKey == objectKey) return f.get();
    return nullptr;
}

i32 SoundWorld::bindFind(u32 objectKey, u32 layer, core::Vec3 world, f32 height) const {
    // 0x6DD8F0: the point into the field's space (0x6DF500), then each bind in sorted order
    const Field* f = field(objectKey);
    if (!f || layer > 1) return -1;
    const core::Vec3 p = f->toLocal.transformPoint(world);
    const SoundField::Layer& l = f->field.layers[layer];
    for (u32 idx : l.sortedBinds) {
        const SoundField::Bind* s = f->field.shapeOf(layer, l.binds[idx]);
        // ([I] a bind without a shape: the exe reads the shape it was linked to without a check;
        // none in the data)
        if (s && bindShapeHolds(*s, p, height)) return i32(l.binds[idx].uid);
    }
    return -1;
}

i32 SoundWorld::areaFind(u32 objectKey, u32 layer, core::Vec3 world) const {
    // 0x6DD800: the ray down from the point (into the field's space, 0x6DF500) onto the area mesh, the
    // hit triangle's UID for the layer (0x511E00: its two area words, & 0xFFFF)
    const Field* f = field(objectKey);
    if (!f || layer > 1) return -1;
    const auto hit = f->mesh->below(f->toLocal.transformPoint(world), f->field.rayDepth);
    return hit ? i32(hit->area[layer]) : -1;
}

void SoundWorld::bindOpenSet(u32 objectKey, u32 layer, i32 uid, f32 level) {
    // 0x6E5B90: the layer's bind of that UID (0x771DF0) with a shape: its open level (0x779A90)
    Field* f = field(objectKey);
    if (!f || layer > 1) return;
    for (const SoundField::Bind& b : f->field.layers[layer].binds) {
        if (i32(b.uid) != uid) continue;
        if (const SoundField::Bind* s = f->field.shapeOf(layer, b)) f->open[s] = bindShapeOpenLevel(level);
        return;
    }
}

i32 SoundWorld::areaCurrent(u32 objectKey, u32 layer) const {
    // 0x6DDBA0
    const Field* f = field(objectKey);
    if (!f || layer > 1) return -1;
    const Field::LayerState& state = f->layers[layer];
    return state.state == 1 ? state.area : -1;
}

bool SoundWorld::bindAreas(u32 objectKey, u32 layer, i32 (&sides)[2]) const {
    // 0x6DDBE0: the first two area slots are the two sides of the bind.
    const Field* f = field(objectKey);
    if (!f || layer > 1 || f->layers[layer].state != 2) return false;
    const auto [first, second] = f->sides[layer][size_t(f->layers[layer].bind)];
    sides[0] = first;
    sides[1] = second;
    return first != -1 || second != -1;
}

i32 SoundWorld::bindCurrent(u32 objectKey, u32 layer) const {
    // 0x6DDCB0: +0x48 in states 2 and 3
    const Field* f = field(objectKey);
    if (!f || layer > 1) return -1;
    const Field::LayerState& st = f->layers[layer];
    return st.state == 2 ? i32(f->field.layers[layer].binds[size_t(st.bind)].uid) : -1;
}

f32 SoundWorld::progression(u32 objectKey, u32 layer) const {
    // 0x6DDD10: +0x58, 0 for a layer past 1
    const Field* f = field(objectKey);
    return f && layer < 2 ? f->layers[layer].weight : 0.0f;
}

std::vector<SoundWorld::LayerReport> SoundWorld::report() const {
    std::vector<LayerReport> out;
    for (const auto& f : fields_) {
        for (u32 l = 0; l < 2; l++) {
            const Field::LayerState& st = f->layers[l];
            auto areaName = [&](int uid) -> std::string {
                for (const SoundField::Area& a : f->field.layers[l].areas)
                    if (int(a.uid) == uid) return a.name;
                return uid < 0 ? "-" : core::format("area %d", uid);
            };
            LayerReport r;
            r.field = system_.library().nameOf(f->objectKey);
            r.layer = l;
            r.state = st.state;
            if (st.state == 1) r.area = areaName(st.area);
            if (st.state == 2) {
                const SoundField::Bind& b = f->field.layers[l].binds[size_t(st.bind)];
                r.bind = b.name;
                r.side0 = areaName(f->sides[l][size_t(st.bind)].first);
                r.side1 = areaName(f->sides[l][size_t(st.bind)].second);
                r.progression = st.weight;
                r.open = f->openOf(f->field.shapeOf(l, b));
                r.volume0 = st.volume[0];
                r.volume1 = st.volume[1];
            }
            out.push_back(std::move(r));
        }
    }
    return out;
}

std::string SoundWorld::bindName(u32 layer, i32 uid) const {
    if (layer > 1) return "-";
    for (const auto& f : fields_)
        for (const SoundField::Bind& b : f->field.layers[layer].binds)
            if (i32(b.uid) == uid) return b.name;
    return "-";
}

std::string SoundWorld::status() const {
    std::string s;
    for (const auto& f : fields_) {
        for (int l = 0; l < 2; l++) {
            const Field::LayerState& st = f->layers[l];
            std::string what;
            auto areaName = [&](int uid) -> std::string {
                for (const SoundField::Area& a : f->field.layers[l].areas) {
                    if (int(a.uid) == uid) return a.name;
                }
                return uid < 0 ? "-" : core::format("area %d", uid);
            };
            if (st.state == 1) {
                what = areaName(st.area);
            } else if (st.state == 2) {
                const auto& sides = f->sides[l][st.bind];
                what = core::format("%s %.0f%% %s", areaName(sides.first).c_str(), (1 - st.weight) * 100,
                                    areaName(sides.second).c_str());
            } else {
                continue;
            }
            if (!s.empty()) s += " · ";
            s += l == 0 ? what : "mix " + what;
        }
    }
    return s;
}

void SoundWorld::list() const {
    const big::Library& lib = system_.library();
    for (const auto& e : emitters_) {
        const SoundKit& k = e->kit;
        const bool autoStart = e->applied && k.complete && k.mode() >= SoundKit::OnceAtStart && k.mode() <= SoundKit::Activated;
        std::string sound = k.useBank ? core::format("%zu bank(s)", k.banks.size()) : lib.nameOf(k.soundKey);
        std::printf("emitter %-44s %s %-15s play %08X stop %08X delay %.1f max %u %s @ %.1f,%.1f,%.1f: %s\n",
                    e->name.c_str(), autoStart ? "AUTO" : (e->applied ? "on  " : "off "), modeName(k.mode()), k.playMode,
                    k.stopMode, k.playDelay, k.maxInstance, k.complete ? "" : "(graph)", e->position.x, e->position.y,
                    e->position.z, sound.c_str());
        if (!k.useBank && k.soundType == u32(SlibType::Set)) {
            if (auto s = system_.set(k.soundKey)) {
                const Insert* v3 = s->insert(Insert::kVolume3d);
                std::printf("        set mode %u, %d mB, bus %u (%d mB), %s", s->playMode, s->volume, s->group,
                            system_.sceneMix().chainLevel(s->group), s->loops() ? "loop" : "one-shot");
                if (v3) {
                    std::printf(", 3D %s near/mid/far %.1f/%.1f/%.1f", (v3->volume3d.flags & 1) ? "sphere" : "box",
                                v3->volume3d.range[0][0], v3->volume3d.range[0][1], v3->volume3d.range[0][2]);
                }
                std::printf("\n");
            }
        }
    }
    for (const auto& f : fields_) {
        std::printf("field %s @ %.1f,%.1f,%.1f: mesh %s (%zu triangles), banks %s / %s, flags %X, ray %.1f\n",
                    f->name.c_str(), f->transform.m[12], f->transform.m[13], f->transform.m[14],
                    lib.nameOf(f->field.meshKey).c_str(), f->mesh->triangleCount(), lib.nameOf(f->field.banks[0]).c_str(),
                    lib.nameOf(f->field.banks[1]).c_str(), f->field.flags, f->field.rayDepth);
        for (int l = 0; l < 2; l++) {
            const SoundField::Layer& layer = f->field.layers[l];
            for (const SoundField::Area& a : layer.areas) {
                std::string item = "-";
                if (f->banks[l] && a.uid < f->banks[l]->items.size()) item = lib.nameOf(f->banks[l]->items[a.uid].key);
                std::printf("  layer %d area %3u %-20s -> %s\n", l, a.uid, a.name.c_str(), item.c_str());
            }
            for (size_t i = 0; i < layer.binds.size(); i++) {
                const SoundField::Bind& b = layer.binds[i];
                const SoundField::Bind* s = f->field.shapeOf(u32(l), b);
                std::printf("  layer %d bind %-16s type %u sides %d / %d%s\n", l, b.name.c_str(), s ? s->type : 0,
                            f->sides[l][i].first, f->sides[l][i].second, s ? "" : " (no shape)");
            }
        }
    }
}

}  // namespace snd
