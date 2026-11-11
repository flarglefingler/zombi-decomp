#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "core/math.h"
#include "k3d/curve.h"
#include "k3d/visibility.h"
#include "vfx/pam.h"
#include "vfx/par.h"

namespace k3d {
class Assets;
struct Scene;
struct ObjectPlacement;
}  // namespace k3d

// The particle runtime: emitters simulated on the CPU (the generator, "mo_PARticuleElem"),
// and camera-facing quads built from them each frame for the SplashRabbids sprite shading.
// The game runs one update per frame with the frame's dt (and its prewarm in 1/30 s steps);
// the engine runs fixed 1/30 s steps so screenshots are deterministic.
// Notes: docs/formats/vfx.md.
namespace vfx {

// One quad corner, as shaders/rabbids/SfxMat.metal FW_vs_Main_Particle reads it (the game's
// 0x20/0x24-byte particle vertices carry the same data: position, UV, colour bytes, the quad
// normal and the normalised age).
struct ParticleVertex {
    f32 position[3];
    f32 uv[2];
    f32 normal[3];
    f32 life;         // NORMAL.w: normalised age (USE_PARTICLE_TIME)
    u8 color[4];      // R, G, B, A; the shader doubles it (0x80 = 1)
};

struct Particle {
    core::Vec3 pos, vel, dir, acc;
    bool fresh = true;         // first update: 0x4E6FD0 skips emitter movement for a new particle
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
    f32 transferTime = 0;       // +0x108: advanced by dt on every record the particle sends
    f32 transferAccum = 0;      // +0x10C: continuous transfers' fraction
    // Mesh particles (render type 2)
    f32 tumble[2] = {};         // +0xD0, +0xD4: the angles about y and z (angle is about x)
    f32 tumbleSpeed[2] = {};    // +0xDC, +0xE0
    u8 mesh = 0;                // +0x05: which of the emitter's meshes
};

// A transfer (FUN_004DF320): the sending particle as it was, and the contact normal ((0, 0, 1) for
// death and continuous transfers). The receiver spawns one particle per record (InTransfert 2).
struct TransferRecord {
    Particle parent;
    core::Vec3 normal{0, 0, 1};
};

struct Emitter {
    std::shared_ptr<const EmitterDef> def;
    ParticleElement element;
    core::Mat4 matrix;              // object x element: rows = axes (with scale), translation
    core::Mat4 steppedMatrix;       // emitter matrix at the previous particle update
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
    core::Vec3 objectPos;           // the object's position: force fields and relative planes are around it
    int targets[4] = {-1, -1, -1, -1};  // transfer targets: indices into the system's emitters
    std::shared_ptr<const k3d::Curve> transferCurves[4];
    std::vector<TransferRecord> inbox;  // gen+0x56C: records waiting for this emitter's next step
    f32 scale = 1;                  // gen+0x94: the .par's global size, from the second step on
};

struct ParticleSystem {
    u32 objectKey = 0;
    u32 parKey = 0;
    core::Vec3 position;
    u32 globalColor = 0xFFFFFFFF;   // the .par's global colour (gen+0x98): multiplies the quads' colour
    f32 globalSize = 1;             // the .par's global size (gen+0x94)
    u8 zList = 3;                   // the .par's u8_ZList (visual instance +0x92): the transparent sort's first key
    u32 drawMask = 0x014E4231;      // the .par's u32_DrawMask, its visual instance's (vt+0x18 at 0x7EA4D0; 0x4DC540's default)
    bool stepped = false;
    f32 lastStep = 1.0f / 30.0f;    // its last step's dt: the quads' age one step back (NORMAL.w)
    std::vector<Emitter> emitters;  // in element order, which is also the update and draw order
};

// A run-time object's registered system as the renderer takes it (vfx/modifier.h,
// Renderer::setRuntimeParticles): the system and its object's sectors.
struct ParticleItem {
    const ParticleSystem* system = nullptr;
    k3d::SectorList sectors;
};

// One mesh particle this frame (FUN_004E6330): a copy of one of the emitter's meshes, drawn with
// the mesh's own materials, and the particle colour as the instance colour.
struct MeshParticle {
    const ParticleSystem* system = nullptr;  // its item: the render list draws a system's elements together
    const Emitter* emitter = nullptr;
    u32 mesh = 0;                   // index into the emitter's meshes
    core::Mat4 transform;           // position, tumbling rotation, per-axis size
    u32 color = 0xFFFFFFFF;         // bytes R, G, B, A
};

// A run of quads with one material, for the renderer.
struct ParticleBatch {
    const Emitter* emitter = nullptr;
    const ParticleSystem* system = nullptr;
    u32 mtaKey = 0;
    u32 firstVertex = 0, vertexCount = 0;  // 4 per quad
    core::Vec3 center;
};

// The .pam definitions with their phase curves baked (0x4E4A40), each loaded once by key (the
// resource manager's); null (logged once) for one that can't be read.
class EmitterDefs {
public:
    std::shared_ptr<const EmitterDef> get(u32 pamKey, k3d::Assets& assets);

private:
    std::unordered_map<u32, std::shared_ptr<const EmitterDef>> defs_;
};

// A system from its .par at `transform` (its object's world matrix): an emitter per element with a
// .pam, only those flagged 0x4 (emitting) with `emittingOnly` (the scene's self-starting systems);
// the transfer targets resolved (0x7E9940). [I] The emitters' random seeds come from `seedKey` and
// the element's index (the game's particles draw the engine's shared LCG, DAT_00D91CC0).
ParticleSystem systemMake(const ParticleSystemDef& def, u32 objectKey, u32 parKey, const core::Mat4& transform,
                          k3d::Assets& assets, EmitterDefs& defs, bool emittingOnly, u32 seedKey);
// Its emitters at a new object matrix (object × element), as the PAR modifier hands its object's
// matrix to each sub-system (0x7E9C00 flag 2 -> 0x849990). The element's 0x200 flag stores
// particles in emitter space; a .pam with 0x1040 moves its live particles at the next step.
void systemPlace(ParticleSystem& sys, const core::Mat4& transform);
// One step of every emitter in element order (the frame function 0x538480's work for each element:
// the spawn driver 0x4DF4A0, then the update 0x4E6FD0); after the first, the .par's global size
// reaches the quad emitters (0x4E6D60).
void systemStep(ParticleSystem& sys, f32 dt);
// The prewarm (mf32_SimTimeInit): steps of `step` up to each emitter's own time, in element order.
void systemPrewarm(ParticleSystem& sys, f32 step);
// The emitter's state is 5 (dead), what PAR_AreAllSubFXDead (0x7ED360) tests of each sub-system.
inline bool emitterDead(const Emitter& e) { return e.state == 5; }

// Quads for these systems' current state, facing the camera (0x491010 / 0x492830).
void quadsBuild(const std::vector<const ParticleSystem*>& systems, core::Vec3 camPos, core::Vec3 camRight,
                core::Vec3 camUp, core::Vec3 camForward, std::vector<ParticleVertex>& vertices,
                std::vector<ParticleBatch>& batches);
// The mesh particles (render type 2) of these systems (0x4E6330).
void meshesBuild(const std::vector<const ParticleSystem*>& systems, std::vector<MeshParticle>& out);

class ParticleWorld {
public:
    // The self-starting systems of the scene: particle objects without an .ai component that
    // have an element flagged 0x4 (emitting), as the game starts them when their world loads.
    ParticleWorld(const k3d::Scene& scene, k3d::Assets& assets);

    // Advances the simulation in fixed 1/30 s steps (the remainder carries over).
    void update(f32 dt);
    // The scene's self-starting emitters are object children too (PAR 0x7E9C00 -> 0x849990).
    void placeObjects(const std::vector<k3d::ObjectPlacement>& placements);
    bool hasAttachedObjects() const { return attached_; }
    static constexpr f32 kStep = 1.0f / 30.0f;

    // Quads for the current state, facing the camera.
    void build(core::Vec3 camPos, core::Vec3 camRight, core::Vec3 camUp, core::Vec3 camForward,
               std::vector<ParticleVertex>& vertices, std::vector<ParticleBatch>& batches) const;

    // The mesh particles (render type 2) for the current state.
    void buildMeshes(std::vector<MeshParticle>& out) const;

    const std::vector<ParticleSystem>& systems() const { return systems_; }
    size_t particleCount() const;
    size_t skippedScripted = 0, skippedNotEmitting = 0, failed = 0;

private:
    std::vector<const ParticleSystem*> list() const;

    std::vector<ParticleSystem> systems_;
    bool attached_ = false;
    f32 carry_ = 0;
};

}  // namespace vfx
