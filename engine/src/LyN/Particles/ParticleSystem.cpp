#include "Particles/ParticleSystem.h"

#include <algorithm>
#include <cstdlib>
#include <bit>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "Math/matrix.h"
#include "Gear/Logging/DebugSwitches.h"

#include "Particles/ParticleSimulation.h"

namespace LyN::Particles {
namespace {

constexpr u32 kMaxParticles = 1000;      // FUN_00490580's cap (255 for mesh particles)
constexpr u32 kMaxMeshParticles = 255;

// 0x4E4A40: a phase curve as 8 samples over its x range.
BakedCurve bake(const LyN::K3D::Curve& c) {
    BakedCurve b;
    b.valid = true;
    b.loop = (c.flags & 1) ? 1.0f : -1.0f;
    const f32 range = c.maxX - c.minX;
    b.scale = range != 0 ? 1.0f / range : 0.0f;
    b.offset = range != 0 ? -c.minX / range : 0.0f;
    for (int i = 0; i < 8; i++) b.samples[i] = c.evaluate(c.minX + range * f32(i) / 7.0f);
    b.samples[8] = b.samples[7];

    return b;
}

// FUN_00490580: how many particles an emitter keeps.
u32 capacityOf(const EmitterDef& d, f32 rate) {
    f32 timeMax = 0;
    for (const PhaseDef& p : d.phases) timeMax = std::max(timeMax, p.timeMax);
    f32 n = 0;
    if (d.emissionMode == 0) {
        f32 bursts = timeMax / d.burstInterval + 1.0f;
        if (d.burstCount != 0) bursts = std::min(bursts, f32(d.burstCount));
        n = f32(d.perBurst) * std::floor(bursts);
    } else {
        n = std::round(rate * timeMax + 0.5f) + 1.0f;
    }

    if ((d.parFlags & ParFlags::kTransferOnly) && d.inTransfer != 0) n = f32(d.transferCapacity);  // receivers
    const u32 cap = d.renderType == 2 ? kMaxMeshParticles : kMaxParticles;
    return std::clamp(u32(std::max(n, 0.0f)), 1u, cap);
}

}  // namespace

std::shared_ptr<const EmitterDef> EmitterDefs::get(u32 pamKey, LyN::K3D::Assets& assets) {
    if (auto it = defs_.find(pamKey); it != defs_.end()) return it->second;
    const LyN::BigFile::Library& lib = assets.library();
    std::shared_ptr<const EmitterDef> pam;
    try {
        auto pbytes = lib.read(pamKey);
        if (!pbytes) throw Gear::LoadError("not in any archive");
        auto d = std::make_shared<EmitterDef>(parseEmitter(LyN::Resource::Resource(std::move(*pbytes))));
        for (PhaseDef& ph : d->phases) {
            for (int s = 0; s < kPhaseCurveCount; s++) {
                if (!ph.curveKeys[s]) continue;
                if (auto c = assets.curve(ph.curveKeys[s])) ph.curves[s] = bake(*c);
            }
        }

        pam = d;
    } catch (const std::exception& e) {
        Gear::logCoded("PAR", Gear::Severity::Warning, 9001, "emitter $k%08X (%s): %s", pamKey,
                       lib.nameOf(pamKey).c_str(), e.what());
    }

    defs_[pamKey] = pam;
    return pam;
}

ParticleSystem systemMake(const ParticleSystemDef& def, u32 objectKey, u32 parKey, const Gear::Mat4& transform,
                          LyN::K3D::Assets& assets, EmitterDefs& defs, bool emittingOnly, u32 seedKey) {
    ParticleSystem sys;
    sys.objectKey = objectKey;
    sys.parKey = parKey;
    sys.position = {transform.m[12], transform.m[13], transform.m[14]};
    sys.matrix = transform;  // the item's matrix (0x4C2B90)
    sys.globalColor = def.globalColor;
    sys.globalSize = def.globalSize;
    sys.zList = def.zList;
    sys.drawMask = def.drawMask;

    for (size_t ei = 0; ei < def.elements.size(); ei++) {
        const ParticleElement& el = def.elements[ei];
        if ((emittingOnly && !(el.flags & ElementFlags::kEmitting)) || !el.pamKey) continue;
        std::shared_ptr<const EmitterDef> pam = defs.get(el.pamKey, assets);
        if (!pam || pam->phases.empty()) continue;
        Emitter em;  // with ParFlags::kTransferOnly it only spawns from its parents' transfers
        em.def = pam;
        em.element = el;
        em.objectPos = sys.position;
        em.matrix = transform * el.local;
        em.steppedMatrix = em.matrix;
        for (int a = 0; a < 3; a++)
            em.axes[a] = normalizeOrZero({em.matrix.m[a * 4], em.matrix.m[a * 4 + 1], em.matrix.m[a * 4 + 2]});
        for (int c = 0; c < kEmitterCurveCount; c++)
            if (pam->curveKeys[c]) em.curves[c] = assets.curve(pam->curveKeys[c]);
        if (pam->positionCurve) em.positionCurve = assets.curve(pam->positionCurve);
        for (int k = 0; k < 4; k++)
            if (pam->transferRateCurve[k]) em.transferCurves[k] = assets.curve(pam->transferRateCurve[k]);
        if (pam->materialKey) {
            if (auto list = assets.materialList(pam->materialKey); list && !list->empty()) {
                const u16 sub = pam->phases[0].subMaterial;
                em.materialKey = sub < list->size() ? (*list)[sub] : (*list)[0];
            }
        }

        em.capacity = capacityOf(*pam, pam->nbPerSec * el.freqFactor);
        em.seed = (seedKey * 2654435761u + u32(ei) * 40503u) & 0x1FFFF;
        em.particles.reserve(em.capacity);
        sys.emitters.push_back(std::move(em));
    }

    // Transfer targets (FUN_007E9940): the element with the slot's mu8_ID in the same system
    // (every transfer names modifier 0, the system itself). A target that doesn't start on its
    // own (element flag 0x4) would never spawn in the game either.
    for (Emitter& em : sys.emitters) {
        const EmitterDef& d = *em.def;
        if (!(d.parFlags & ParFlags::kTransfer)) continue;
        for (int k = 0; k < 4; k++) {
            if (d.transferMode[k] == TransferMode::kNone || d.transferModifierId[k] != 0) continue;
            for (size_t j = 0; j < sys.emitters.size(); j++)
                if (sys.emitters[j].element.id == d.transferTarget[k]) em.targets[k] = int(j);
        }
    }

    return sys;
}

void systemPlace(ParticleSystem& sys, const Gear::Mat4& transform) {
    sys.position = {transform.m[12], transform.m[13], transform.m[14]};
    sys.matrix = transform;  // 0x7E9C00 flag 2: the item's matrix (0x4C2B90) and each sub-system's (0x849990)
    for (Emitter& em : sys.emitters) {
        em.objectPos = sys.position;
        em.matrix = transform * em.element.local;
        for (int a = 0; a < 3; a++)
            em.axes[a] = normalizeOrZero({em.matrix.m[a * 4], em.matrix.m[a * 4 + 1], em.matrix.m[a * 4 + 2]});
    }
}

void systemPrewarm(ParticleSystem& sys, f32 step) {
    // Prewarm (mf32_SimTimeInit): the frame function catches up in steps of at most 1/30 s,
    // each emitter for its own time, in element order.
    f32 longest = 0;
    for (const Emitter& e : sys.emitters) longest = std::max(longest, e.def->simTimeInit);
    for (f32 t = 0; t < longest; t += step)
        for (Emitter& e : sys.emitters)
            if (t < e.def->simTimeInit) emitterStep(sys, e, step);
}

void systemStep(ParticleSystem& sys, f32 dt) {
    for (Emitter& e : sys.emitters) emitterStep(sys, e, dt);

    // 0x4E6D60, after the update: the .par's global size reaches the generators (quads only),
    // so the first step runs at 1
    if (!sys.stepped)
        for (Emitter& e : sys.emitters)
            if (e.def->renderType == 0 || e.def->renderType == 1) e.scale = sys.globalSize;
    sys.stepped = true;
    sys.lastStep = dt;
}

namespace {
bool oldOrder() {
    static const bool old = Gear::switchGet("ZD_PARTICLE_OLD_ORDER") != nullptr;
    return old;
}
}  // namespace

Gear::Vec3 itemCentre(const ParticleSystem& sys) {
    return oldOrder() ? sys.position : LyN::K3D::volumeCenter(sys.volume, sys.matrix);
}

Gear::Vec3 meshItemCentre(const ParticleSystem& sys, const Emitter& emitter) {
    if (oldOrder()) return sys.position;

    // 0x4E6330's tail gives the mesh item the emitter's matrix (+0x214) for an emitter-space emitter; the
    // item's own is the identity (0x490850: DAT_00DB9260)
    if (emitter.element.flags & ElementFlags::kEmitterSpace) return LyN::K3D::volumeCenter(sys.volume, emitter.matrix);
    return LyN::K3D::volumeCenter(sys.volume, Gear::Mat4::identity());
}

ParticleWorld::ParticleWorld(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    const LyN::BigFile::Library& lib = assets.library();
    EmitterDefs defs;
    for (const LyN::K3D::SceneParticles& sp : scene.particles) {
        if (sp.scripted) {  // driven by gamecode (started, stopped and tuned by script)
            skippedScripted++;
            continue;
        }

        try {
            auto bytes = lib.read(sp.parKey);
            if (!bytes) throw Gear::LoadError("not in any archive");
            const ParticleSystemDef def = parseParticleSystem(LyN::Resource::Resource(std::move(*bytes)));

            // 0x759960: a PAR without its apply flag is not self-starting.
            // A script that later applies it resolves the level object and runs
            // its Modifier; do not also start a permanent scene copy here.
            if ((def.modifierFlags & 5) != 5) {
                skippedScripted++;
                continue;
            }

            bool emitting = false;
            for (const ParticleElement& el : def.elements) emitting |= (el.flags & ElementFlags::kEmitting) != 0;
            if (!emitting) {
                skippedNotEmitting++;
                continue;
            }

            ParticleSystem sys =
                systemMake(def, sp.objectKey, sp.parKey, sp.transform, assets, defs, true, sp.objectKey);
            if (sys.emitters.empty()) continue;
            attached_ |= sp.fatherKey != 0;

            // The item's volume object: as made (0xB6EF90) unless the object was prepared before its first flush
            // (k3d::BuildActivity), then the item's box (0x538730, 0x538C70)
            Prepared prep;
            prep.sectors = sp.sectors;
            prep.applied = sp.applied;
            prep.activeAlways = sp.activeAlways;
            prep.data = assets.particleVolume(sp.parKey);
            static const bool asMade = Gear::switchGet("ZD_NO_PARTICLE_VOLUMES") != nullptr;  // (K3D/ObjectVolume.cpp)
            if (sp.boxAtLoad && prep.data && !asMade) {
                sys.volume = boxVolume(prep.data->box);
                prep.prepared = true;
            }

            systems_.push_back(std::move(sys));
            prepared_.push_back(std::move(prep));
        } catch (const std::exception& e) {
            failed++;
            Gear::logCoded("PAR", Gear::Severity::Warning, 9002, "particle system $k%08X (%s): %s", sp.parKey,
                           lib.nameOf(sp.parKey).c_str(), e.what());
        }
    }

    for (ParticleSystem& sys : systems_) systemPrewarm(sys, kStep);
    size_t emitters = 0;
    for (const ParticleSystem& s : systems_) emitters += s.emitters.size();
    LOG_INFO("particles: %zu systems (%zu emitters) start on their own; %zu scripted, %zu not emitting, %zu failed",
             systems_.size(), emitters, skippedScripted, skippedNotEmitting, failed);
}

size_t ParticleWorld::particleCount() const {
    size_t n = 0;
    for (const ParticleSystem& s : systems_)
        for (const Emitter& e : s.emitters) n += e.particles.size();
    return n;
}

void ParticleWorld::placeObjects(const std::vector<LyN::K3D::ObjectPlacement>& placements) {
    if (!attached_) return;
    for (ParticleSystem& sys : systems_)
        for (const LyN::K3D::ObjectPlacement& p : placements)
            if (sys.objectKey == p.objectKey) {
                systemPlace(sys, p.transform);
                break;
            }
}

void ParticleWorld::update(f32 dt) {
    carry_ += dt;
    while (carry_ >= kStep) {
        carry_ -= kStep;
        for (ParticleSystem& sys : systems_) systemStep(sys, kStep);
    }
}

void ParticleWorld::prepare(const SectorGate& active) {
    // 0x63B9C0: an object the gate (0x602FE0) passes has its modifiers' vt+0x3C called (0x63D8B0): the particle
    // system's hands its box on (0x7E9B60 -> 0x7596F0 -> 0x538730, 0x538C70), once (Particles/ParticleVolume.h). The
    // gate's other tests, the object's applied bit, are the scene's `applied`.
    static const bool asMade = Gear::switchGet("ZD_NO_PARTICLE_VOLUMES") != nullptr;
    if (asMade) return;
    for (size_t i = 0; i < systems_.size(); i++) {
        Prepared& p = prepared_[i];
        if (p.prepared || !p.applied || !p.data || (p.data->modifierFlags & 1) == 0) continue;
        if (!active(p.sectors, p.activeAlways ? 0x40000u : 0u)) continue;
        systems_[i].volume = boxVolume(p.data->box);
        p.prepared = true;
    }
}

std::vector<const ParticleSystem*> ParticleWorld::list() const {
    std::vector<const ParticleSystem*> l;
    l.reserve(systems_.size());
    for (const ParticleSystem& s : systems_) l.push_back(&s);
    return l;
}

void ParticleWorld::build(Gear::Vec3 camPos, Gear::Vec3 camRight, Gear::Vec3 camUp, Gear::Vec3 camForward,
                          std::vector<ParticleVertex>& vertices, std::vector<ParticleBatch>& batches) const {
    quadsBuild(list(), camPos, camRight, camUp, camForward, vertices, batches);
}

void ParticleWorld::buildMeshes(std::vector<MeshParticle>& out) const { meshesBuild(list(), out); }

}  // namespace LyN::Particles
