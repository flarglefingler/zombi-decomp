#pragma once

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "K3D/Scene.h"
#include "Zones/Zone.h"
#include "Sound/Snf/Field.h"
#include "Sound/SnkKit.h"
#include "Sound/SnkKitModifier.h"
#include "Sound/SLib/Resources/Smp.h"
#include "Sound/SLib/System/system.h"

// SoundWorld.h: the sound world of a loaded level, one per scene. It holds the scene's sound objects: a player for each
// sound kit (an Emitter, which is the kit's KitPlayer) and a runtime for each sound field (SoundWorld::Field, declared
// in Sound/Snf/FieldRuntime.h). Each frame update() runs the fields against the listener, the sector pass for the kits
// whose objects the engine's world does not run, the state machine of every kit player, and then SLib's own update
// (System::update). It also answers the gamecode's questions about a field's areas and binds (snf::Interface), steps a
// run-time object's kit modifier (kitApply) and gives the tools their reports (status, list, report, candidates,
// activeSources). The code is SoundWorld.cpp; the specification is docs/formats/sound.md (the kit player's state
// machine, Sector activity, Run-time kits, Localizers, the sound fields).
//
// The sound side of a loaded level: the sound kits (emitters, class 22) and sound fields
// (room ambience, class 23) of the scene's objects, run every frame against the listener,
// the way the engine runs them with the gamecode's object controls:
//  - a kit's player (0x6E0240) starts on objects applied at load (mu32_ControlFlags bit
//    0x4 -> Apply, 0x632287); the kit modifier's callback (0x75EFC0) handles later apply
//    changes. Modes 3-6 start on their own, mode 1 when the listener (standing in for the
//    player) enters the kit's event zone; condition graphs (mode 2) need their gamecode.
//  - a field (0x69DE00 -> 0x6DF5F0 area lookup, 0x6DE8F0 / 0x6DBDC0 per layer) plays the
//    ambience bank item of the area under the listener, and blends two areas' beds by the
//    listener's position inside a door (bind), steepened by the bind's open level, which the
//    gamecode's doors set through snf::Interface (Sound/Snf/SnfInterface.h).
namespace LyN::World {
class Objects;
}

namespace LyN::Objects {
class GameObject;
}

namespace LyN::Sound {
class KitModifier;
}

namespace LyN::Sound {

class SoundWorld {
public:
    SoundWorld(System& system, const LyN::K3D::Scene& scene);
    ~SoundWorld();
    void setObjects(LyN::World::Objects* objects) { objects_ = objects; }

    // A streaming commit keeps the same object instances for worlds still named by the
    // next state (0x610FD0 -> 0x60EC90). Keep their active kit/field players too;
    // the previous world's destructor stops only the dropped objects' instances.
    void takeRetainedFrom(SoundWorld& previous);

    // The previous world's destructor clears its occlusion callback. Rebind after the
    // handoff so the new sound field answers source occlusion probes.
    void activate();
    static SoundWorld* active();

    // The sound-kit modifier's vt+0x9C (0x75EFC0) changes its live player when
    // MDF_ControlApplySet or the owner's apply state changes. A scene object's kit is found by its keys;
    // a run-time object's kit has its player in its modifier (Sound/SnkKitModifier.h).
    // `sectorFlag`: the change comes from the sector pass (0x630A10), not from a control change.
    void kitApplyChanged(u32 objectKey, u32 componentKey, bool applies, bool sectorFlag);
    void kitApplyChanged(KitModifier& modifier, bool applies, bool sectorFlag);

    // A run-time object's kit modifier, stepped at its object's turn in the object pass (its vt+0x38, 0x6E0240; the
    // player is made at the first step, as the loader makes it): the object's matrix places it, its zones and
    // triggers are the object's. A kit the scene's sound objects also hold is the scene's (a level object the
    // gamecode also runs), not stepped here.
    void kitApply(KitModifier& modifier, f32 dt);

