// ParticleSimulation: the particle simulation of one emitter, step by step. Holds the generator's frame step
// (emitterStep: the spawn driver, then the update of every live particle), the spawn of new particles (shape,
// velocity by speed type, rotation, acceleration), the transfers between emitters (send: queue a record of a
// particle in another emitter's inbox), the contact response (contact) and the per-particle update (updateParticle:
// transfers, motion, offsets, rotation, appearance, UV, constraint fields).
//
// Was: particles.cpp, its second of three parts (the old file's lines 358 to 1056; the helpers rnd, lerpColor,
// transformVector, bitsOf, nonZero and kTwoPi moved in from its first part). The file was split in wave 5 into
// ParticleSystem.cpp (systems and quads), ParticleSimulation.cpp (this file) and ParticleGeometry.cpp (the quad
// geometry).
//
// Specified by docs/formats/vfx.md.

#include "Particles/ParticleSimulation.h"

#include <algorithm>
#include <cstdlib>
#include <bit>
#include <cmath>

#include "Camera/View.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "Math/Matrices.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::Particles {
namespace {

constexpr f32 kTwoPi = 6.2831855f;
constexpr f32 kPi = kTwoPi * 0.5f;            // the hemisphere's longitude range
constexpr f32 kQuarterTurn = kTwoPi * 0.25f;  // the sphere's latitude is drawn in -kQuarterTurn .. kQuarterTurn

// The engine's LCG (0x4E60A0): seed = (seed * kRandomMultiplier + kRandomIncrement) & kRandomMask, value
// (seed >> 8) ^ seed, scaled to [0, 1].
constexpr u32 kRandomMultiplier = 0xF25;
constexpr u32 kRandomIncrement = 0x7385;
constexpr u32 kRandomMask = 0x1FFFF;         // the 17 bits of the state and of the value
constexpr f32 kRandomScale = 7.629453e-06f;  // 1 / 0x1FFFF
constexpr f32 kRandomRange = 131071.0f;      // 0x1FFFF as a float: the mesh pick scales the value back by it
constexpr int kRandomValueShift = 8;

// A colour is 4 bytes (R, G, B, A, the alpha in the top byte).
constexpr int kBitsPerByte = 8;
constexpr int kColorChannels = 4;
constexpr u32 kByteMask = 0xFF;
constexpr int kMaxChannel = 255;
constexpr f32 kMaxChannelFloat = 255.0f;
constexpr int kAlphaShift = 24;
constexpr u32 kAlphaMask = 0xFF000000;
constexpr u32 kRgbMask = 0xFFFFFF;

// The palette of a particle: 8 colours between ColorMin and ColorMax; the phase's colour curves pick between two.
constexpr int kPaletteSize = 8;
constexpr int kPaletteLast = 7;
constexpr f32 kPaletteLastFloat = 7.0f;

// Counts of the emitter's tables.
constexpr int kAxisCount = 3;            // x, y, z: the emitter's axes, the box's axes, the size slots
constexpr f32 kAxisCountFloat = 3.0f;
constexpr int kTransferSlotCount = 4;    // the sub-emitter slots (EmitterDef::transferMode...)
constexpr int kConstraintSlotCount = 8;  // EmitterDef::constraints
constexpr int kMatrixSize = 16;          // the 4x4 matrix's elements
constexpr int kMatrixTranslation = 12;   // its translation row

// Small numbers of the exe's routines.
constexpr f32 kMatrixMoveThreshold = 1e-6f;     // 0xB64930: two emitter matrices differ above this
constexpr f32 kMinLifetime = 1e-4f;             // a particle lives at least this long (seconds)
constexpr f32 kEulerPoleThreshold =
    1.0f - 0.001f;  // 0xB62440: the third element's size within which the angles are plain
constexpr f32 kInheritMinStep = 0.001f;        // 0x4E4B10: the velocity of PARFlags 0x40000 needs a step above this
constexpr f32 kMinFalloffRadius = 0.01f;        // [I] below this radius a constraint has no falloff
constexpr f32 kKeepSpeedMinSpeed = 0.001f;      // [I] the vortex keeps the speed only above this
constexpr f32 kUvAnimRateScale = 0.016666668f;  // 1 / 60: the UV animation rate to a rate per second

// Emitter states (Emitter::state, +0xA0): 0 idle, 1 running, 4 emission over, 5 dead.
constexpr int kStateIdle = 0;
constexpr int kStateRunning = 1;
constexpr int kStateEmissionOver = 4;
constexpr int kStateDead = 5;

// EmitterDef::emissionMode (+0x1BC): 0 bursts, 1 continuous.
constexpr int kEmissionBursts = 0;

// EmitterDef::inTransfer (+0x68): 2 spawns one particle per record.
constexpr u32 kInTransferPerRecord = 2;

// EmitterDef::renderType (+0x5C): 0 quads, 2 meshes (1 and 3 are drawn as quads of other kinds).
constexpr int kRenderTypeMesh = 2;
constexpr int kRenderTypeFirstSized = 1;  // [I] 1..3: the constraint planes use the x size for the z reach
constexpr int kRenderTypeLastSized = 3;   // [I] 2 and 3: size z is drawn at random as well

// EmitterDef::shape (FUN_00548600): 0 point, 1 box, 2 disc, 3 sphere, 4 hemisphere, 5 cylinder, 6 mesh.
constexpr int kShapeBox = 1;
constexpr int kShapeDisc = 2;
constexpr int kShapeSphere = 3;
constexpr int kShapeHemisphere = 4;
constexpr int kShapeCylinder = 5;
constexpr int kShapeModeDiscXY = 3;  // a disc's shapeMode: 1 YZ plane, 2 XZ, 3 XY

// EmitterDef::speedType (+0x58), FUN_004E4B10: 0..5 along an emitter axis (x, y, z, -x, -y, -z), 6 random
// direction, 7 radial out, 8 mesh normals, 9 and 10 from a record, 0xB and 0xC cones about the record, 0xD radial
// in, 0xE physical, 0xF towards the camera of the nearest view.
constexpr int kSpeedAlongX = 0;
constexpr int kSpeedAlongY = 1;
constexpr int kSpeedAlongZ = 2;
constexpr int kSpeedAlongMinusX = 3;
constexpr int kSpeedAlongMinusY = 4;
constexpr int kSpeedAlongMinusZ = 5;
constexpr int kSpeedRandom = 6;
constexpr int kSpeedRadialOut = 7;
constexpr int kSpeedRecordNormal = 9;
constexpr int kSpeedRecordVelocity = 10;
constexpr int kSpeedRadialIn = 0xD;
constexpr int kSpeedPhysical = 0xE;
constexpr int kSpeedTowardsCamera = 0xF;

// EmitterDef::orientation (+0x60) 0x10: random fixed axes, two random unit vectors drawn at the spawn (0x4E12A0).
constexpr int kOrientationRandomAxes = 0x10;

// EmitterDef::contactMode (+0x64).
constexpr int kContactKill = 2;
constexpr int kContactKillWhenStill = 3;
constexpr int kContactStick = 4;
constexpr int kContactStickThenKill = 5;

// PhaseDef::flags: 0x20 the phase dies on contact; 0x40 the time runs over TimeMax; bits 8 to 15 turn the
// constraint slots 0 to 7 off for the phase.
constexpr int kPhaseDiesOnContact = 0x20;
constexpr int kPhaseTimeOverMax = 0x40;
constexpr u32 kPhaseConstraintOffFirst = 0x100u;

// ParFlags: bits 24 to 31 turn the constraint slots 0 to 7 on.
constexpr u32 kConstraintOnFirst = 0x1000000u;

// PhaseDef::uvMode: 0 the whole texture, 1 an animated tile range, 2 a random tile.
constexpr int kUvTileRange = 1;
constexpr int kUvRandomTile = 2;

// PhaseDef::uvFlags: 1 and 2 mirror U and V at random, 4 and 8 mirror them always.
constexpr int kUvRandomMirrorU = 1;
constexpr int kUvRandomMirrorV = 2;
constexpr int kUvAlwaysMirrorU = 4;
constexpr int kUvAlwaysMirrorV = 8;

// Constraint::type (the slot's field kind), FUN_004E0500: 1..6 planes x>=, x<=, y>=, y<=, z>= (floor), z<=
// (ceiling); 7 drag; 8 external fields and colliders; 9 point attractor; 10 flocking; 11 vortex about an axis; 12
// nothing; 13 random contact.
constexpr u32 kConstraintXMin = 1;
constexpr u32 kConstraintXMax = 2;
constexpr u32 kConstraintYMin = 3;
constexpr u32 kConstraintYMax = 4;
constexpr u32 kConstraintFloor = 5;
constexpr u32 kConstraintCeiling = 6;
constexpr u32 kConstraintDrag = 7;
constexpr u32 kConstraintPointAttractor = 9;
constexpr u32 kConstraintVortex = 11;

// Constraint::params, by kind (the indices not named stay vector components x, y, z at the given start).
//   plane:     0 position, 1 bounce (the speed kept, reversed), 2 flags (bit 0: relative to the object's height)
//   drag:      0..2 the drag per axis, 3 flag for the angular speed, 4 the angular drag
//   attractor: 0..2 centre, 3 radius, 4 strength, 5 flags (bit 0: keep the speed)
//   vortex:    0..2 centre, 3..5 axis, 6 radius about the axis, 7 pull, 8 swirl, 9 push, 10 outer radius,
//              11 flags (bit 0: keep the speed)
constexpr int kPlanePosition = 0;
constexpr int kPlaneBounce = 1;
constexpr int kPlaneFlags = 2;
constexpr int kDragAngularFlag = 3;
constexpr int kDragAngular = 4;
constexpr int kAttractorRadius = 3;
constexpr int kAttractorStrength = 4;
constexpr int kAttractorFlags = 5;
constexpr int kVortexAxis = 3;
constexpr int kVortexAxisRadius = 6;
constexpr int kVortexPull = 7;
constexpr int kVortexSwirl = 8;
constexpr int kVortexPush = 9;
constexpr int kVortexOuterRadius = 10;
constexpr int kVortexFlags = 11;

bool nonZero(Gear::Vec3 vector) { return vector.x != 0 || vector.y != 0 || vector.z != 0; }

Gear::Vec3 transformVector(const Gear::Mat4& matrix, Gear::Vec3 vector) {
    const Gear::Vec3 origin = matrix.transformPoint({});
    return matrix.transformPoint(vector) - origin;
}

// Flags stored in float slots are tested as raw bits (test byte ptr [slot], 1): 1.0f reads as off,
// the integer 1 (a denormal) as on.
u32 bitsOf(f32 value) { return std::bit_cast<u32>(value); }

// FUN_00b60620: a colour lerp, per byte.
u32 lerpColor(u32 from, u32 to, f32 t) {
    u32 out = 0;
    for (int k = 0; k < kColorChannels; k++) {
        const f32 channelFrom = f32((from >> (kBitsPerByte * k)) & kByteMask);
        const f32 channelTo = f32((to >> (kBitsPerByte * k)) & kByteMask);

        out |= u32(std::clamp(int((channelTo - channelFrom) * t + channelFrom), 0, kMaxChannel)) << (kBitsPerByte * k);
    }

    return out;
}

// FUN_00B62440 on the emitter's rotation block (+0x254: the unit axes as rows): the angles about x, y and z that a
// mesh particle starts with besides its own. Within 0.999 of the pole (the matrix's third element, the x axis's z) x is
// the atan2 of the y axis's z and the z axis's z, y the arcsine's negative and z the atan2 of the x axis's y and x;
// beyond it x is the atan2 of the z axis's negated y and the y axis's y, y a quarter turn by the element's sign and z 0.
Gear::Vec3 emitterEulerAngles(Gear::Vec3 axisX, Gear::Vec3 axisY, Gear::Vec3 axisZ) {
    // (the exe's atan2 takes and gives doubles, its asin is the float one)
    if (std::fabs(axisX.z) <= kEulerPoleThreshold) {
        return {f32(std::atan2(double(axisY.z), double(axisZ.z))), -std::asin(axisX.z),
                f32(std::atan2(double(axisX.y), double(axisX.x)))};
    }

    return {f32(std::atan2(double(-axisZ.y), double(axisY.y))), axisX.z * kQuarterTurn, 0.0f};
}

void spawn(const ParticleSystem& sys, Emitter& emitter, u32 count, f32 dt, const TransferRecord* record = nullptr);
bool updateParticle(ParticleSystem& sys, Emitter& emitter, Particle& particle, f32 dt, const Gear::Mat4* movement);
void contact(ParticleSystem& sys, Emitter& emitter, Particle& particle, int slot, Gear::Vec3 normal, f32 dt);
void send(ParticleSystem& sys, Emitter& emitter, int transferSlot, Particle& particle, Gear::Vec3 normal, f32 dt);

// The engine's LCG (0x4E60A0): seed = (seed * 0xF25 + 0x7385) & 0x1FFFF, value (seed >> 8) ^ seed.
f32 rnd(Emitter& emitter) {
    emitter.seed = (emitter.seed * kRandomMultiplier + kRandomIncrement) & kRandomMask;
    return f32(((emitter.seed >> kRandomValueShift) ^ emitter.seed) & kRandomMask) * kRandomScale;
}

f32 rnd(Emitter& emitter, f32 a, f32 b) { return a + (b - a) * rnd(emitter); }

}  // namespace

