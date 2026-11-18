#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "Abi/Reflection.h"
#include "Abi/SoundInterfaces.h"
#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "K3D/Visibility.h"
#include "Objects/ObjectModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SnkKit.h"
#include "Zones/Zone.h"

// The sound kit modifier of a run-time object, the sound kit player it steps, and the engine's snk::Interface.
//   KitPlayer     a sound kit's player: the data at the kit component's +0x48 that the per-frame update 0x6E0240
//                 steps (play and stop timers and counts, the object's zones, the instances it started).
//   KitModifier   the sound kit modifier (component class 22, .skm): a run-time object's kit and its player.
//   SnkInterface  the engine's snk::Interface: the banks of a run-time object's kits, loaded through the sound system.
// Was: kit_player.h (KitPlayer), kit_modifier.h / kit_modifier.cpp (KitModifier), SnkInterface.h / SnkInterface.cpp
// (SnkInterface).
// Docs: docs/formats/sound.md (the sound kit and its player).

namespace LyN::Sound {

class System;

}  // namespace LyN::Sound

// Forward declarations of the types of other modules that the code below names.
namespace LyN::Objects {
class GameObject;
}
namespace LyN::Zones {
class Modifier;
}

namespace LyN::Sound {

// A sound kit's player: the data at the kit component's +0x48 (created by the loader 0x80B8B0, reset by 0x813BE0)
// that the per-frame update 0x6E0240 (the modifier's vt+0x38) steps. The scene's sound objects keep theirs in
// snd::SoundWorld; a run-time object's kit modifier keeps its own (Sound/SnkKitModifier.h), stepped by its object's
// apply at the object's turn, which is where the exe runs it.
struct KitPlayer {
    u32 objectKey = 0;
    u32 componentKey = 0;
    std::string name;
    SoundKit kit;
    std::unique_ptr<reflx::TriggerStock> triggers[SoundKit::kTriggerCount];
    Gear::Mat4 transform;
    Gear::Vec3 position;
    Gear::Vec3 axes[3];
    bool applied = false;  // active at load: the player runs

    std::vector<LyN::Zones::Zone> zones;  // the object's event zones, in component order

    // a run-time object's: the zones' modifiers, in the same order
    std::vector<const LyN::Zones::Modifier*> zoneModifiers;

    int state = 0;                              // +0x64
    f32 playTimer = 0;                          // +0x68
    f32 stopTimer = 0;                          // +0x6C
    u16 playCount = 0;                          // +0x70
    u16 stopCount = 0;                          // +0x72
    u32 signals = 0;                            // +0x54: 1/4 activation, 2/8 deactivation
    std::vector<System::InstanceId> instances;  // +0x5C list

    // The instance list's nodes (0x14 bytes) also keep, for localizer mode 1, the offset of the sound from the object
    // (+4..+0xC): where the zone's random point lay against the object when the sound started.
    std::unordered_map<System::InstanceId, Gear::Vec3> offsets;

    // The object that carries the kit when it is a run-time object's (null for the scene's sound objects, whose
    // transform is the scene's placement): its triggers run on it, and its matrix places the sound
    LyN::Objects::GameObject* owner = nullptr;

    // Whose switch values its instances read (SLib's instance +0x14C): a run-time kit's is its modifier (what the
    // gamecode's SND_SwitchSet names, Sound/SLib/System/SLibSystem.h), the scene's the player itself; 0: the
    // player's address
    Owner switchOwner = 0;

    // The scene's sound objects the gamecode doesn't run (no AI instance, so no engine object): the object pass's
    // activity test for them (0x602FE0, SoundWorld::sectorsPass). The object's sectors (0x63E1E0) and its control
    // (0x40000: active whatever its sectors, from the file's 0x20000); `sectorOff` is the object's inactive bit
    // (+0x18 & 0x10000, 0x632E70), `sectorHeld` that the kit was applied (or script-applied meanwhile) when its sector
    // went inactive, so that its coming back applies it again (0x630A10 with the sector flag)
    LyN::K3D::SectorList sectors;
    u32 sectorControl = 0;
    bool sectorOff = false;
    bool sectorHeld = false;
};

// The sound kit modifier (component class 22, .skm; vtable 0xCA4B50, loader 0x80B8B0) of a
// run-time object (World/Objects.h): its kit, whose banks (+0x3C, count +0x38) the gamecode plays
// items of through snk::Interface and slib::ai (Sound/SnkKitModifier.h, Sound/SLib/SlibAI.h). The kit's
// own player (play and stop modes, zones) is stepped by the modifier's apply, at its object's turn in the object pass
// (vt+0x38, 0x6E0240), through the sound world (Sound/SoundWorld.h): the scene's sound objects, which the world takes in
// whole, are stepped by the world itself.
class KitModifier final : public LyN::Objects::Modifier {
public:
    KitModifier(u32 fileKey, u32 objectKey, SoundKit kit)
        : LyN::Objects::Modifier(kComponentSoundKit, fileKey, objectKey), kit_(std::move(kit)) {
        appliedSet((kit_.modifierFlags & 1) != 0);
    }

    // A copy has the kit, not its player: that is made when it first steps
    KitModifier(const KitModifier& other) : LyN::Objects::Modifier(other), kit_(other.kit_), merged_(other.merged_) {}

    // The unload (vt+0x10, 0x75F140): the player's instances destroyed
    ~KitModifier() override;

    // Reads the .skm. Throws core::LoadError.
    static std::unique_ptr<KitModifier> load(const LyN::BigFile::Library& library, u32 skmKey, u32 objectKey);

    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<KitModifier>(*this); }

    void applyChanged(bool applies, bool flag) override;

    // vt+0x38 (0x6E0240): the kit player's update
    void apply(f32 dt) override;

    // The kit's player (the data at +0x48): none until the modifier first steps in a sound world
    KitPlayer* player() const { return player_.get(); }

    void playerSet(std::unique_ptr<KitPlayer> player) { player_ = std::move(player); }

    const SoundKit& kit() const { return kit_; }

    // [I] A bank of this kit a merge replaced (snk::Interface::kitBankSet), owned by the sound system;
    // null for the kit's own
    const SnkBank* mergedBank(u32 bank) const { return bank < merged_.size() ? merged_[bank] : nullptr; }

    void mergedBankSet(u32 bank, const SnkBank* merged) {
        if (merged_.size() <= bank) merged_.resize(bank + 1, nullptr);
        merged_[bank] = merged;
    }

private:
    SoundKit kit_;
    std::unique_ptr<KitPlayer> player_;
    std::vector<const SnkBank*> merged_;
};

// The engine's snk::Interface (Abi/SoundInterfaces.h; the exe's snk::Implementation): the banks of a
// run-time object's sound kits (Sound/SnkKitModifier.h), loaded through the sound system.
class SnkInterface final : public snk::Interface {
public:
    // The sound system the banks come from; null (no sound: the headless mode, screenshots) gives none.
    void setSystem(System* system) { system_ = system; }

    // 0x6E5C40: the kit's bank of that index (the bank the System caches, as the handle).
    const SnkBank* kitBankGet(MDF* kit, u32 bank) override;

    void kitBankSet(MDF* kit, u32 bank, const SnkBank* merged) override;

private:
    System* system_ = nullptr;
};

}  // namespace LyN::Sound
