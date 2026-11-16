#include "Sound/SoundWorld.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include "AiNative/ClassRegistrator.h"
#include "Gear/Logging/Log.h"
#include "Gear/Math/Random.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"
#include "K3D/Visual/visual.h"
#include "Sound/Snf/AreaRay.h"
#include "Sound/Snf/BindShape.h"
#include "Sound/Snf/FieldRuntime.h"
#include "Sound/SLib/modifier_owner.h"
#include "Sound/Snk/kit_localizer.h"
#include "Sound/Snk/kit_modifier.h"
#include "Zones/ZoneModifier.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::Sound {

namespace {

SoundWorld* gActiveSoundWorld = nullptr;

constexpr u32 kControlApplyAtLoad = 0x4;  // mu32_ControlFlags: Apply (0x8) set at load (0x632287)

const char* modeName(u8 mode) {
    switch (mode) {
        case SoundKit::kNone:
            return "script";
        case SoundKit::kZone:
            return "zone";
        case SoundKit::kCondition:
            return "condition";
        case SoundKit::kOnceAtStart:
            return "once";
        case SoundKit::kAlways:
            return "always";
        case SoundKit::kActivatedWithControl:
            return "activation(ctl)";
        case SoundKit::kActivated:
            return "activation";
        case SoundKit::kMixState:
            return "mix-state";
        default:
            return "?";
    }
}

Gear::Vec3 axisOf(const Gear::Mat4& m, int i) { return Gear::normalize({m.m[i * 4], m.m[i * 4 + 1], m.m[i * 4 + 2]}); }

}  // namespace

