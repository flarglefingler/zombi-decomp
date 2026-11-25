#pragma once

#include <cmath>

#include "Gear/Math/Math.h"
#include "Gear/Math/Random.h"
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

// A direction through a matrix: the point carried by it less the origin carried by it.
inline Gear::Vec3 transformVector(const Gear::Mat4& matrix, Gear::Vec3 vector) {
    const Gear::Vec3 origin = matrix.transformPoint({});
    return matrix.transformPoint(vector) - origin;
}

// The shared random numbers a particle draws (Gear/Math/Random.h), as the exe's 0x4C8FC0 does:
//   tableDraw   the next entry of the table of 2,048 floats at the shared cursor (DAT_00DB9360, DAT_00DBB360)
//   rangeDraw   one such entry between `from` and `to`, (to - from) * entry + from
inline f32 tableDraw() { return Gear::randomTable().next(); }
inline f32 rangeDraw(f32 from, f32 to) { return (to - from) * tableDraw() + from; }

// One step of the frame function (0x538480) on one emitter of a system, defined in ParticleSimulation.cpp.
void emitterStep(ParticleSystem& system, Emitter& emitter, f32 dt);

// The prewarm of one emitter (0x538480's loop over its .pam's SimTimeInit), before its first step of a time above 0.
void emitterPrewarm(ParticleSystem& system, Emitter& emitter);

// FUN_004E12A0 (ParticleSpawn.cpp): `count` new particles, or with a record the one a parent's transfer makes, for an
// emitter stepped by `dt` in a system whose item is where `system` says.
void spawn(const ParticleSystem& system, Emitter& emitter, u32 count, f32 dt, const TransferRecord* record = nullptr);

}  // namespace LyN::Particles