    // The kit modifier's unload (vt+0x10, 0x75F140 -> 0x8138E0): every instance of its player destroyed
    void kitPlayerRelease(KitPlayer& player);

    // The world's reinit (0x601880 -> 0x601CF0 -> 0x632250), after SLib's (System::worldReinit): each
    // kit's modifier's vt+0x1C (0x75F340: its player reset, 0x813BE0) and each field's (0x738D50: its
    // layers back to no area, their beds' instances destroyed), so the next update starts what plays
    // by itself again
    void reinit();

    // `wallDt`: the wall-clock time of the frame for SLib's clock (System::update), none: `dt`
    void update(f32 dt, const Listener& listener, f32 wallDt = -1.0f);

    // Offline sound diagnostics: keep field states and room mixes, omit ambient beds/emitters.
    void setSourceOnly(bool on) { sourceOnly_ = on; }

    // "Hall · reverb Hall" for the window title: the current areas of each field.
    std::string status() const;

    // Every emitter and field with what it will do (ZD_SND_LIST=1).
    void list() const;

    // The bind shapes' progressions sampled over their boxes (every 0.1 m): per bind how many points it holds,
    // the range of its progression and the steps between neighbours that are larger than 0.25 (a shape's
    // progression runs continuously but for a shut door's step). A check of the transcription, not the game's.
    void scanBinds() const;

    // Each field's find at the listener (0x737E90) as the global update weighs them:
    // "<field> L<layer> area|bind <uid> z <height>"
    std::vector<std::string> candidates() const;

    size_t emitterCount() const { return emitters_.size(); }
    size_t autoEmitters() const;
    size_t fieldCount() const { return fields_.size(); }

    // What snf::Interface asks of the field the scene's object `objectKey` carries (none: −1, 0):
    // vt+0x28 (0x6DD8F0): the UID of the layer's first bind, in m_sortedBindIndex order, whose
    // shape holds the world point, at most `height` above its box (0x6DE010); −1 for none.
    i32 bindFind(u32 objectKey, u32 layer, Gear::Vec3 world, f32 height) const;

    // vt+0x24 (0x6E59C0 -> 0x6DD800): the layer's area UID under the world point, −1 for none
    i32 areaFind(u32 objectKey, u32 layer, Gear::Vec3 world) const;

    // vt+0x1C (0x6E5B90 -> 0x771DF0, 0x779A90): the open level of the layer's bind with that UID,
    // kept on its shape (+0x60, clamped to 0..1); a layer-0 bind shares its layer-1 bind's shape.
    void bindOpenSet(u32 objectKey, u32 layer, i32 uid, f32 level);

    // vt+0x10 (0x6DDCB0): the UID of the bind the listener is in on the layer, −1 otherwise.
    i32 areaCurrent(u32 objectKey, u32 layer) const;
    i32 bindAreas(u32 objectKey, u32 layer, i32 (&areas)[4]) const;
    i32 bindCurrent(u32 objectKey, u32 layer) const;

    // vt+0x18 (0x6DDD10): the layer's progression through its bind (+0x58, as the last frame left it).
    f32 progression(u32 objectKey, u32 layer) const;

    // A field's layer as the last update left it, for the tools: its state (0 no area, 1 an area,
    // 2 inside a bind), the area or bind and the two sides, the progression and the bind's open
    // level, and the level of each side's bed.
    struct LayerReport {
        std::string field;
        u32 layer = 0;
        int state = 0;
        std::string area, bind, side0, side1;
        f32 progression = 0, open = 1;
        i32 volume0 = 0, volume1 = 0;  // mB
    };

    std::vector<LayerReport> report() const;

    // Headless area-boundary checks: active sound-field beds/mixes and object kits.
    std::vector<std::string> activeSources() const;

    // A bind's name by its UID on a layer, in any field ("-" for none)
    std::string bindName(u32 layer, i32 uid) const;

