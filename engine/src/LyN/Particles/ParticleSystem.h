#pragma once

#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/Curve.h"
#include "K3D/ObjectVolume.h"
#include "K3D/Visibility.h"
#include "Particles/ParticleDefinitions.h"
#include "Particles/ParticleVolume.h"

// ParticleSystem (header): the particle runtime's data and its entry points, one file for what the game keeps in a
// particle modifier's sub-systems.
//   Particle, Emitter, ParticleSystem   one live particle, one generator ("mo_PARticuleElem"), one .par's emitters.
//   TransferRecord                      what a sending particle hands to another emitter of its system.
//   EmitterDefs                         the .pam definitions with their phase curves baked, loaded once by key.
//   ParticleWorld                       the scene's self-starting systems, stepped in fixed 1/30 s steps.
//   systemMake / systemPlace / systemStep / systemPrewarm   build, move, step and prewarm one system.
//   quadsBuild / meshesBuild            the camera-facing quads and the mesh particles of the current state
//                                       (ParticleGeometry.cpp); emitterStep (ParticleSimulation.h) is the step itself.
// Was: particles.h / particles.cpp (part 1 of 3: the old file's lines 1 to 357 are ParticleSystem.cpp; the simulation
// went to ParticleSimulation.cpp and the quad and mesh building to ParticleGeometry.cpp when the file was split).
// Docs: docs/formats/vfx.md.

namespace LyN::Particles {
struct Emitter;
struct ParticleSystem;
}  // namespace LyN::Particles

namespace LyN::K3D {
class Assets;
struct Scene;
struct ObjectPlacement;
}  // namespace LyN::K3D

// The particle runtime: emitters simulated on the CPU (the generator, "mo_PARticuleElem"),
// and camera-facing quads built from them each frame for the SplashRabbids sprite shading.
// The game runs one update per frame with the frame's dt (and its prewarm in 1/30 s steps);
// the engine runs fixed 1/30 s steps so screenshots are deterministic.
// Notes: docs/formats/vfx.md.
namespace LyN::Particles {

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
    Gear::Vec3 pos, vel, dir, acc;
    bool fresh = true;         // first update: 0x4E6FD0 skips emitter movement for a new particle
    Gear::Vec3 radial;          // +0x70: speed type 0xE's direction from the emitter
    Gear::Vec3 velStart;        // +0x120: initial velocity (speed boost curve)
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

    // Orientation 0x10 (random fixed axes): the quad's normal and up, two random unit vectors made at the spawn
    // (0x4E12A0: +0x58 and +0x64); the right is up x normal
    Gear::Vec3 fixedNormal;     // +0x58
    Gear::Vec3 fixedUp;         // +0x64
};

// A transfer (FUN_004DF320): the sending particle as it was, and the contact normal ((0, 0, 1) for
// death and continuous transfers). The receiver spawns one particle per record (InTransfert 2).
struct TransferRecord {
    Particle parent;
    Gear::Vec3 normal{0, 0, 1};
};

struct Emitter {
    // The generator's state (+0xA0). 2 and 3 are not traced.
    static constexpr int kStateIdle = 0;
    static constexpr int kStateRunning = 1;
    static constexpr int kStateEmissionOver = 4;
    static constexpr int kStateDead = 5;

    // A .pam has four transfer slots (EmitterDef::transferMode and the arrays beside it).
    static constexpr int kTransferSlotCount = 4;

