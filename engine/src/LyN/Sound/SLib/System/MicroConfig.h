#pragma once

#include <vector>

#include "Gear/Types.h"
#include "Resource/ResourceContainer.h"

// The micros' configuration (`_Mic_Config.mic`, tag MIC_, SND_MicroConfig; reader 0x5EAC20, version 0x1008). A micro
// is a listener: on PC the first, FPS A, follows the camera, the second is the GamePad's (the Prepper's pad). Each
// micro definition (0x28 bytes in the exe) holds its level, the pan's inside and outside cosines for the two
// listener axes, its flags, the physical output it is routed to, and its inserts: the only insert type the shipped file
// has is the type 1, four curves of the angle and of the distance between the micro's forward axis and the source
// (Curves_Mic_Vol, Curves_Mic_Filt, then two distance curves that are absent), which the sets' insert type 27 applies
// (Sound/SLib/System/MicAngle.h).
namespace LyN::Sound {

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

}  // namespace LyN::Sound
