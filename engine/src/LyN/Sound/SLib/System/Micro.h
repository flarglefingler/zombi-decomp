#pragma once

#include <span>
#include <vector>

#include "Gear/Math/Math.h"
#include "Gear/Types.h"
#include "K3D/Curve.h"
#include "Resource/ResourceContainer.h"
#include "Sound/SLib/Mixer/Volume.h"

// The SLib micros (the listeners): their configuration file and the sets' micro-angle insert.
//   MicroDef, MicroConfig     the micros' configuration (_Mic_Config.mic, reader 0x5EAC20): level, pan cosines, flags,
//                             physical output and the type 1 angle insert's four curve keys of each micro.
//   MicAngleMicro/Result      the input and the output of the set insert type 27 (0x5F6450): the level and the low-pass
//                             cutoff an instance gets from the angle and the distance to each micro.
//   parseMicroConfig, micAngle  the reader and the insert's computation.
// Was: MicroConfig.h, MicAngle.h (and, in the source, SystemMicro.cpp).
// Specified in docs/formats/sound.md.

namespace LyN::Sound {

// The micros' configuration (`_Mic_Config.mic`, tag MIC_, SND_MicroConfig; reader 0x5EAC20, version 0x1008). A micro
// is a listener: on PC the first, FPS A, follows the camera, the second is the GamePad's (the Prepper's pad). Each
// micro definition (0x28 bytes in the exe) holds its level, the pan's inside and outside cosines for the two
// listener axes, its flags, the physical output it is routed to, and its inserts: the only insert type the shipped file
// has is the type 1, four curves of the angle and of the distance between the micro's forward axis and the source
// (Curves_Mic_Vol, Curves_Mic_Filt, then two distance curves that are absent), which the sets' insert type 27 applies
// (Sound/SLib/System/Micro.h).
struct MicroDef {
    u32 id = 0;                       // def +0: the micro's number (the ID 100 + n the kits' activators name)
    u32 flags = 0;                    // +4 (m_microFlags, version >= 0x1006)
    i32 level = 0;                    // +8 (m_microLevel): millibels
    f32 panCosInside[2] = {0.04362f, 0.04362f};    // +0xC / +0x10 (the constructor's 0x3D32AAE3)
    f32 panCosOutside[2] = {0.99619f, 0.99619f};   // +0x14 / +0x18 (0x3F7F06F7)
    i32 physicalOutput = 0;           // +0x24 (i32_PhysicalOutput, version >= 0x1008)

    // The type 1 insert (0x5F7440): the curves that the sets' type 27 insert reads, 0 where the file has none
    struct AngleInsert {
        u32 volumeAngle = 0;          // +8: millibels /100 over the angle in degrees
        u32 filterAngle = 0;          // +0xC: a low-pass cutoff in Hz over the angle
        u32 volumeDistance = 0;       // +0x10
        u32 filterDistance = 0;       // +0x14
    };

    bool hasAngleInsert = false;
    AngleInsert angleInsert;
};

struct MicroConfig {
    std::vector<MicroDef> micros;     // by index, as the file lists them
};

// Reads a .mic of version 0x1008 (the shipped one); throws core::LoadError for another.
MicroConfig parseMicroConfig(const LyN::Resource::Resource& resource);

// The sets' insert type 27 (resource class 0xC8D990, instance class 0xC8D9A0, update 0x5F6450): the micros' angle
// insert. Every update of a set instance that has it, for each micro in the set's micro mask that has an angle insert
// (the micro config's type 1, Sound/SLib/System/Micro.h), it measures the angle between the micro's forward axis and the
// direction to the source, and the distance, and from the micro's curves gives the instance a level on that micro
// (Curves_Mic_Vol over the angle: 0 dB in front, -12 dB behind, plus the distance curve when there is one) and a
// low-pass cutoff (Curves_Mic_Filt over the angle: 20 kHz in front, 5 kHz behind), the cutoffs of the micros averaged
// with the weight of the inverse of the distance. The cutoff joins the instance's other low-pass cutoffs (the lowest
// wins, +0x30), the level its micro level register (+0x184).
struct MicAngleMicro {
    Gear::Vec3 position;               // micro +0x2C
    Gear::Vec3 forward;                // micro +0x44
    u32 index = 0;                     // micro +0x28 (the level register's slot)
    Millibel level = 0;                // the micro's own level (def +8), which weighs its share of the average
    const LyN::K3D::Curve* volumeAngle = nullptr;  // the type 1 insert's +8 .. +0x14, null where the file has none
    const LyN::K3D::Curve* filterAngle = nullptr;
    const LyN::K3D::Curve* volumeDistance = nullptr;
    const LyN::K3D::Curve* filterDistance = nullptr;
    bool configured = false;  // the micro has the type 1 insert (0x5DECD0)
    bool inMask = true;  // the set's micro mask has the micro (0x5C9010)
};

struct MicAngleResult {
    struct Level {
        u32 micro = 0;
        Millibel level = 0;  // added to the micro's register (0x5E1BA0)
    };

    std::vector<Level> levels;  // one entry for each micro that had the insert
    bool applied = false;  // at least one micro had the insert
    u32 cutoff = 0;  // the weighted mean of the micros' cutoffs, truncated: min'd into +0x30
};

// 0x5F6450. `source` is the instance's position (+0x3C), `micros` the SLib micros in order (0x5E0CC0).
MicAngleResult micAngle(Gear::Vec3 source, std::span<const MicAngleMicro> micros);

}  // namespace LyN::Sound
