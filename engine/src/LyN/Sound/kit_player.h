#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "Abi/Reflection.h"
#include "Gear/Math/Math.h"
#include "K3D/Visibility.h"
#include "Sound/SLib/System/system.h"
#include "Sound/kit.h"
#include "Zones/Zone.h"

namespace LyN::Objects {
class GameObject;
}
namespace LyN::Zones {
class Modifier;
}

// A sound kit's player: the data at the kit component's +0x48 (created by the loader 0x80B8B0, reset by 0x813BE0)
// that the per-frame update 0x6E0240 (the modifier's vt+0x38) steps. The scene's sound objects keep theirs in
// snd::SoundWorld; a run-time object's kit modifier keeps its own (Sound/kit_modifier.h), stepped by its object's
// apply at the object's turn, which is where the exe runs it.
namespace LyN::Sound {

struct KitPlayer {
    u32 objectKey = 0;
    u32 componentKey = 0;
    std::string name;
    SoundKit kit;
    std::unique_ptr<reflx::TriggerStock> triggers[SoundKit::kTriggerCount];
    Gear::Mat4 transform;
    Gear::Vec3 position;
    Gear::Vec3 axes[3];
    bool applied = false;             // active at load: the player runs
    std::vector<LyN::Zones::Zone> zones;     // the object's event zones, in component order
    std::vector<const LyN::Zones::Modifier*>
        zoneModifiers;  // a run-time object's: the zones' modifiers, in the same order
    int state = 0;                    // +0x64
    f32 playTimer = 0;                // +0x68
    f32 stopTimer = 0;                // +0x6C
    u16 playCount = 0;                // +0x70
    u16 stopCount = 0;                // +0x72
    u32 signals = 0;                  // +0x54: 1/4 activation, 2/8 deactivation
    std::vector<System::InstanceId> instances;  // +0x5C list

    // The instance list's nodes (0x14 bytes) also keep, for localizer mode 1, the offset of the sound from the object
    // (+4..+0xC): where the zone's random point lay against the object when the sound started.
    std::unordered_map<System::InstanceId, Gear::Vec3> offsets;

    // The object that carries the kit when it is a run-time object's (null for the scene's sound objects, whose
    // transform is the scene's placement): its triggers run on it, and its matrix places the sound
    LyN::Objects::GameObject* owner = nullptr;

    // Whose switch values its instances read (SLib's instance +0x14C): a run-time kit's is its modifier (what the
    // gamecode's SND_SwitchSet names, Sound/SLib/System/modifier_owner.h), the scene's the player itself; 0: the player's address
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

}  // namespace LyN::Sound