    using Emitter = KitPlayer;
    struct Field;

private:
    void updateEmitter(Emitter& emitter, f32 dt);
    void sectorsPass();  // 0x602FE0 / 0x630A10 for the scene's sound objects the engine's world doesn't run
    void updateFields();
    u32 occlusionFrequency(Gear::Vec3 source) const;
    Field* field(u32 objectKey) const;  // the field the scene's object carries
    i32 runTrigger(Emitter& emitter, SoundKit::TriggerSlot slot) const;
    std::optional<Gear::Vec3> activatorPosition(bool isMicro, u32 value) const;
    bool zoneHolds(const Emitter& emitter, u32 index, Gear::Vec3 point) const;  // 0x775D90
    bool playCondition(Emitter& emitter) const;
    bool stopCondition(Emitter& emitter) const;

    // The engine's object manager (the run-time objects, the sector test), set by setObjects; null in the tools that
    // run no gamecode. Declared here, between the methods, as the member order of the class is kept.
    LyN::World::Objects* objects_ = nullptr;
    void playKit(Emitter& emitter);
    void stopKit(Emitter& emitter);

    // 0x6E10C0 (modes 3, 4 and 7 of the kit's localizer): the place the localizer objects give the sound against
    // the listener, none when none of them exists (or is applied, with the localizer flag's bit 0)
    std::optional<Gear::Vec3> localizerPlace(const Emitter& emitter) const;
    static bool localizerPlaces(const Emitter& emitter);  // the kit's mode is 3, 4 or 7

    // 0x6E2140: where the object of a localizer entry stands, none when the loader found no such object or it is
    // not requested active (control flag 0x8) while the flag asks for that
    std::optional<Gear::Vec3> localizerObject(u32 objectKey, bool needsApplied) const;

    // 0x6E0D70 / 0x6E0240: the position (and the silence) a placed instance gets
    void localizerApply(const Emitter& emitter, System::InstanceId id);

    // 0x6E0D70, mode 1: the instance put at a random point of the kit's event zone, its offset from the object kept
    void zoneOffsetApply(Emitter& emitter, System::InstanceId id);
    void reinitPlayer(Emitter& emitter);  // 0x75F340

    // 0x813BE0: the player's instances destroyed, its signals | 5, its state 0 (a once-limited kit's
    // finished state 7 kept), its timers 0, its counts 0 for the limit kinds that reset
    void playerReset(Emitter& emitter);

    // The player of a run-time object's kit made from the object (its matrix, zones and applied state)
    std::unique_ptr<KitPlayer> kitPlayerMake(const KitModifier& modifier) const;

    // A run-time kit's place against its object as it is now (the instances follow it: SLib's vt+0x2C)
    void kitPlayerPlace(KitPlayer& player) const;
    void kitApplyChanged(Emitter& emitter, bool applies, bool sectorFlag);  // 0x75EFC0 on one player
    bool sceneKit(u32 objectKey, u32 componentKey) const { return sceneKits_.count({objectKey, componentKey}) != 0; }

    // The scene's emitter stands for a level object itself (a loaded one), not for a copy of it (OBJ_Duplicate): every
    // copy has its own kit player
    static bool sceneKit(const LyN::Objects::GameObject* object);

    System& system_;    // SLib's system, which plays what the kits and fields start
    Listener listener_;  // the listener of the last update()
    std::set<std::pair<u32, u32>> sceneKits_;  // the (object, kit file) pairs of the scene's emitters
    std::vector<std::unique_ptr<Emitter>> emitters_;  // the scene's kit players, in the scene's order
    std::vector<std::unique_ptr<Field>> fields_;  // the scene's sound fields (applied at load), in the scene's order
    std::unordered_map<u32, LyN::K3D::ScenePlacement> placements_;  // the scene's objects by key (localizer objects)
    bool sourceOnly_ = false;  // setSourceOnly: the offline diagnostics keep the fields and omit beds and emitters
};

}  // namespace LyN::Sound
