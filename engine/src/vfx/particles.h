#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "core/math.h"
#include "k3d/curve.h"
#include "vfx/pam.h"
#include "vfx/par.h"

namespace k3d {
class Assets;
struct Scene;
}  // namespace k3d

// The particle runtime: emitters simulated on the CPU (the generator, "mo_PARticuleElem"),
// and camera-facing quads built from them each frame for the SplashRabbids sprite shading.
// The game runs one update per frame with the frame's dt (and its prewarm in 1/30 s steps);
// the engine runs fixed 1/30 s steps so screenshots are deterministic.
// Notes: docs/formats/vfx.md.
namespace vfx {

// One quad corner, as material/particles.metal reads it (the game's 0x20/0x24-byte particle vertices
// carry the same data: position, UV, colour bytes, the quad normal and the normalised age).
struct ParticleVertex {
    f32 position[3];
    f32 uv[2];
    f32 normal[3];
    f32 life;         // NORMAL.w: normalised age (USE_PARTICLE_TIME)
    u8 color[4];      // R, G, B, A; the shader doubles it (0x80 = 1)
};

struct Particle {
    core::Vec3 pos, vel, dir, acc;
    core::Vec3 radial;          // +0x70: speed type 0xE's direction from the emitter
    core::Vec3 velStart;        // +0x120: initial velocity (speed boost curve)
    f32 boostPrev = 0;          // +0x12C
    f32 age = 0;                // +0x0C: seconds
    f32 elapsed = 0;            // +0x8C: in the phase
    f32 remaining = 0;          // +0x88
    f32 invLife = 1;            // +0x08
    f32 angle = 0;              // +0x1C
    f32 angularSpeed = 0;       // +0xD8
    f32 startSize[3] = {};      // +0x90
    u32 startColor = 0;         // +0x9C
    f32 size[3] = {};           // +0x20
    u32 color = 0;              // +0x2C, bytes R, G, B, A
    f32 uv[4] = {0, 0, 1, 1};   // +0x30: u0, v0, u1, v1
    u32 palette[8] = {};        // +0xE4
};

struct Emitter {
    std::shared_ptr<const EmitterDef> def;
    ParticleElement element;
    core::Mat4 matrix;              // object x element: rows = axes (with scale), translation
    core::Vec3 axes[3];             // unit axes (the rotation part, +0x40)
    std::shared_ptr<const k3d::Curve> curves[kEmitterCurveCount];
    std::shared_ptr<const k3d::Curve> positionCurve;
    u32 materialKey = 0;            // the .mta of phase 0's sub-material
    int state = 0;                  // +0xA0: 0 idle, 1 running, 4 emission over, 5 dead
    f32 age = 0;                    // +0x68
    f32 emitAge = 0;                // +0x6C
    f32 accumulator = 0;            // +0x538
    u32 spawned = 0;                // +0x70
    u32 capacity = 0;               // +0x540
    f32 invEmitterLife = 1;         // +0x558
    u32 seed = 1;
    std::vector<Particle> particles;
};

struct ParticleSystem {
    u32 objectKey = 0;
    u32 parKey = 0;
    core::Vec3 position;
    std::vector<Emitter> emitters;
};

// A run of quads with one material, for the renderer.
struct ParticleBatch {
    const Emitter* emitter = nullptr;
    const ParticleSystem* system = nullptr;
    u32 mtaKey = 0;
    u32 firstVertex = 0, vertexCount = 0;  // 4 per quad
    core::Vec3 center;
};

class ParticleWorld {
public:
    // The self-starting systems of the scene: particle objects without an .ai component that
    // have an element flagged 0x4 (emitting), as the game starts them when their world loads.
    ParticleWorld(const k3d::Scene& scene, k3d::Assets& assets);

    // Advances the simulation in fixed 1/30 s steps (the remainder carries over).
    void update(f32 dt);
    static constexpr f32 kStep = 1.0f / 30.0f;

    // Quads for the current state, facing the camera.
    void build(core::Vec3 camPos, core::Vec3 camRight, core::Vec3 camUp, core::Vec3 camForward,
               std::vector<ParticleVertex>& vertices, std::vector<ParticleBatch>& batches) const;

    const std::vector<ParticleSystem>& systems() const { return systems_; }
    size_t particleCount() const;
    size_t skippedScripted = 0, skippedNotEmitting = 0, failed = 0;

private:
    void step(Emitter& e, f32 dt);
    void spawn(Emitter& e, u32 count, f32 dt);
    bool updateParticle(Emitter& e, Particle& p, f32 dt);
    f32 rnd(Emitter& e);  // 0..1
    f32 rnd(Emitter& e, f32 a, f32 b) { return a + (b - a) * rnd(e); }

    std::vector<ParticleSystem> systems_;
    f32 carry_ = 0;
};

}  // namespace vfx