SoundWorld::SoundWorld(System& system, const LyN::K3D::Scene& scene) : system_(system) {
    const LyN::BigFile::Library& lib = system.library();
    for (const LyN::K3D::ScenePlacement& placement : scene.placements)
        placements_.emplace(placement.objectKey, placement);
    for (const LyN::K3D::SceneSoundObject& so : scene.soundObjects) {
        const std::string objName = lib.nameOf(so.objectKey);
        std::vector<LyN::Zones::Zone> zones;
        for (const LyN::Resource::Ref& ref : so.refs) {
            if (ref.role != LyN::Zones::kComponent || !ref.resolvedByLoader()) continue;
            try {
                auto bytes = lib.read(ref.key);
                if (!bytes) throw Gear::LoadError("not in any archive");
                zones.push_back(LyN::Zones::parse(LyN::Resource::Resource(std::move(*bytes))));
            } catch (const std::exception& e) {
                LOG_WARN("zone %08X (%s): %s", ref.key, lib.nameOf(ref.key).c_str(), e.what());
                zones.push_back({});
            }
        }

        for (const LyN::Resource::Ref& ref : so.refs) {
            if (!ref.resolvedByLoader()) continue;
            try {
                if (ref.role == kComponentSoundKit) {
                    auto bytes = lib.read(ref.key);
                    if (!bytes) throw Gear::LoadError("not in any archive");
                    auto e = std::make_unique<Emitter>();
                    e->objectKey = so.objectKey;
                    e->componentKey = ref.key;
                    e->name = objName;
                    e->kit = parseSoundKit(LyN::Resource::Resource(std::move(*bytes)));
                    e->transform = so.transform;
                    e->position = {so.transform.m[12], so.transform.m[13], so.transform.m[14]};
                    for (int i = 0; i < 3; i++) e->axes[i] = axisOf(so.transform, i);

                    // 0x63EBC0 copies the MDF header's bit 0 to its apply flag;
                    // 0x632287 applies the owner from its control flags.
                    e->applied = (so.controlFlags & kControlApplyAtLoad) && (e->kit.modifierFlags & 1);
                    e->zones = zones;
                    e->signals = 1 | 4;  // FUN_00813BE0: the player's reset sets the activation bits
                    e->sectors = so.sectors;
                    e->sectorControl = (so.controlFlags & 0x20000u) ? 0x40000u : 0u;  // 0x632250
                    sceneKits_.insert({e->objectKey, e->componentKey});
                    emitters_.push_back(std::move(e));
                } else if (ref.role == kComponentSoundField && (so.controlFlags & kControlApplyAtLoad)) {
                    // (All 53 sound-field objects in the game are applied at load.)
                    auto bytes = lib.read(ref.key);
                    if (!bytes) throw Gear::LoadError("not in any archive");
                    auto f = std::make_unique<Field>();
                    f->objectKey = so.objectKey;
                    f->componentKey = ref.key;
                    f->name = objName;
                    f->field = parseSoundField(LyN::Resource::Resource(std::move(*bytes)));

                    // The field's frame is the file's own (0x835360: the matrix and the offset after the mesh key), not
                    // its object's transform (0x6DF590, 0x6DF500)
                    f->matrix = fieldFrame(f->field);
                    f->inverse = LyN::Math::invert(f->matrix);
                    auto geo = lib.read(f->field.meshKey);
                    if (!geo) throw Gear::LoadError(Gear::format("area mesh %08X missing", f->field.meshKey));
                    LyN::K3D::Visual visual = LyN::K3D::parseVisual(LyN::Resource::Resource(std::move(*geo)));
                    f->mesh = std::make_unique<LyN::K3D::GeometricRay>(visual.mesh);
                    for (int l = 0; l < 2; l++) {
                        if (f->field.banks[l]) f->banks[l] = system_.bank(f->field.banks[l]);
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
    system_.setOcclusionEvaluator([this](Gear::Vec3 source) { return occlusionFrequency(source); });
}

SoundWorld* SoundWorld::active() { return gActiveSoundWorld; }

bool SoundWorld::sceneKit(const LyN::Objects::GameObject* object) { return !object->duplicated; }

void SoundWorld::kitApplyChanged(u32 objectKey, u32 componentKey, bool applies, bool flag) {
    for (auto& ptr : emitters_) {
        Emitter& e = *ptr;
        if (e.objectKey != objectKey || e.componentKey != componentKey) continue;

        // 0x75EFC0 does nothing for a control change (no sector flag) of an object whose sector is inactive
        // (+0x18 & 0x10000 set); its kit comes back applied or not as the control left it (0x630A10, sectorsPass)
        if (e.sectorOff && !flag) {
            e.sectorHeld = applies;
            continue;
        }

        kitApplyChanged(e, applies, flag);
    }
}

void SoundWorld::kitApplyChanged(KitModifier& modifier, bool applies, bool flag) {
    if (!modifier.owner()) return;

    // A kit of the scene's sound objects is found by its keys; else it is a run-time object's, whose player (once it
    // has stepped) is its modifier's
    if (sceneKit(modifier.owner()) && sceneKit(modifier.owner()->key(), modifier.fileKey())) {
        kitApplyChanged(modifier.owner()->key(), modifier.fileKey(), applies, flag);
    } else if (KitPlayer* player = modifier.player()) {
        kitApplyChanged(*player, applies, flag);
    }
}

void SoundWorld::kitApplyChanged(Emitter& e, bool applies, bool flag) {
    if (Gear::switchGet("ZD_SND_LOG"))
        LOG_INFO("sound: %s %s (flag %d)", e.name.c_str(), applies ? "applies" : "unapplies", flag ? 1 : 0);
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
        if (e.kit.stopModeByte() == SoundKit::kActivatedWithControl || e.kit.stopModeByte() == SoundKit::kActivated) {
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

std::unique_ptr<KitPlayer> SoundWorld::kitPlayerMake(const KitModifier& modifier) const {
    // The loader makes the player with the component (0x80B8B0) and its init resets it (0x75F340 -> 0x813BE0, which sets
    // the activation bits); the zones are the object's own class 19 components (0x6E1C60)
    auto e = std::make_unique<KitPlayer>();
    LyN::Objects::GameObject* object = modifier.owner();
    e->objectKey = object->key();
    e->componentKey = modifier.fileKey();
    e->name = system_.library().nameOf(e->objectKey);
    e->kit = modifier.kit();
    e->owner = object;
    e->switchOwner = modifierOwner(&modifier);
    for (const auto& m : object->modifiers())
        if (const auto* zone = dynamic_cast<const LyN::Zones::Modifier*>(m.get())) {
            e->zones.push_back(zone->zone());
            e->zoneModifiers.push_back(zone);
        }
    e->signals = 1 | 4;

    return e;
}

void SoundWorld::kitPlayerPlace(KitPlayer& e) const {
    e.transform = e.owner->matrix;
    e.position = e.owner->posGet();
    for (int i = 0; i < 3; i++) e.axes[i] = axisOf(e.transform, i);
}

void SoundWorld::kitApply(KitModifier& modifier, f32 dt) {
    // 0x63D530 applies the modifier (vt+0x38) at its object's turn, when the object and the modifier are applied
    if (sourceOnly_ || !modifier.owner()) return;
    LyN::Objects::GameObject* object = modifier.owner();
    if (sceneKit(object) && sceneKit(object->key(), modifier.fileKey())) return;
    if (!modifier.player()) {
        modifier.playerSet(kitPlayerMake(modifier));
        if (Gear::switchGet("ZD_SND_LOG"))
            LOG_INFO("sound: %s's kit steps (mode %u)", modifier.player()->name.c_str(), modifier.kit().mode());
    }

    KitPlayer& e = *modifier.player();
    e.owner = object;
    e.applied = true;  // (the pass only reaches an applied modifier)
    kitPlayerPlace(e);
    updateEmitter(e, dt);

    // SLib's instances follow their object (the player's start gave them the owner, vt+0x2C): the localizers that
    // place the sound themselves (modes 1, 3, 4, 7) do so in the update's last loop
    if (!localizerPlaces(e) && e.kit.localizerMode != 1)
        for (System::InstanceId id : e.instances)
            if (system_.playing(id)) system_.followPosition(id, e.position);
}

void SoundWorld::kitPlayerRelease(KitPlayer& e) {
    // 0x75F140 -> 0x8138E0: each instance of the player's list that is still alive (0x5C37D0) destroyed (SLib vt+8)
    for (System::InstanceId id : e.instances) system_.destroy(id);
    e.instances.clear();
    e.offsets.clear();
}

void SoundWorld::playerReset(Emitter& e) {
    // 0x813BE0
    e.signals |= 5;
    for (System::InstanceId id : e.instances) system_.destroy(id);  // SLib vt+8 (DAT_00D9B7A4)
    e.instances.clear();
    e.offsets.clear();
    if (e.kit.limitKind() == 3 || e.state != 7) e.state = 0;
    e.playTimer = 0;
    e.stopTimer = 0;
    if (e.kit.limitKind() == 0 || e.kit.limitKind() == 3) e.playCount = 0;
    if ((e.kit.stopMode & 0xFF0000) == 0 || (e.kit.stopMode & 0xFF0000) == 0x30000) e.stopCount = 0;
    for (auto& trigger : e.triggers)
        if (trigger) trigger->reset();  // 0x7AC660 / 0x7AC8F0
}

void SoundWorld::reinitPlayer(Emitter& e) {
    // 0x75F340: the player reset (0x813BE0), then a once-at-start kit with a negative delay
    // (+0x10) waits at state 1, or ends (7) once its limit is reached (kinds 1 and 3, or the
    // custom kind 2's, 0x6E1690: the shipped data has no such kit)
    playerReset(e);
    const SoundKit& k = e.kit;
    if (e.state == 0 && k.mode() == SoundKit::kOnceAtStart && k.playDelay <= 0.0f && k.playDelay != 0.0f) {
        e.state = 1;
        if (k.limitKind() == 2) {
            if (!system_.customLimitHolds(e.componentKey, e.playCount, k.playLimit)) e.state = 7;
        } else if ((k.limitKind() == 1 || k.limitKind() == 3) && k.playLimit <= e.playCount) {
            e.state = 7;
        }
    }
}

void SoundWorld::reinit() {
    for (auto& ptr : emitters_) reinitPlayer(*ptr);

    // (the run-time objects' kit modifiers get the same vt+0x1C)
    if (objects_)
        for (const auto& object : objects_->all())
            for (const auto& modifier : object->modifiers())
                if (const auto* kit = dynamic_cast<const KitModifier*>(modifier.get()); kit && kit->player())
                    reinitPlayer(*kit->player());
    for (auto& ptr : fields_)
        for (Field::Layer& st : ptr->layers) {
            // 0x738D50, per layer: no area (+0x44 0, +0x48 −1, +0x4C..+0x54 0), the four slots'
            // instances destroyed (SLib vt+8) and emptied
            for (Field::Slot& slot : st.slots)
                if (slot.instance) system_.destroy(slot.instance);
            st = Field::Layer{};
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

                // (the sector table is rebuilt with the scene: the kept player's sectors are the new scene's)
                current->sectors = old->sectors;
                current->sectorControl = old->sectorControl;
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

    // The objects of the worlds a commit drops are deleted (0x6311A0), each kit modifier's unload destroys its
    // player's instances (0x75F140 -> 0x8138E0: SLib vt+8, at once, with no fade-out) and each field's layers their
    // beds' (0x738D50); the engine's sound objects are the scene's, so the world's end does it for the ones it holds
    for (auto& e : emitters_) kitPlayerRelease(*e);
    for (auto& f : fields_) {
        for (auto& layer : f->layers) {
            for (auto& slot : layer.slots) system_.destroy(slot.instance);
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
// listener's area; in a bind the side the source is on rises toward 20 kHz with its share of the
// door progression (0x6DE130; the exe caches the pick per sound, [I] not mirrored: none in the data
// asks).
// The executable uses field flags 4 for layer 0, otherwise 8 for 1.
u32 SoundWorld::occlusionFrequency(Gear::Vec3 source) const {
    const Field* chosen = nullptr;
    int area = -1, layer = 0;
    f32 highest = -1e30f;

    for (const auto& fp : fields_) {
        const Field& f = *fp;
        if (!(f.field.flags & 12)) continue;
        const int l = (f.field.flags & 4) ? 0 : 1;
        const auto hit = castFromWorld(f, source);
        if (!hit || hit->world.z < highest) continue;
        chosen = &f;
        highest = hit->world.z;
        area = hit->area[l];
        layer = l;
    }

    if (!chosen || area < 0) return 0;
    const Field::Layer& st = chosen->layers[layer];
    const u32 closed = system_.config().occlusionInitFreq;
    if (st.state == 0 || st.uid == area) return 0;
    if (st.state == 1) return closed;

    // states 2 and 3: the source's area is one of the bind's two sides, the cutoff rising with that side's share
    const f32 open = st.slots[0].area == area   ? 1.0f - st.frame[0].progression
                     : st.slots[1].area == area ? st.frame[0].progression
                                                : 0.0f;

    return u32(roundAway(f32(closed) + open * f32(20000 - closed)));
}

size_t SoundWorld::autoEmitters() const {
    return size_t(std::count_if(emitters_.begin(), emitters_.end(), [](const auto& e) {
        const u8 m = e->kit.mode();
        return e->applied && e->kit.complete && m >= SoundKit::kOnceAtStart && m <= SoundKit::kActivated;
    }));
}

i32 SoundWorld::runTrigger(Emitter& e, SoundKit::TriggerSlot slot) const {
    if (!objects_) return -2;
    auto& trigger = e.triggers[slot];
    if (!trigger) {
        const SoundKit::TriggerStock& stock = e.kit.triggers[slot];
        if (stock.bytes.empty()) return -2;
        const reflx::Resource resource{stock.bytes.data(), stock.bytes.size(), stock.refs.data(), stock.refs.size()};
        trigger = objects_->classes().triggerStock(resource);
        if (!trigger) return -2;
    }

    // (a run-time object's kit runs its triggers on its own object, the model's key being a copy's too)
    return trigger->run(e.owner ? e.owner : objects_->loadedObject(e.objectKey));
}

// The position of a zone-mode kit's activator (0x771630, from 0x846F50's record). A micro (the byte 1: its ID
// 100 + n, n below 16): the micro's position, here the one camera micro's, the listener. An object: its position
// when the world has it (the record's object, resolved from m_ref.m_key; the exe's loader reads the byte as the
// object type 0 and 0x771630 answers 0 for a record without the object), none when the key is 0 or no object has
// it ([I] for a key: no shipped kit names one; where the exe resolves a record's object isn't traced). The shipped kits:
// 73 name micro 100; SND_MC_Out_0 (the Front Gates' distant screams) an object with the key 0, so its zone test never
// holds and the kit never plays [V EXE 0x846F50, 0x771630, 0x6E1770].
std::optional<Gear::Vec3> SoundWorld::activatorPosition(bool isMicro, u32 value) const {
    if (isMicro) {
        // ([I] the micros 101..115 are never active here: the exe answers their stored position, none shipped asks)
        if (value == 100) return listener_.position;
        return std::nullopt;
    }

    if (!value || !objects_) return std::nullopt;
    const LyN::Objects::GameObject* object = objects_->loadedObject(value);
    if (!object) return std::nullopt;
    return object->posGet();
}

// 0x775D90 (the kit's zone test, 0x6E1770 / 0x6E19C0 case 1): the zone applied (0x775DE0: its body in the zone world)
// and the body's point test. A run-time object's zone is its modifier, which asks its physics body where it has one
// (ZDE_OverlapBvPos, the library's shape test); the scene's sound objects have no modifier, so their zone is
// applied when its object is, its file says so (the header's apply bit, not disabled, not a navmesh zone, 0x75E3B0)
// and the sphere or box at the object holds the point [I] (the library's test of that shape).
bool SoundWorld::zoneHolds(const Emitter& e, u32 index, Gear::Vec3 point) const {
    if (index >= e.zones.size()) return false;
    if (index < e.zoneModifiers.size() && e.zoneModifiers[index]) {
        const LyN::Zones::Modifier& zone = *e.zoneModifiers[index];
        if (zone.entity()) return zone.overlapPos(point);
        return zone.active() && zone.zone().contains(e.transform, point);  // (no physics world: the tools)
    }

    const LyN::Zones::Zone& zone = e.zones[index];
    if (!e.applied || !(zone.headerFlags & 1) || (zone.flags & 2) || zone.affectsNavmesh) return false;
    return zone.contains(e.transform, point);
}

// Play conditions (0x6E1770).
bool SoundWorld::playCondition(Emitter& e) const {
    const SoundKit& k = e.kit;
    bool c = false;
    switch (k.mode()) {
        case SoundKit::kAlways:
            return true;
        case SoundKit::kActivatedWithControl:
            return (e.signals & 1) != 0;
        case SoundKit::kActivated:
            return (e.signals & 4) != 0;
        case SoundKit::kOnceAtStart:
            return e.playCount == 0;
        case SoundKit::kCondition: {
            const i32 result = runTrigger(e, SoundKit::kPlayTest);
            return result >= 0 && ((result != 0) != k.inverted());
        }
        case SoundKit::kZone: {
            // 0x6E1770 case 1: the object's zone of that index (0x6E1C60) and the activator's position
            // (0x771630); with either missing the result stays 0, whether or not the condition is inverted
            if (k.playZone >= e.zones.size()) return false;
            const std::optional<Gear::Vec3> at = activatorPosition(k.playActivatorIsMicro, k.playActivator);
            if (!at) return false;
            c = zoneHolds(e, k.playZone, *at);

            return k.inverted() ? !c : c;
        }
        case SoundKit::kMixState: {  // 0x6E1770: the group's count of updated set instances, last update's
            const bool active = system_.groupActive(k.playArg);
            return k.inverted() ? !active : active;
        }
        default:
            return false;
    }
}

// Stop conditions (0x6E19C0): the mirror, with the deactivation bits.
bool SoundWorld::stopCondition(Emitter& e) const {
    const SoundKit& k = e.kit;
    const bool inverted = (k.stopMode & 0xFF00) == 0x100;
    switch (k.stopModeByte()) {
        case SoundKit::kAlways:
            return true;
        case SoundKit::kActivatedWithControl:
            return (e.signals & 2) != 0;
        case SoundKit::kActivated:
            return (e.signals & 8) != 0;
        case SoundKit::kOnceAtStart:
            return e.stopCount == 0;
        case SoundKit::kZone: {
            // 0x6E19C0 case 1, as the play condition's
            if (k.stopZone >= e.zones.size()) return false;
            const std::optional<Gear::Vec3> at = activatorPosition(k.stopActivatorIsMicro, k.stopActivator);
            if (!at) return false;
            const bool c = zoneHolds(e, k.stopZone, *at);

            return inverted ? !c : c;
        }
        case SoundKit::kCondition: {
            const i32 result = runTrigger(e, SoundKit::kStopTest);
            return result >= 0 && ((result != 0) != inverted);
        }
        case SoundKit::kMixState: {  // 0x6E19C0
            const bool active = system_.groupActive(k.stopArg);
            return inverted ? !active : active;
        }
        default:
            return false;
    }
}

bool SoundWorld::localizerPlaces(const Emitter& e) {
    const u16 mode = e.kit.localizerMode;
    return mode == 3 || mode == 4 || mode == 7;
}

std::optional<Gear::Vec3> SoundWorld::localizerObject(u32 objectKey, bool needsApplied) const {
    // The loader keeps the object's pointer (a reference nothing loaded is none). The world's own object, when the
    // gamecode runs one, carries the state the apply controls changed since the load.
    if (objects_) {
        if (const LyN::Objects::GameObject* object = objects_->loadedObject(objectKey)) {
            if (needsApplied && !(object->control & LyN::Objects::GameObject::kControlApply)) return std::nullopt;
            return object->posGet();
        }
    }

    const auto it = placements_.find(objectKey);
    if (it == placements_.end()) return std::nullopt;
    if (needsApplied && !it->second.requested) return std::nullopt;
    return it->second.position;
}

std::optional<Gear::Vec3> SoundWorld::localizerPlace(const Emitter& e) const {
    const SoundKit& k = e.kit;
    std::vector<LocalizerObject> found;
    for (const SoundKit::Localizer& entry : k.localizers) {
        const auto position = localizerObject(entry.object, (k.localizerFlag & 1) != 0);
        if (!position) continue;
        found.push_back({*position, mbToLinear(entry.weightMb)});
    }

    // 0x6E10C0 gives the one micro of the engine, the listener's, to 0x6E1CF0
    return LyN::Sound::localizerPlace(found, u32(k.localizers.size()), listener_.position, k.localizerMode != 3);
}

void SoundWorld::localizerApply(const Emitter& e, System::InstanceId id) {
    // 0x6E10C0: the place when an object was found; else the kit's own object, and the instance is held at -10000 mB
    // for this update (its level register, +0x24)
    if (const auto place = localizerPlace(e)) {
        system_.setPosition(id, *place);
    } else {
        system_.setPosition(id, e.position);
        system_.volumeAdd(id, kSilence);
    }
}

// 0x6E0D70, localizer mode 1: the sound is put at a random point of the kit's event zone (0x6E1C60: the object's
// component of the kit's zone index, none for -1 or past the end; 0x775940 for the point, from three reads of the shared
// random table, taken whether or not the zone exists) and its offset from the object kept (the list node's +4..+0xC) for
// the update's last loop. With no zone the point is the origin of the world.
void SoundWorld::zoneOffsetApply(Emitter& e, System::InstanceId id) {
    Gear::RandomTable& table = Gear::randomTable();
    const Gear::Vec3 draw{table.next() * 1.0f + 0.0f, table.next() * 1.0f + 0.0f, table.next() * 1.0f + 0.0f};
    Gear::Vec3 point{0, 0, 0};
    const u32 index = e.kit.localizerZone;

    if (index != 0xFFFFFFFFu && index < e.zones.size()) point = e.zones[index].randomPoint(e.transform, draw);
    system_.setPosition(id, point);
    e.offsets[id] = point - e.position;
}

// FUN_006E0C20: plays the kit's sound (or every item of its first bank) while under
// mu_MaxInstance; the localizer (mode 0: static at the object) places it.
void SoundWorld::playKit(Emitter& e) {
    e.instances.erase(std::remove_if(e.instances.begin(), e.instances.end(),
                                     [&](System::InstanceId id) {
                                         const bool dead = !system_.playing(id);
                                         if (dead) e.offsets.erase(id);
                                         return dead;
                                     }),
                      e.instances.end());
    if (e.instances.size() >= e.kit.maxInstance) return;
    runTrigger(e, SoundKit::kPlayExec);  // 0x6E0C20: before starting the sound, result ignored
    PlayParams p;
    p.positioned = true;
    p.deferred = true;  // 0x6E0D70: SLib's vt+4 with the flag 0x20, the start waits for the next update (SA-035)
    p.position = e.position;

    // 0x6E0D70: the localizer places the sound as it starts (modes 3, 4, 7: the localizer objects, held silent when
    // there are none); the other modes put it at the object
    const bool placed = localizerPlaces(e);
    if (placed) {
        if (const auto place = localizerPlace(e)) p.position = *place;
    }

    for (int i = 0; i < 3; i++) p.axes[i] = e.axes[i];

    // the kit is its instances' switch owner
    p.owner = e.switchOwner ? e.switchOwner : Owner(reinterpret_cast<uintptr_t>(&e));
    auto start = [&](u32 key, u32 type) {
        if (System::InstanceId id = system_.play(key, type, p)) {
            // 0x6E0D70 gives every instance its kit's object to follow (vt+0x2C), which the object system's events
            // name; the scene's sound objects have one only where the gamecode runs the object too
            LyN::Objects::GameObject* follows =
                e.owner ? e.owner : (objects_ ? objects_->loadedObject(e.objectKey) : nullptr);

            // (a scene object the gamecode doesn't run has none: the player stands for it in the sector events,
            // sectorsPass)
            system_.trackObject(id, follows ? static_cast<const void*>(follows) : static_cast<const void*>(&e));

            // The exe plays with SLib's flag 0x20, so the start waits for the next update (0x5C24E0) and this follow comes
            // before the filter insert registered a probe, which 0x5C82B0 tests (flag 0x80000): it joins no keyed probe
            // (followObject only sets the instance's position object); a re-follow of a started instance does
            if (follows) system_.followObject(id, follows, follows->ref(), 0xFF, true);
            if (placed) localizerApply(e, id);
            if (e.kit.localizerMode == 1) zoneOffsetApply(e, id);
            e.instances.push_back(id);
            if (Gear::switchGet("ZD_SND_LOG"))
                LOG_INFO("sound: %s plays %s", e.name.c_str(), system_.describe(id).c_str());
        } else if (Gear::switchGet("ZD_SND_LOG")) {
            LOG_INFO("sound: %s plays nothing (%s, type %u)", e.name.c_str(), system_.library().nameOf(key).c_str(),
                     type);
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
    e.offsets.clear();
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
        if (kind == 2) return !system_.customLimitHolds(e.componentKey, e.playCount, k.playLimit);  // 0x6E1690
        return (kind == 1 || kind == 3) && k.playLimit <= e.playCount;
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
                runTrigger(e, SoundKit::kStopExec);  // 0x6E15C0, result ignored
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
            if (k.mode() == SoundKit::kNone) {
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
                case SoundKit::kZone:
                case SoundKit::kCondition:
                case SoundKit::kAlways:
                case SoundKit::kActivatedWithControl:
                case SoundKit::kActivated:
                case SoundKit::kMixState:
                    e.state = limitReached() ? 7 : 6;
                    break;
                default:
                    e.state = 4;
                    break;
            }

            break;
        case 6:  // re-arm on the falling edge; "always" re-arms at once
            if (k.mode() == SoundKit::kAlways || !playCondition(e)) e.state = 1;
            break;
        case 4:
        case 7:
            stopKit(e);
            break;
    }

    if (entry != 0) e.signals &= ~5u;

    // 0x6E0240's last loop: each instance the player has left, placed again against the micro as it is now
    // (modes 3, 4, 7), or at its offset from the object as it stands (mode 1: the zone's random point of the start)
    if (localizerPlaces(e)) {
        for (System::InstanceId id : e.instances) {
            if (system_.playing(id)) localizerApply(e, id);
        }
    } else if (k.localizerMode == 1) {
        for (System::InstanceId id : e.instances) {
            const auto offset = e.offsets.find(id);
            if (!system_.playing(id) || offset == e.offsets.end()) continue;
            system_.setPosition(id, e.position + offset->second);
        }
    }
}

void SoundWorld::updateFields() {
    // 0x69DE00 per field object, then the world's global update (0x69DF10 -> 0x7380B0). A field with
    // flags bit 0 clear updates alone (0x69DEB0); the others wait for the manager. Every instance a field
    // stopped is muted again first (the end of 0x69DE00).
    std::vector<Field*> global;
    for (auto& f : fields_) {
        f->bedsMuted = sourceOnly_;
        fieldStoppedMute(system_, *f);
        if (f->field.flags & 0x40) continue;  // "Global SNF is not enabled on WORLD" (0x7383B0): an error in the exe
        if (f->field.flags & 1) {
            fieldListenerUpdate(*f, listener_);
            global.push_back(f.get());
        } else {
            fieldListenerUpdate(*f, listener_);
            fieldUpdateAlone(system_, *f);
        }
    }

    globalSnfUpdate(system_, global);
}

// The object pass applies only the active objects (0x601010, 0x602FE0): the object's control 0x40000, or no sector
// (or the sector 0), or one of its sectors raised by the player's landing (ViD_SectoUpdateApply). The engine's world
// runs the objects with an AI instance (their kit modifiers hear of a change through KitModifier::applyChanged);
// the scene's other sound objects (a kit alone on its object) are tested here, and change as 0x630A10 changes an
// object: SLib is told first (0x11 / 0x12: the instances that follow the object are stopped or held by their sets'
// flags 0x800 / 0x1000), then the kit's callback (0x75EFC0 with the sector flag). An inactive object's kit is not
// stepped, so a condition kit whose object lies in a sector the player isn't near (SND_Chill_Tunnel_BooStinger,
// sector 21 beside the crawler's 19) doesn't play (T333).
void SoundWorld::sectorsPass() {
    if (!objects_) return;
    for (auto& ptr : emitters_) {
        Emitter& e = *ptr;
        const bool active = objects_->sectorsActive(e.sectors, e.sectorControl);
        if (active && !e.sectorOff) continue;  // (sectorOff is the inactive bit)
        if (objects_->loadedObject(e.objectKey)) {
            // The world runs the object (a script named it and levelObject took it in, or its load had not reached
            // it yet at the first frames): its object pass tells the kit modifier from here (KitModifier::
            // applyChanged), starting from an active object (0x632250), so a hold made before is undone
            if (e.sectorOff) {
                e.sectorOff = false;
                if (e.sectorHeld) {
                    e.sectorHeld = false;
                    kitApplyChanged(e, true, true);
                }
            }

            continue;
        }

        if (!active == e.sectorOff) continue;  // inactive and was: no change
        e.sectorOff = !active;

        // (0x630A10: the SLib event names the object; the player stands for a scene object the gamecode doesn't run)
        system_.objectEvent(active ? System::ObjectEvent::SectorActive : System::ObjectEvent::SectorInactive, &e);
        if (!active) {
            if (e.applied) {
                kitApplyChanged(e, false, true);
                e.sectorHeld = true;
            }
        } else if (e.sectorHeld) {
            e.sectorHeld = false;
            kitApplyChanged(e, true, true);
        }
    }
}

void SoundWorld::update(f32 dt, const Listener& listener, f32 wallDt) {
    listener_ = listener;
    system_.setListener(listener);
    updateFields();
    if (!sourceOnly_) {
        sectorsPass();
        for (auto& e : emitters_) updateEmitter(*e, dt);
    }

    system_.update(dt, wallDt);
}

SoundWorld::Field* SoundWorld::field(u32 objectKey) const {
    for (const auto& f : fields_)
        if (f->objectKey == objectKey) return f.get();
    return nullptr;
}

i32 SoundWorld::bindFind(u32 objectKey, u32 layer, Gear::Vec3 world, f32 height) const {
    // 0x6DD8F0: the point into the field's space (0x6DF500), then each bind in sorted order
    const Field* f = field(objectKey);
    if (!f || layer > 1) return -1;
    const Gear::Vec3 p = worldToField(*f, world);
    const SoundField::Layer& l = f->field.layers[layer];
    for (u32 idx : l.sortedBinds) {
        const SoundField::Bind* s = f->field.shapeOf(layer, l.binds[idx]);

        // ([I] a bind without a shape: the exe reads the shape it was linked to without a check;
        // none in the data)
        if (s && bindShapeHolds(*s, p, height)) return i32(l.binds[idx].uid);
    }

    return -1;
}

i32 SoundWorld::areaFind(u32 objectKey, u32 layer, Gear::Vec3 world) const {
    // 0x6DD800: the ray down from the point (into the field's space, 0x6DF500) onto the area mesh, the
    // hit triangle's UID for the layer (0x511E00: its two area words, & 0xFFFF)
    const Field* f = field(objectKey);
    if (!f || layer > 1) return -1;
    const auto hit = castFromWorld(*f, world);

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
    // 0x6DDBA0: the area UID in state 1
    const Field* f = field(objectKey);
    if (!f || layer > 1) return -1;
    const Field::Layer& state = f->layers[layer];

    return state.state == 1 ? state.uid : -1;
}

i32 SoundWorld::bindAreas(u32 objectKey, u32 layer, i32 (&areas)[4]) const {
    // 0x6DDBE0: in states 2 and 3 the UIDs of the area slots that hold one (−1 for the others), and how many
    const Field* f = field(objectKey);
    for (i32& a : areas) a = -1;
    if (!f || layer > 1) return 0;
    const Field::Layer& st = f->layers[layer];
    if (st.state != 2 && st.state != 3) return 0;
    i32 count = 0;
    for (int i = 0; i < 4; i++) {
        if (st.slots[i].area < 0) continue;
        areas[i] = st.slots[i].area;
        count++;
    }

    return count;
}

i32 SoundWorld::bindCurrent(u32 objectKey, u32 layer) const {
    // 0x6DDCB0: +0x48 in states 2 and 3
    const Field* f = field(objectKey);
    if (!f || layer > 1) return -1;
    const Field::Layer& st = f->layers[layer];

    return st.state == 2 || st.state == 3 ? st.uid : -1;
}

f32 SoundWorld::progression(u32 objectKey, u32 layer) const {
    // 0x6DDD10: +0x58, 0 for a layer past 1
    const Field* f = field(objectKey);
    return f && layer < 2 ? f->layers[layer].frame[0].progression : 0.0f;
}

std::vector<SoundWorld::LayerReport> SoundWorld::report() const {
    std::vector<LayerReport> out;
    for (const auto& f : fields_) {
        for (u32 l = 0; l < 2; l++) {
            const Field::Layer& st = f->layers[l];
            auto areaName = [&](int uid) -> std::string {
                for (const SoundField::Area& a : f->field.layers[l].areas)
                    if (int(a.uid) == uid) return a.name;
                return uid < 0 ? "-" : Gear::format("area %d", uid);
            };
            LayerReport r;
            r.field = system_.library().nameOf(f->objectKey);
            r.layer = l;
            r.state = st.state;
            if (st.state == 1) r.area = areaName(st.area);
            if ((st.state == 2 || st.state == 3) && st.bind >= 0) {
                const SoundField::Bind& b = f->field.layers[l].binds[size_t(st.bind)];
                r.bind = b.name;
                r.side0 = areaName(st.slots[0].area);
                r.side1 = areaName(st.slots[1].area);
                r.progression = st.frame[0].progression;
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
            const Field::Layer& st = f->layers[l];
            std::string what;
            auto areaName = [&](int uid) -> std::string {
                for (const SoundField::Area& a : f->field.layers[l].areas) {
                    if (int(a.uid) == uid) return a.name;
                }
                return uid < 0 ? "-" : Gear::format("area %d", uid);
            };
            if (st.state == 1) {
                what = areaName(st.area);
            } else if (st.state == 2 || st.state == 3) {
                what = Gear::format("%s %.0f%% %s", areaName(st.slots[0].area).c_str(),
                                    (1 - st.frame[0].progression) * 100, areaName(st.slots[1].area).c_str());
            } else {
                continue;
            }

            if (!s.empty()) s += " · ";
            s += l == 0 ? what : "mix " + what;
        }
    }

    return s;
}

std::vector<std::string> SoundWorld::candidates() const {
    std::vector<std::string> out;
    for (const auto& f : fields_) {
        GlobalSnf::Candidate c[2];
        fieldCandidates(*f, c);
        for (u32 l = 0; l < 2; l++)
            if (c[l].kind)
                out.push_back(Gear::format("%s L%u %s %d z %.3f", f->name.c_str(), l, c[l].kind == 1 ? "area" : "bind",
                                           c[l].uid, c[l].z));
    }

    return out;
}

void SoundWorld::scanBinds() const {
    for (const auto& f : fields_) {
        for (u32 l = 0; l < 2; l++) {
            const SoundField::Layer& layer = f->field.layers[l];
            for (size_t i = 0; i < layer.binds.size(); i++) {
                const SoundField::Bind& b = layer.binds[i];
                const SoundField::Bind* s = f->field.shapeOf(l, b);
                if (!s) continue;
                constexpr f32 step = 0.1f;
                const int nx = int((s->boxMax.x - s->boxMin.x) / step) + 1,
                          ny = int((s->boxMax.y - s->boxMin.y) / step) + 1;

                if (nx <= 0 || ny <= 0 || nx > 4000 || ny > 4000) continue;
                std::vector<f32> grid(size_t(nx) * size_t(ny), -1.0f);
                f32 lo = 2, hi = -1;
                size_t held = 0;
                std::map<int, size_t> over;  // a perimeter's samples by the area under them (-1: no floor)
                size_t below = 0, equal = 0, above = 0;  // and by the floor's height against the box's top

                for (int y = 0; y < ny; y++)
                    for (int x = 0; x < nx; x++) {
                        const Gear::Vec3 p{s->boxMin.x + f32(x) * step, s->boxMin.y + f32(y) * step,
                                           s->type == 5 ? std::max((s->vects[0].z + s->vects[1].z) * 0.5f, s->boxMin.z)
                                                        : s->boxMin.z + 0.5f};

                        if (!bindShapeHolds(*s, p)) continue;
                        BindFrame frame;
                        bindShapeProgression(*s, 1.0f, p, {0, 1, 0}, [](u32, f32 v) { return v; }, frame);
                        grid[size_t(y) * size_t(nx) + size_t(x)] = frame.progression;
                        lo = std::min(lo, frame.progression);
                        hi = std::max(hi, frame.progression);
                        held++;
                        if (s->type == 4) {
                            const auto hit = castFromField(*f, p);
                            over[hit ? int(hit->area[l]) : -1]++;

                            // the floor against the box's top, as 0x737E90 asks (the floor below the top: the bind holds)
                            if (hit)
                                (hit->world.z < fieldToWorld(*f, s->boxMax).z    ? below
                                 : hit->world.z == fieldToWorld(*f, s->boxMax).z ? equal
                                                                                 : above)++;
                        }
                    }
                size_t jumps = 0;
                f32 worst = 0;
                int jx = 0, jy = 0;

                for (int y = 0; y < ny; y++)
                    for (int x = 0; x < nx; x++) {
                        const f32 a = grid[size_t(y) * size_t(nx) + size_t(x)];
                        if (a < 0) continue;
                        for (int d = 0; d < 2; d++) {
                            const int xx = x + (d == 0), yy = y + (d == 1);
                            if (xx >= nx || yy >= ny) continue;
                            const f32 c = grid[size_t(yy) * size_t(nx) + size_t(xx)];
                            if (c < 0) continue;
                            const f32 delta = std::fabs(a - c);
                            if (delta > 0.25f) {
                                if (!jumps || delta > worst) {
                                    worst = delta;
                                    jx = x;
                                    jy = y;
                                }

                                jumps++;
                            }
                        }
                    }
                if (jumps && Gear::switchGet("ZD_SCAN_BINDS_VERBOSE")) {
                    for (size_t k = 0; k < s->vects.size(); k++)
                        std::printf("    p%zu %.3f %.3f %.3f\n", k, s->vects[k].x, s->vects[k].y, s->vects[k].z);
                    for (size_t k = 0; k < s->depths.size(); k++) std::printf("    depth%zu %.3f\n", k, s->depths[k]);
                    for (size_t k = 0; k < s->angles.size(); k++) std::printf("    angle%zu %.3f\n", k, s->angles[k]);
                    for (int dy = -1; dy <= 1; dy++) {
                        for (int dx = -1; dx <= 1; dx++) {
                            const int xx = jx + dx, yy = jy + dy;
                            const f32 v = xx >= 0 && yy >= 0 && xx < nx && yy < ny
                                              ? grid[size_t(yy) * size_t(nx) + size_t(xx)]
                                              : -9;

                            std::printf(" %6.3f", v);
                        }

                        std::printf("\n");
                    }
                }

                std::printf("bind %s L%u %-22s type %u held %6zu range %.3f..%.3f jumps %zu%s\n", f->name.c_str(), l,
                            b.name.c_str(), s->type, held, held ? lo : 0.0f, held ? hi : 0.0f, jumps,
                            jumps ? Gear::format(" (worst %.2f at %.2f,%.2f)", worst, s->boxMin.x + f32(jx) * step,
                                                 s->boxMin.y + f32(jy) * step)
                                        .c_str()
                                  : "");
                if (s->type == 4) {
                    // A perimeter's two sides: the areas under the held samples, and under its side points (probed
                    // from the point itself, as the layer does, layer_update.cpp)
                    auto areaName = [&](int uid) -> std::string {
                        for (const SoundField::Area& a : layer.areas)
                            if (int(a.uid) == uid) return a.name;
                        return uid < 0 ? "-" : Gear::format("area %d", uid);
                    };
                    std::string line = "    held over:";
                    for (const auto& [uid, n] : over) line += Gear::format(" %s %zu", areaName(uid).c_str(), n);
                    Gear::Vec3 points[4];
                    const int count = bindShapeSidePoints(*s, points);
                    line += "; sides:";
                    for (int k = 0; k < count; k++) {
                        const auto hit = castFromField(*f, points[k]);
                        line += Gear::format(" %s (%.2f,%.2f)", areaName(hit ? int(hit->area[l]) : -1).c_str(),
                                             points[k].x, points[k].y);
                    }

                    std::printf("%s\n", line.c_str());
                    std::printf(
                        "    floor below the box top %zu, equal %zu, above %zu (the bind holds where it is below)\n",
                        below, equal, above);
                }
            }
        }
    }
}

void SoundWorld::list() const {
    const LyN::BigFile::Library& lib = system_.library();
    for (const auto& e : emitters_) {
        const SoundKit& k = e->kit;
        const bool autoStart =
            e->applied && k.complete && k.mode() >= SoundKit::kOnceAtStart && k.mode() <= SoundKit::kActivated;
        std::string sound = k.useBank ? Gear::format("%zu bank(s)", k.banks.size()) : lib.nameOf(k.soundKey);

        // A zone-mode kit's activator (0x846F50): "micro 100" (the camera's) or "object 8B0114C0" (0: none)
        std::string activator;
        if (k.mode() == SoundKit::kZone)
            activator = k.playActivatorIsMicro
                            ? Gear::format(" zone %u activator micro %u", k.playZone, k.playActivator)
                            : Gear::format(" zone %u activator object %08X", k.playZone, k.playActivator);
        std::printf(
            "emitter %-44s %s %-15s play %08X stop %08X delay %.1f max %u loc %u/%u limits %u/%u%s %s @ %.1f,%.1f,%.1f: %s\n",
            e->name.c_str(), autoStart ? "AUTO" : (e->applied ? "on  " : "off "), modeName(k.mode()), k.playMode,
            k.stopMode, k.playDelay, k.maxInstance, unsigned(k.localizerMode), unsigned(k.localizerFlag),
            unsigned(k.playLimit), unsigned(k.stopLimit), activator.c_str(), k.complete ? "" : "(graph)", e->position.x,
            e->position.y, e->position.z, sound.c_str());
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
        std::printf(
            "field %s @ %.1f,%.1f,%.1f: mesh %s (%zu triangles), banks %s / %s, flags %X, ray %.1f, activator z %.2f\n",
            f->name.c_str(), f->matrix.t.x, f->matrix.t.y, f->matrix.t.z, lib.nameOf(f->field.meshKey).c_str(),
            f->mesh->triangleCount(), lib.nameOf(f->field.banks[0]).c_str(), lib.nameOf(f->field.banks[1]).c_str(),
            f->field.flags, f->field.rayDepth, f->field.activatorZ);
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
                std::printf("  layer %d bind %-16s type %u%s flag %u v%u mid %.2f/%.2f curves %zu depths %zu\n", l,
                            b.name.c_str(), s ? s->type : 0, s ? "" : " (no shape)", s ? s->transitionFlag : 0,
                            s ? s->aslotVersion : 0, s ? s->midFraction[0] : 0.0f, s ? s->midFraction[1] : 0.0f,
                            s ? s->curves.size() : 0, s ? s->depths.size() : 0);
            }
        }
    }
}

}  // namespace LyN::Sound