    std::shared_ptr<const EmitterDef> def;
    ParticleElement element;
    Gear::Mat4 matrix;              // object x element: rows = axes (with scale), translation
    Gear::Mat4 steppedMatrix;       // emitter matrix at the previous particle update
    Gear::Vec3 axes[3];             // unit axes (the rotation part, +0x40)
    std::shared_ptr<const LyN::K3D::Curve> curves[kEmitterCurveCount];
    std::shared_ptr<const LyN::K3D::Curve> positionCurve;
    u32 materialKey = 0;            // the .mta of phase 0's sub-material
    int state = kStateIdle;         // +0xA0: 0 idle, 1 running, 4 emission over, 5 dead
    f32 age = 0;                    // +0x68
    f32 emitAge = 0;                // +0x6C
    f32 accumulator = 0;            // +0x538
    u32 spawned = 0;                // +0x70
    u32 capacity = 0;               // +0x540
    f32 invEmitterLife = 1;         // +0x558
    std::vector<Gear::Vec3> positionRing;  // +0x564: the first spawn positions of a .pam with a ring (+0x54), replayed
    u32 positionRingCursor = 0;  // +0x560
    bool positionRingFull = false;  // +0x55C: every place of the ring holds one
    f32 prewarmElapsed = 0;  // +0x74: the prewarm's clock, run up to the .pam's SimTimeInit
    std::vector<Particle> particles;
    Gear::Vec3 objectPos;  // the object's position: force fields and relative planes are around it
    int targets[kTransferSlotCount] = {-1, -1, -1, -1};  // transfer targets: indices into the system's emitters
    std::shared_ptr<const LyN::K3D::Curve> transferCurves[kTransferSlotCount];
    std::vector<TransferRecord> inbox;  // gen+0x56C: records waiting for this emitter's next step
    f32 scale = 1;  // gen+0x94: the .par's global size, from the second step on
};

struct ParticleSystem {
    // The .par's global colour when it is white: the quads' colour is not multiplied.
    static constexpr u32 kNoGlobalColor = 0xFFFFFFFF;

    // The .par's u8_ZList when nothing sets it (visual instance +0x92) and the visual instance's u32_DrawMask
    // default (vt+0x18 at 0x7EA4D0; 0x4DC540's default).
    static constexpr u8 kDefaultZList = 3;
    static constexpr u32 kDefaultDrawMask = 0x014E4231;

    // The fixed step of the engine's runs and of the prewarm (the game's own update uses the frame's dt).
    static constexpr f32 kStepSeconds = 1.0f / 30.0f;

    u32 objectKey = 0;
    u32 parKey = 0;
    Gear::Vec3 position;

    // The item's previous position (+0x178): the one before its last step that found it moved (0x538480), where it
    // is made (0x4DCB50, at the modifier's init) or a PAR_ResetOldMatrix (0x4DCAF0) put it. The emitters with
    // PARFlags 0x40000 take its difference from the position as the object's movement
    Gear::Vec3 previousPosition;

    // Its render item's matrix (+0x20: the object's, which the PAR modifier hands it when its object's matrix
    // changes, 0x7E9C00 flag 2 -> 0x4C2B90) and its volume object (+0x60, vt+0x10 / vt+0x24: the sort centre and
    // the sector cull, 0x4D10D0 and 0x47D820). The volume is the box of no size at the origin 0xB6EF90 makes until
    // the preparation hands it the item's box (0x538C70, Particles/ParticleVolume.h): then it is that box, in the
    // object's space. The mesh particles' items (below) keep the same two values (0x538C70 hands the box to each
    // mesh's volume together with the item's).
    Gear::Mat4 matrix = Gear::Mat4::identity();
    LyN::K3D::ObjectVolume volume = LyN::K3D::volumeObjectAsMade();
    u32 globalColor = kNoGlobalColor;  // the .par's global colour (gen+0x98): multiplies the quads' colour
    f32 globalSize = 1;  // the .par's global size (gen+0x94)
    u8 zList = kDefaultZList;  // the .par's u8_ZList (visual instance +0x92): the transparent sort's first key

    // the .par's u32_DrawMask, its visual instance's (vt+0x18 at 0x7EA4D0; 0x4DC540's default)
    u32 drawMask = kDefaultDrawMask;
    bool stepped = false;
    f32 lastStep = kStepSeconds;  // its last step's dt: the quads' age one step back (NORMAL.w)
    std::vector<Emitter> emitters;  // in element order, which is also the update and draw order
};

