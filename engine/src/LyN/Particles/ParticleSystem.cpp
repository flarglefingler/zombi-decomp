#include "Particles/ParticleSystem.h"

#include <algorithm>
#include <cmath>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"

#include "Particles/ParticleSimulation.h"

// The particle runtime's system level: the .pam definitions' cache, a system made from its .par, placed, prewarmed and
// stepped, and the world of the scene's self-starting systems.
//   bake / capacityOf       a phase curve as 8 samples (0x4E4A40) and an emitter's particle cap (FUN_00490580).
//   EmitterDefs             the .pam definitions with their phase curves baked, each loaded once by key.
//   systemMake / systemPlace / systemStep / systemPrewarm   one system: make it from its .par, move it with its
//                           object, step every emitter in element order, catch up at the start.
//   itemCentre / meshItemCentre   the centres the render sort reads (0x4D10D0).
//   ParticleWorld           the scene's systems that start on their own, in fixed 1/30 s steps, and the quads and mesh
//                           particles built from them.
// Was: particles.cpp (part 1 of 3: the old file's lines 1 to 357). The file was split in wave 5: the simulation
// (emitterStep) is ParticleSimulation.cpp, the quad and mesh building is ParticleGeometry.cpp.
// Docs: docs/formats/vfx.md.

namespace LyN::Particles {
namespace {

constexpr u32 kMaxParticles = 1000;  // FUN_00490580's cap (255 for mesh particles)
constexpr u32 kMaxMeshParticles = 255;

// The .pam's renderType (+0x5C): 0 and 1 are quads (the .par's global size reaches them, 0x4E6D60), 2 is meshes.
// [I] what 1 is: quads, as 0x4E6D60 treats it.
constexpr u8 kRenderTypeQuads = 0;
constexpr u8 kRenderTypeQuadsAlternate = 1;
constexpr u8 kRenderTypeMeshes = 2;

// The .pam's emissionMode (+0x1BC): 0 bursts, 1 continuous.
constexpr u8 kEmissionBursts = 0;

// A baked phase curve (0x4E4A40): 8 samples over the curve's x range, and the last one repeated at index 8.
constexpr int kBakedSampleCount = 8;
constexpr int kBakedLastSample = kBakedSampleCount - 1;
constexpr u32 kCurveLoopFlag = 1;  // the curve's flags bit that makes it wrap

// The .par modifier's flags (0x759960): 5 = the apply bits that make a system start on its own.
constexpr u32 kModifierSelfStartFlags = 5;

// The control value the sector gate (0x602FE0) is told for an object that is active whatever its sectors
// (Prepared::activeAlways).
constexpr u32 kGateControlActiveAlways = 0x40000u;

// [I] The emitters' random seeds (the game's particles draw the engine's shared LCG, DAT_00D91CC0): a multiplicative
// hash of the system's seed key and the element's index, kept to the LCG's 17 bits.
constexpr u32 kSeedKeyMultiplier = 2654435761u;
constexpr u32 kSeedElementMultiplier = 40503u;
constexpr u32 kSeedMask = 0x1FFFF;

// 0x538480: how far the item's position may differ from its previous one before it becomes the previous one.
constexpr f32 kPreviousPositionTolerance = 1e-6f;

// Coded log lines of ours (the 9xxx range).
constexpr int kLogEmitterFailed = 9001;
constexpr int kLogSystemFailed = 9002;

// The rows of a matrix: three axes (with scale), then the translation in elements 12 to 14.
constexpr int kAxisCount = 3;
constexpr int kMatrixRowSize = 4;

// 0x4E4A40: a phase curve as 8 samples over its x range.
BakedCurve bake(const LyN::K3D::Curve& curve) {
    BakedCurve baked;
    baked.valid = true;
    baked.loop = (curve.flags & kCurveLoopFlag) ? 1.0f : -1.0f;
    const f32 range = curve.maxX - curve.minX;
    baked.scale = range != 0 ? 1.0f / range : 0.0f;
    baked.offset = range != 0 ? -curve.minX / range : 0.0f;

    for (int i = 0; i < kBakedSampleCount; i++) {
        baked.samples[i] = curve.evaluate(curve.minX + range * f32(i) / f32(kBakedLastSample));
    }

    baked.samples[kBakedSampleCount] = baked.samples[kBakedLastSample];

    return baked;
}

// FUN_00490580: how many particles an emitter keeps.
u32 capacityOf(const EmitterDef& definition, f32 rate) {
    f32 timeMax = 0;
    for (const PhaseDef& phase : definition.phases) {
        timeMax = std::max(timeMax, phase.timeMax);
    }

    f32 count = 0;
    if (definition.emissionMode == kEmissionBursts) {
        f32 bursts = timeMax / definition.burstInterval + 1.0f;
        if (definition.burstCount != 0) bursts = std::min(bursts, f32(definition.burstCount));
        count = f32(definition.perBurst) * std::floor(bursts);
    } else {
        count = std::round(rate * timeMax + 0.5f) + 1.0f;
    }

    // receivers
    if ((definition.parFlags & ParFlags::kTransferOnly) && definition.inTransfer != 0) {
        count = f32(definition.transferCapacity);
    }

    const u32 cap = definition.renderType == kRenderTypeMeshes ? kMaxMeshParticles : kMaxParticles;
    return std::clamp(u32(std::max(count, 0.0f)), 1u, cap);
}

// The unit axes of an emitter's matrix: its first three rows, normalised.
void axesFromMatrix(Emitter& emitter) {
    for (int axis = 0; axis < kAxisCount; axis++) {
        emitter.axes[axis] =
            normalizeOrZero({emitter.matrix.m[axis * kMatrixRowSize], emitter.matrix.m[axis * kMatrixRowSize + 1],
                             emitter.matrix.m[axis * kMatrixRowSize + 2]});
    }
}

}  // namespace

std::shared_ptr<const EmitterDef> EmitterDefs::get(u32 pamKey, LyN::K3D::Assets& assets) {
    if (auto cached = defs_.find(pamKey); cached != defs_.end()) return cached->second;
    const LyN::BigFile::Library& library = assets.library();
    std::shared_ptr<const EmitterDef> emitterDef;
    try {
        auto bytes = library.read(pamKey);
        if (!bytes) throw Gear::LoadError("not in any archive");
        auto parsed = std::make_shared<EmitterDef>(parseEmitter(LyN::Resource::Resource(std::move(*bytes))));

        for (PhaseDef& phase : parsed->phases) {
            for (int slot = 0; slot < kPhaseCurveCount; slot++) {
                if (!phase.curveKeys[slot]) continue;
                if (auto curve = assets.curve(phase.curveKeys[slot])) phase.curves[slot] = bake(*curve);
            }
        }

        emitterDef = parsed;
    } catch (const std::exception& error) {
        Gear::logCoded("PAR", Gear::Severity::Warning, kLogEmitterFailed, "emitter $k%08X (%s): %s", pamKey,
                       library.nameOf(pamKey).c_str(), error.what());
    }

    defs_[pamKey] = emitterDef;
    return emitterDef;
}

ParticleSystem systemMake(const ParticleSystemDef& def, u32 objectKey, u32 parKey, const Gear::Mat4& transform,
                          LyN::K3D::Assets& assets, EmitterDefs& defs, bool emittingOnly, u32 seedKey) {
    ParticleSystem system;
    system.objectKey = objectKey;
    system.parKey = parKey;
    system.position = {transform.m[12], transform.m[13], transform.m[14]};
    system.previousPosition = system.position;  // 0x4DCB50, at the modifier's init (0x759960)
    system.matrix = transform;  // the item's matrix (0x4C2B90)
    system.globalColor = def.globalColor;
    system.globalSize = def.globalSize;
    system.zList = def.zList;
    system.drawMask = def.drawMask;

    for (size_t elementIndex = 0; elementIndex < def.elements.size(); elementIndex++) {
        const ParticleElement& element = def.elements[elementIndex];
        if ((emittingOnly && !(element.flags & ElementFlags::kEmitting)) || !element.pamKey) continue;
        std::shared_ptr<const EmitterDef> pam = defs.get(element.pamKey, assets);
        if (!pam || pam->phases.empty()) continue;

        Emitter emitter;  // with ParFlags::kTransferOnly it only spawns from its parents' transfers
        emitter.def = pam;
        emitter.element = element;
        emitter.objectPos = system.position;
        emitter.matrix = transform * element.local;
        emitter.steppedMatrix = emitter.matrix;
        axesFromMatrix(emitter);

        for (int curve = 0; curve < kEmitterCurveCount; curve++) {
            if (pam->curveKeys[curve]) emitter.curves[curve] = assets.curve(pam->curveKeys[curve]);
        }

        if (pam->positionCurve) emitter.positionCurve = assets.curve(pam->positionCurve);

        for (int slot = 0; slot < Emitter::kTransferSlotCount; slot++) {
            if (pam->transferRateCurve[slot]) emitter.transferCurves[slot] = assets.curve(pam->transferRateCurve[slot]);
        }

        if (pam->materialKey) {
            if (auto list = assets.materialList(pam->materialKey); list && !list->empty()) {
                const u16 subMaterial = pam->phases[0].subMaterial;
                emitter.materialKey = subMaterial < list->size() ? (*list)[subMaterial] : (*list)[0];
            }
        }

        emitter.capacity = capacityOf(*pam, pam->nbPerSec * element.freqFactor);
        emitter.seed = (seedKey * kSeedKeyMultiplier + u32(elementIndex) * kSeedElementMultiplier) & kSeedMask;
        emitter.particles.reserve(emitter.capacity);
        system.emitters.push_back(std::move(emitter));
    }

    // Transfer targets (FUN_007E9940): the element with the slot's mu8_ID in the same system
    // (every transfer names modifier 0, the system itself). A target that doesn't start on its
    // own (element flag 0x4) would never spawn in the game either.
    for (Emitter& emitter : system.emitters) {
        const EmitterDef& definition = *emitter.def;
        if (!(definition.parFlags & ParFlags::kTransfer)) continue;

        for (int slot = 0; slot < Emitter::kTransferSlotCount; slot++) {
            if (definition.transferMode[slot] == TransferMode::kNone || definition.transferModifierId[slot] != 0) {
                continue;
            }

            for (size_t target = 0; target < system.emitters.size(); target++) {
                if (system.emitters[target].element.id == definition.transferTarget[slot]) {
                    emitter.targets[slot] = int(target);
                }
            }
        }
    }

    return system;
}

void systemPlace(ParticleSystem& system, const Gear::Mat4& transform) {
    system.position = {transform.m[12], transform.m[13], transform.m[14]};
    system.matrix = transform;  // 0x7E9C00 flag 2: the item's matrix (0x4C2B90) and each sub-system's (0x849990)

    for (Emitter& emitter : system.emitters) {
        emitter.objectPos = system.position;
        emitter.matrix = transform * emitter.element.local;
        axesFromMatrix(emitter);
    }
}

void systemPrewarm(ParticleSystem& system, f32 step) {
    // Prewarm (mf32_SimTimeInit): the frame function catches up in steps of at most 1/30 s,
    // each emitter for its own time, in element order.
    f32 longest = 0;
    for (const Emitter& emitter : system.emitters) {
        longest = std::max(longest, emitter.def->simTimeInit);
    }

    for (f32 t = 0; t < longest; t += step) {
        for (Emitter& emitter : system.emitters) {
            if (t < emitter.def->simTimeInit) emitterStep(system, emitter, step);
        }
    }
}

void systemStep(ParticleSystem& system, f32 dt) {
    for (Emitter& emitter : system.emitters) {
        emitterStep(system, emitter, dt);
    }

    // 0x4E6D60, after the update: the .par's global size reaches the generators (quads only),
    // so the first step runs at 1
    if (!system.stepped) {
        for (Emitter& emitter : system.emitters) {
            if (emitter.def->renderType == kRenderTypeQuads || emitter.def->renderType == kRenderTypeQuadsAlternate) {
                emitter.scale = system.globalSize;
            }
        }
    }

    // 0x538480's end: an item that moved more than 1e-6 on an axis since its last step keeps this position for the
    // next (and has its box handed over again, which the engine's one-time hand-over doesn't need)
    if (dt > 0) {
        const Gear::Vec3 moved = system.position - system.previousPosition;
        if (std::fabs(moved.x) > kPreviousPositionTolerance || std::fabs(moved.y) > kPreviousPositionTolerance ||
            std::fabs(moved.z) > kPreviousPositionTolerance) {
            system.previousPosition = system.position;
        }
    }

    system.stepped = true;
    system.lastStep = dt;
}

namespace {
bool oldOrder() {
    static const bool old = Gear::switchGet("ZD_PARTICLE_OLD_ORDER") != nullptr;
    return old;
}
}  // namespace

Gear::Vec3 itemCentre(const ParticleSystem& system) {
    return oldOrder() ? system.position : LyN::K3D::volumeCenter(system.volume, system.matrix);
}

Gear::Vec3 meshItemCentre(const ParticleSystem& system, const Emitter& emitter) {
    if (oldOrder()) return system.position;

    // 0x4E6330's tail gives the mesh item the emitter's matrix (+0x214) for an emitter-space emitter; the
    // item's own is the identity (0x490850: DAT_00DB9260)
    if (emitter.element.flags & ElementFlags::kEmitterSpace) {
        return LyN::K3D::volumeCenter(system.volume, emitter.matrix);
    }

    return LyN::K3D::volumeCenter(system.volume, Gear::Mat4::identity());
}

ParticleWorld::ParticleWorld(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    const LyN::BigFile::Library& library = assets.library();
    EmitterDefs defs;
    for (const LyN::K3D::SceneParticles& sceneParticles : scene.particles) {
        if (sceneParticles.scripted) {  // driven by gamecode (started, stopped and tuned by script)
            skippedScripted++;
            continue;
        }

        try {
            auto bytes = library.read(sceneParticles.parKey);
            if (!bytes) throw Gear::LoadError("not in any archive");
            const ParticleSystemDef def = parseParticleSystem(LyN::Resource::Resource(std::move(*bytes)));

            // 0x759960: a PAR without its apply flag is not self-starting.
            // A script that later applies it resolves the level object and runs
            // its Modifier; do not also start a permanent scene copy here.
            if ((def.modifierFlags & kModifierSelfStartFlags) != kModifierSelfStartFlags) {
                skippedScripted++;
                continue;
            }

            bool emitting = false;
            for (const ParticleElement& element : def.elements) {
                emitting |= (element.flags & ElementFlags::kEmitting) != 0;
            }

            if (!emitting) {
                skippedNotEmitting++;
                continue;
            }

            ParticleSystem system = systemMake(def, sceneParticles.objectKey, sceneParticles.parKey,
                                               sceneParticles.transform, assets, defs, true, sceneParticles.objectKey);
            if (system.emitters.empty()) continue;
            attached_ |= sceneParticles.fatherKey != 0;

            // The item's volume object: as made (0xB6EF90) unless the object was prepared before its first flush
            // (k3d::BuildActivity), then the item's box (0x538730, 0x538C70)
            Prepared prepared;
            prepared.sectors = sceneParticles.sectors;
            prepared.applied = sceneParticles.applied;
            prepared.activeAlways = sceneParticles.activeAlways;
            prepared.data = assets.particleVolume(sceneParticles.parKey);
            static const bool asMade = Gear::switchGet("ZD_NO_PARTICLE_VOLUMES") != nullptr;  // (K3D/ObjectVolume.cpp)
            if (sceneParticles.boxAtLoad && prepared.data && !asMade) {
                system.volume = boxVolume(prepared.data->box);
                prepared.prepared = true;
            }

            systems_.push_back(std::move(system));
            prepared_.push_back(std::move(prepared));
        } catch (const std::exception& error) {
            failed++;
            Gear::logCoded("PAR", Gear::Severity::Warning, kLogSystemFailed, "particle system $k%08X (%s): %s",
                           sceneParticles.parKey, library.nameOf(sceneParticles.parKey).c_str(), error.what());
        }
    }

    for (ParticleSystem& system : systems_) {
        systemPrewarm(system, kStep);
    }

    size_t emitters = 0;
    for (const ParticleSystem& system : systems_) {
        emitters += system.emitters.size();
    }

    LOG_INFO(Gear::Module::Particles,
             "particles: %zu systems (%zu emitters) start on their own; %zu scripted, %zu not emitting, %zu failed",
             systems_.size(), emitters, skippedScripted, skippedNotEmitting, failed);
}

size_t ParticleWorld::particleCount() const {
    size_t count = 0;
    for (const ParticleSystem& system : systems_) {
        for (const Emitter& emitter : system.emitters) {
            count += emitter.particles.size();
        }
    }

    return count;
}

void ParticleWorld::placeObjects(const std::vector<LyN::K3D::ObjectPlacement>& placements) {
    if (!attached_) return;

    for (ParticleSystem& system : systems_) {
        for (const LyN::K3D::ObjectPlacement& placement : placements) {
            if (system.objectKey == placement.objectKey) {
                systemPlace(system, placement.transform);
                break;
            }
        }
    }
}

void ParticleWorld::update(f32 dt) {
    carry_ += dt;
    while (carry_ >= kStep) {
        carry_ -= kStep;
        for (ParticleSystem& system : systems_) {
            systemStep(system, kStep);
        }
    }
}

void ParticleWorld::prepare(const SectorGate& active) {
    // 0x63B9C0: an object the gate (0x602FE0) passes has its modifiers' vt+0x3C called (0x63D8B0): the particle
    // system's hands its box on (0x7E9B60 -> 0x7596F0 -> 0x538730, 0x538C70), once (Particles/ParticleVolume.h). The
    // gate's other tests, the object's applied bit, are the scene's `applied`.
    static const bool asMade = Gear::switchGet("ZD_NO_PARTICLE_VOLUMES") != nullptr;
    if (asMade) return;

    for (size_t i = 0; i < systems_.size(); i++) {
        Prepared& prepared = prepared_[i];
        if (prepared.prepared || !prepared.applied || !prepared.data || (prepared.data->modifierFlags & 1) == 0) {
            continue;
        }

        if (!active(prepared.sectors, prepared.activeAlways ? kGateControlActiveAlways : 0u)) continue;

        systems_[i].volume = boxVolume(prepared.data->box);
        prepared.prepared = true;
    }
}

std::vector<const ParticleSystem*> ParticleWorld::list() const {
    std::vector<const ParticleSystem*> pointers;
    pointers.reserve(systems_.size());
    for (const ParticleSystem& system : systems_) {
        pointers.push_back(&system);
    }

    return pointers;
}

void ParticleWorld::build(Gear::Vec3 cameraPosition, Gear::Vec3 cameraRight, Gear::Vec3 cameraUp,
                          Gear::Vec3 cameraForward, std::vector<ParticleVertex>& vertices,
                          std::vector<ParticleBatch>& batches) const {
    quadsBuild(list(), cameraPosition, cameraRight, cameraUp, cameraForward, vertices, batches);
}

void ParticleWorld::buildMeshes(std::vector<MeshParticle>& out) const { meshesBuild(list(), out); }

}  // namespace LyN::Particles
