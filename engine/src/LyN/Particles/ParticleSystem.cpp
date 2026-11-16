#include "Particles/ParticleSystem.h"

#include <algorithm>
#include <cstdlib>
#include <bit>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "Math/matrix.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::Particles {
namespace {

constexpr f32 kTwoPi = 6.2831855f;
constexpr u32 kMaxParticles = 1000;      // FUN_00490580's cap (255 for mesh particles)
constexpr u32 kMaxMeshParticles = 255;

Gear::Vec3 normalizeOrZero(Gear::Vec3 v) {
    const f32 l = Gear::length(v);
    return l > 0 ? v * (1.0f / l) : Gear::Vec3{};
}

bool nonZero(Gear::Vec3 v) { return v.x != 0 || v.y != 0 || v.z != 0; }

Gear::Vec3 transformVector(const Gear::Mat4& m, Gear::Vec3 v) {
    const Gear::Vec3 o = m.transformPoint({});
    return m.transformPoint(v) - o;
}

// Flags stored in float slots are tested as raw bits (test byte ptr [slot], 1): 1.0f reads as off,
// the integer 1 (a denormal) as on.
u32 bitsOf(f32 v) { return std::bit_cast<u32>(v); }

// FUN_00b60620: a colour lerp, per byte.
u32 lerpColor(u32 a, u32 b, f32 t) {
    u32 out = 0;
    for (int k = 0; k < 4; k++) {
        const f32 ca = f32((a >> (8 * k)) & 0xFF), cb = f32((b >> (8 * k)) & 0xFF);
        out |= u32(std::clamp(int((cb - ca) * t + ca), 0, 255)) << (8 * k);
    }

    return out;
}

// Rodrigues rotation of v about the unit axis n (FUN_00b6c420).
Gear::Vec3 rotateAbout(Gear::Vec3 v, Gear::Vec3 n, f32 angle) {
    const f32 c = std::cos(angle), s = std::sin(angle);
    return v * c + Gear::cross(n, v) * s + n * (Gear::dot(n, v) * (1 - c));
}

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

// The simulation's steps (the generator's), on one emitter of a system.
void emitterStep(ParticleSystem& sys, Emitter& e, f32 dt);
void spawn(Emitter& e, u32 count, f32 dt, const TransferRecord* record = nullptr);
bool updateParticle(ParticleSystem& sys, Emitter& e, Particle& p, f32 dt, const Gear::Mat4* movement);
void contact(ParticleSystem& sys, Emitter& e, Particle& p, int slot, Gear::Vec3 normal, f32 dt);
void send(ParticleSystem& sys, Emitter& e, int k, Particle& p, Gear::Vec3 normal, f32 dt);

// The engine's LCG (0x4E60A0): seed = (seed * 0xF25 + 0x7385) & 0x1FFFF, value (seed >> 8) ^ seed.
f32 rnd(Emitter& e) {
    e.seed = (e.seed * 0xF25 + 0x7385) & 0x1FFFF;
    return f32(((e.seed >> 8) ^ e.seed) & 0x1FFFF) * 7.629453e-06f;
}

f32 rnd(Emitter& e, f32 a, f32 b) { return a + (b - a) * rnd(e); }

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

namespace {

// One step of the frame function (0x538480): the spawn driver (0x4DF4A0 -> 0x4E12A0), then the
// particle update (0x4E6FD0). Emitters step in element order, so a record sent to a later element
// is spawned in the same step, to an earlier one in the next.
void emitterStep(ParticleSystem& sys, Emitter& e, f32 dt) {
    const EmitterDef& d = *e.def;

    // 0x4E6FD0: PAM 0x1000 follows translation; with 0x40 it follows rotation too.
    // Newly spawned particles are already at the current emitter position.
    // 0x4E6FD0 -> 0xB64930 compares the old and new emitter matrices at 1e-6.
    bool moved = false;
    for (int i = 0; i < 16; i++) moved |= std::fabs(e.matrix.m[i] - e.steppedMatrix.m[i]) > 1e-6f;
    Gear::Mat4 delta;
    const bool follow = moved && (d.parFlags & ParFlags::kFollowTranslation);
    if (follow) {
        if (d.parFlags & ParFlags::kLocalSpace) {
            delta = LyN::Math::mul(LyN::Math::invertAffine(e.steppedMatrix), e.matrix);
        } else {
            // 0x4E6FD0, !0x40 && 0x1000: add generator +0x498..+0x4A0 to position
            // after motion. The Molotov's Fire1.pam uses precisely this branch.
            delta = Gear::Mat4::identity();
            for (int axis = 0; axis < 3; ++axis)
                delta.m[12 + axis] = e.matrix.m[12 + axis] - e.steppedMatrix.m[12 + axis];
        }
    }

    e.steppedMatrix = e.matrix;

    // The spawn driver takes every queued record. With ParFlags::kTransferOnly the emitter never
    // emits on its own; InTransfert 2 (all shipped receivers) spawns one particle per record, the
    // oldest first. Records sent to other emitters are dropped.
    std::vector<TransferRecord> records;
    records.swap(e.inbox);
    if (!(e.element.flags & ElementFlags::kEmitting)) {
        // Not emitting (0x4DF4A0's first branch): asked to stop (element flag 8: the PAR modifier's
        // MDF_Seti 0x3D, PAR_SubFX_Seti's 0x3D), its emission is over (state 4, unless past it),
        // and dead once it has no particle left (state 5); otherwise it waits. The scene's
        // self-starting elements all emit.
        if (e.element.flags & ElementFlags::kStopRequested) {
            if (e.state <= 3) e.state = 4;
            if (e.particles.empty()) e.state = 5;
        }
    } else if (d.parFlags & ParFlags::kTransferOnly) {
        if (d.inTransfer == 2) {
            for (const TransferRecord& r : records) {
                if (e.particles.size() >= e.capacity) break;

                // 0x4E12A0 with the record: an emitter whose emission is over spawns nothing (and
                // is dead without particles)
                if (e.state >= 4) {
                    if (e.particles.empty()) e.state = 5;
                    break;
                }

                e.age = r.parent.transferTime;  // gen+0x68 = the record's +0x108
                e.state = 1;
                spawn(e, 1, dt, &r);
            }
        }  // InTransfert 0 and 1 (adopting the parent) aren't in the shipped data
    } else if (e.state >= 4) {
        // 0x4E12A0's start: the emission over, the emitter is dead (state 5) at the first step that
        // finds it without particles, before the update
        if (e.particles.empty()) e.state = 5;
    } else {
        e.age += dt;
        const f32 delay = d.delay * e.element.delayFactor;

        if (e.age >= delay) {
            // FUN_004DF7C0: the rate (the rate-vs-speed curve at the emitter's speed, 0 here)
            f32 rate = d.nbPerSec * e.element.freqFactor;
            if (e.curves[kCurveRateVsSpeed]) rate *= e.curves[kCurveRateVsSpeed]->evaluate(0);
            u32 n = 0;
            if (rate >= 0) {
                // FUN_004DF860
                if (d.emissionMode == 0) {
                    e.accumulator += dt;
                    if (d.burstCount == 0 || e.spawned < u32(d.perBurst) * d.burstCount) {
                        if (e.accumulator >= d.burstInterval) {
                            e.accumulator -= d.burstInterval;
                            n = d.perBurst;
                        } else if (e.state == 0) {
                            n = d.perBurst;
                        }
                    } else {
                        e.state = 4;
                    }
                } else {
                    const f32 life = d.emitterLifeTime * e.element.lifeTimeFactor;
                    e.invEmitterLife = life != 0 ? 1.0f / life : 1.0f;
                    if (life == 0 || e.age - delay < life) {
                        if (std::fabs(rate) > 1e-7f) {
                            e.emitAge += dt;
                            if (const auto& c = e.curves[kCurveRate]) {
                                const f32 wrap = c->maxX;
                                rate *= c->evaluate(wrap > 0 ? std::fmod(e.emitAge, wrap) : e.emitAge);
                            }

                            const f32 x = dt * rate + e.accumulator;
                            n = u32(std::max(x, 0.0f));
                            e.accumulator = x - f32(n);
                        }
                    } else {
                        e.state = 4;
                    }
                }

                const u32 live = u32(e.particles.size());
                n = std::min(n, e.capacity > live ? e.capacity - live : 0u);
                if (n > 0) {
                    e.state = 1;
                    spawn(e, n, dt);
                }
            }
        }
    }

    for (size_t i = 0; i < e.particles.size();) {
        if (updateParticle(sys, e, e.particles[i], dt, follow ? &delta : nullptr)) {
            i++;
        } else {
            e.particles.erase(e.particles.begin() + ptrdiff_t(i));
        }
    }
}

// FUN_004E12A0: n new particles; with a record, one particle from a parent's transfer.
void spawn(Emitter& e, u32 count, f32 dt, const TransferRecord* record) {
    const EmitterDef& d = *e.def;
    const PhaseDef& ph = d.phases[0];
    const f32 emitterTime = e.invEmitterLife * e.age;

    auto emitterCurve = [&](int c, f32 fallback) {
        return e.curves[c] ? e.curves[c]->evaluate(emitterTime) : fallback;
    };

    // ParFlags::kAtParent: the emitter's position (gen+0x294) is the parent's for this spawn
    Gear::Mat4 matrix = e.matrix;
    if (record && (d.parFlags & ParFlags::kAtParent)) {
        matrix.m[12] = record->parent.pos.x;
        matrix.m[13] = record->parent.pos.y;
        matrix.m[14] = record->parent.pos.z;
    }

    const Gear::Vec3 emitterPos{matrix.m[12], matrix.m[13], matrix.m[14]};
    const Gear::Vec3 X = e.axes[0], Y = e.axes[1], Z = e.axes[2];
    for (u32 k = 0; k < count; k++) {
        Particle p;
        e.spawned++;

        // FUN_004E60A0: lifetime and palette
        f32 life = rnd(e, ph.timeMin, ph.timeMax);
        if (ph.curves[kPhaseLifetime].valid) {
            const f32 u = ph.curves[kPhaseLifetime].eval(rnd(e));
            life = u * (ph.timeMax - ph.timeMin) + ph.timeMin;
        }

        life = std::max(life, 1e-4f);
        p.remaining = life;
        p.invLife = 1.0f / life;
        for (int j = 0; j < 8; j++)
            p.palette[j] = (d.parFlags & ParFlags::kRandomColor) ? lerpColor(ph.colorMin[j], ph.colorMax[j], rnd(e))
                                                                 : ph.colorMin[j];

        // FUN_004E5B30: the start state
        u32 color =
            (d.parFlags & ParFlags::kRandomColor) ? lerpColor(ph.colorMin[0], ph.colorMax[0], rnd(e)) : ph.colorMin[0];
        if (e.curves[kCurveAlpha]) {
            const f32 a = std::clamp(f32(color >> 24) * emitterCurve(kCurveAlpha, 1), 0.0f, 255.0f);
            color = (color & 0xFFFFFF) | (u32(a) << 24);
        }

        p.startColor = color;
        p.startSize[0] = rnd(e, ph.sizeMin[0], ph.sizeMax[0]);
        if (d.parFlags & ParFlags::kSquare) {
            p.startSize[1] = p.startSize[0];
        } else {
            p.startSize[1] = rnd(e, ph.sizeMin[1], ph.sizeMax[1]);
            if (d.renderType == 2 || d.renderType == 3) p.startSize[2] = rnd(e, ph.sizeMin[2], ph.sizeMax[2]);
        }

        p.startSize[0] *= emitterCurve(kCurveSizeX, 1);
        p.startSize[1] *= emitterCurve(kCurveSizeY, 1);
        f32 uv[4] = {0, 0, 1, 1};  // u0, v0, u1, v1 (v counts up from the bottom)
        const f32 divX = f32(std::max<u16>(ph.uvDivX, 1)), divY = f32(std::max<u16>(ph.uvDivY, 1));
        if (ph.uvMode == 1 || ph.uvMode == 2) {
            f32 col = ph.uvFirstX, row = ph.uvFirstY;
            if (ph.uvMode == 2) {
                const u32 n = std::min(u32(rnd(e) * divX * divY), u32(divX * divY) - 1);
                col = f32(n % u32(divX));
                row = f32(n / u32(divX));
            }

            uv[0] = col / divX;
            uv[2] = uv[0] + 1.0f / divX;
            uv[3] = 1.0f - row / divY;
            uv[1] = 1.0f - (row + 1.0f) / divY;
        }

        if (((ph.uvFlags & 1) && rnd(e) < 0.5f) || (ph.uvFlags & 4)) std::swap(uv[0], uv[2]);
        if (((ph.uvFlags & 2) && rnd(e) < 0.5f) || (ph.uvFlags & 8)) std::swap(uv[1], uv[3]);
        std::copy(uv, uv + 4, p.uv);
        std::copy(p.startSize, p.startSize + 3, p.size);
        p.color = p.startColor;

        // The position on the shape (emitter space), then into the world.
        const f32* c = d.shapeCenter;
        Gear::Vec3 local{c[0], c[1], c[2]};
        const bool surface = (d.parFlags & ParFlags::kSurface) != 0;
        auto radius = [&]() { return surface ? d.radius : rnd(e, d.radiusMin, d.radius); };

        switch (d.shape) {
            case 1: {  // box: volume (mode 0) or the plane through the centre (modes 1..3)
                const f32 lo[3] = {c[0] + d.boxMin[0], c[1] + d.boxMin[1], c[2] + d.boxMin[2]};
                const f32 hi[3] = {c[0] + d.boxMax[0], c[1] + d.boxMax[1], c[2] + d.boxMax[2]};
                f32 q[3];

                for (int a = 0; a < 3; a++) q[a] = rnd(e, lo[a], hi[a]);
                if (d.shapeMode == 0) {
                    if (surface) {  // on a face
                        const int a = std::min(int(rnd(e) * 3.0f), 2);
                        q[a] = rnd(e) < 0.5f ? lo[a] : hi[a];
                    } else if (d.radiusMin > 0) {  // the shell outside the box scaled by RadiusMin
                        const int a = std::min(int(rnd(e) * 3.0f), 2);
                        const bool top = rnd(e) < 0.5f;
                        const f32 inner = c[a] + (top ? d.boxMax[a] : d.boxMin[a]) * d.radiusMin;

                        q[a] = rnd(e, inner, top ? hi[a] : lo[a]);
                    }
                } else {
                    const int fixed = d.shapeMode - 1;  // mode 1: x = centre, 2: y, 3: z
                    q[fixed] = c[fixed];
                    if (surface) {  // on an edge
                        const int a = (fixed + 1 + (rnd(e) < 0.5f ? 0 : 1)) % 3;
                        q[a] = rnd(e) < 0.5f ? lo[a] : hi[a];
                    }
                }

                local = {q[0], q[1], q[2]};
                break;
            }
            case 2: {  // disc in the YZ (mode 1), XZ (2) or XY (3) plane
                const f32 ang = rnd(e) * kTwoPi, r = radius();
                const Gear::Vec3 A = d.shapeMode == 1 ? Gear::Vec3{0, 1, 0} : Gear::Vec3{1, 0, 0};
                const Gear::Vec3 B = d.shapeMode == 3 ? Gear::Vec3{0, 1, 0} : Gear::Vec3{0, 0, 1};

                local = local + A * (r * std::cos(ang)) + B * (r * std::sin(ang));
                break;
            }
            case 3:
            case 4: {  // sphere; hemisphere (z >= 0)
                const bool hemi = d.shape == 4;
                const f32 a = rnd(e) * (hemi ? kTwoPi * 0.5f : kTwoPi);
                const f32 b = rnd(e, -kTwoPi * 0.25f, kTwoPi * 0.25f), r = radius();
                const f32 ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);

                local = hemi ? local + Gear::Vec3{r * ca * cb, r * sb, r * sa * cb}
                             : local + Gear::Vec3{r * ca * cb, r * sa * cb, r * sb};
                break;
            }
            case 5: {  // cylinder about z, height centred
                const f32 ang = rnd(e) * kTwoPi, r = radius();
                local =
                    local + Gear::Vec3{r * std::cos(ang), r * std::sin(ang), rnd(e, -0.5f * d.height, 0.5f * d.height)};
                break;
            }
            default:  // point; mesh points (shape 6) aren't loaded: the centre
                break;
        }

        if (e.positionCurve) local = local * e.positionCurve->evaluate(emitterTime);
        p.pos = matrix.transformPoint(local);

        // FUN_004E4B10: the velocity by speed type
        const Gear::Vec3 centre = d.shape <= 4 ? matrix.transformPoint({c[0], c[1], c[2]}) : emitterPos;
        const f32 speed = rnd(e, d.speedMin, d.speedMax);
        switch (d.speedType) {
            case 0:
            case 1:
            case 2:
            case 3:
            case 4:
            case 5: {
                // FUN_004E6DC0: the main axis and the two across it
                static const int kMain[6] = {0, 1, 2, 0, 1, 2};
                Gear::Vec3 axis[3] = {X, Y, Z};
                Gear::Vec3 main = axis[kMain[d.speedType]], p1, p2;

                switch (d.speedType) {
                    case 0:
                        p1 = Y, p2 = Z;
                        break;
                    case 1:
                        p1 = X, p2 = Z;
                        break;
                    case 2:
                        p1 = X, p2 = Y;
                        break;
                    case 3:
                        main = X * -1.0f, p1 = Y, p2 = Z * -1.0f;
                        break;
                    case 4:
                        main = Y * -1.0f, p1 = X, p2 = Z * -1.0f;
                        break;
                    default:
                        main = Z * -1.0f, p1 = X, p2 = Y * -1.0f;
                        break;
                }

                const bool dx = e.curves[kCurveSpawnDirX] != nullptr, dy = e.curves[kCurveSpawnDirY] != nullptr;
                if (dx) main.x += emitterCurve(kCurveSpawnDirX, 0);
                if (dy) {
                    main.y += emitterCurve(kCurveSpawnDirY, 0);
                    main.z += emitterCurve(kCurveSpawnDirY, 0);  // +0x21C read again for z
                }

                if (dx || dy) main = normalizeOrZero(main);
                const f32 cone = emitterCurve(kCurveCone, 1);
                if (d.speedAngle1 == 0 && d.speedAngle2 == 0) {
                    p.vel = main * speed;
                } else {
                    const f32 a = rnd(e, -d.speedAngle1, d.speedAngle1) * cone;
                    const f32 b = rnd(e, -d.speedAngle2, d.speedAngle2) * cone;
                    p.vel = main * (std::cos(a) * speed * std::cos(b)) + p1 * (std::sin(a) * speed * std::cos(b)) +
                            p2 * (std::sin(b) * speed);
                }

                break;
            }
            case 6:
                p.vel = normalizeOrZero({rnd(e) * 2 - 1, rnd(e) * 2 - 1, rnd(e) * 2 - 1}) * speed;
                break;
            case 7:
            case 0xD: {  // radial, out (7) or in (0xD)
                const Gear::Vec3 r = p.pos - centre;
                const f32 l = Gear::length(r);
                p.vel = l != 0 ? r * ((d.speedType == 0xD ? -speed : speed) / l) : Gear::Vec3{};
                break;
            }
            case 0xE: {  // physical: along the emitter's Z, around it and away from its centre
                p.radial = normalizeOrZero(p.pos - centre);
                const Gear::Vec3 axis = Z;
                p.vel = axis * rnd(e, d.physAxial[0] - d.physAxial[1], d.physAxial[0] + d.physAxial[1]);
                p.vel = p.vel + Gear::cross(axis, p.radial) * rnd(e, d.physTangential[0] - d.physTangential[1],
                                                                  d.physTangential[0] + d.physTangential[1]);
                p.vel = p.vel + p.radial * rnd(e, d.physRadial[0] - d.physRadial[1], d.physRadial[0] + d.physRadial[1]);

                break;
            }
            case 9:  // from a record: along the contact normal at the parent's speed
                if (record) p.vel = record->normal * Gear::length(record->parent.vel);
                break;
            case 10:  // from a record: the parent's velocity
                if (record) p.vel = record->parent.vel;
                break;
            default:  // mesh normals (8), cones about the record (0xB, 0xC), towards the camera (0xF): not modelled
                break;
        }

        p.velStart = p.vel;
        if (e.curves[kCurveSpeedBoost]) {
            p.boostPrev = e.curves[kCurveSpeedBoost]->evaluate(dt);
            p.vel = p.vel * p.boostPrev;
        }

        p.dir = normalizeOrZero(p.vel);

        // Rotation; mesh particles also tumble about y and z (the emitter matrix's Euler angles,
        // 0xB62440, would be added to the start angles: static emitters aren't turned)
        p.angularSpeed = rnd(e, d.angleMin, d.angleMax);
        if (d.renderType == 2) {
            p.tumble[0] = rnd(e, d.angleInitMin, d.angleInitMax);
            p.tumble[1] = rnd(e, d.angleInitMin, d.angleInitMax);
            p.tumbleSpeed[0] = rnd(e, d.angleOther[0], d.angleOther[1]);
            p.tumbleSpeed[1] = rnd(e, d.angleOther[2], d.angleOther[3]);
            if (!d.meshes.empty()) p.mesh = u8(u32(rnd(e) * 131071.0f) % d.meshes.size());
        }

        if (record && (d.parFlags & ParFlags::kParentAngularSpeed)) p.angularSpeed = record->parent.angularSpeed;
        p.angle = rnd(e, d.angleInitMin, d.angleInitMax);
        if (e.curves[kCurveAngularSpeed]) p.angle += e.curves[kCurveAngularSpeed]->evaluate(dt) * p.angularSpeed * dt;

        // Acceleration
        if (d.speedType == 0xE) {
            for (int a = 0; a < 3; a++) {
                const f32 v = rnd(e, d.axialAcc[a] - d.deltaAxialAcc[a], d.axialAcc[a] + d.deltaAxialAcc[a]);
                (a == 0 ? p.acc.x : a == 1 ? p.acc.y : p.acc.z) = v;
            }

            p.acc = p.acc + p.radial * rnd(e, d.radialAcc[0] - d.radialAcc[1], d.radialAcc[0] + d.radialAcc[1]);
        } else {
            p.acc = {rnd(e, d.accMin[0], d.accMax[0]), rnd(e, d.accMin[1], d.accMax[1]),
                     rnd(e, d.accMin[2], d.accMax[2])};
        }

        p.acc = p.acc * emitterCurve(kCurveAccelSpawn, 1);
        if (record && (d.parFlags & ParFlags::kParentAcceleration) && d.speedType != 0xE) p.acc = record->parent.acc;

        // 0x4E12A0, element +0x524 & 0x200: the quad builder applies the live
        // emitter matrix at draw time. Position, velocity and direction are stored local.
        if (e.element.flags & ElementFlags::kEmitterSpace) {
            const Gear::Mat4 inv = LyN::Math::invertAffine(e.matrix);
            p.pos = inv.transformPoint(p.pos);
            p.vel = transformVector(inv, p.vel);
            p.dir = transformVector(inv, p.dir);
        }

        e.particles.push_back(p);
    }
}

// FUN_004DF320: queue a record of the particle into transfer slot k's target.
void send(ParticleSystem& sys, Emitter& e, int k, Particle& p, Gear::Vec3 normal, f32 dt) {
    if (e.targets[k] < 0) return;
    sys.emitters[size_t(e.targets[k])].inbox.push_back({p, normal});
    p.transferTime += dt;
}

// FUN_004E6B40: a particle touched constraint slot `slot` with this normal.
void contact(ParticleSystem& sys, Emitter& e, Particle& p, int slot, Gear::Vec3 normal, f32 dt) {
    const EmitterDef& d = *e.def;
    if (d.phases[0].flags & 0x20) p.remaining = -1.0f;  // the phase dies on contact
    if (d.parFlags & ParFlags::kContactFriction) {  // 0x4E11B0
        p.vel.x *= std::exp(-d.contactFriction[0] * dt);
        p.vel.y *= std::exp(-d.contactFriction[1] * dt);
        p.vel.z *= std::exp(-d.contactFriction[2] * dt);
        p.angularSpeed *= std::exp(-d.contactFrictionAngular * dt);
    }

    if (d.contactDeflection != 0)
        p.vel = rotateAbout(p.vel, {0, 0, 1}, rnd(e, -d.contactDeflection, d.contactDeflection));
    const bool still = !nonZero(p.vel);
    auto stick = [&]() {  // 0x4E4120
        f32* v[3] = {&p.vel.x, &p.vel.y, &p.vel.z};
        for (int c = 0; c < 3; c++)
            if (*v[c] != 0 && std::fabs(*v[c]) < d.contactLimitSpeed[c]) *v[c] = 0;
        if (std::fabs(p.angularSpeed) < d.contactLimitAngular) p.angularSpeed = 0;
    };

    switch (d.contactMode) {
        case 2:
            p.remaining = -1.0f;
            break;
        case 3:
            if (still) p.remaining = -1.0f;
            break;
        case 4:
            stick();
            break;
        case 5:
            stick();
            if (!nonZero(p.vel)) p.remaining = -1.0f;
            break;
        default:
            break;
    }

    if (d.parFlags & ParFlags::kTransfer) {
        for (int k = 0; k < 4; k++) {
            if (e.targets[k] < 0) continue;
            const u32 mode = d.transferMode[k];
            if (mode != u32(slot + 1) && mode != TransferMode::kOnContact) continue;
            for (u32 n = 0; n < d.transferCount[k]; n++) send(sys, e, k, p, normal, dt);
            if (d.parFlags & ParFlags::kKillAfterTransfer) p.remaining = -1.0f;
        }
    }
}

// FUN_004E6FD0 for one particle; false when it dies (one phase: FUN_004E8060 kills it).
bool updateParticle(ParticleSystem& sys, Emitter& e, Particle& p, f32 dt, const Gear::Mat4* movement) {
    const EmitterDef& d = *e.def;
    const PhaseDef& ph = d.phases[0];
    const bool transfers = (d.parFlags & ParFlags::kTransfer) != 0;

    if (!(dt <= p.remaining)) {
        // FUN_004E8060, the last phase over: the death transfers, then the particle goes
        if (transfers) {
            for (int k = 0; k < 4; k++)
                if (d.transferMode[k] == TransferMode::kOnDeath)
                    for (u32 n = 0; n < d.transferCount[k]; n++) send(sys, e, k, p, {0, 0, 1}, dt);
        }

        return false;
    }

    // FUN_004E9030: continuous transfers, before the motion (one record per whole unit)
    if (transfers) {
        const f32 age01 = p.elapsed * p.invLife;
        for (int k = 0; k < 4; k++) {
            if (d.transferMode[k] != TransferMode::kContinuous || e.targets[k] < 0) continue;
            const f32 rate = e.transferCurves[k] ? e.transferCurves[k]->evaluate(age01) : d.transferRate[k];
            if (d.transferRandom[k] == 0) {
                f32 acc = p.transferAccum + rate * dt;
                for (; acc >= 1.0f; acc -= 1.0f) send(sys, e, k, p, {0, 0, 1}, dt);
                p.transferAccum = acc;
            } else {
                f32 f = (rnd(e) + 0.5f) * rate * dt;
                for (; f >= 1.0f; f -= 1.0f) send(sys, e, k, p, {0, 0, 1}, dt);
                if (rnd(e) < f) send(sys, e, k, p, {0, 0, 1}, dt);
            }
        }
    }

    p.remaining -= dt;
    p.elapsed += dt;
    p.age += dt;
    const f32 t = (ph.flags & 0x40) ? p.elapsed / ph.timeMax : p.elapsed * p.invLife;
    auto slot = [&](int s, f32 fallback) { return ph.curves[s].valid ? ph.curves[s].eval(t) : fallback; };
    const f32 scale = e.scale;  // the generator's +0x94: the .par's global size

    // 0x4E6FD0 rotates +0x40 and +0x7C before the motion, only on a matrix change
    // and only for particles which existed before this step.
    if (movement && !p.fresh && (d.parFlags & ParFlags::kLocalSpace)) {
        p.vel = transformVector(*movement, p.vel);
        p.acc = transformVector(*movement, p.acc);
    }

    if (d.speedType == 0xE) {  // FUN_004E82A0
        p.vel = p.vel + p.acc * dt;
        if (e.curves[kCurveSpeedBoost]) {
            const f32 b = e.curves[kCurveSpeedBoost]->evaluate(p.elapsed);
            p.vel = p.vel + p.velStart * (b - p.boostPrev);
            p.boostPrev = b;
        }

        const Gear::Vec3 move = p.vel;
        p.dir = normalizeOrZero(move);
        p.vel.z -= rnd(e, d.gravity[0] - d.gravity[1], d.gravity[0] + d.gravity[1]) * dt;
        p.pos = p.pos + move * (scale * dt);
    } else {
        if (nonZero(p.acc)) p.vel = p.vel + p.acc * (slot(kPhaseAccel, 1) * dt);  // FUN_004E8BA0
        if (nonZero(p.vel)) {  // FUN_004E8680
            const Gear::Vec3 move = p.vel * slot(kPhaseSpeed, 1);
            p.dir = normalizeOrZero(move);
            p.pos = p.pos + move * (scale * dt);
        }
    }

    // FUN_004E84F0: position offsets
    if (ph.curves[kPhaseOffsetX].valid) p.pos.x += ph.curves[kPhaseOffsetX].eval(t);
    if (ph.curves[kPhaseOffsetY].valid) p.pos.y += ph.curves[kPhaseOffsetY].eval(t);
    if (ph.curves[kPhaseOffsetZ].valid) p.pos.z += ph.curves[kPhaseOffsetZ].eval(t);

    // 0x4E6FD0, +0x274 & 0x1040: after the motion and phase offsets, move the
    // existing particle from the old emitter frame to the current one.
    if (movement && !p.fresh) p.pos = movement->transformPoint(p.pos);
    p.fresh = false;

    // FUN_004E7EB0: rotation
    if (p.angularSpeed != 0) {
        f32 w = p.angularSpeed;
        if (e.curves[kCurveAngularSpeed]) w *= e.curves[kCurveAngularSpeed]->evaluate(p.elapsed);
        w *= slot(kPhaseAngularSpeed, 1);
        if (ph.curves[kPhaseAngularAdd].valid) w += ph.curves[kPhaseAngularAdd].eval(t);
        p.angle += w * dt;
    }

    if (d.renderType == 2) {
        p.tumble[0] += p.tumbleSpeed[0] * dt;
        p.tumble[1] += p.tumbleSpeed[1] * dt;
    }

    // FUN_004E35E0: appearance over the normalised age
    const f32 age01 = p.elapsed * p.invLife;
    auto paletteAt = [&](const BakedCurve& c, f32& f) {
        const f32 x = std::clamp(c.eval(age01), 0.0f, 7.0f);
        const int i = int(x);
        f = x - f32(i);
        return i;
    };

    u32 color = p.color;
    if (ph.curves[kPhaseColor].valid) {
        f32 f;
        const int i = paletteAt(ph.curves[kPhaseColor], f);
        const u32 a = p.palette[i], b = p.palette[std::min(i + 1, 7)];

        color = (color & 0xFF000000) | (lerpColor(a, b, f) & 0xFFFFFF);
    }

    if (ph.curves[kPhaseAlpha].valid) {
        f32 f;
        const int i = paletteAt(ph.curves[kPhaseAlpha], f);
        const f32 a = f32(p.palette[i] >> 24), b = f32(p.palette[std::min(i + 1, 7)] >> 24);

        color = (color & 0xFFFFFF) | (u32(std::clamp(int(std::lround((b - a) * f + a)), 0, 255)) << 24);
    }

    p.color = color;
    for (int k = 0; k < 3; k++) {
        const BakedCurve& c = ph.curves[kPhaseSizeX + k];
        p.size[k] = p.startSize[k] * (c.valid ? c.eval(age01) : 1.0f);
    }

    // FUN_004E9700: UV over life, tile range mode
    if (ph.uvMode == 1) {
        const f32 u = d.uvAnimRate != 0 ? p.age * d.uvAnimRate * 0.016666668f : age01;
        const u32 divX = std::max<u16>(ph.uvDivX, 1), divY = std::max<u16>(ph.uvDivY, 1);
        const int frames = int((ph.uvLastY - ph.uvFirstY) * divX + ph.uvLastX) - int(ph.uvFirstX) + 1;
        const u32 index = u32(std::max(0, int(std::lround(f32(frames) * u)))) + divX * ph.uvFirstY + ph.uvFirstX;
        const bool mirrorU = p.uv[2] <= p.uv[0] && p.uv[0] != p.uv[2],
                   mirrorV = p.uv[3] <= p.uv[1] && p.uv[1] != p.uv[3];

        p.uv[0] = f32(index % divX) / f32(divX);
        p.uv[2] = p.uv[0] + 1.0f / f32(divX);
        const f32 row = f32(index / divX) / f32(divY);
        p.uv[1] = 1.0f - (row + 1.0f / f32(divY));
        p.uv[3] = 1.0f - row;
        if (mirrorU) std::swap(p.uv[0], p.uv[2]);
        if (mirrorV) std::swap(p.uv[1], p.uv[3]);
    }

    // FUN_004E0500: constraints (slots on in PARFlags bits 24+, off in the phase's bits 8+). The
    // fields are around the object's position, in world axes, and push once per update (no dt).
    if (d.parFlags & ParFlags::kConstraintSlots) {
        const f32 rxy = d.mulSizeX * p.size[0] * scale;
        const f32 rz = d.mulSizeY * ((d.renderType >= 1 && d.renderType <= 3) ? p.size[0] : p.size[1]) * scale;
        const Gear::Vec3 E = e.objectPos;

        for (int i = 0; i < 8; i++) {
            if (!(d.parFlags & (0x1000000u << i)) || (ph.flags & (0x100u << i))) continue;
            const Constraint& c = d.constraints[i];
            const f32* q = c.params;
            auto plane = [&](f32& coord, f32& vel, f32 at, f32 r, bool below, Gear::Vec3 n) {
                if (below ? coord - r < at : at < coord + r) {
                    coord = below ? at + r : at - r;
                    vel = -q[1] * vel;
                    contact(sys, e, p, i, n, dt);
                }
            };

            switch (c.type) {
                case 1:
                    plane(p.pos.x, p.vel.x, q[0], rxy, true, {1, 0, 0});
                    break;
                case 2:
                    plane(p.pos.x, p.vel.x, q[0], rxy, false, {-1, 0, 0});
                    break;
                case 3:
                    plane(p.pos.y, p.vel.y, q[0], rxy, true, {0, 1, 0});
                    break;
                case 4:
                    plane(p.pos.y, p.vel.y, q[0], rxy, false, {0, -1, 0});
                    break;
                case 5:
                case 6: {  // floor, ceiling: relative to the object's height when p2's bit 0 is set
                    const f32 at = q[0] + ((bitsOf(q[2]) & 1) ? E.z : 0.0f);
                    plane(p.pos.z, p.vel.z, at, rz, c.type == 5, {0, 0, c.type == 5 ? 1.0f : -1.0f});
                    break;
                }
                case 7:  // drag
                    p.vel.x *= std::exp(-q[0] * dt);
                    p.vel.y *= std::exp(-q[1] * dt);
                    p.vel.z *= std::exp(-q[2] * dt);
                    if (bitsOf(q[3]) != 0) p.angularSpeed *= std::exp(-q[4] * dt);

                    break;
                case 9: {  // point attractor (0x4E0E60)
                    Gear::Vec3 to = E + Gear::Vec3{q[0], q[1], q[2]} - p.pos;
                    const f32 d2 = Gear::dot(to, to);
                    if (d2 > q[3] * q[3]) break;
                    const f32 f = q[3] < 0.01f ? 1.0f : d2 / (q[3] * q[3]);
                    const bool keepSpeed = bitsOf(q[5]) & 1;
                    const f32 speed = Gear::length(p.vel);

                    p.vel = p.vel + normalizeOrZero(to) * ((1.0f - f) * q[4]);
                    if (keepSpeed) p.vel = normalizeOrZero(p.vel) * speed;
                    break;
                }
                case 11: {  // vortex about an axis (0x4E0B42)
                    const Gear::Vec3 A = E + Gear::Vec3{q[0], q[1], q[2]}, axis{q[3], q[4], q[5]};
                    const Gear::Vec3 rel = p.pos - A;
                    if (Gear::dot(rel, rel) > q[10] * q[10]) break;
                    const Gear::Vec3 unit = normalizeOrZero(axis);
                    const Gear::Vec3 toAxis = A + unit * Gear::dot(rel, unit) - p.pos;
                    const f32 d2 = Gear::dot(toAxis, toAxis);

                    if (d2 > q[6] * q[6]) break;
                    const f32 w = 1.0f - (q[6] < 0.01f ? 1.0f : d2 / (q[6] * q[6]));
                    const bool keepSpeed = bitsOf(q[11]) & 1;
                    const f32 speed = Gear::length(p.vel);
                    const Gear::Vec3 n = normalizeOrZero(toAxis);

                    p.vel = p.vel + n * (q[7] * w);  // pull toward the axis
                    p.vel = p.vel + normalizeOrZero(Gear::cross(n, axis)) * (q[8] * w);  // swirl around it
                    p.vel = p.vel + unit * (q[9] * w);  // push along it
                    if (keepSpeed && speed > 0.001f) p.vel = normalizeOrZero(p.vel) * speed;

                    break;
                }
                default:  // 8 external fields and colliders, 10 flocking, 13 random contact: no shipped
                    break;  // emitter uses them; 12 does nothing
            }
        }

        if (p.remaining == -1.0f) return false;  // killed by a contact: gone at once, no death transfers
    }

    return true;
}

}  // namespace

