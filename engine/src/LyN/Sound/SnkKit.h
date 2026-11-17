#pragma once

#include <vector>
#include <optional>

#include "Abi/Reflection.h"
#include "Gear/Math/Math.h"
#include "Resource/ResourceContainer.h"
#include "Gear/Types.h"

// SnkKit (header): SoundKit, LocalizerObject.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   kit.h                              SoundKit
//   SnkKit.h                    LocalizerObject

namespace LyN::Sound {

// Sound kits (.skm, tag SNK, version 17): object component class 22, the emitter. It names a
// sound (a set, multi-player...) or a list of banks, and carries a small player: when to play
// (u_PlayMode), when to stop (mu_StopMode), delays, limits and how the sound follows the
// object (localizer). Loader 0x80B8B0 (component vtable 0xCA4B50); the player's per-frame
// state machine is 0x6E0240. Format notes: docs/formats/sound.md.
constexpr u32 kComponentSoundKit = 22;

struct SoundKit {
    // Play / stop mode, low byte (conditions 0x6E1770 / 0x6E19C0).
    enum Mode : u8 {
        kNone = 0,        // no player: gamecode plays bank items (actors, weapons...)
        kZone = 1,        // the activator is inside one of the object's event zones
        kCondition = 2,   // a KUHC condition graph evaluated by gamecode
        kOnceAtStart = 3, // true while the play count is 0
        kAlways = 4,      // re-triggers whenever the sound has finished
        kActivatedWithControl = 5,  // signal bit 1 (object activation "with control", 0x75EFC0)
        kActivated = 6,   // signal bit 4 (object activation)
        kMixState = 7,    // a scene-mix group state (SLib +0x1808 -> +0x2F14[index])
    };

    u32 version = 0;
    u32 modifierFlags = 0;      // generic MDF header +0xC; bit 0 is initial apply (0x63EBC0)
    bool useBank = false;        // m_useBank
    u32 soundKey = 0;            // the sound (no bank)
    u32 soundType = 0;           // m_soundFileType: SLib type (3 set, 5 scene mix, 6 micro, 7 multi-player)
    std::vector<u32> banks;      // .snk, when useBank

    // u_PlayMode: low byte the mode; byte 1 bit 0 inverts the condition (modes 1, 2, 7);
    // byte 2 the limit kind (1 or 3: a count, 2: custom); byte 3 == 1 re-triggers while the
    // condition holds.
    u32 playMode = 0;
    u32 playZone = 0;            // mu_PlayActivationZde: index among the object's zones (mode 1)
    u32 playArg = 0;             // mode 7: the group index
    bool playActivatorIsMicro = true;  // 0x846F50: u8 1 = a micro (mu_MicId), else an object
    u32 playActivator = 0;             // the micro's ID (100: the camera's), or the object's key (0: none)
    struct TriggerStock {
        std::vector<u8> bytes;
        std::vector<reflx::Reference> refs;
    };

    enum TriggerSlot { kPlayTest, kPlayExec, kStopTest, kStopExec, kTriggerCount };
    TriggerStock triggers[kTriggerCount];
    f32 playDelay = 0;           // seconds (player +0x10)
    u16 playLimit = 0;           // mu_PlayLimit
    u16 stopLimit = 0;           // mu_StopLimit
    u32 stopMode = 0;            // mu_StopMode, same encoding
    u32 stopZone = 0;
    bool stopActivatorIsMicro = true;  // mu_StopMode 1's activator, the same encoding
    u32 stopActivator = 0;
    u32 stopArg = 0;             // stop mode 7: the scene-mix group index
    f32 stopDelay = 0;           // (+0x30)

    // mu_LocalizerMode (+0x38): how the sound is placed (0x6E0D70 at its start, then every update of 0x6E0240):
    // 0 / 1 static at the object (1 with the zone's random offset: +0x3C), 2 following the object, 3 at the
    // weighted centre of the localizer objects, 4 (and 7) in the direction of that centre at the nearest
    // one's distance, 5 and 6 per channel (a position for each channel, 5: the objects' own, 6: a weighted
    // centre per channel)
    u16 localizerMode = 0;
    u16 localizerFlag = 0;       // mu_LocalizerFlag (+0x3A): bit 0 counts only the objects that are applied
    u32 localizerZone = 0xFFFFFFFFu;  // +0x3C: mode 1's event zone (an index among the object's), -1 none (0x6E1C60)
    u32 localizerRange = 0xFF;   // +0x40: passed to the instance's follow of the owner (mode 2: vt+0x2C)
    u32 localizerCount = 0;      // mu_LocalizerCount (+0x44)
    struct Localizer {
        u32 object = 0;          // an object's key (the loader resolves it to the object)
        i32 weightMb = 0;        // its weight in millibels (0x5C2B20), or for mode 5 the channel it places
    };

    std::vector<Localizer> localizers;  // modes 3, 4 and 5
    struct ChannelLocalizer {
        u32 channel = 0;
        std::vector<Localizer> objects;
    };

    std::vector<ChannelLocalizer> channelLocalizers;  // mode 6
    u32 maxInstance = 0;         // mu_MaxInstance
    bool complete = false;       // the player data was read to its end

    u8 mode() const { return u8(playMode & 0xFF); }
    u8 stopModeByte() const { return u8(stopMode & 0xFF); }
    bool inverted() const { return (playMode & 0xFF00) == 0x100; }
    u8 limitKind() const { return u8((playMode >> 16) & 0xFF); }
    bool retrigger() const { return (playMode >> 24) == 1; }
};

SoundKit parseSoundKit(const LyN::Resource::Resource& resource);  // throws core::LoadError

// Where a sound kit's localizer (mu_LocalizerMode 3, 4 and 7) puts its sound: a place made of the localizer objects
// the kit names, against the listener's micro. The kit player computes it when the sound starts (0x6E0D70) and after
// every update of its state machine (0x6E0240) through 0x6E10C0, which asks 0x6E1CF0. Format notes: docs/formats/sound.md.
// One of the kit's localizer objects that exists (and, with the localizer flag's bit 0, is applied), with its weight
// as a linear gain (0x5C2B20 of the entry's millibels)
struct LocalizerObject {
    Gear::Vec3 position;
    f32 weight = 1;
};

// 0x6E1CF0. `count` is the number of entries the kit has (those that were found are in `found`): each found object
// weighs its gain over the square of its distance to the micro, and the place is the weighted mean of their
// positions. With `toNearest` (modes 4 and 7) and more than one entry, the place is put on the line from the micro
// to that mean at the distance of the nearest object. None when no object was found.
std::optional<Gear::Vec3> localizerPlace(const std::vector<LocalizerObject>& found, u32 count, Gear::Vec3 micro,
                                         bool toNearest);

}  // namespace LyN::Sound
