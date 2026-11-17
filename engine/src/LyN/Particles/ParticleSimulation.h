#pragma once

#include <cmath>

#include "Gear/Math/Math.h"
#include "Particles/ParticleSystem.h"

namespace LyN::Particles {

// What the particle files share (they were one file): two small vector routines and the step of one emitter.

inline Gear::Vec3 normalizeOrZero(Gear::Vec3 v) {
    const f32 l = Gear::length(v);
    return l > 0 ? v * (1.0f / l) : Gear::Vec3{};
}

// Rodrigues rotation of v about the unit axis n (FUN_00b6c420).
inline Gear::Vec3 rotateAbout(Gear::Vec3 v, Gear::Vec3 n, f32 angle) {
    const f32 c = std::cos(angle), s = std::sin(angle);
    return v * c + Gear::cross(n, v) * s + n * (Gear::dot(n, v) * (1 - c));
}

// One step of the frame function (0x538480) on one emitter of a system, defined in ParticleSimulation.cpp.
void emitterStep(ParticleSystem& sys, Emitter& e, f32 dt);

}  // namespace LyN::Particles