// FUN_00491010 / 0x492830 with the axes of FUN_00494300.
void quadsBuild(const std::vector<const ParticleSystem*>& systems, Gear::Vec3 camPos, Gear::Vec3 camRight,
                Gear::Vec3 camUp, Gear::Vec3 camForward, std::vector<ParticleVertex>& vertices,
                std::vector<ParticleBatch>& batches) {
    const Gear::Vec3 toCamera = camForward * -1.0f;

    // (the vertices this call adds, counted first: the list grows once instead of by doubling)
    size_t quads = 0;
    for (const ParticleSystem* sp : systems)
        for (const Emitter& e : sp->emitters) {
            if (e.particles.empty() || !e.materialKey || e.def->renderType == 2) continue;
            const EmitterDef& d = *e.def;
            const bool multi = d.quadPoints.size() >= 2 && !(d.parFlags & ParFlags::kSinglePoint);
            quads += e.particles.size() * (multi ? d.quadPoints.size() : 1);
        }
    if (quads) vertices.reserve(vertices.size() + 4 * quads);

    // (the particles of one emitter in drawing order: kept between calls)
    static thread_local std::vector<const Particle*> order;
    for (const ParticleSystem* sp : systems) {
        const ParticleSystem& sys = *sp;
        for (const Emitter& e : sys.emitters) {
            if (e.particles.empty() || !e.materialKey || e.def->renderType == 2) continue;
            const EmitterDef& d = *e.def;
            ParticleBatch b;
            b.emitter = &e;
            b.system = &sys;
            b.mtaKey = e.materialKey;
            b.firstVertex = u32(vertices.size());

            // Each emitter is its own render instance, walked in element order (0x5381E0), all of the system's
            // item; the sort keys the item (itemCentre), the batches share it, which keeps the elements' order
            // inside a system. The centre kept here is the system's position, where the forward lights are picked
            // ([I] the exe's pick for the item isn't traced).
            b.center = sys.position;
            order.clear();
            order.reserve(e.particles.size());
            for (const Particle& p : e.particles) order.push_back(&p);
            if (d.parFlags & ParFlags::kSort) {  // back to front
                std::stable_sort(order.begin(), order.end(), [&](const Particle* a, const Particle* c) {
                    const bool local = (e.element.flags & ElementFlags::kEmitterSpace) != 0;
                    const Gear::Vec3 ap = local ? e.matrix.transformPoint(a->pos) : a->pos;
                    const Gear::Vec3 cp = local ? e.matrix.transformPoint(c->pos) : c->pos;

                    return Gear::length(ap - camPos) > Gear::length(cp - camPos);
                });
            }

            const Gear::Vec3 X = e.axes[0], Y = e.axes[1], Z = e.axes[2];

            // Multi-point quads (0x492830): several quads per particle, offset in world axes
            static const QuadPoint kSingle;
            const bool multi = d.quadPoints.size() >= 2 && !(d.parFlags & ParFlags::kSinglePoint);
            const QuadPoint* points = multi ? d.quadPoints.data() : &kSingle;
            const size_t pointCount = multi ? d.quadPoints.size() : 1;

            for (const Particle* pp : order) {
                const Particle& p = *pp;

                // The .par's global colour, per byte (0x492859)
                u32 color = p.color;
                if (sys.globalColor != 0xFFFFFFFF) {
                    color = 0;
                    for (int c = 0; c < 4; c++) {
                        const u32 a = (p.color >> (8 * c)) & 0xFF, g = (sys.globalColor >> (8 * c)) & 0xFF;
                        color |= u32(std::lround(f32(a * g) / 255.0f)) << (8 * c);
                    }
                }

                for (size_t qi = 0; qi < pointCount; qi++) {
                    const QuadPoint& qp = points[qi];
                    const f32 sx = p.size[0] * e.scale * qp.sizeMul[0], sy = p.size[1] * e.scale * qp.sizeMul[1];
                    const f32 angle = p.angle + qp.angle;
                    Gear::Vec3 right, up, n;

                    switch (d.orientation) {
                        case 1:
                            right = Y, up = Z, n = X;
                            break;
                        case 2:
                            up = Z, n = Y, right = X * -1.0f;
                            break;
                        case 3:
                            right = X, up = Y, n = Z;
                            break;
                        case 4:
                            right = normalizeOrZero({camRight.x, camRight.y, 0});
                            up = {0, 0, 1};
                            n = {right.y, -right.x, 0};
                            break;
                        case 7:
                        case 8:
                        case 9:  // an emitter axis, turned to the camera
                            n = toCamera;
                            up = d.orientation == 7 ? X : d.orientation == 8 ? Z : Y;
                            right = normalizeOrZero(Gear::cross(up, n));
                            break;
                        case 10:  // stretched along the velocity, facing the camera
                            n = toCamera;
                            up = p.dir;
                            right = normalizeOrZero(Gear::cross(up, n));
                            break;
                        case 0xB:
                        case 0xC:
                        case 0xD:  // the velocity within an emitter plane
                            n = d.orientation == 0xB ? X : d.orientation == 0xC ? Y : Z;
                            up = p.dir;
                            right = Gear::cross(up, n);
                            break;
                        case 0xE:  // facing along the motion
                            n = p.dir;
                            if (n.x * n.x >= 0.0002f || n.y * n.y >= 0.0002f) {
                                right = normalizeOrZero(Gear::cross({0, 0, -1}, n));
                                up = Gear::cross(right, n);
                            } else {
                                right = {1, 0, 0}, up = {0, 1, 0};
                            }

                            break;
                        case 0xF:
                            right = {1, 0, 0}, up = {0, 1, 0}, n = {0, 0, 1};
                            break;
                        default:
                            right = camRight, up = camUp, n = toCamera;
                            break;  // 0: camera-facing
                    }

                    right = right * sx;
                    up = up * sy;
                    const Gear::Vec3 worldPos =
                        (e.element.flags & ElementFlags::kEmitterSpace) ? e.matrix.transformPoint(p.pos) : p.pos;
                    Gear::Vec3 pos = worldPos + Gear::Vec3{qp.offset[0], qp.offset[1], qp.offset[2]};

                    if (std::fabs(angle) > 0.001f) {
                        const Gear::Vec3 axis = normalizeOrZero(n);
                        if (d.rotateOffset > 0.01f)
                            pos = pos + normalizeOrZero(rotateAbout(up, axis, -angle)) * d.rotateOffset;
                        right = rotateAbout(right, axis, angle);
                        up = rotateAbout(up, axis, angle);
                    }

                    const f32 px = d.localPivot[0], py = d.localPivot[1];
                    pos = pos + n * d.localPivot[2];
                    const f32 l = -(1.0f + px), r = 1.0f - px, bo = -(1.0f + py), t = 1.0f - py;

                    // Corners and their UVs as the builder writes them: (-r, +u) u0 v1, (-r, -u) u0 v0,
                    // (+r, -u) u1 v0, (+r, +u) u1 v1.
                    const Gear::Vec3 corners[4] = {pos + right * l + up * t, pos + right * l + up * bo,
                                                   pos + right * r + up * bo, pos + right * r + up * t};
                    f32 u0 = p.uv[0], v0 = p.uv[1], u1 = p.uv[2], v1 = p.uv[3];

                    if (qp.flags & 1) std::swap(u0, u1);
                    if (qp.flags & 2) std::swap(v0, v1);
                    const f32 uvs[4][2] = {{u0, v1}, {u0, v0}, {u1, v0}, {u1, v1}};
                    const Gear::Vec3 nn = normalizeOrZero(n);
                    const f32 life = std::max(0.0f, (p.age - sys.lastStep) * p.invLife);

                    for (int k = 0; k < 4; k++) {
                        ParticleVertex v;
                        v.position[0] = corners[k].x, v.position[1] = corners[k].y, v.position[2] = corners[k].z;
                        v.uv[0] = uvs[k][0], v.uv[1] = uvs[k][1];
                        v.normal[0] = nn.x, v.normal[1] = nn.y, v.normal[2] = nn.z;
                        v.life = life;
                        for (int c = 0; c < 4; c++) v.color[c] = u8((color >> (8 * c)) & 0xFF);
                        vertices.push_back(v);
                    }
                }
            }

            b.vertexCount = u32(vertices.size()) - b.firstVertex;
            if (b.vertexCount) batches.push_back(b);
        }
    }
}

