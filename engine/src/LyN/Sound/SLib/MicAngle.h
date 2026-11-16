#pragma once

#include <span>
#include <vector>

#include "Gear/Math/Math.h"
#include "Gear/Core/Types.h"
#include "K3D/Curve.h"
#include "Sound/SLib/volume.h"

// The sets' insert type 27 (resource class 0xC8D990, instance class 0xC8D9A0, update 0x5F6450): the micros' angle
// insert. Every update of a set instance that has it, for each micro in the set's micro mask that has an angle insert
// (the micro config's type 1, Sound/SLib/MicroConfig.h), it measures the angle between the micro's forward axis and the
// direction to the source, and the distance, and from the micro's curves gives the instance a level on that micro
// (Curves_Mic_Vol over the angle: 0 dB in front, -12 dB behind, plus the distance curve when there is one) and a
// low-pass cutoff (Curves_Mic_Filt over the angle: 20 kHz in front, 5 kHz behind), the cutoffs of the micros averaged
// with the weight of the inverse of the distance. The cutoff joins the instance's other low-pass cutoffs (the lowest
// wins, +0x30), the level its micro level register (+0x184).
namespace snd {

struct MicAngleMicro {
    core::Vec3 position;               // micro +0x2C
    core::Vec3 forward;                // micro +0x44
    u32 index = 0;                     // micro +0x28 (the level register's slot)
    Millibel level = 0;                // the micro's own level (def +8), which weighs its share of the average
    const k3d::Curve* volumeAngle = nullptr;       // the type 1 insert's +8 .. +0x14, null where the file has none
    const k3d::Curve* filterAngle = nullptr;
    const k3d::Curve* volumeDistance = nullptr;
    const k3d::Curve* filterDistance = nullptr;
    bool configured = false;           // the micro has the type 1 insert (0x5DECD0)
    bool inMask = true;                // the set's micro mask has the micro (0x5C9010)
};

struct MicAngleResult {
    struct Level {
        u32 micro = 0;
        Millibel level = 0;            // added to the micro's register (0x5E1BA0)
    };

    std::vector<Level> levels;         // one entry for each micro that had the insert
    bool applied = false;              // at least one micro had the insert
    u32 cutoff = 0;                    // the weighted mean of the micros' cutoffs, truncated: min'd into +0x30
};

// 0x5F6450. `source` is the instance's position (+0x3C), `micros` the SLib micros in order (0x5E0CC0).
MicAngleResult micAngle(core::Vec3 source, std::span<const MicAngleMicro> micros);

}  // namespace snd
