// SoundWorld.cpp: the sound world of a loaded level (SoundWorld.h). The constructor builds a kit player (Emitter) for
// each sound kit of the scene's sound objects and a runtime (Field) for each applied sound field, with the zones of the
// kit's object. update() is the frame: the fields against the listener (updateFields), the sector pass for the kits
// whose objects the engine's world does not run (sectorsPass), each kit player's state machine (updateEmitter, the
// exe's 0x6E0240, with its play and stop conditions 0x6E1770 / 0x6E19C0, the start 0x6E0C20 and the localizers
// 0x6E10C0 / 0x6E0D70), and SLib's own update. The rest is what the gamecode's interfaces and the tools ask: the kit modifier's
// apply callback (0x75EFC0), a run-time object's kit (kitApply), a field's areas and binds (bindFind, areaFind, ...)
// and the reports (status, report, candidates, activeSources). Specified in docs/formats/sound.md.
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
#include "Sound/SLib/System/modifier_owner.h"
#include "Sound/SnkKit.h"
#include "Sound/SnkKitModifier.h"
#include "Zones/ZoneModifier.h"
#include "Gear/Logging/Trace.h"

namespace LyN::Sound {

namespace {

SoundWorld* gActiveSoundWorld = nullptr;

// The object's control flags (mu32_ControlFlags) the world reads
constexpr u32 kControlApplyAtLoad = 0x4;  // mu32_ControlFlags: Apply (0x8) set at load (0x632287)
constexpr u32 kControlActiveFromAnySectorInFile = 0x20000u;  // the file's flag: active from any sector (0x632250)
constexpr u32 kControlActiveFromAnySector = 0x40000u;  // the object's control it becomes (0x602FE0, 0x632250)

// A kit player's signal bits (+0x54): set by the kit modifier's callback (0x75EFC0), read by the play and stop
// conditions of modes 5 and 6 (0x6E1770 / 0x6E19C0), set to 1 | 4 by the player's reset (0x813BE0)
constexpr u32 kSignalControlActivate = 1;  // play mode 5: the object's activation "with control"
constexpr u32 kSignalControlDeactivate = 2;  // stop mode 5
constexpr u32 kSignalActivate = 4;  // play mode 6: the object's activation
constexpr u32 kSignalDeactivate = 8;  // stop mode 6

// A kit player's state (+0x64: the player's state machine 0x6E0240, the table of docs/formats/sound.md)
constexpr int kStateInitial = 0;  // -> 4 for a kit without a mode, else 1 (7 if its limit is reached)
constexpr int kStateWaitingToPlay = 1;  // waits for the play condition and the play delay
constexpr int kStatePlaying = 2;  // playing, no stop mode
constexpr int kStatePlayingStoppable = 3;  // playing, waiting for the stop condition and delay
constexpr int kStateNothingToDo = 4;  // stops and frees everything (a kit without a mode, or a mode-3 kit done)
constexpr int kStatePlayDone = 5;  // chooses between 6 (re-arm), 7 (limit reached) and 4
constexpr int kStateRearm = 6;  // re-arms on the falling edge ("always" re-arms at once)
constexpr int kStateLimitReached = 7;  // stops and frees everything

// The kit's limit kinds (the play mode's byte 2, and the stop mode's: 0x6E0240, 0x6E1690, 0x813BE0)
constexpr int kLimitKindNone = 0;  // [I] no limit: the play count is reset with the player (0x813BE0)
constexpr int kLimitKindCount = 1;  // a count (the play limit)
constexpr int kLimitKindCustom = 2;  // custom (0x6E1690: SLib's customLimitHolds)
constexpr int kLimitKindCountResets = 3;  // a count, which the player's reset clears (0x813BE0)

constexpr u32 kStopModeLimitKindMask = 0xFF0000;  // the stop mode's byte 2
constexpr u32 kStopModeLimitKindCountResets = 0x30000;  // the stop mode's byte 2 equal to kLimitKindCountResets
constexpr u32 kStopModeInvertMask = 0xFF00;  // the stop mode's byte 1 (bit 0 inverts the condition)
constexpr u32 kStopModeInverted = 0x100;  // byte 1 is exactly 1

// The kit's localizer modes (mu_LocalizerMode: where the sound is placed, 0x6E0D70 / 0x6E10C0)
constexpr u16 kLocalizerRandomZonePoint = 1;  // at a random point of the kit's event zone (0x6E0D70)
constexpr u16 kLocalizerObjectsMode3 = 3;  // placed by the localizer objects (0x6E10C0)
constexpr u16 kLocalizerObjectsMode4 = 4;  // the same, mode 4
constexpr u16 kLocalizerObjectsMode7 = 7;  // the same, mode 7
constexpr u32 kNoZoneIndex = 0xFFFFFFFFu;  // the kit's localizer zone index for no zone (0x6E1C60)

constexpr int kLayerCount = 2;  // a field's layers
constexpr int kSlotCount = 4;  // a layer's area slots (+0x84 + 8 * i)
constexpr int kStopUpdateLimit = 10;  // 0x75EFC0 steps a stopping kit's player this often at most to settle it

// A sound field's flags (m_snfFlags)
constexpr u32 kFieldFlagGlobal = 1;  // updated by the manager (0x69DF10), else alone (0x69DEB0)
constexpr u32 kFieldFlagLayer0 = 4;  // the field answers occlusion probes as layer 0 (0x6DE130)
constexpr u32 kFieldFlagLayer1 = 8;  // ... as layer 1
constexpr u32 kFieldFlagGlobalNotEnabled = 0x40;  // the exe asserts "Global SNF is not enabled on WORLD" (0x737DB0)

constexpr u32 kOcclusionOpenFrequency = 20000;  // the cutoff of an open door, Hz (0x6DE130)
constexpr u32 kCameraMicroId = 100;  // the micro ID of the one micro the engine has, the camera's (0x771630)
constexpr i32 kTriggerUnavailable = -2;  // runTrigger: no objects, no stock or no trigger: nothing run
constexpr u32 kFollowWholeObject = 0xFF;  // [I] followObject's bone argument: no bone, the object's own position

Gear::Vec3 axisOf(const Gear::Mat4& matrix, int index) {
    return Gear::normalize({matrix.m[index * 4], matrix.m[index * 4 + 1], matrix.m[index * 4 + 2]});
}

}  // namespace

SoundWorld::SoundWorld(System& system, const LyN::K3D::Scene& scene) : system_(system) {
    const LyN::BigFile::Library& library = system.library();
    for (const LyN::K3D::ScenePlacement& placement : scene.placements)
        placements_.emplace(placement.objectKey, placement);

    for (const LyN::K3D::SceneSoundObject& soundObject : scene.soundObjects) {
        const std::string objectName = library.nameOf(soundObject.objectKey);
        std::vector<LyN::Zones::Zone> zones;
        for (const LyN::Resource::Ref& ref : soundObject.refs) {
            if (ref.role != LyN::Zones::kComponent || !ref.resolvedByLoader()) continue;

            try {
                auto bytes = library.read(ref.key);
                if (!bytes) throw Gear::LoadError("not in any archive");
                zones.push_back(LyN::Zones::parse(LyN::Resource::Resource(std::move(*bytes))));
            } catch (const std::exception& error) {
                Gear::logCoded("Sound", Gear::Severity::Warning, 9001, "zone $k%08X (%s): %s", ref.key,
                               library.nameOf(ref.key).c_str(), error.what());
                zones.push_back({});
            }
        }

        for (const LyN::Resource::Ref& ref : soundObject.refs) {
            if (!ref.resolvedByLoader()) continue;

            try {
                if (ref.role == kComponentSoundKit) {
                    auto bytes = library.read(ref.key);
                    if (!bytes) throw Gear::LoadError("not in any archive");
                    auto emitter = std::make_unique<Emitter>();
                    emitter->objectKey = soundObject.objectKey;
                    emitter->componentKey = ref.key;
                    emitter->name = objectName;
                    emitter->kit = parseSoundKit(LyN::Resource::Resource(std::move(*bytes)));
                    emitter->transform = soundObject.transform;
                    emitter->position = {soundObject.transform.m[12], soundObject.transform.m[13],
                                         soundObject.transform.m[14]};
                    for (int i = 0; i < 3; i++) emitter->axes[i] = axisOf(soundObject.transform, i);

                    // 0x63EBC0 copies the MDF header's bit 0 to its apply flag;
                    // 0x632287 applies the owner from its control flags.
                    emitter->applied =
                        (soundObject.controlFlags & kControlApplyAtLoad) && (emitter->kit.modifierFlags & 1);
                    emitter->zones = zones;

                    // FUN_00813BE0: the player's reset sets the activation bits
                    emitter->signals = kSignalControlActivate | kSignalActivate;
                    emitter->sectors = soundObject.sectors;

                    // 0x632250
                    emitter->sectorControl = (soundObject.controlFlags & kControlActiveFromAnySectorInFile)
                                                 ? kControlActiveFromAnySector
                                                 : 0u;
                    sceneKits_.insert({emitter->objectKey, emitter->componentKey});
                    emitters_.push_back(std::move(emitter));
                } else if (ref.role == kComponentSoundField && (soundObject.controlFlags & kControlApplyAtLoad)) {
                    // (All 53 sound-field objects in the game are applied at load.)
                    auto bytes = library.read(ref.key);
                    if (!bytes) throw Gear::LoadError("not in any archive");
                    auto soundField = std::make_unique<Field>();
                    soundField->objectKey = soundObject.objectKey;
                    soundField->componentKey = ref.key;
                    soundField->name = objectName;
                    soundField->field = parseSoundField(LyN::Resource::Resource(std::move(*bytes)));

                    // The field's frame is the file's own (0x835360: the matrix and the offset after the mesh key), not
                    // its object's transform (0x6DF590, 0x6DF500)
                    soundField->matrix = fieldFrame(soundField->field);
                    soundField->inverse = LyN::Math::invert(soundField->matrix);
                    auto geometryBytes = library.read(soundField->field.meshKey);
                    if (!geometryBytes)
                        throw Gear::LoadError(Gear::format("area mesh %08X missing", soundField->field.meshKey));

                    LyN::K3D::Visual visual = LyN::K3D::parseVisual(LyN::Resource::Resource(std::move(*geometryBytes)));
                    soundField->mesh = std::make_unique<LyN::K3D::GeometricRay>(visual.mesh);
                    for (int layer = 0; layer < kLayerCount; layer++) {
                        if (soundField->field.banks[layer])
                            soundField->banks[layer] = system_.bank(soundField->field.banks[layer]);
                    }

                    fields_.push_back(std::move(soundField));
                }
            } catch (const std::exception& error) {
                Gear::logCoded("Sound", Gear::Severity::Warning, 9002, "sound component $k%08X (%s) on %s: %s", ref.key,
                               library.nameOf(ref.key).c_str(), objectName.c_str(), error.what());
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

void SoundWorld::kitApplyChanged(u32 objectKey, u32 componentKey, bool applies, bool sectorFlag) {
    for (auto& emitterPointer : emitters_) {
        Emitter& emitter = *emitterPointer;
        if (emitter.objectKey != objectKey || emitter.componentKey != componentKey) continue;

        // 0x75EFC0 does nothing for a control change (no sector flag) of an object whose sector is inactive
        // (+0x18 & 0x10000 set); its kit comes back applied or not as the control left it (0x630A10, sectorsPass)
        if (emitter.sectorOff && !sectorFlag) {
            emitter.sectorHeld = applies;
            continue;
        }

        kitApplyChanged(emitter, applies, sectorFlag);
    }
}

void SoundWorld::kitApplyChanged(KitModifier& modifier, bool applies, bool sectorFlag) {
    if (!modifier.owner()) return;

    // A kit of the scene's sound objects is found by its keys; else it is a run-time object's, whose player (once it
    // has stepped) is its modifier's
    if (sceneKit(modifier.owner()) && sceneKit(modifier.owner()->key(), modifier.fileKey())) {
        kitApplyChanged(modifier.owner()->key(), modifier.fileKey(), applies, sectorFlag);
    } else if (KitPlayer* player = modifier.player()) {
        kitApplyChanged(*player, applies, sectorFlag);
    }
}

// 0x75EFC0 on one player
void SoundWorld::kitApplyChanged(Emitter& emitter, bool applies, bool sectorFlag) {
    if (Gear::traceOn(Gear::Channel::Sound))
        Gear::trace(Gear::Channel::Sound, "sound: %s %s (flag %d)\n", emitter.name.c_str(),
                    applies ? "applies" : "unapplies", sectorFlag ? 1 : 0);

    if (applies) {
        // 0x75EFC0: the control and ordinary activation bits of the kit player.
        if (sectorFlag) emitter.signals |= kSignalControlActivate;
        emitter.signals |= kSignalActivate;
        emitter.applied = true;
    } else {
        // 0x75EFC0 reads player +0x20, the stop mode, not the play mode.
        // Stop modes 5/6 step their 0x6E0240 state machine
        // through the stop signal before the component stops updating.
        // (The first store below is overwritten by the second: the original's shape is kept.)
        if (sectorFlag) emitter.signals = kSignalControlDeactivate;
        emitter.signals = kSignalDeactivate;
        if (emitter.kit.stopModeByte() == SoundKit::kActivatedWithControl ||
            emitter.kit.stopModeByte() == SoundKit::kActivated) {
            for (int step = 0; step < kStopUpdateLimit; ++step) {
                updateEmitter(emitter, 0);
                if (emitter.state == kStateLimitReached || emitter.state == kStateNothingToDo ||
                    emitter.state == kStateInitial || emitter.state == kStateWaitingToPlay)
                    break;
            }

            // 0x813BE0 if ten updates cannot settle the player
            if (emitter.state != kStateLimitReached && emitter.state != kStateNothingToDo &&
                emitter.state != kStateInitial && emitter.state != kStateWaitingToPlay)
                playerReset(emitter);
        }

        emitter.signals &= ~(kSignalControlDeactivate | kSignalDeactivate);
        emitter.applied = false;
    }
}

std::unique_ptr<KitPlayer> SoundWorld::kitPlayerMake(const KitModifier& modifier) const {
    // The loader makes the player with the component (0x80B8B0) and its init resets it (0x75F340 -> 0x813BE0, which sets
    // the activation bits); the zones are the object's own class 19 components (0x6E1C60)
    auto player = std::make_unique<KitPlayer>();
    LyN::Objects::GameObject* object = modifier.owner();
    player->objectKey = object->key();
    player->componentKey = modifier.fileKey();
    player->name = system_.library().nameOf(player->objectKey);
    player->kit = modifier.kit();
    player->owner = object;
    player->switchOwner = modifierOwner(&modifier);
    for (const auto& objectModifier : object->modifiers())
        if (const auto* zone = dynamic_cast<const LyN::Zones::Modifier*>(objectModifier.get())) {
            player->zones.push_back(zone->zone());
            player->zoneModifiers.push_back(zone);
        }

    player->signals = kSignalControlActivate | kSignalActivate;

    return player;
}

void SoundWorld::kitPlayerPlace(KitPlayer& player) const {
    player.transform = player.owner->matrix;
    player.position = player.owner->posGet();
    for (int i = 0; i < 3; i++) player.axes[i] = axisOf(player.transform, i);
}

void SoundWorld::kitApply(KitModifier& modifier, f32 dt) {
    // 0x63D530 applies the modifier (vt+0x38) at its object's turn, when the object and the modifier are applied
    if (sourceOnly_ || !modifier.owner()) return;

    LyN::Objects::GameObject* object = modifier.owner();
    if (sceneKit(object) && sceneKit(object->key(), modifier.fileKey())) return;

    if (!modifier.player()) {
        modifier.playerSet(kitPlayerMake(modifier));
        if (Gear::traceOn(Gear::Channel::Sound))
            Gear::trace(Gear::Channel::Sound, "sound: %s's kit steps (mode %u)\n", modifier.player()->name.c_str(),
                        modifier.kit().mode());
    }

    KitPlayer& player = *modifier.player();
    player.owner = object;
    player.applied = true;  // (the pass only reaches an applied modifier)
    kitPlayerPlace(player);
    updateEmitter(player, dt);

    // SLib's instances follow their object (the player's start gave them the owner, vt+0x2C): the localizers that
    // place the sound themselves (modes 1, 3, 4, 7) do so in the update's last loop
    if (!localizerPlaces(player) && player.kit.localizerMode != kLocalizerRandomZonePoint)
        for (System::InstanceId id : player.instances)
            if (system_.playing(id)) system_.followPosition(id, player.position);
}

void SoundWorld::kitPlayerRelease(KitPlayer& player) {
    // 0x75F140 -> 0x8138E0: each instance of the player's list that is still alive (0x5C37D0) destroyed (SLib vt+8)
    for (System::InstanceId id : player.instances) system_.destroy(id);
    player.instances.clear();
    player.offsets.clear();
}

void SoundWorld::playerReset(Emitter& emitter) {
    // 0x813BE0
    emitter.signals |= kSignalControlActivate | kSignalActivate;
    for (System::InstanceId id : emitter.instances) system_.destroy(id);  // SLib vt+8 (DAT_00D9B7A4)
    emitter.instances.clear();
    emitter.offsets.clear();
    if (emitter.kit.limitKind() == kLimitKindCountResets || emitter.state != kStateLimitReached)
        emitter.state = kStateInitial;

    emitter.playTimer = 0;
    emitter.stopTimer = 0;
    if (emitter.kit.limitKind() == kLimitKindNone || emitter.kit.limitKind() == kLimitKindCountResets)
        emitter.playCount = 0;

    if ((emitter.kit.stopMode & kStopModeLimitKindMask) == 0 ||
        (emitter.kit.stopMode & kStopModeLimitKindMask) == kStopModeLimitKindCountResets)
        emitter.stopCount = 0;

    for (auto& trigger : emitter.triggers)
        if (trigger) trigger->reset();  // 0x7AC660 / 0x7AC8F0
}

void SoundWorld::reinitPlayer(Emitter& emitter) {
    // 0x75F340: the player reset (0x813BE0), then a once-at-start kit with a negative delay
    // (+0x10) waits at state 1, or ends (7) once its limit is reached (kinds 1 and 3, or the
    // custom kind 2's, 0x6E1690: the shipped data has no such kit)
    playerReset(emitter);
    const SoundKit& kit = emitter.kit;
    if (emitter.state == kStateInitial && kit.mode() == SoundKit::kOnceAtStart && kit.playDelay <= 0.0f &&
        kit.playDelay != 0.0f) {
        emitter.state = kStateWaitingToPlay;
        if (kit.limitKind() == kLimitKindCustom) {
            if (!system_.customLimitHolds(emitter.componentKey, emitter.playCount, kit.playLimit))
                emitter.state = kStateLimitReached;
        } else if ((kit.limitKind() == kLimitKindCount || kit.limitKind() == kLimitKindCountResets) &&
                   kit.playLimit <= emitter.playCount) {
            emitter.state = kStateLimitReached;
        }
    }
}

void SoundWorld::reinit() {
    for (auto& emitterPointer : emitters_) reinitPlayer(*emitterPointer);

    // (the run-time objects' kit modifiers get the same vt+0x1C)
    if (objects_)
        for (const auto& object : objects_->all())
            for (const auto& modifier : object->modifiers())
                if (const auto* kit = dynamic_cast<const KitModifier*>(modifier.get()); kit && kit->player())
                    reinitPlayer(*kit->player());

    for (auto& fieldPointer : fields_)
        for (Field::Layer& layerState : fieldPointer->layers) {
            // 0x738D50, per layer: no area (+0x44 0, +0x48 −1, +0x4C..+0x54 0), the four slots'
            // instances destroyed (SLib vt+8) and emptied
            for (Field::Slot& slot : layerState.slots)
                if (slot.instance) system_.destroy(slot.instance);

            layerState = Field::Layer{};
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
    for (auto& emitter : emitters_) kitPlayerRelease(*emitter);
    for (auto& soundField : fields_) {
        for (auto& layer : soundField->layers) {
            for (auto& slot : layer.slots) system_.destroy(slot.instance);
        }
    }
}

std::vector<std::string> SoundWorld::activeSources() const {
    std::vector<std::string> sources;
    auto label = [&](System::InstanceId id) {
        std::string description = system_.describe(id);
        if (const size_t at = description.find(" ("); at != std::string::npos) description.resize(at);
        return description;
    };

    for (const auto& soundField : fields_)
        for (u32 layer = 0; layer < kLayerCount; layer++)
            for (const Field::Slot& slot : soundField->layers[layer].slots)
                if (slot.instance && system_.playing(slot.instance))
                    sources.push_back("field " + soundField->name + " L" + std::to_string(layer) + " " +
                                      label(slot.instance));

    for (const auto& emitter : emitters_)
        for (System::InstanceId id : emitter->instances)
            if (system_.playing(id)) sources.push_back("kit " + emitter->name + " " + label(id));

    std::sort(sources.begin(), sources.end());

    return sources;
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

    for (const auto& fieldPointer : fields_) {
        const Field& soundField = *fieldPointer;
        if (!(soundField.field.flags & (kFieldFlagLayer0 | kFieldFlagLayer1))) continue;

        const int fieldLayer = (soundField.field.flags & kFieldFlagLayer0) ? 0 : 1;
        const auto hit = castFromWorld(soundField, source);
        if (!hit || hit->world.z < highest) continue;

        chosen = &soundField;
        highest = hit->world.z;
        area = hit->area[fieldLayer];
        layer = fieldLayer;
    }

    if (!chosen || area < 0) return 0;

    const Field::Layer& layerState = chosen->layers[layer];
    const u32 closed = system_.config().occlusionInitFreq;
    if (layerState.state == 0 || layerState.uid == area) return 0;
    if (layerState.state == 1) return closed;

    // states 2 and 3: the source's area is one of the bind's two sides, the cutoff rising with that side's share
    f32 open = 0.0f;
    if (layerState.slots[0].area == area) {
        open = 1.0f - layerState.frame[0].progression;
    } else if (layerState.slots[1].area == area) {
        open = layerState.frame[0].progression;
    }

    return u32(roundAway(f32(closed) + open * f32(kOcclusionOpenFrequency - closed)));
}

size_t SoundWorld::autoEmitters() const {
    return size_t(std::count_if(emitters_.begin(), emitters_.end(), [](const auto& emitter) {
        const u8 mode = emitter->kit.mode();
        return emitter->applied && emitter->kit.complete && mode >= SoundKit::kOnceAtStart &&
               mode <= SoundKit::kActivated;
    }));
}

i32 SoundWorld::runTrigger(Emitter& emitter, SoundKit::TriggerSlot slot) const {
    if (!objects_) return kTriggerUnavailable;

    auto& trigger = emitter.triggers[slot];
    if (!trigger) {
        const SoundKit::TriggerStock& stock = emitter.kit.triggers[slot];
        if (stock.bytes.empty()) return kTriggerUnavailable;

        const reflx::Resource resource{stock.bytes.data(), stock.bytes.size(), stock.refs.data(), stock.refs.size()};
        trigger = objects_->classes().triggerStock(resource);
        if (!trigger) return kTriggerUnavailable;
    }

    // (a run-time object's kit runs its triggers on its own object, the model's key being a copy's too)
    return trigger->run(emitter.owner ? emitter.owner : objects_->loadedObject(emitter.objectKey));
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
        if (value == kCameraMicroId) return listener_.position;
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
bool SoundWorld::zoneHolds(const Emitter& emitter, u32 index, Gear::Vec3 point) const {
    if (index >= emitter.zones.size()) return false;

    if (index < emitter.zoneModifiers.size() && emitter.zoneModifiers[index]) {
        const LyN::Zones::Modifier& zoneModifier = *emitter.zoneModifiers[index];
        if (zoneModifier.entity()) return zoneModifier.overlapPos(point);

        // (no physics world: the tools)
        return zoneModifier.active() && zoneModifier.zone().contains(emitter.transform, point);
    }

    const LyN::Zones::Zone& zone = emitter.zones[index];
    if (!emitter.applied || !(zone.headerFlags & 1) || (zone.flags & 2) || zone.affectsNavmesh) return false;

    return zone.contains(emitter.transform, point);
}

// Play conditions (0x6E1770).
bool SoundWorld::playCondition(Emitter& emitter) const {
    const SoundKit& kit = emitter.kit;
    bool holds = false;
    switch (kit.mode()) {
        case SoundKit::kAlways:
            return true;
        case SoundKit::kActivatedWithControl:
            return (emitter.signals & kSignalControlActivate) != 0;
        case SoundKit::kActivated:
            return (emitter.signals & kSignalActivate) != 0;
        case SoundKit::kOnceAtStart:
            return emitter.playCount == 0;
        case SoundKit::kCondition: {
            const i32 result = runTrigger(emitter, SoundKit::kPlayTest);
            return result >= 0 && ((result != 0) != kit.inverted());
        }
        case SoundKit::kZone: {
            // 0x6E1770 case 1: the object's zone of that index (0x6E1C60) and the activator's position
            // (0x771630); with either missing the result stays 0, whether or not the condition is inverted
            if (kit.playZone >= emitter.zones.size()) return false;

            const std::optional<Gear::Vec3> activator = activatorPosition(kit.playActivatorIsMicro, kit.playActivator);
            if (!activator) return false;

            holds = zoneHolds(emitter, kit.playZone, *activator);

            return kit.inverted() ? !holds : holds;
        }
        case SoundKit::kMixState: {  // 0x6E1770: the group's count of updated set instances, last update's
            const bool active = system_.groupActive(kit.playArg);
            return kit.inverted() ? !active : active;
        }
        default:
            return false;
    }
}

// Stop conditions (0x6E19C0): the mirror, with the deactivation bits.
bool SoundWorld::stopCondition(Emitter& emitter) const {
    const SoundKit& kit = emitter.kit;
    const bool inverted = (kit.stopMode & kStopModeInvertMask) == kStopModeInverted;
    switch (kit.stopModeByte()) {
        case SoundKit::kAlways:
            return true;
        case SoundKit::kActivatedWithControl:
            return (emitter.signals & kSignalControlDeactivate) != 0;
        case SoundKit::kActivated:
            return (emitter.signals & kSignalDeactivate) != 0;
        case SoundKit::kOnceAtStart:
            return emitter.stopCount == 0;
        case SoundKit::kZone: {
            // 0x6E19C0 case 1, as the play condition's
            if (kit.stopZone >= emitter.zones.size()) return false;

            const std::optional<Gear::Vec3> activator = activatorPosition(kit.stopActivatorIsMicro, kit.stopActivator);
            if (!activator) return false;

            const bool holds = zoneHolds(emitter, kit.stopZone, *activator);

            return inverted ? !holds : holds;
        }
        case SoundKit::kCondition: {
            const i32 result = runTrigger(emitter, SoundKit::kStopTest);
            return result >= 0 && ((result != 0) != inverted);
        }
        case SoundKit::kMixState: {  // 0x6E19C0
            const bool active = system_.groupActive(kit.stopArg);
            return inverted ? !active : active;
        }
        default:
            return false;
    }
}

bool SoundWorld::localizerPlaces(const Emitter& emitter) {
    const u16 mode = emitter.kit.localizerMode;
    return mode == kLocalizerObjectsMode3 || mode == kLocalizerObjectsMode4 || mode == kLocalizerObjectsMode7;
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

    const auto placement = placements_.find(objectKey);
    if (placement == placements_.end()) return std::nullopt;
    if (needsApplied && !placement->second.requested) return std::nullopt;

    return placement->second.position;
}

std::optional<Gear::Vec3> SoundWorld::localizerPlace(const Emitter& emitter) const {
    const SoundKit& kit = emitter.kit;
    std::vector<LocalizerObject> found;
    for (const SoundKit::Localizer& entry : kit.localizers) {
        const auto position = localizerObject(entry.object, (kit.localizerFlag & 1) != 0);
        if (!position) continue;

        found.push_back({*position, mbToLinear(entry.weightMb)});
    }

    // 0x6E10C0 gives the one micro of the engine, the listener's, to 0x6E1CF0
    return LyN::Sound::localizerPlace(found, u32(kit.localizers.size()), listener_.position,
                                      kit.localizerMode != kLocalizerObjectsMode3);
}

void SoundWorld::localizerApply(const Emitter& emitter, System::InstanceId id) {
    // 0x6E10C0: the place when an object was found; else the kit's own object, and the instance is held at -10000 mB
    // for this update (its level register, +0x24)
    if (const auto place = localizerPlace(emitter)) {
        system_.setPosition(id, *place);
    } else {
        system_.setPosition(id, emitter.position);
        system_.volumeAdd(id, kSilence);
    }
}

// 0x6E0D70, localizer mode 1: the sound is put at a random point of the kit's event zone (0x6E1C60: the object's
// component of the kit's zone index, none for -1 or past the end; 0x775940 for the point, from three reads of the shared
// random table, taken whether or not the zone exists) and its offset from the object kept (the list node's +4..+0xC) for
// the update's last loop. With no zone the point is the origin of the world.
void SoundWorld::zoneOffsetApply(Emitter& emitter, System::InstanceId id) {
    Gear::RandomTable& table = Gear::randomTable();
    const Gear::Vec3 draw{table.next() * 1.0f + 0.0f, table.next() * 1.0f + 0.0f, table.next() * 1.0f + 0.0f};
    Gear::Vec3 point{0, 0, 0};
    const u32 index = emitter.kit.localizerZone;

    if (index != kNoZoneIndex && index < emitter.zones.size())
        point = emitter.zones[index].randomPoint(emitter.transform, draw);

    system_.setPosition(id, point);
    emitter.offsets[id] = point - emitter.position;
}

// FUN_006E0C20: plays the kit's sound (or every item of its first bank) while under
// mu_MaxInstance; the localizer (mode 0: static at the object) places it.
void SoundWorld::playKit(Emitter& emitter) {
    emitter.instances.erase(std::remove_if(emitter.instances.begin(), emitter.instances.end(),
                                           [&](System::InstanceId id) {
                                               const bool dead = !system_.playing(id);
                                               if (dead) emitter.offsets.erase(id);
                                               return dead;
                                           }),
                            emitter.instances.end());
    if (emitter.instances.size() >= emitter.kit.maxInstance) return;

    runTrigger(emitter, SoundKit::kPlayExec);  // 0x6E0C20: before starting the sound, result ignored
    PlayParams params;
    params.positioned = true;
    params.deferred = true;  // 0x6E0D70: SLib's vt+4 with the flag 0x20, the start waits for the next update (SA-035)
    params.position = emitter.position;

    // 0x6E0D70: the localizer places the sound as it starts (modes 3, 4, 7: the localizer objects, held silent when
    // there are none); the other modes put it at the object
    const bool placed = localizerPlaces(emitter);
    if (placed) {
        if (const auto place = localizerPlace(emitter)) params.position = *place;
    }

    for (int i = 0; i < 3; i++) params.axes[i] = emitter.axes[i];

    // the kit is its instances' switch owner
    params.owner = emitter.switchOwner ? emitter.switchOwner : Owner(reinterpret_cast<uintptr_t>(&emitter));
    auto start = [&](u32 key, u32 type) {
        if (System::InstanceId id = system_.play(key, type, params)) {
            // 0x6E0D70 gives every instance its kit's object to follow (vt+0x2C), which the object system's events
            // name; the scene's sound objects have one only where the gamecode runs the object too
            LyN::Objects::GameObject* follows = emitter.owner;
            if (!follows && objects_) follows = objects_->loadedObject(emitter.objectKey);

            // (a scene object the gamecode doesn't run has none: the player stands for it in the sector events,
            // sectorsPass)
            system_.trackObject(id, follows ? static_cast<const void*>(follows) : static_cast<const void*>(&emitter));

            // The exe plays with SLib's flag 0x20, so the start waits for the next update (0x5C24E0) and this follow comes
            // before the filter insert registered a probe, which 0x5C82B0 tests (flag 0x80000): it joins no keyed probe
            // (followObject only sets the instance's position object); a re-follow of a started instance does
            if (follows) system_.followObject(id, follows, follows->ref(), kFollowWholeObject, true);
            if (placed) localizerApply(emitter, id);
            if (emitter.kit.localizerMode == kLocalizerRandomZonePoint) zoneOffsetApply(emitter, id);

            emitter.instances.push_back(id);
            if (Gear::traceOn(Gear::Channel::Sound))
                Gear::trace(Gear::Channel::Sound, "sound: %s plays %s\n", emitter.name.c_str(),
                            system_.describe(id).c_str());
        } else if (Gear::traceOn(Gear::Channel::Sound)) {
            Gear::trace(Gear::Channel::Sound, "sound: %s plays nothing (%s, type %u)\n", emitter.name.c_str(),
                        system_.library().nameOf(key).c_str(), type);
        }
    };

    if (!emitter.kit.useBank) {
        start(emitter.kit.soundKey, emitter.kit.soundType);
    } else if (!emitter.kit.banks.empty()) {
        if (auto bank = system_.bank(emitter.kit.banks[0])) {
            for (const Bank::Item& item : bank->items) start(item.key, item.type);
        }
    }
}

void SoundWorld::stopKit(Emitter& emitter) {
    for (System::InstanceId id : emitter.instances) system_.stop(id);
    emitter.instances.clear();
    emitter.offsets.clear();
}

// The player's state machine (0x6E0240).
void SoundWorld::updateEmitter(Emitter& emitter, f32 dt) {
    if (!emitter.applied || !emitter.kit.complete) return;  // components of objects that aren't applied don't update

    const SoundKit& kit = emitter.kit;
    const int entryState = emitter.state;
    auto isPlaying = [&] {  // FUN_006E1C10
        for (System::InstanceId id : emitter.instances) {
            if (system_.playing(id)) return true;
        }

        return false;
    };

    auto limitReached = [&] {
        const u8 kind = kit.limitKind();
        if (kind == kLimitKindCustom)
            return !system_.customLimitHolds(emitter.componentKey, emitter.playCount, kit.playLimit);  // 0x6E1690

        return (kind == kLimitKindCount || kind == kLimitKindCountResets) && kit.playLimit <= emitter.playCount;
    };

    auto retriggerPlay = [&] {
        if (playCondition(emitter)) {
            emitter.playTimer += dt;
            if (kit.playDelay <= emitter.playTimer) playKit(emitter);
        } else {
            emitter.playTimer = 0;
        }
    };

    auto checkStop = [&] {
        if (stopCondition(emitter)) {
            emitter.stopTimer += dt;
            if (kit.stopDelay <= emitter.stopTimer) {
                runTrigger(emitter, SoundKit::kStopExec);  // 0x6E15C0, result ignored
                stopKit(emitter);
                emitter.stopCount++;
                emitter.state = kStatePlayDone;
            }
        } else {
            emitter.stopTimer = 0;
        }
    };

    switch (emitter.state) {
        case kStateInitial:
            if (kit.mode() == SoundKit::kNone) {
                emitter.state = kStateNothingToDo;
            } else {
                emitter.state = kStateWaitingToPlay;
                if (limitReached()) emitter.state = kStateLimitReached;
            }

            break;
        case kStateWaitingToPlay:
            if (playCondition(emitter)) {
                emitter.playTimer += dt;
                if (kit.playDelay <= emitter.playTimer) {
                    playKit(emitter);
                    emitter.playCount++;
                    emitter.state = kit.stopModeByte() == 0 ? kStatePlaying : kStatePlayingStoppable;
                    emitter.stopTimer = 0;
                }
            } else {
                emitter.playTimer = 0;
            }

            break;
        case kStatePlaying:
            if (kit.retrigger()) {
                retriggerPlay();
                if (!playCondition(emitter) && !isPlaying()) emitter.state = kStatePlayDone;
            } else if (!isPlaying()) {
                emitter.state = kStatePlayDone;
            }

            break;
        case kStatePlayingStoppable:
            if (kit.retrigger()) {
                retriggerPlay();
                checkStop();
            } else if (!isPlaying()) {
                emitter.state = kStatePlayDone;
            } else {
                checkStop();
            }

            break;
        case kStatePlayDone:
            switch (kit.mode()) {
                case SoundKit::kZone:
                case SoundKit::kCondition:
                case SoundKit::kAlways:
                case SoundKit::kActivatedWithControl:
                case SoundKit::kActivated:
                case SoundKit::kMixState:
                    emitter.state = limitReached() ? kStateLimitReached : kStateRearm;
                    break;
                default:
                    emitter.state = kStateNothingToDo;
                    break;
            }

            break;
        case kStateRearm:  // re-arm on the falling edge; "always" re-arms at once
            if (kit.mode() == SoundKit::kAlways || !playCondition(emitter)) emitter.state = kStateWaitingToPlay;
            break;
        case kStateNothingToDo:
        case kStateLimitReached:
            stopKit(emitter);
            break;
    }

    if (entryState != kStateInitial) emitter.signals &= ~(kSignalControlActivate | kSignalActivate);

    // 0x6E0240's last loop: each instance the player has left, placed again against the micro as it is now
    // (modes 3, 4, 7), or at its offset from the object as it stands (mode 1: the zone's random point of the start)
    if (localizerPlaces(emitter)) {
        for (System::InstanceId id : emitter.instances) {
            if (system_.playing(id)) localizerApply(emitter, id);
        }
    } else if (kit.localizerMode == kLocalizerRandomZonePoint) {
        for (System::InstanceId id : emitter.instances) {
            const auto offset = emitter.offsets.find(id);
            if (!system_.playing(id) || offset == emitter.offsets.end()) continue;

            system_.setPosition(id, emitter.position + offset->second);
        }
    }
}

void SoundWorld::updateFields() {
    // 0x69DE00 per field object, then the world's global update (0x69DF10 -> 0x7380B0). A field with
    // flags bit 0 clear updates alone (0x69DEB0); the others wait for the manager. Every instance a field
    // stopped is muted again first (the end of 0x69DE00).
    std::vector<Field*> global;
    for (auto& soundField : fields_) {
        soundField->bedsMuted = sourceOnly_;
        fieldStoppedMute(system_, *soundField);
        if (soundField->field.flags & kFieldFlagGlobalNotEnabled) {
            // 0x737DB0 / 0x7383B0: the exe's assert, which writes the line every time the update runs (its sink is
            // empty in retail); here once for each field
            static std::set<const void*> reported;
            if (reported.insert(soundField.get()).second)
                Gear::logCoded("SNF", Gear::Severity::Error, 1006, "Global SNF is not enabled on WORLD !n");

            continue;
        }

        if (soundField->field.flags & kFieldFlagGlobal) {
            fieldListenerUpdate(*soundField, listener_);
            global.push_back(soundField.get());
        } else {
            fieldListenerUpdate(*soundField, listener_);
            fieldUpdateAlone(system_, *soundField);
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

    for (auto& emitterPointer : emitters_) {
        Emitter& emitter = *emitterPointer;
        const bool active = objects_->sectorsActive(emitter.sectors, emitter.sectorControl);
        if (active && !emitter.sectorOff) continue;  // (sectorOff is the inactive bit)

        if (objects_->loadedObject(emitter.objectKey)) {
            // The world runs the object (a script named it and levelObject took it in, or its load had not reached
            // it yet at the first frames): its object pass tells the kit modifier from here (KitModifier::
            // applyChanged), starting from an active object (0x632250), so a hold made before is undone
            if (emitter.sectorOff) {
                emitter.sectorOff = false;
                if (emitter.sectorHeld) {
                    emitter.sectorHeld = false;
                    kitApplyChanged(emitter, true, true);
                }
            }

            continue;
        }

        if (!active == emitter.sectorOff) continue;  // inactive and was: no change

        emitter.sectorOff = !active;

        // (0x630A10: the SLib event names the object; the player stands for a scene object the gamecode doesn't run)
        system_.objectEvent(active ? System::ObjectEvent::SectorActive : System::ObjectEvent::SectorInactive, &emitter);
        if (!active) {
            if (emitter.applied) {
                kitApplyChanged(emitter, false, true);
                emitter.sectorHeld = true;
            }
        } else if (emitter.sectorHeld) {
            emitter.sectorHeld = false;
            kitApplyChanged(emitter, true, true);
        }
    }
}

void SoundWorld::update(f32 dt, const Listener& listener, f32 wallDt) {
    listener_ = listener;
    system_.setListener(listener);
    updateFields();
    if (!sourceOnly_) {
        sectorsPass();
        for (auto& emitter : emitters_) updateEmitter(*emitter, dt);
    }

    system_.update(dt, wallDt);
}

SoundWorld::Field* SoundWorld::field(u32 objectKey) const {
    for (const auto& soundField : fields_)
        if (soundField->objectKey == objectKey) return soundField.get();

    return nullptr;
}

i32 SoundWorld::bindFind(u32 objectKey, u32 layer, Gear::Vec3 world, f32 height) const {
    // 0x6DD8F0: the point into the field's space (0x6DF500), then each bind in sorted order
    const Field* soundField = field(objectKey);
    if (!soundField || layer >= kLayerCount) return -1;

    const Gear::Vec3 point = worldToField(*soundField, world);
    const SoundField::Layer& fieldLayer = soundField->field.layers[layer];
    for (u32 index : fieldLayer.sortedBinds) {
        const SoundField::Bind* shape = soundField->field.shapeOf(layer, fieldLayer.binds[index]);

        // ([I] a bind without a shape: the exe reads the shape it was linked to without a check;
        // none in the data)
        if (shape && bindShapeHolds(*shape, point, height)) return i32(fieldLayer.binds[index].uid);
    }

    return -1;
}

i32 SoundWorld::areaFind(u32 objectKey, u32 layer, Gear::Vec3 world) const {
    // 0x6DD800: the ray down from the point (into the field's space, 0x6DF500) onto the area mesh, the
    // hit triangle's UID for the layer (0x511E00: its two area words, & 0xFFFF)
    const Field* soundField = field(objectKey);
    if (!soundField || layer >= kLayerCount) return -1;

    const auto hit = castFromWorld(*soundField, world);

    return hit ? i32(hit->area[layer]) : -1;
}

void SoundWorld::bindOpenSet(u32 objectKey, u32 layer, i32 uid, f32 level) {
    // 0x6E5B90: the layer's bind of that UID (0x771DF0) with a shape: its open level (0x779A90)
    Field* soundField = field(objectKey);
    if (!soundField || layer >= kLayerCount) return;

    for (const SoundField::Bind& bind : soundField->field.layers[layer].binds) {
        if (i32(bind.uid) != uid) continue;

        if (const SoundField::Bind* shape = soundField->field.shapeOf(layer, bind))
            soundField->open[shape] = bindShapeOpenLevel(level);

        return;
    }
}

i32 SoundWorld::areaCurrent(u32 objectKey, u32 layer) const {
    // 0x6DDBA0: the area UID in state 1
    const Field* soundField = field(objectKey);
    if (!soundField || layer >= kLayerCount) return -1;

    const Field::Layer& layerState = soundField->layers[layer];

    return layerState.state == 1 ? layerState.uid : -1;
}

i32 SoundWorld::bindAreas(u32 objectKey, u32 layer, i32 (&areas)[4]) const {
    // 0x6DDBE0: in states 2 and 3 the UIDs of the area slots that hold one (−1 for the others), and how many
    const Field* soundField = field(objectKey);
    for (i32& area : areas) area = -1;

    if (!soundField || layer >= kLayerCount) return 0;

    const Field::Layer& layerState = soundField->layers[layer];
    if (layerState.state != 2 && layerState.state != 3) return 0;

    i32 count = 0;
    for (int i = 0; i < kSlotCount; i++) {
        if (layerState.slots[i].area < 0) continue;

        areas[i] = layerState.slots[i].area;
        count++;
    }

    return count;
}

i32 SoundWorld::bindCurrent(u32 objectKey, u32 layer) const {
    // 0x6DDCB0: +0x48 in states 2 and 3
    const Field* soundField = field(objectKey);
    if (!soundField || layer >= kLayerCount) return -1;

    const Field::Layer& layerState = soundField->layers[layer];

    return layerState.state == 2 || layerState.state == 3 ? layerState.uid : -1;
}

f32 SoundWorld::progression(u32 objectKey, u32 layer) const {
    // 0x6DDD10: +0x58, 0 for a layer past 1
    const Field* soundField = field(objectKey);
    return soundField && layer < kLayerCount ? soundField->layers[layer].frame[0].progression : 0.0f;
}

std::vector<SoundWorld::LayerReport> SoundWorld::report() const {
    std::vector<LayerReport> reports;
    for (const auto& soundField : fields_) {
        for (u32 layer = 0; layer < kLayerCount; layer++) {
            const Field::Layer& layerState = soundField->layers[layer];
            auto areaName = [&](int uid) -> std::string {
                for (const SoundField::Area& area : soundField->field.layers[layer].areas)
                    if (int(area.uid) == uid) return area.name;

                return uid < 0 ? "-" : Gear::format("area %d", uid);
            };

            LayerReport layerReport;
            layerReport.field = system_.library().nameOf(soundField->objectKey);
            layerReport.layer = layer;
            layerReport.state = layerState.state;
            if (layerState.state == 1) layerReport.area = areaName(layerState.area);

            if ((layerState.state == 2 || layerState.state == 3) && layerState.bind >= 0) {
                const SoundField::Bind& bind = soundField->field.layers[layer].binds[size_t(layerState.bind)];
                layerReport.bind = bind.name;
                layerReport.side0 = areaName(layerState.slots[0].area);
                layerReport.side1 = areaName(layerState.slots[1].area);
                layerReport.progression = layerState.frame[0].progression;
                layerReport.open = soundField->openOf(soundField->field.shapeOf(layer, bind));
                layerReport.volume0 = layerState.volume[0];
                layerReport.volume1 = layerState.volume[1];
            }

            reports.push_back(std::move(layerReport));
        }
    }

    return reports;
}

std::string SoundWorld::bindName(u32 layer, i32 uid) const {
    if (layer >= kLayerCount) return "-";

    for (const auto& soundField : fields_)
        for (const SoundField::Bind& bind : soundField->field.layers[layer].binds)
            if (i32(bind.uid) == uid) return bind.name;

    return "-";
}

std::string SoundWorld::status() const {
    std::string text;
    for (const auto& soundField : fields_) {
        for (int layer = 0; layer < kLayerCount; layer++) {
            const Field::Layer& layerState = soundField->layers[layer];
            std::string what;
            auto areaName = [&](int uid) -> std::string {
                for (const SoundField::Area& area : soundField->field.layers[layer].areas) {
                    if (int(area.uid) == uid) return area.name;
                }

                return uid < 0 ? "-" : Gear::format("area %d", uid);
            };

            if (layerState.state == 1) {
                what = areaName(layerState.area);
            } else if (layerState.state == 2 || layerState.state == 3) {
                what = Gear::format("%s %.0f%% %s", areaName(layerState.slots[0].area).c_str(),
                                    (1 - layerState.frame[0].progression) * 100,
                                    areaName(layerState.slots[1].area).c_str());
            } else {
                continue;
            }

            if (!text.empty()) text += " · ";
            text += layer == 0 ? what : "mix " + what;
        }
    }

    return text;
}

std::vector<std::string> SoundWorld::candidates() const {
    std::vector<std::string> lines;
    for (const auto& soundField : fields_) {
        GlobalSnf::Candidate candidate[kLayerCount];
        fieldCandidates(*soundField, candidate);
        for (u32 layer = 0; layer < kLayerCount; layer++)
            if (candidate[layer].kind)
                lines.push_back(Gear::format("%s L%u %s %d z %.3f", soundField->name.c_str(), layer,
                                             candidate[layer].kind == 1 ? "area" : "bind", candidate[layer].uid,
                                             candidate[layer].z));
    }

    return lines;
}

}  // namespace LyN::Sound