// One step of the frame function (0x538480): the spawn driver (0x4DF4A0 -> 0x4E12A0), then the
// particle update (0x4E6FD0). Emitters step in element order, so a record sent to a later element
// is spawned in the same step, to an earlier one in the next.
void emitterStep(ParticleSystem& sys, Emitter& emitter, f32 dt) {
    const EmitterDef& def = *emitter.def;

    // 0x4E6FD0: PAM 0x1000 follows translation; with 0x40 it follows rotation too.
    // Newly spawned particles are already at the current emitter position.
    // 0x4E6FD0 -> 0xB64930 compares the old and new emitter matrices at 1e-6.
    bool moved = false;
    for (int i = 0; i < kMatrixSize; i++) {
        moved |= std::fabs(emitter.matrix.m[i] - emitter.steppedMatrix.m[i]) > kMatrixMoveThreshold;
    }

    Gear::Mat4 delta;
    const bool follow = moved && (def.parFlags & ParFlags::kFollowTranslation);
    if (follow) {
        if (def.parFlags & ParFlags::kLocalSpace) {
            delta = LyN::Math::mul(LyN::Math::invertAffine(emitter.steppedMatrix), emitter.matrix);
        } else {
            // 0x4E6FD0, !0x40 && 0x1000: add generator +0x498..+0x4A0 to position
            // after motion. The Molotov's Fire1.pam uses precisely this branch.
            delta = Gear::Mat4::identity();
            for (int axis = 0; axis < kAxisCount; ++axis) {
                delta.m[kMatrixTranslation + axis] =
                    emitter.matrix.m[kMatrixTranslation + axis] - emitter.steppedMatrix.m[kMatrixTranslation + axis];
            }
        }
    }

    emitter.steppedMatrix = emitter.matrix;

    // The spawn driver takes every queued record. With ParFlags::kTransferOnly the emitter never
    // emits on its own; InTransfert 2 (all shipped receivers) spawns one particle per record, the
    // oldest first. Records sent to other emitters are dropped.
    std::vector<TransferRecord> records;
    records.swap(emitter.inbox);
    if (!(emitter.element.flags & ElementFlags::kEmitting)) {
        // Not emitting (0x4DF4A0's first branch): asked to stop (element flag 8: the PAR modifier's
        // MDF_Seti 0x3D, PAR_SubFX_Seti's 0x3D), its emission is over (state 4, unless past it),
        // and dead once it has no particle left (state 5); otherwise it waits. The scene's
        // self-starting elements all emit.
        if (emitter.element.flags & ElementFlags::kStopRequested) {
            if (emitter.state <= kStateEmissionOver - 1) {
                emitter.state = kStateEmissionOver;
            }

            if (emitter.particles.empty()) {
                emitter.state = kStateDead;
            }
        }
    } else if (def.parFlags & ParFlags::kTransferOnly) {
        if (def.inTransfer == kInTransferPerRecord) {
            for (const TransferRecord& record : records) {
                if (emitter.particles.size() >= emitter.capacity) {
                    break;
                }

                // 0x4E12A0 with the record: an emitter whose emission is over spawns nothing (and
                // is dead without particles)
                if (emitter.state >= kStateEmissionOver) {
                    if (emitter.particles.empty()) {
                        emitter.state = kStateDead;
                    }

                    break;
                }

                emitter.age = record.parent.transferTime;  // gen+0x68 = the record's +0x108
                emitter.state = kStateRunning;
                spawn(sys, emitter, 1, dt, &record);
            }
        }  // InTransfert 0 and 1 (adopting the parent) aren't in the shipped data
    } else if (emitter.state >= kStateEmissionOver) {
        // 0x4E12A0's start: the emission over, the emitter is dead (state 5) at the first step that
        // finds it without particles, before the update
        if (emitter.particles.empty()) {
            emitter.state = kStateDead;
        }
    } else {
        emitter.age += dt;
        const f32 delay = def.delay * emitter.element.delayFactor;

        if (emitter.age >= delay) {
            // FUN_004DF7C0: the rate (the rate-vs-speed curve at the emitter's speed, 0 here)
            f32 rate = def.nbPerSec * emitter.element.freqFactor;
            if (emitter.curves[kCurveRateVsSpeed]) {
                rate *= emitter.curves[kCurveRateVsSpeed]->evaluate(0);
            }

            u32 spawnCount = 0;
            if (rate >= 0) {
                // FUN_004DF860
                if (def.emissionMode == kEmissionBursts) {
                    emitter.accumulator += dt;
                    if (def.burstCount == 0 || emitter.spawned < u32(def.perBurst) * def.burstCount) {
                        if (emitter.accumulator >= def.burstInterval) {
                            emitter.accumulator -= def.burstInterval;
                            spawnCount = def.perBurst;
                        } else if (emitter.state == kStateIdle) {
                            spawnCount = def.perBurst;
                        }
                    } else {
                        emitter.state = kStateEmissionOver;
                    }
                } else {
                    const f32 life = def.emitterLifeTime * emitter.element.lifeTimeFactor;
                    emitter.invEmitterLife = life != 0 ? 1.0f / life : 1.0f;
                    if (life == 0 || emitter.age - delay < life) {
                        if (std::fabs(rate) > 1e-7f) {
                            emitter.emitAge += dt;
                            if (const auto& rateCurve = emitter.curves[kCurveRate]) {
                                const f32 wrap = rateCurve->maxX;
                                rate *=
                                    rateCurve->evaluate(wrap > 0 ? std::fmod(emitter.emitAge, wrap) : emitter.emitAge);
                            }

                            const f32 particlesDue = dt * rate + emitter.accumulator;
                            spawnCount = u32(std::max(particlesDue, 0.0f));
                            emitter.accumulator = particlesDue - f32(spawnCount);
                        }
                    } else {
                        emitter.state = kStateEmissionOver;
                    }
                }

                const u32 live = u32(emitter.particles.size());
                spawnCount = std::min(spawnCount, emitter.capacity > live ? emitter.capacity - live : 0u);
                if (spawnCount > 0) {
                    emitter.state = kStateRunning;
                    spawn(sys, emitter, spawnCount, dt);
                }
            }
        }
    }

    // 0x4E6FD0: the update of every particle, in order; the ones that die are removed.
    for (size_t i = 0; i < emitter.particles.size();) {
        if (updateParticle(sys, emitter, emitter.particles[i], dt, follow ? &delta : nullptr)) {
            i++;
        } else {
            emitter.particles.erase(emitter.particles.begin() + ptrdiff_t(i));
        }
    }
}

