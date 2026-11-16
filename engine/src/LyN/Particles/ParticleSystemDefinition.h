#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Resource/ResourceContainer.h"

// Particle systems (.par, tag PAR, resource version 53): an object's component class 10 (the
// PAR modifier, vtable 0xCA44C0). A system is a list of emitter elements, each with a local
// transform and a .pam holding its parameters. Load callback 0x7EA4D0, element 0x7EA170.
// Format notes: docs/formats/vfx.md.
namespace LyN::Particles {

// Element flags (+0x550, the generator's +0x524).
namespace ElementFlags {
constexpr u32 kVisible = 0x1;
constexpr u32 kUpdated = 0x2;       // the update (0x4E6FD0) runs only with it
constexpr u32 kEmitting = 0x4;      // the spawn driver (0x4DF4A0) spawns only with it: the element starts on its own
constexpr u32 kStopRequested = 0x8;
constexpr u32 kFollowObject = 0x100;
constexpr u32 kEmitterSpace = 0x200;  // particles stored in emitter space
}  // namespace ElementFlags

struct ParticleElement {
    u32 version = 0;
    u32 flags = 0;              // ElementFlags
    u8 id = 0;                  // mu8_ID
    Gear::Mat4 local;           // mo_PARticuleElem.getLocalMatrix(): rows are the axes, translation in metres
    f32 freqFactor = 1;         // mf32_FreqFactor: emission rate multiplier
    f32 freqFactorInit = 1;
    f32 lifeTimeFactor = 1;     // EmitterLifeTimeFactor
    f32 delayFactor = 1;        // DelayBeforeGenerationFactor
    f32 intervalFactor = 1;     // IntervalBetweenTwoPhasisFactor
    f32 randomSeedFactor = 1;
    f32 autoStopLoopFactor = 1;
    u32 pamKey = 0;             // .pam
    u32 slot = 0;               // its sub-system slot (the modifier's +0x2C list keeps the empty ones)
};

struct ParticleSystemDef {
    // The modifier header's mu32_Flags (+0xC): bit 0 the file's apply, bit 2 its render, which the
    // modifier's init takes (0x759960 -> 0x63EBC0). 741 of the 763 files have both; the 17 explosive
    // barrels' BarrelOnFire systems and VFX_Camera_Water_OnLens neither, four render without apply
    u32 modifierFlags = 0;
    std::vector<ParticleElement> elements;  // empty sub-system slots are dropped
    u32 slotCount = 0;          // the sub-system slots, empty ones included (the modifier's +0x198)

    // u8_ZList (resource version 52 on); before, the item's default 3: 0x4D0790 sets +0x90 to 0x30001
    u8 zList = 3;
    u32 drawMask = 0x014E4231;  // u32_DrawMask (before resource version 52, the item's own: 0x4DC540)

    // +0x1B0: multiplies each particle's colour byte by byte at the draw (0x492859, particles.cpp)
    u32 globalColor = 0xFFFFFFFF;

    // +0x1AC: the quad generators' scale from the first step on (0x4E6D60, particles.cpp; the modifier scales it, modifier.cpp)
    f32 globalSize = 1;
    size_t trailingBytes = 0;   // left after the last field (0 in every shipped file)
};

ParticleSystemDef parseParticleSystem(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::Particles