// The system's item centre as the sort reads it (0x4D10D0 -> the volume's vt+0x10, 0xB66800): the volume's centre
// through the item's matrix.
// (ZD_PARTICLE_OLD_ORDER=1, a debugging aid like ZD_NO_PARTICLE_VOLUMES: the system's position, as the sort took it
// before 2026-11-13; a render that differs with it unset and not with it set owes the difference to the item's centre.)
Gear::Vec3 itemCentre(const ParticleSystem& system);

// The sort centre of one of an emitter's mesh items (the render items 0x490470 makes per mesh of a mesh particle
// emitter, +0x530, children of the system's item, 0x4DCAA0 -> 0x4C2BD0: the lists add them after their parent,
// 0x4A93C0, each keyed by 0x4D10D0 of its own): the same volume through the item's matrix, which is the identity
// (0x490850 gives it the global DAT_00DB9260, made from the identity block at 0xDB9218 by 0xB89390) unless the
// emitter keeps its particles in its own space (flag 0x200 of its +0x524: 0x4E6330 gives it the emitter's matrix,
// +0x214, every frame). The box lies in the object's space, so a mesh item sorts by its object-space centre
// taken as a world point (docs/known-bugs.md).
Gear::Vec3 meshItemCentre(const ParticleSystem& system, const Emitter& emitter);

// A run-time object's registered system as the renderer takes it (Particles/ParticleModifier.h,
// Renderer::setRuntimeParticles): the system and its object's sectors.
struct ParticleItem {
    const ParticleSystem* system = nullptr;
    LyN::K3D::SectorList sectors;
};

// One mesh particle this frame (FUN_004E6330): a copy of one of the emitter's meshes, drawn with
// the mesh's own materials, and the particle colour as the instance colour.
struct MeshParticle {
    static constexpr u32 kOpaqueWhite = 0xFFFFFFFF;  // R, G, B, A all 0xFF: the instance colour of an untinted particle

    const ParticleSystem* system = nullptr;  // its item: the render list draws a system's elements together
    const Emitter* emitter = nullptr;
    u32 mesh = 0;  // index into the emitter's meshes
    Gear::Mat4 transform;  // position, tumbling rotation, per-axis size
    u32 color = kOpaqueWhite;  // bytes R, G, B, A
};

// A run of quads with one material, for the renderer.
struct ParticleBatch {
    const Emitter* emitter = nullptr;
    const ParticleSystem* system = nullptr;
    u32 mtaKey = 0;
    u32 firstVertex = 0, vertexCount = 0;  // 4 per quad

    // the system's position (the forward lights' pick); the sort and the cull take itemCentre / its volume
    Gear::Vec3 center;
};

// The .pam definitions with their phase curves baked (0x4E4A40), each loaded once by key (the
// resource manager's); null (logged once) for one that can't be read.
class EmitterDefs {
public:
    std::shared_ptr<const EmitterDef> get(u32 pamKey, LyN::K3D::Assets& assets);

private:
    std::unordered_map<u32, std::shared_ptr<const EmitterDef>> defs_;
};

// A system from its .par at `transform` (its object's world matrix): an emitter per element with a
// .pam, only those flagged 0x4 (emitting) with `emittingOnly` (the scene's self-starting systems);
// the transfer targets resolved (0x7E9940).
ParticleSystem systemMake(const ParticleSystemDef& def, u32 objectKey, u32 parKey, const Gear::Mat4& transform,
                          LyN::K3D::Assets& assets, EmitterDefs& defs, bool emittingOnly);

// Its emitters at a new object matrix (object × element), as the PAR modifier hands its object's
// matrix to each sub-system (0x7E9C00 flag 2 -> 0x849990). The element's 0x200 flag stores
// particles in emitter space; a .pam with 0x1040 moves its live particles at the next step.
void systemPlace(ParticleSystem& system, const Gear::Mat4& transform);