namespace {

// FUN_004E12A0: n new particles; with a record, one particle from a parent's transfer.
void spawn(const ParticleSystem& sys, Emitter& emitter, u32 count, f32 dt, const TransferRecord* record) {
    const EmitterDef& def = *emitter.def;
    const PhaseDef& phase = def.phases[0];
    const f32 emitterTime = emitter.invEmitterLife * emitter.age;

    auto emitterCurve = [&](int curveSlot, f32 fallback) {
        return emitter.curves[curveSlot] ? emitter.curves[curveSlot]->evaluate(emitterTime) : fallback;
    };

    // ParFlags::kAtParent: the emitter's position (gen+0x294) is the parent's for this spawn
    Gear::Mat4 matrix = emitter.matrix;
    if (record && (def.parFlags & ParFlags::kAtParent)) {
        matrix.m[kMatrixTranslation] = record->parent.pos.x;
        matrix.m[kMatrixTranslation + 1] = record->parent.pos.y;
        matrix.m[kMatrixTranslation + 2] = record->parent.pos.z;
    }

    const Gear::Vec3 emitterPos{matrix.m[kMatrixTranslation], matrix.m[kMatrixTranslation + 1],
                                matrix.m[kMatrixTranslation + 2]};
    const Gear::Vec3 axisX = emitter.axes[0];
    const Gear::Vec3 axisY = emitter.axes[1];
    const Gear::Vec3 axisZ = emitter.axes[2];

    for (u32 k = 0; k < count; k++) {
        Particle particle;
        emitter.spawned++;

        // FUN_004E60A0: lifetime and palette
        f32 life = rnd(emitter, phase.timeMin, phase.timeMax);
        if (phase.curves[kPhaseLifetime].valid) {
            const f32 lifeFraction = phase.curves[kPhaseLifetime].eval(rnd(emitter));
            life = lifeFraction * (phase.timeMax - phase.timeMin) + phase.timeMin;
        }

        life = std::max(life, kMinLifetime);
        particle.remaining = life;
        particle.invLife = 1.0f / life;
        for (int j = 0; j < kPaletteSize; j++) {
            particle.palette[j] = (def.parFlags & ParFlags::kRandomColor)
                                      ? lerpColor(phase.colorMin[j], phase.colorMax[j], rnd(emitter))
                                      : phase.colorMin[j];
        }

        // FUN_004E5B30: the start state
        u32 color = (def.parFlags & ParFlags::kRandomColor)
                        ? lerpColor(phase.colorMin[0], phase.colorMax[0], rnd(emitter))
                        : phase.colorMin[0];

        if (emitter.curves[kCurveAlpha]) {
            const f32 alpha =
                std::clamp(f32(color >> kAlphaShift) * emitterCurve(kCurveAlpha, 1), 0.0f, kMaxChannelFloat);
            color = (color & kRgbMask) | (u32(alpha) << kAlphaShift);
        }

        particle.startColor = color;
        particle.startSize[0] = rnd(emitter, phase.sizeMin[0], phase.sizeMax[0]);
        if (def.parFlags & ParFlags::kSquare) {
            particle.startSize[1] = particle.startSize[0];
        } else {
            particle.startSize[1] = rnd(emitter, phase.sizeMin[1], phase.sizeMax[1]);
            if (def.renderType == kRenderTypeMesh || def.renderType == kRenderTypeLastSized) {
                particle.startSize[2] = rnd(emitter, phase.sizeMin[2], phase.sizeMax[2]);
            }
        }

        particle.startSize[0] *= emitterCurve(kCurveSizeX, 1);
        particle.startSize[1] *= emitterCurve(kCurveSizeY, 1);

        // The texture tile at spawn: the whole texture, the range's first tile or a random one, mirrored by the
        // phase's flags.
        f32 uv[4] = {0, 0, 1, 1};  // u0, v0, u1, v1 (v counts up from the bottom)
        const f32 columns = f32(std::max<u16>(phase.uvDivX, 1));
        const f32 rows = f32(std::max<u16>(phase.uvDivY, 1));

        if (phase.uvMode == kUvTileRange || phase.uvMode == kUvRandomTile) {
            f32 column = phase.uvFirstX;
            f32 row = phase.uvFirstY;
            if (phase.uvMode == kUvRandomTile) {
                const u32 tile = std::min(u32(rnd(emitter) * columns * rows), u32(columns * rows) - 1);
                column = f32(tile % u32(columns));
                row = f32(tile / u32(columns));
            }

            uv[0] = column / columns;
            uv[2] = uv[0] + 1.0f / columns;
            uv[3] = 1.0f - row / rows;
            uv[1] = 1.0f - (row + 1.0f) / rows;
        }

        if (((phase.uvFlags & kUvRandomMirrorU) && rnd(emitter) < 0.5f) || (phase.uvFlags & kUvAlwaysMirrorU)) {
            std::swap(uv[0], uv[2]);
        }

        if (((phase.uvFlags & kUvRandomMirrorV) && rnd(emitter) < 0.5f) || (phase.uvFlags & kUvAlwaysMirrorV)) {
            std::swap(uv[1], uv[3]);
        }

        std::copy(uv, uv + 4, particle.uv);
        std::copy(particle.startSize, particle.startSize + kAxisCount, particle.size);
        particle.color = particle.startColor;

        // The position on the shape (emitter space), then into the world.
        const f32* shapeCenter = def.shapeCenter;
        Gear::Vec3 local{shapeCenter[0], shapeCenter[1], shapeCenter[2]};
        const bool surface = (def.parFlags & ParFlags::kSurface) != 0;
        auto shapeRadius = [&]() { return surface ? def.radius : rnd(emitter, def.radiusMin, def.radius); };

        switch (def.shape) {
            case kShapeBox: {  // box: volume (mode 0) or the plane through the centre (modes 1..3)
                const f32 low[3] = {shapeCenter[0] + def.boxMin[0], shapeCenter[1] + def.boxMin[1],
                                    shapeCenter[2] + def.boxMin[2]};
                const f32 high[3] = {shapeCenter[0] + def.boxMax[0], shapeCenter[1] + def.boxMax[1],
                                     shapeCenter[2] + def.boxMax[2]};
                f32 point[3];

                for (int axis = 0; axis < kAxisCount; axis++) {
                    point[axis] = rnd(emitter, low[axis], high[axis]);
                }

                if (def.shapeMode == 0) {
                    if (surface) {  // on a face
                        const int axis = std::min(int(rnd(emitter) * kAxisCountFloat), 2);
                        point[axis] = rnd(emitter) < 0.5f ? low[axis] : high[axis];
                    } else if (def.radiusMin > 0) {  // the shell outside the box scaled by RadiusMin
                        const int axis = std::min(int(rnd(emitter) * kAxisCountFloat), 2);
                        const bool top = rnd(emitter) < 0.5f;
                        const f32 inner =
                            shapeCenter[axis] + (top ? def.boxMax[axis] : def.boxMin[axis]) * def.radiusMin;

                        point[axis] = rnd(emitter, inner, top ? high[axis] : low[axis]);
                    }
                } else {
                    const int fixedAxis = def.shapeMode - 1;  // mode 1: x = centre, 2: y, 3: z
                    point[fixedAxis] = shapeCenter[fixedAxis];
                    if (surface) {  // on an edge
                        const int axis = (fixedAxis + 1 + (rnd(emitter) < 0.5f ? 0 : 1)) % kAxisCount;
                        point[axis] = rnd(emitter) < 0.5f ? low[axis] : high[axis];
                    }
                }

                local = {point[0], point[1], point[2]};
                break;
            }
            case kShapeDisc: {  // disc in the YZ (mode 1), XZ (2) or XY (3) plane
                const f32 theta = rnd(emitter) * kTwoPi;
                const f32 radius = shapeRadius();
                const Gear::Vec3 inPlaneU = def.shapeMode == 1 ? Gear::Vec3{0, 1, 0} : Gear::Vec3{1, 0, 0};
                const Gear::Vec3 inPlaneV =
                    def.shapeMode == kShapeModeDiscXY ? Gear::Vec3{0, 1, 0} : Gear::Vec3{0, 0, 1};

                local = local + inPlaneU * (radius * std::cos(theta)) + inPlaneV * (radius * std::sin(theta));
                break;
            }
            case kShapeSphere:
            case kShapeHemisphere: {  // sphere; hemisphere (z >= 0)
                const bool hemisphere = def.shape == kShapeHemisphere;
                const f32 azimuth = rnd(emitter) * (hemisphere ? kPi : kTwoPi);
                const f32 elevation = rnd(emitter, -kQuarterTurn, kQuarterTurn);
                const f32 radius = shapeRadius();
                const f32 cosAzimuth = std::cos(azimuth);
                const f32 sinAzimuth = std::sin(azimuth);
                const f32 cosElevation = std::cos(elevation);
                const f32 sinElevation = std::sin(elevation);

                local = hemisphere ? local + Gear::Vec3{radius * cosAzimuth * cosElevation, radius * sinElevation,
                                                        radius * sinAzimuth * cosElevation}
                                   : local + Gear::Vec3{radius * cosAzimuth * cosElevation,
                                                        radius * sinAzimuth * cosElevation, radius * sinElevation};

                break;
            }
            case kShapeCylinder: {  // cylinder about z, height centred
                const f32 theta = rnd(emitter) * kTwoPi;
                const f32 radius = shapeRadius();

                local = local + Gear::Vec3{radius * std::cos(theta), radius * std::sin(theta),
                                           rnd(emitter, -0.5f * def.height, 0.5f * def.height)};
                break;
            }
            default:  // point; mesh points (shape 6) aren't loaded: the centre
                break;
        }

        if (emitter.positionCurve) {
            local = local * emitter.positionCurve->evaluate(emitterTime);
        }

        particle.pos = matrix.transformPoint(local);

        // 0x4E12A0 (at 0x4E280D): PARFlags 0x40000 puts the particle back along the item's movement since its last
        // step (the previous position less the current), scaled by OBJTFactor; [I] the item's +0x80 is its position
        // (docs/deviations.md T371)
        if (def.parFlags & ParFlags::kInheritVelocity) {
            particle.pos = particle.pos + (sys.previousPosition - sys.position) * def.objtFactor;
        }

        // 0x4E12A0: orientation 0x10, two random unit vectors, the normal (+0x58) and the up (+0x64), each from three
        // draws (x from the third, z from the first)
        if (def.orientation == kOrientationRandomAxes) {
            const f32 firstUp = rnd(emitter);
            const f32 secondUp = rnd(emitter);
            const f32 thirdUp = rnd(emitter);
            particle.fixedUp = normalizeOrZero({thirdUp * 2.0f - 1.0f, secondUp * 2.0f - 1.0f, firstUp * 2.0f - 1.0f});

            const f32 firstNormal = rnd(emitter);
            const f32 secondNormal = rnd(emitter);
            const f32 thirdNormal = rnd(emitter);
            particle.fixedNormal =
                normalizeOrZero({thirdNormal * 2.0f - 1.0f, secondNormal * 2.0f - 1.0f, firstNormal * 2.0f - 1.0f});
        }

        // FUN_004E4B10: the velocity by speed type
        const Gear::Vec3 speedCentre = def.shape <= kShapeHemisphere
                                           ? matrix.transformPoint({shapeCenter[0], shapeCenter[1], shapeCenter[2]})
                                           : emitterPos;
        const f32 speed = rnd(emitter, def.speedMin, def.speedMax);

        switch (def.speedType) {
            case kSpeedAlongX:
            case kSpeedAlongY:
            case kSpeedAlongZ:
            case kSpeedAlongMinusX:
            case kSpeedAlongMinusY:
            case kSpeedAlongMinusZ:
            case kSpeedTowardsCamera: {
                // FUN_004E6DC0: the main axis and the two across it (for 0xF, 0x4E4B10's own case: the direction to
                // the nearest view's eye from the particle (0x478020 at the emitter's position), a horizontal axis
                // across it (the direction x up, the z of the result zeroed in the cross) and the cross of the two)
                Gear::Vec3 main;
                Gear::Vec3 across1;
                Gear::Vec3 across2;

                switch (def.speedType) {
                    case kSpeedAlongX:
                        main = axisX;
                        across1 = axisY;
                        across2 = axisZ;
                        break;
                    case kSpeedAlongY:
                        main = axisY;
                        across1 = axisX;
                        across2 = axisZ;
                        break;
                    case kSpeedAlongZ:
                        main = axisZ;
                        across1 = axisX;
                        across2 = axisY;
                        break;
                    case kSpeedAlongMinusX:
                        main = axisX * -1.0f;
                        across1 = axisY;
                        across2 = axisZ * -1.0f;
                        break;
                    case kSpeedAlongMinusY:
                        main = axisY * -1.0f;
                        across1 = axisX;
                        across2 = axisZ * -1.0f;
                        break;
                    case kSpeedTowardsCamera:
                        main = normalizeOrZero(LyN::Camera::nearestViewPosition(emitterPos) - particle.pos);
                        across1 = normalizeOrZero({main.y, -main.x, 0});
                        across2 = Gear::cross(across1, main);
                        break;
                    default:
                        main = axisZ * -1.0f;
                        across1 = axisX;
                        across2 = axisY * -1.0f;
                        break;
                }

                const bool hasDirectionX = emitter.curves[kCurveSpawnDirX] != nullptr;
                const bool hasDirectionY = emitter.curves[kCurveSpawnDirY] != nullptr;
                if (hasDirectionX) {
                    main.x += emitterCurve(kCurveSpawnDirX, 0);
                }

                if (hasDirectionY) {
                    main.y += emitterCurve(kCurveSpawnDirY, 0);
                    main.z += emitterCurve(kCurveSpawnDirY, 0);  // +0x21C read again for z
                }

                if (hasDirectionX || hasDirectionY) {
                    main = normalizeOrZero(main);
                }

                const f32 cone = emitterCurve(kCurveCone, 1);
                if (def.speedAngle1 == 0 && def.speedAngle2 == 0) {
                    particle.vel = main * speed;
                } else {
                    const f32 angle1 = rnd(emitter, -def.speedAngle1, def.speedAngle1) * cone;
                    const f32 angle2 = rnd(emitter, -def.speedAngle2, def.speedAngle2) * cone;
                    particle.vel = main * (std::cos(angle1) * speed * std::cos(angle2)) +
                                   across1 * (std::sin(angle1) * speed * std::cos(angle2)) +
                                   across2 * (std::sin(angle2) * speed);
                }

                break;
            }
            case kSpeedRandom:
                particle.vel =
                    normalizeOrZero({rnd(emitter) * 2 - 1, rnd(emitter) * 2 - 1, rnd(emitter) * 2 - 1}) * speed;
                break;
            case kSpeedRadialOut:
            case kSpeedRadialIn: {  // radial, out (7) or in (0xD)
                const Gear::Vec3 offset = particle.pos - speedCentre;
                const f32 distance = Gear::length(offset);
                particle.vel = distance != 0 ? offset * ((def.speedType == kSpeedRadialIn ? -speed : speed) / distance)
                                             : Gear::Vec3{};

                break;
            }
            case kSpeedPhysical: {  // physical: along the emitter's Z, around it and away from its centre
                particle.radial = normalizeOrZero(particle.pos - speedCentre);
                const Gear::Vec3 physicalAxis = axisZ;
                particle.vel = physicalAxis *
                               rnd(emitter, def.physAxial[0] - def.physAxial[1], def.physAxial[0] + def.physAxial[1]);
                particle.vel = particle.vel + Gear::cross(physicalAxis, particle.radial) *
                                                  rnd(emitter, def.physTangential[0] - def.physTangential[1],
                                                      def.physTangential[0] + def.physTangential[1]);
                particle.vel = particle.vel + particle.radial * rnd(emitter, def.physRadial[0] - def.physRadial[1],
                                                                    def.physRadial[0] + def.physRadial[1]);

                break;
            }
            case kSpeedRecordNormal:  // from a record: along the contact normal at the parent's speed
                if (record) {
                    particle.vel = record->normal * Gear::length(record->parent.vel);
                }

                break;
            case kSpeedRecordVelocity:  // from a record: the parent's velocity
                if (record) {
                    particle.vel = record->parent.vel;
                }

                break;
            default:  // mesh normals (8), cones about the record (0xB, 0xC), towards the camera (0xF): not modelled
                break;
        }

        // 0x4E4B10 (at 0x4E5697): the item's movement over the step, scaled by OBJTFactor, joins the velocity, before
        // the speed boost takes its copy of it
        if ((def.parFlags & ParFlags::kInheritVelocity) && kInheritMinStep < dt) {
            particle.vel = particle.vel + (sys.position - sys.previousPosition) * (def.objtFactor / dt);
        }

        particle.velStart = particle.vel;
        if (emitter.curves[kCurveSpeedBoost]) {
            particle.boostPrev = emitter.curves[kCurveSpeedBoost]->evaluate(dt);
            particle.vel = particle.vel * particle.boostPrev;
        }

        particle.dir = normalizeOrZero(particle.vel);

        // Rotation (0x4E12A0): the angular speed, with PARFlags 0x8000 its sign by the particle's direction against
        // the view's right (a particle moving to its left turns the other way, and with 0x20000 its UV is mirrored
        // in V); mesh particles also tumble about y and z.
        // [I] the vector the exe tests against is the first row of the matrix at the display object's +0x4C
        // (DAT_00D94460, 0x4772B0 hands it to the view), taken here as the window view's right (docs/deviations.md T372)
        particle.angularSpeed = rnd(emitter, def.angleMin, def.angleMax);
        if (def.parFlags & ParFlags::kSignByFacing) {
            Gear::Vec3 viewRight;
            LyN::Camera::CAM_ViewHorizonGet(i64(LyN::Camera::windowView()), &viewRight);
            if (Gear::dot(particle.vel, viewRight) < 0) {
                particle.angularSpeed = -particle.angularSpeed;
                if (def.parFlags & ParFlags::kSwapUvMirrored) {
                    std::swap(particle.uv[1], particle.uv[3]);
                }
            }
        }

        if (def.renderType == kRenderTypeMesh) {
            particle.tumbleSpeed[0] = rnd(emitter, def.angleOther[0], def.angleOther[1]);
            particle.tumbleSpeed[1] = rnd(emitter, def.angleOther[2], def.angleOther[3]);
            if (!def.meshes.empty()) {
                particle.mesh = u8(u32(rnd(emitter) * kRandomRange) % def.meshes.size());
            }
        }

        if (record && (def.parFlags & ParFlags::kParentAngularSpeed)) {
            particle.angularSpeed = record->parent.angularSpeed;
        }

        // The start angles: a mesh particle's three are the .pam's range plus the angles of the emitter's axes
        // (0xB62440: FUN_00B62440 of the rotation block at +0x254), one draw each, x then y then z (0x4E12A0)
        if (def.renderType == kRenderTypeMesh) {
            const Gear::Vec3 euler = emitterEulerAngles(axisX, axisY, axisZ);
            particle.angle = rnd(emitter, def.angleInitMin, def.angleInitMax) + euler.x;
            particle.tumble[0] = rnd(emitter, def.angleInitMin, def.angleInitMax) + euler.y;
            particle.tumble[1] = rnd(emitter, def.angleInitMin, def.angleInitMax) + euler.z;
        } else {
            particle.angle = rnd(emitter, def.angleInitMin, def.angleInitMax);
        }

        if (emitter.curves[kCurveAngularSpeed]) {
            // 0x4E12A0: the three angles (+0x1C, +0xD0, +0xD4) all take it
            const f32 turn = emitter.curves[kCurveAngularSpeed]->evaluate(dt) * particle.angularSpeed * dt;
            particle.angle += turn;
            particle.tumble[0] += turn;
            particle.tumble[1] += turn;
        }

        // Acceleration
        if (def.speedType == kSpeedPhysical) {
            for (int axis = 0; axis < kAxisCount; axis++) {
                const f32 value = rnd(emitter, def.axialAcc[axis] - def.deltaAxialAcc[axis],
                                      def.axialAcc[axis] + def.deltaAxialAcc[axis]);
                (axis == 0 ? particle.acc.x : axis == 1 ? particle.acc.y : particle.acc.z) = value;
            }

            particle.acc = particle.acc + particle.radial * rnd(emitter, def.radialAcc[0] - def.radialAcc[1],
                                                                def.radialAcc[0] + def.radialAcc[1]);
        } else {
            particle.acc = {rnd(emitter, def.accMin[0], def.accMax[0]), rnd(emitter, def.accMin[1], def.accMax[1]),
                            rnd(emitter, def.accMin[2], def.accMax[2])};
        }

        particle.acc = particle.acc * emitterCurve(kCurveAccelSpawn, 1);
        if (record && (def.parFlags & ParFlags::kParentAcceleration) && def.speedType != kSpeedPhysical) {
            particle.acc = record->parent.acc;
        }

        // 0x4E12A0, element +0x524 & 0x200: the quad builder applies the live
        // emitter matrix at draw time. Position, velocity and direction are stored local.
        if (emitter.element.flags & ElementFlags::kEmitterSpace) {
            const Gear::Mat4 inverse = LyN::Math::invertAffine(emitter.matrix);
            particle.pos = inverse.transformPoint(particle.pos);
            particle.vel = transformVector(inverse, particle.vel);
            particle.dir = transformVector(inverse, particle.dir);
        }

        emitter.particles.push_back(particle);
    }
}

// FUN_004DF320: queue a record of the particle into transfer slot k's target.
void send(ParticleSystem& sys, Emitter& emitter, int transferSlot, Particle& particle, Gear::Vec3 normal, f32 dt) {
    if (emitter.targets[transferSlot] < 0) {
        return;
    }

    sys.emitters[size_t(emitter.targets[transferSlot])].inbox.push_back({particle, normal});
    particle.transferTime += dt;
}

// FUN_004E6B40: a particle touched constraint slot `slot` with this normal.
void contact(ParticleSystem& sys, Emitter& emitter, Particle& particle, int slot, Gear::Vec3 normal, f32 dt) {
    const EmitterDef& def = *emitter.def;
    if (def.phases[0].flags & kPhaseDiesOnContact) {
        particle.remaining = -1.0f;  // the phase dies on contact
    }

    if (def.parFlags & ParFlags::kContactFriction) {  // 0x4E11B0
        particle.vel.x *= std::exp(-def.contactFriction[0] * dt);
        particle.vel.y *= std::exp(-def.contactFriction[1] * dt);
        particle.vel.z *= std::exp(-def.contactFriction[2] * dt);
        particle.angularSpeed *= std::exp(-def.contactFrictionAngular * dt);
    }

    if (def.contactDeflection != 0) {
        particle.vel =
            rotateAbout(particle.vel, {0, 0, 1}, rnd(emitter, -def.contactDeflection, def.contactDeflection));
    }

    const bool still = !nonZero(particle.vel);
    auto stick = [&]() {  // 0x4E4120
        f32* velocity[kAxisCount] = {&particle.vel.x, &particle.vel.y, &particle.vel.z};
        for (int component = 0; component < kAxisCount; component++) {
            if (*velocity[component] != 0 && std::fabs(*velocity[component]) < def.contactLimitSpeed[component]) {
                *velocity[component] = 0;
            }
        }

        if (std::fabs(particle.angularSpeed) < def.contactLimitAngular) {
            particle.angularSpeed = 0;
        }
    };

    switch (def.contactMode) {
        case kContactKill:
            particle.remaining = -1.0f;
            break;
        case kContactKillWhenStill:
            if (still) {
                particle.remaining = -1.0f;
            }

            break;
        case kContactStick:
            stick();
            break;
        case kContactStickThenKill:
            stick();
            if (!nonZero(particle.vel)) {
                particle.remaining = -1.0f;
            }

            break;
        default:
            break;
    }

    if (def.parFlags & ParFlags::kTransfer) {
        for (int k = 0; k < kTransferSlotCount; k++) {
            if (emitter.targets[k] < 0) {
                continue;
            }

            // Modes 1..8 fire on the contact with constraint slot mode - 1, kOnContact on any slot.
            const u32 mode = def.transferMode[k];
            if (mode != u32(slot + 1) && mode != TransferMode::kOnContact) {
                continue;
            }

            for (u32 n = 0; n < def.transferCount[k]; n++) {
                send(sys, emitter, k, particle, normal, dt);
            }

            if (def.parFlags & ParFlags::kKillAfterTransfer) {
                particle.remaining = -1.0f;
            }
        }
    }
}

// FUN_004E6FD0 for one particle; false when it dies (one phase: FUN_004E8060 kills it).
bool updateParticle(ParticleSystem& sys, Emitter& emitter, Particle& particle, f32 dt, const Gear::Mat4* movement) {
    const EmitterDef& def = *emitter.def;
    const PhaseDef& phase = def.phases[0];
    const bool transfers = (def.parFlags & ParFlags::kTransfer) != 0;

    if (!(dt <= particle.remaining)) {
        // FUN_004E8060, the last phase over: the death transfers, then the particle goes
        if (transfers) {
            for (int k = 0; k < kTransferSlotCount; k++) {
                if (def.transferMode[k] == TransferMode::kOnDeath) {
                    for (u32 n = 0; n < def.transferCount[k]; n++) {
                        send(sys, emitter, k, particle, {0, 0, 1}, dt);
                    }
                }
            }
        }

        return false;
    }

    // FUN_004E9030: continuous transfers, before the motion (one record per whole unit)
    if (transfers) {
        const f32 normalizedAge = particle.elapsed * particle.invLife;
        for (int k = 0; k < kTransferSlotCount; k++) {
            if (def.transferMode[k] != TransferMode::kContinuous || emitter.targets[k] < 0) {
                continue;
            }

            const f32 rate =
                emitter.transferCurves[k] ? emitter.transferCurves[k]->evaluate(normalizedAge) : def.transferRate[k];
            if (def.transferRandom[k] == 0) {
                f32 accumulated = particle.transferAccum + rate * dt;
                for (; accumulated >= 1.0f; accumulated -= 1.0f) {
                    send(sys, emitter, k, particle, {0, 0, 1}, dt);
                }

                particle.transferAccum = accumulated;
            } else {
                f32 records = (rnd(emitter) + 0.5f) * rate * dt;
                for (; records >= 1.0f; records -= 1.0f) {
                    send(sys, emitter, k, particle, {0, 0, 1}, dt);
                }

                if (rnd(emitter) < records) {
                    send(sys, emitter, k, particle, {0, 0, 1}, dt);
                }
            }
        }
    }

    particle.remaining -= dt;
    particle.elapsed += dt;
    particle.age += dt;
    const f32 t =
        (phase.flags & kPhaseTimeOverMax) ? particle.elapsed / phase.timeMax : particle.elapsed * particle.invLife;
    auto phaseCurve = [&](int curveSlot, f32 fallback) {
        return phase.curves[curveSlot].valid ? phase.curves[curveSlot].eval(t) : fallback;
    };

    const f32 scale = emitter.scale;  // the generator's +0x94: the .par's global size

    // 0x4E6FD0 rotates +0x40 and +0x7C before the motion, only on a matrix change
    // and only for particles which existed before this step.
    if (movement && !particle.fresh && (def.parFlags & ParFlags::kLocalSpace)) {
        particle.vel = transformVector(*movement, particle.vel);
        particle.acc = transformVector(*movement, particle.acc);
    }

    if (def.speedType == kSpeedPhysical) {  // FUN_004E82A0
        particle.vel = particle.vel + particle.acc * dt;
        if (emitter.curves[kCurveSpeedBoost]) {
            const f32 boost = emitter.curves[kCurveSpeedBoost]->evaluate(particle.elapsed);
            particle.vel = particle.vel + particle.velStart * (boost - particle.boostPrev);
            particle.boostPrev = boost;
        }

        const Gear::Vec3 move = particle.vel;
        particle.dir = normalizeOrZero(move);
        particle.vel.z -= rnd(emitter, def.gravity[0] - def.gravity[1], def.gravity[0] + def.gravity[1]) * dt;
        particle.pos = particle.pos + move * (scale * dt);
    } else {
        if (nonZero(particle.acc)) {  // FUN_004E8BA0
            particle.vel = particle.vel + particle.acc * (phaseCurve(kPhaseAccel, 1) * dt);
        }

        if (nonZero(particle.vel)) {  // FUN_004E8680
            const Gear::Vec3 move = particle.vel * phaseCurve(kPhaseSpeed, 1);
            particle.dir = normalizeOrZero(move);
            particle.pos = particle.pos + move * (scale * dt);
        }
    }

    // FUN_004E84F0: position offsets
    if (phase.curves[kPhaseOffsetX].valid) {
        particle.pos.x += phase.curves[kPhaseOffsetX].eval(t);
    }

    if (phase.curves[kPhaseOffsetY].valid) {
        particle.pos.y += phase.curves[kPhaseOffsetY].eval(t);
    }

    if (phase.curves[kPhaseOffsetZ].valid) {
        particle.pos.z += phase.curves[kPhaseOffsetZ].eval(t);
    }

    // 0x4E6FD0, +0x274 & 0x1040: after the motion and phase offsets, move the
    // existing particle from the old emitter frame to the current one.
    if (movement && !particle.fresh) {
        particle.pos = movement->transformPoint(particle.pos);
    }

    particle.fresh = false;

    // FUN_004E7EB0: rotation
    if (particle.angularSpeed != 0) {
        f32 turnSpeed = particle.angularSpeed;
        if (emitter.curves[kCurveAngularSpeed]) {
            turnSpeed *= emitter.curves[kCurveAngularSpeed]->evaluate(particle.elapsed);
        }

        turnSpeed *= phaseCurve(kPhaseAngularSpeed, 1);
        if (phase.curves[kPhaseAngularAdd].valid) {
            turnSpeed += phase.curves[kPhaseAngularAdd].eval(t);
        }

        particle.angle += turnSpeed * dt;
    }

    if (def.renderType == kRenderTypeMesh) {
        particle.tumble[0] += particle.tumbleSpeed[0] * dt;
        particle.tumble[1] += particle.tumbleSpeed[1] * dt;
    }

    // FUN_004E35E0: appearance over the normalised age
    const f32 normalizedAge = particle.elapsed * particle.invLife;
    auto paletteAt = [&](const BakedCurve& curve, f32& fraction) {
        const f32 position = std::clamp(curve.eval(normalizedAge), 0.0f, kPaletteLastFloat);
        const int index = int(position);
        fraction = position - f32(index);
        return index;
    };

    u32 color = particle.color;
    if (phase.curves[kPhaseColor].valid) {
        f32 fraction;
        const int index = paletteAt(phase.curves[kPhaseColor], fraction);
        const u32 colorFrom = particle.palette[index];
        const u32 colorTo = particle.palette[std::min(index + 1, kPaletteLast)];

        color = (color & kAlphaMask) | (lerpColor(colorFrom, colorTo, fraction) & kRgbMask);
    }

    if (phase.curves[kPhaseAlpha].valid) {
        f32 fraction;
        const int index = paletteAt(phase.curves[kPhaseAlpha], fraction);
        const f32 alphaFrom = f32(particle.palette[index] >> kAlphaShift);
        const f32 alphaTo = f32(particle.palette[std::min(index + 1, kPaletteLast)] >> kAlphaShift);

        color = (color & kRgbMask) |
                (u32(std::clamp(int(std::lround((alphaTo - alphaFrom) * fraction + alphaFrom)), 0, kMaxChannel))
                 << kAlphaShift);
    }

    particle.color = color;
    for (int k = 0; k < kAxisCount; k++) {
        const BakedCurve& sizeCurve = phase.curves[kPhaseSizeX + k];
        particle.size[k] = particle.startSize[k] * (sizeCurve.valid ? sizeCurve.eval(normalizedAge) : 1.0f);
    }

    // FUN_004E9700: UV over life, tile range mode
    if (phase.uvMode == kUvTileRange) {
        const f32 frameProgress =
            def.uvAnimRate != 0 ? particle.age * def.uvAnimRate * kUvAnimRateScale : normalizedAge;
        const u32 columns = std::max<u16>(phase.uvDivX, 1);
        const u32 rows = std::max<u16>(phase.uvDivY, 1);
        const int frames = int((phase.uvLastY - phase.uvFirstY) * columns + phase.uvLastX) - int(phase.uvFirstX) + 1;
        const u32 index =
            u32(std::max(0, int(std::lround(f32(frames) * frameProgress)))) + columns * phase.uvFirstY + phase.uvFirstX;
        const bool mirrorU = particle.uv[2] <= particle.uv[0] && particle.uv[0] != particle.uv[2];
        const bool mirrorV = particle.uv[3] <= particle.uv[1] && particle.uv[1] != particle.uv[3];

        particle.uv[0] = f32(index % columns) / f32(columns);
        particle.uv[2] = particle.uv[0] + 1.0f / f32(columns);
        const f32 row = f32(index / columns) / f32(rows);
        particle.uv[1] = 1.0f - (row + 1.0f / f32(rows));
        particle.uv[3] = 1.0f - row;
        if (mirrorU) {
            std::swap(particle.uv[0], particle.uv[2]);
        }

        if (mirrorV) {
            std::swap(particle.uv[1], particle.uv[3]);
        }
    }

    // FUN_004E0500: constraints (slots on in PARFlags bits 24+, off in the phase's bits 8+). The
    // fields are around the object's position, in world axes, and push once per update (no dt).
    if (def.parFlags & ParFlags::kConstraintSlots) {
        const f32 reachXY = def.mulSizeX * particle.size[0] * scale;
        const f32 reachZ =
            def.mulSizeY *
            ((def.renderType >= kRenderTypeFirstSized && def.renderType <= kRenderTypeLastSized) ? particle.size[0]
                                                                                                 : particle.size[1]) *
            scale;
        const Gear::Vec3 objectPosition = emitter.objectPos;

        for (int i = 0; i < kConstraintSlotCount; i++) {
            if (!(def.parFlags & (kConstraintOnFirst << i)) || (phase.flags & (kPhaseConstraintOffFirst << i))) {
                continue;
            }

            const Constraint& constraint = def.constraints[i];
            const f32* params = constraint.params;
            auto plane = [&](f32& coordinate, f32& velocity, f32 limit, f32 reach, bool isMinimum,
                             Gear::Vec3 planeNormal) {
                if (isMinimum ? coordinate - reach < limit : limit < coordinate + reach) {
                    coordinate = isMinimum ? limit + reach : limit - reach;
                    velocity = -params[kPlaneBounce] * velocity;
                    contact(sys, emitter, particle, i, planeNormal, dt);
                }
            };

            switch (constraint.type) {
                case kConstraintXMin:
                    plane(particle.pos.x, particle.vel.x, params[kPlanePosition], reachXY, true, {1, 0, 0});
                    break;
                case kConstraintXMax:
                    plane(particle.pos.x, particle.vel.x, params[kPlanePosition], reachXY, false, {-1, 0, 0});
                    break;
                case kConstraintYMin:
                    plane(particle.pos.y, particle.vel.y, params[kPlanePosition], reachXY, true, {0, 1, 0});
                    break;
                case kConstraintYMax:
                    plane(particle.pos.y, particle.vel.y, params[kPlanePosition], reachXY, false, {0, -1, 0});
                    break;
                case kConstraintFloor:
                case kConstraintCeiling: {  // floor, ceiling: relative to the object's height when p2's bit 0 is set
                    const f32 limit =
                        params[kPlanePosition] + ((bitsOf(params[kPlaneFlags]) & 1) ? objectPosition.z : 0.0f);
                    plane(particle.pos.z, particle.vel.z, limit, reachZ, constraint.type == kConstraintFloor,
                          {0, 0, constraint.type == kConstraintFloor ? 1.0f : -1.0f});

                    break;
                }
                case kConstraintDrag:  // drag
                    particle.vel.x *= std::exp(-params[0] * dt);
                    particle.vel.y *= std::exp(-params[1] * dt);
                    particle.vel.z *= std::exp(-params[2] * dt);
                    if (bitsOf(params[kDragAngularFlag]) != 0) {
                        particle.angularSpeed *= std::exp(-params[kDragAngular] * dt);
                    }

                    break;
                case kConstraintPointAttractor: {  // point attractor (0x4E0E60)
                    Gear::Vec3 toCentre = objectPosition + Gear::Vec3{params[0], params[1], params[2]} - particle.pos;
                    const f32 distanceSquared = Gear::dot(toCentre, toCentre);
                    if (distanceSquared > params[kAttractorRadius] * params[kAttractorRadius]) {
                        break;
                    }

                    const f32 falloff = params[kAttractorRadius] < kMinFalloffRadius
                                            ? 1.0f
                                            : distanceSquared / (params[kAttractorRadius] * params[kAttractorRadius]);
                    const bool keepSpeed = bitsOf(params[kAttractorFlags]) & 1;
                    const f32 speed = Gear::length(particle.vel);

                    particle.vel =
                        particle.vel + normalizeOrZero(toCentre) * ((1.0f - falloff) * params[kAttractorStrength]);
                    if (keepSpeed) {
                        particle.vel = normalizeOrZero(particle.vel) * speed;
                    }

                    break;
                }
                case kConstraintVortex: {  // vortex about an axis (0x4E0B42)
                    const Gear::Vec3 vortexCentre = objectPosition + Gear::Vec3{params[0], params[1], params[2]};
                    const Gear::Vec3 axis{params[kVortexAxis], params[kVortexAxis + 1], params[kVortexAxis + 2]};
                    const Gear::Vec3 relative = particle.pos - vortexCentre;

                    if (Gear::dot(relative, relative) > params[kVortexOuterRadius] * params[kVortexOuterRadius]) {
                        break;
                    }

                    const Gear::Vec3 unit = normalizeOrZero(axis);
                    const Gear::Vec3 toAxis = vortexCentre + unit * Gear::dot(relative, unit) - particle.pos;
                    const f32 distanceSquared = Gear::dot(toAxis, toAxis);

                    if (distanceSquared > params[kVortexAxisRadius] * params[kVortexAxisRadius]) {
                        break;
                    }

                    const f32 falloff =
                        1.0f - (params[kVortexAxisRadius] < kMinFalloffRadius
                                    ? 1.0f
                                    : distanceSquared / (params[kVortexAxisRadius] * params[kVortexAxisRadius]));
                    const bool keepSpeed = bitsOf(params[kVortexFlags]) & 1;
                    const f32 speed = Gear::length(particle.vel);
                    const Gear::Vec3 towardAxis = normalizeOrZero(toAxis);

                    particle.vel = particle.vel + towardAxis * (params[kVortexPull] * falloff);  // pull toward the axis
                    particle.vel = particle.vel + normalizeOrZero(Gear::cross(towardAxis, axis)) *
                                                      (params[kVortexSwirl] * falloff);  // swirl around it
                    particle.vel = particle.vel + unit * (params[kVortexPush] * falloff);  // push along it
                    if (keepSpeed && speed > kKeepSpeedMinSpeed) {
                        particle.vel = normalizeOrZero(particle.vel) * speed;
                    }

                    break;
                }
                default:  // 8 external fields and colliders, 10 flocking, 13 random contact: no shipped
                    break;  // emitter uses them; 12 does nothing
            }
        }

        if (particle.remaining == -1.0f) {
            return false;  // killed by a contact: gone at once, no death transfers
        }
    }

    return true;
}

}  // namespace

}  // namespace LyN::Particles