// FUN_004E6330: per live particle, a 3x4 matrix: the position, and the three sizes as the axes'
// lengths, turned by the tumbling angles (0xB629A0) when PARFlags 0xE00 has their bits. The Euler
// order isn't traced; any order looks the same on tumbling debris.
void meshesBuild(const std::vector<const ParticleSystem*>& systems, std::vector<MeshParticle>& out) {
    for (const ParticleSystem* sp : systems) {
        for (const Emitter& e : sp->emitters) {
            const EmitterDef& d = *e.def;
            if (d.renderType != 2 || d.meshes.empty()) continue;
            for (const Particle& p : e.particles) {
                const f32 ax = (d.parFlags & 0x200) ? p.angle : 0.0f, ay = (d.parFlags & 0x400) ? p.tumble[0] : 0.0f,
                          az = (d.parFlags & 0x800) ? p.tumble[1] : 0.0f;
                const f32 cx = std::cos(ax), sx = std::sin(ax), cy = std::cos(ay), sy = std::sin(ay), cz = std::cos(az),
                          sz = std::sin(az);
                const f32 r[3][3] = {{cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx},
                                     {sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx},
                                     {-sy, cy * sx, cy * cx}};  // Rz * Ry * Rx
                MeshParticle m;

                m.system = sp;
                m.emitter = &e;
                m.mesh = p.mesh;
                m.color = p.color;
                m.transform = Gear::Mat4::identity();
                for (int row = 0; row < 3; row++) {
                    for (int col = 0; col < 3; col++) m.transform.at(row, col) = r[row][col] * p.size[col] * e.scale;
                }

                m.transform.at(0, 3) = p.pos.x;
                m.transform.at(1, 3) = p.pos.y;
                m.transform.at(2, 3) = p.pos.z;
                out.push_back(m);
            }
        }
    }
}

}  // namespace LyN::Particles