// One step of every emitter in element order (the frame function 0x538480's work for each element: its prewarm the
// first time (a step of a time above 0), the spawn driver 0x4DF4A0, then the update 0x4E6FD0); after the first, the
// .par's global size reaches the quad emitters (0x4E6D60).
void systemStep(ParticleSystem& system, f32 dt);

// The prewarm (mf32_SimTimeInit) of every emitter, one after the other in element order, as a first step of a time
// above 0 does it.
void systemPrewarm(ParticleSystem& system);

// The emitter's state is 5 (dead), what PAR_AreAllSubFXDead (0x7ED360) tests of each sub-system.
inline bool emitterDead(const Emitter& emitter) { return emitter.state == Emitter::kStateDead; }

// Quads for these systems' current state, facing the camera (0x491010 / 0x492830).
void quadsBuild(const std::vector<const ParticleSystem*>& systems, Gear::Vec3 cameraPosition, Gear::Vec3 cameraRight,
                Gear::Vec3 cameraUp, Gear::Vec3 cameraForward, std::vector<ParticleVertex>& vertices,
                std::vector<ParticleBatch>& batches);

// The mesh particles (render type 2) of these systems (0x4E6330).
void meshesBuild(const std::vector<const ParticleSystem*>& systems, std::vector<MeshParticle>& out);

class ParticleWorld {
public:
    // The self-starting systems of the scene: particle objects without an .ai component that
    // have an element flagged 0x4 (emitting), as the game starts them when their world loads.
    ParticleWorld(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets);

    // Advances the simulation in fixed 1/30 s steps (the remainder carries over).
    void update(f32 dt);

    // The scene's self-starting emitters are object children too (PAR 0x7E9C00 -> 0x849990).
    void placeObjects(const std::vector<LyN::K3D::ObjectPlacement>& placements);
    bool hasAttachedObjects() const { return attached_; }
    static constexpr f32 kStep = ParticleSystem::kStepSeconds;

    // The object pass's preparation of the scene's systems (0x63B9C0 -> 0x63D8B0 -> vt+0x3C, 0x7E9B60 -> 0x538C70),
    // before the frame's render: each system whose object is applied from load and whose .par applies hands its
    // item's box to its volume object, once its object passes the sector gate (0x602FE0: `active` is told the
    // object's sectors and control flag, as obj::GameObject::control has them), as the run-time objects' modifiers
    // do (vfx::Modifier::prepare). The systems placed with their box at the load have it already.
    using SectorGate = std::function<bool(const LyN::K3D::SectorList& sectors, u32 control)>;
    void prepare(const SectorGate& active);

    // Quads for the current state, facing the camera.
    void build(Gear::Vec3 cameraPosition, Gear::Vec3 cameraRight, Gear::Vec3 cameraUp, Gear::Vec3 cameraForward,
               std::vector<ParticleVertex>& vertices, std::vector<ParticleBatch>& batches) const;

    // The mesh particles (render type 2) for the current state.
    void buildMeshes(std::vector<MeshParticle>& out) const;

    const std::vector<ParticleSystem>& systems() const { return systems_; }
    size_t particleCount() const;
    size_t skippedScripted = 0, skippedNotEmitting = 0, failed = 0;

private:
    std::vector<const ParticleSystem*> list() const;

    std::vector<ParticleSystem> systems_;

    // What the preparation needs of each system's object (parallel to systems_)
    struct Prepared {
        LyN::K3D::SectorList sectors;  // the object's sectors, as it was placed
        bool applied = false;  // the object is applied from load
        bool activeAlways = false;  // control flag 0x20000: active whatever its sectors
        std::shared_ptr<const ParticleVolumeData> data;  // the item's box; null for a .par that can't be read
        bool prepared = false;  // the item's box is in the volume object
    };

    std::vector<Prepared> prepared_;
    bool attached_ = false;
    f32 carry_ = 0;
};

}  // namespace LyN::Particles
