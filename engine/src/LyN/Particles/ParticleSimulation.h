#pragma once

#include <cmath>

#include "Gear/Math/Math.h"
#include "Particles/ParticleSystem.h"

namespace LyN::Particles {

// ParticleSimulation (private header): what the three particle files share. ParticleSystem.cpp, ParticleSimulation.cpp
// and ParticleGeometry.cpp include it and nothing else does. They were one file, so the two small vector routines and
// the step of one emitter are declared here instead of in the public ParticleSystem.h.
//   normalizeOrZero   a unit vector, or the zero vector for one of no length.
//   rotateAbout       a vector turned about a unit axis (the exe's FUN_00b6c420).
//   emitterStep       one step of one emitter, defined in ParticleSimulation.cpp.
// Was: particles.h / particles.cpp (the helpers and the declaration of the old file's step function).
// Docs: docs/formats/vfx.md.

// What the particle files share (they were one file): two small vector routines and the step of one emitter.

inline Gear::Vec3 normalizeOrZero(Gear::Vec3 vector) {
    const f32 vectorLength = Gear::length(vector);
    return vectorLength > 0 ? vector * (1.0f / vectorLength) : Gear::Vec3{};
}

// Rodrigues rotation of v about the unit axis n (FUN_00b6c420).
inline Gear::Vec3 rotateAbout(Gear::Vec3 vector, Gear::Vec3 axis, f32 angle) {
    const f32 cosine = std::cos(angle), sine = std::sin(angle);
    return vector * cosine + Gear::cross(axis, vector) * sine + axis * (Gear::dot(axis, vector) * (1 - cosine));
}

// One step of the frame function (0x538480) on one emitter of a system, defined in ParticleSimulation.cpp.
void emitterStep(ParticleSystem& system, Emitter& emitter, f32 dt);

}  // namespace LyN::Particles
