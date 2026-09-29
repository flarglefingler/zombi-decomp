#include "vfx/particles.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "k3d/scene.h"

namespace vfx {
namespace {

constexpr f32 kTwoPi = 6.2831855f;
constexpr u32 kMaxParticles = 1000;      // FUN_00490580's cap (255 for mesh particles)
constexpr u32 kMaxMeshParticles = 255;

core::Vec3 normalizeOrZero(core::Vec3 v) {
    const f32 l = core::length(v);
    return l > 0 ? v * (1.0f / l) : core::Vec3{};
}

bool nonZero(core::Vec3 v) { return v.x != 0 || v.y != 0 || v.z != 0; }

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
core::Vec3 rotateAbout(core::Vec3 v, core::Vec3 n, f32 angle) {
    const f32 c = std::cos(angle), s = std::sin(angle);
    return v * c + core::cross(n, v) * s + n * (core::dot(n, v) * (1 - c));
}

// 0x4E4A40: a phase curve as 8 samples over its x range.
BakedCurve bake(const k3d::Curve& c) {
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
    const u32 cap = d.renderType == 2 ? kMaxMeshParticles : kMaxParticles;
    return std::clamp(u32(std::max(n, 0.0f)), 1u, cap);
}

}  // namespace

ParticleWorld::ParticleWorld(const k3d::Scene& scene, k3d::Assets& assets) {
    const big::Library& lib = assets.library();
    std::unordered_map<u32, std::shared_ptr<const EmitterDef>> pams;
    for (const k3d::SceneParticles& sp : scene.particles) {
        if (sp.scripted) {  // driven by gamecode (started, stopped and tuned by script)
            skippedScripted++;
            continue;
        }
        try {
            auto bytes = lib.read(sp.parKey);
            if (!bytes) throw core::LoadError("not in any archive");
            const ParticleSystemDef def = parseParticleSystem(res::Resource(std::move(*bytes)));
            bool emitting = false;
            for (const ParticleElement& el : def.elements) emitting |= (el.flags & ElementFlags::kEmitting) != 0;
            if (!emitting) {
                skippedNotEmitting++;
                continue;
            }
            ParticleSystem sys;
            sys.objectKey = sp.objectKey;
            sys.parKey = sp.parKey;
            sys.position = {sp.transform.m[12], sp.transform.m[13], sp.transform.m[14]};
            for (size_t ei = 0; ei < def.elements.size(); ei++) {
                const ParticleElement& el = def.elements[ei];
                if (!(el.flags & ElementFlags::kEmitting) || !el.pamKey) continue;
                std::shared_ptr<const EmitterDef> pam;
                if (auto it = pams.find(el.pamKey); it != pams.end()) {
                    pam = it->second;
                } else {
                    try {
                        auto pbytes = lib.read(el.pamKey);
                        if (!pbytes) throw core::LoadError("not in any archive");
                        auto d = std::make_shared<EmitterDef>(parseEmitter(res::Resource(std::move(*pbytes))));
                        for (PhaseDef& ph : d->phases) {
                            for (int s = 0; s < kPhaseCurveCount; s++) {
                                if (!ph.curveKeys[s]) continue;
                                if (auto c = assets.curve(ph.curveKeys[s])) ph.curves[s] = bake(*c);
                            }
                        }
                        pam = d;
                    } catch (const std::exception& e) {
                        LOG_WARN("emitter %08X (%s): %s", el.pamKey, lib.nameOf(el.pamKey).c_str(), e.what());
                    }
                    pams[el.pamKey] = pam;
                }
                if (!pam || pam->phases.empty()) continue;
                if (pam->parFlags & ParFlags::kTransferOnly) continue;  // waits for a parent's transfer
                Emitter em;
                em.def = pam;
                em.element = el;
                em.matrix = sp.transform * el.local;
                for (int a = 0; a < 3; a++)
                    em.axes[a] = normalizeOrZero({em.matrix.m[a * 4], em.matrix.m[a * 4 + 1], em.matrix.m[a * 4 + 2]});
                for (int c = 0; c < kEmitterCurveCount; c++)
                    if (pam->curveKeys[c]) em.curves[c] = assets.curve(pam->curveKeys[c]);
                if (pam->positionCurve) em.positionCurve = assets.curve(pam->positionCurve);
                if (pam->materialKey) {
                    if (auto list = assets.materialList(pam->materialKey); list && !list->empty()) {
                        const u16 sub = pam->phases[0].subMaterial;
                        em.materialKey = sub < list->size() ? (*list)[sub] : (*list)[0];
                    }
                }
                em.capacity = capacityOf(*pam, pam->nbPerSec * el.freqFactor);
                em.seed = (sp.objectKey * 2654435761u + u32(ei) * 40503u) & 0x1FFFF;
                em.particles.reserve(em.capacity);
                sys.emitters.push_back(std::move(em));
            }
            if (sys.emitters.empty()) continue;
            systems_.push_back(std::move(sys));
        } catch (const std::exception& e) {
            failed++;
            LOG_WARN("particle system %08X (%s): %s", sp.parKey, lib.nameOf(sp.parKey).c_str(), e.what());
        }
    }
    // Prewarm (mf32_SimTimeInit): the frame function catches up in steps of at most 1/30 s.
    for (ParticleSystem& sys : systems_) {
        for (Emitter& e : sys.emitters) {
            for (f32 t = 0; t < e.def->simTimeInit; t += kStep) step(e, kStep);
        }
    }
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

f32 ParticleWorld::rnd(Emitter& e) {
    // The engine's LCG (0x4E60A0): seed = (seed * 0xF25 + 0x7385) & 0x1FFFF, value (seed >> 8) ^ seed.
    e.seed = (e.seed * 0xF25 + 0x7385) & 0x1FFFF;
    return f32(((e.seed >> 8) ^ e.seed) & 0x1FFFF) * 7.629453e-06f;
}

void ParticleWorld::update(f32 dt) {
    carry_ += dt;
    while (carry_ >= kStep) {
        carry_ -= kStep;
        for (ParticleSystem& sys : systems_)
            for (Emitter& e : sys.emitters) step(e, kStep);
    }
}

// One step of the frame function (0x538480): the spawn driver (0x4DF4A0 -> 0x4E12A0), then the
// particle update (0x4E6FD0).
void ParticleWorld::step(Emitter& e, f32 dt) {
    const EmitterDef& d = *e.def;
    if (e.state < 4) {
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
        if (updateParticle(e, e.particles[i], dt)) {
            i++;
        } else {
            e.particles.erase(e.particles.begin() + ptrdiff_t(i));
        }
    }
    if (e.state == 4 && e.particles.empty()) e.state = 5;
}

// FUN_004E12A0: n new particles.
void ParticleWorld::spawn(Emitter& e, u32 count, f32 dt) {
    const EmitterDef& d = *e.def;
    const PhaseDef& ph = d.phases[0];
    const f32 emitterTime = e.invEmitterLife * e.age;
    auto emitterCurve = [&](int c, f32 fallback) { return e.curves[c] ? e.curves[c]->evaluate(emitterTime) : fallback; };
    const core::Vec3 emitterPos{e.matrix.m[12], e.matrix.m[13], e.matrix.m[14]};
    const core::Vec3 X = e.axes[0], Y = e.axes[1], Z = e.axes[2];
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
            p.palette[j] = (d.parFlags & ParFlags::kRandomColor) ? lerpColor(ph.colorMin[j], ph.colorMax[j], rnd(e)) : ph.colorMin[j];

        // FUN_004E5B30: the start state
        u32 color = (d.parFlags & ParFlags::kRandomColor) ? lerpColor(ph.colorMin[0], ph.colorMax[0], rnd(e)) : ph.colorMin[0];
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
        core::Vec3 local{c[0], c[1], c[2]};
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
                const core::Vec3 A = d.shapeMode == 1 ? core::Vec3{0, 1, 0} : core::Vec3{1, 0, 0};
                const core::Vec3 B = d.shapeMode == 3 ? core::Vec3{0, 1, 0} : core::Vec3{0, 0, 1};
                local = local + A * (r * std::cos(ang)) + B * (r * std::sin(ang));
                break;
            }
            case 3:
            case 4: {  // sphere; hemisphere (z >= 0)
                const bool hemi = d.shape == 4;
                const f32 a = rnd(e) * (hemi ? kTwoPi * 0.5f : kTwoPi);
                const f32 b = rnd(e, -kTwoPi * 0.25f, kTwoPi * 0.25f), r = radius();
                const f32 ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
                local = hemi ? local + core::Vec3{r * ca * cb, r * sb, r * sa * cb} : local + core::Vec3{r * ca * cb, r * sa * cb, r * sb};
                break;
            }
            case 5: {  // cylinder about z, height centred
                const f32 ang = rnd(e) * kTwoPi, r = radius();
                local = local + core::Vec3{r * std::cos(ang), r * std::sin(ang), rnd(e, -0.5f * d.height, 0.5f * d.height)};
                break;
            }
            default:  // point; mesh points (shape 6) aren't loaded: the centre
                break;
        }
        if (e.positionCurve) local = local * e.positionCurve->evaluate(emitterTime);
        p.pos = e.matrix.transformPoint(local);

        // FUN_004E4B10: the velocity by speed type
        const core::Vec3 centre = d.shape <= 4 ? e.matrix.transformPoint({c[0], c[1], c[2]}) : emitterPos;
        const f32 speed = rnd(e, d.speedMin, d.speedMax);
        switch (d.speedType) {
            case 0: case 1: case 2: case 3: case 4: case 5: {
                // FUN_004E6DC0: the main axis and the two across it
                static const int kMain[6] = {0, 1, 2, 0, 1, 2};
                core::Vec3 axis[3] = {X, Y, Z};
                core::Vec3 main = axis[kMain[d.speedType]], p1, p2;
                switch (d.speedType) {
                    case 0: p1 = Y, p2 = Z; break;
                    case 1: p1 = X, p2 = Z; break;
                    case 2: p1 = X, p2 = Y; break;
                    case 3: main = X * -1.0f, p1 = Y, p2 = Z * -1.0f; break;
                    case 4: main = Y * -1.0f, p1 = X, p2 = Z * -1.0f; break;
                    default: main = Z * -1.0f, p1 = X, p2 = Y * -1.0f; break;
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
                const core::Vec3 r = p.pos - centre;
                const f32 l = core::length(r);
                p.vel = l != 0 ? r * ((d.speedType == 0xD ? -speed : speed) / l) : core::Vec3{};
                break;
            }
            case 0xE: {  // physical: along the emitter's Z, around it and away from its centre
                p.radial = normalizeOrZero(p.pos - centre);
                const core::Vec3 axis = Z;
                p.vel = axis * rnd(e, d.physAxial[0] - d.physAxial[1], d.physAxial[0] + d.physAxial[1]);
                p.vel = p.vel + core::cross(axis, p.radial) *
                                    rnd(e, d.physTangential[0] - d.physTangential[1], d.physTangential[0] + d.physTangential[1]);
                p.vel = p.vel + p.radial * rnd(e, d.physRadial[0] - d.physRadial[1], d.physRadial[0] + d.physRadial[1]);
                break;
            }
            default:  // mesh normals (8), inherited (9..0xC), camera-relative (0xF): not modelled
                break;
        }
        p.velStart = p.vel;
        if (e.curves[kCurveSpeedBoost]) {
            p.boostPrev = e.curves[kCurveSpeedBoost]->evaluate(dt);
            p.vel = p.vel * p.boostPrev;
        }
        p.dir = normalizeOrZero(p.vel);

        // Rotation
        p.angularSpeed = rnd(e, d.angleMin, d.angleMax);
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
            p.acc = {rnd(e, d.accMin[0], d.accMax[0]), rnd(e, d.accMin[1], d.accMax[1]), rnd(e, d.accMin[2], d.accMax[2])};
        }
        p.acc = p.acc * emitterCurve(kCurveAccelSpawn, 1);
        e.particles.push_back(p);
    }
}

// FUN_004E6FD0 for one particle; false when it dies (one phase: FUN_004E8060 kills it).
bool ParticleWorld::updateParticle(Emitter& e, Particle& p, f32 dt) {
    const EmitterDef& d = *e.def;
    const PhaseDef& ph = d.phases[0];
    if (!(dt <= p.remaining)) return false;
    p.remaining -= dt;
    p.elapsed += dt;
    p.age += dt;
    const f32 t = (ph.flags & 0x40) ? p.elapsed / ph.timeMax : p.elapsed * p.invLife;
    auto slot = [&](int s, f32 fallback) { return ph.curves[s].valid ? ph.curves[s].eval(t) : fallback; };
    constexpr f32 scale = 1.0f;  // the generator's +0x94 (1 unless a script sets it)
    if (d.speedType == 0xE) {  // FUN_004E82A0
        p.vel = p.vel + p.acc * dt;
        if (e.curves[kCurveSpeedBoost]) {
            const f32 b = e.curves[kCurveSpeedBoost]->evaluate(p.elapsed);
            p.vel = p.vel + p.velStart * (b - p.boostPrev);
            p.boostPrev = b;
        }
        const core::Vec3 move = p.vel;
        p.dir = normalizeOrZero(move);
        p.vel.z -= rnd(e, d.gravity[0] - d.gravity[1], d.gravity[0] + d.gravity[1]) * dt;
        p.pos = p.pos + move * (scale * dt);
    } else {
        if (nonZero(p.acc)) p.vel = p.vel + p.acc * (slot(kPhaseAccel, 1) * dt);  // FUN_004E8BA0
        if (nonZero(p.vel)) {                                                     // FUN_004E8680
            const core::Vec3 move = p.vel * slot(kPhaseSpeed, 1);
            p.dir = normalizeOrZero(move);
            p.pos = p.pos + move * (scale * dt);
        }
    }
    // FUN_004E84F0: position offsets
    if (ph.curves[kPhaseOffsetX].valid) p.pos.x += ph.curves[kPhaseOffsetX].eval(t);
    if (ph.curves[kPhaseOffsetY].valid) p.pos.y += ph.curves[kPhaseOffsetY].eval(t);
    if (ph.curves[kPhaseOffsetZ].valid) p.pos.z += ph.curves[kPhaseOffsetZ].eval(t);
    // FUN_004E7EB0: rotation
    if (p.angularSpeed != 0) {
        f32 w = p.angularSpeed;
        if (e.curves[kCurveAngularSpeed]) w *= e.curves[kCurveAngularSpeed]->evaluate(p.elapsed);
        w *= slot(kPhaseAngularSpeed, 1);
        if (ph.curves[kPhaseAngularAdd].valid) w += ph.curves[kPhaseAngularAdd].eval(t);
        p.angle += w * dt;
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
        const bool mirrorU = p.uv[2] <= p.uv[0] && p.uv[0] != p.uv[2], mirrorV = p.uv[3] <= p.uv[1] && p.uv[1] != p.uv[3];
        p.uv[0] = f32(index % divX) / f32(divX);
        p.uv[2] = p.uv[0] + 1.0f / f32(divX);
        const f32 row = f32(index / divX) / f32(divY);
        p.uv[1] = 1.0f - (row + 1.0f / f32(divY));
        p.uv[3] = 1.0f - row;
        if (mirrorU) std::swap(p.uv[0], p.uv[2]);
        if (mirrorV) std::swap(p.uv[1], p.uv[3]);
    }
    // FUN_004E0500: constraints (slots on in PARFlags bits 24+, off in the phase's bits 8+)
    if (d.parFlags & ParFlags::kConstraintSlots) {
        const f32 rxy = d.mulSizeX * p.size[0] * scale;
        const f32 rz = d.mulSizeY * ((d.renderType >= 1 && d.renderType <= 3) ? p.size[0] : p.size[1]) * scale;
        const f32 emitterZ = e.matrix.m[14];
        for (int i = 0; i < 8; i++) {
            if (!(d.parFlags & (0x1000000u << i)) || (ph.flags & (0x100u << i))) continue;
            const Constraint& c = d.constraints[i];
            const f32* q = c.params;
            switch (c.type) {
                case 1: if (p.pos.x - rxy < q[0]) p.pos.x = q[0] + rxy, p.vel.x = -q[1] * p.vel.x; break;
                case 2: if (q[0] < p.pos.x + rxy) p.pos.x = q[0] - rxy, p.vel.x = -q[1] * p.vel.x; break;
                case 3: if (p.pos.y - rxy < q[0]) p.pos.y = q[0] + rxy, p.vel.y = -q[1] * p.vel.y; break;
                case 4: if (q[0] < p.pos.y + rxy) p.pos.y = q[0] - rxy, p.vel.y = -q[1] * p.vel.y; break;
                case 5:
                case 6: {
                    const f32 plane = q[0] + ((u32(q[2]) & 1) ? emitterZ : 0.0f);
                    if (c.type == 5 && p.pos.z - rz < plane) p.pos.z = plane + rz, p.vel.z = -q[1] * p.vel.z;
                    if (c.type == 6 && plane < p.pos.z + rz) p.pos.z = plane - rz, p.vel.z = -q[1] * p.vel.z;
                    break;
                }
                case 7:  // drag
                    p.vel.x *= std::exp(-q[0] * dt);
                    p.vel.y *= std::exp(-q[1] * dt);
                    p.vel.z *= std::exp(-q[2] * dt);
                    if (q[3] != 0) p.angularSpeed *= std::exp(-q[4] * dt);
                    break;
                default:  // world collision (8) and force fields (9..13): not modelled
                    break;
            }
        }
    }
    return true;
}

// FUN_00491010 / 0x492830 with the axes of FUN_00494300.
void ParticleWorld::build(core::Vec3 camPos, core::Vec3 camRight, core::Vec3 camUp, core::Vec3 camForward,
                          std::vector<ParticleVertex>& vertices, std::vector<ParticleBatch>& batches) const {
    const core::Vec3 toCamera = camForward * -1.0f;
    for (const ParticleSystem& sys : systems_) {
        for (const Emitter& e : sys.emitters) {
            if (e.particles.empty() || !e.materialKey) continue;
            const EmitterDef& d = *e.def;
            ParticleBatch b;
            b.emitter = &e;
            b.system = &sys;
            b.mtaKey = e.materialKey;
            b.firstVertex = u32(vertices.size());
            b.center = {e.matrix.m[12], e.matrix.m[13], e.matrix.m[14]};
            std::vector<const Particle*> order;
            order.reserve(e.particles.size());
            for (const Particle& p : e.particles) order.push_back(&p);
            if (d.parFlags & ParFlags::kSort) {  // back to front
                std::stable_sort(order.begin(), order.end(), [&](const Particle* a, const Particle* c) {
                    return core::length(a->pos - camPos) > core::length(c->pos - camPos);
                });
            }
            const core::Vec3 X = e.axes[0], Y = e.axes[1], Z = e.axes[2];
            for (const Particle* pp : order) {
                const Particle& p = *pp;
                const f32 sx = p.size[0], sy = p.size[1];
                core::Vec3 right, up, n;
                switch (d.orientation) {
                    case 1: right = Y, up = Z, n = X; break;
                    case 2: up = Z, n = Y, right = X * -1.0f; break;
                    case 3: right = X, up = Y, n = Z; break;
                    case 4:
                        right = normalizeOrZero({camRight.x, camRight.y, 0});
                        up = {0, 0, 1};
                        n = {right.y, -right.x, 0};
                        break;
                    case 7: case 8: case 9:  // an emitter axis, turned to the camera
                        n = toCamera;
                        up = d.orientation == 7 ? X : d.orientation == 8 ? Z : Y;
                        right = normalizeOrZero(core::cross(up, n));
                        break;
                    case 10:  // stretched along the velocity, facing the camera
                        n = toCamera;
                        up = p.dir;
                        right = normalizeOrZero(core::cross(up, n));
                        break;
                    case 0xB: case 0xC: case 0xD:  // the velocity within an emitter plane
                        n = d.orientation == 0xB ? X : d.orientation == 0xC ? Y : Z;
                        up = p.dir;
                        right = core::cross(up, n);
                        break;
                    case 0xE:  // facing along the motion
                        n = p.dir;
                        if (n.x * n.x >= 0.0002f || n.y * n.y >= 0.0002f) {
                            right = normalizeOrZero(core::cross({0, 0, -1}, n));
                            up = core::cross(right, n);
                        } else {
                            right = {1, 0, 0}, up = {0, 1, 0};
                        }
                        break;
                    case 0xF: right = {1, 0, 0}, up = {0, 1, 0}, n = {0, 0, 1}; break;
                    default: right = camRight, up = camUp, n = toCamera; break;  // 0: camera-facing
                }
                right = right * sx;
                up = up * sy;
                core::Vec3 pos = p.pos;
                if (std::fabs(p.angle) > 0.001f) {
                    const core::Vec3 axis = normalizeOrZero(n);
                    if (d.rotateOffset > 0.01f) pos = pos + normalizeOrZero(rotateAbout(up, axis, -p.angle)) * d.rotateOffset;
                    right = rotateAbout(right, axis, p.angle);
                    up = rotateAbout(up, axis, p.angle);
                }
                const f32 px = d.localPivot[0], py = d.localPivot[1];
                pos = pos + n * d.localPivot[2];
                const f32 l = -(1.0f + px), r = 1.0f - px, bo = -(1.0f + py), t = 1.0f - py;
                // Corners and their UVs as the builder writes them: (-r, +u) u0 v1, (-r, -u) u0 v0,
                // (+r, -u) u1 v0, (+r, +u) u1 v1.
                const core::Vec3 corners[4] = {pos + right * l + up * t, pos + right * l + up * bo, pos + right * r + up * bo,
                                               pos + right * r + up * t};
                const f32 uvs[4][2] = {{p.uv[0], p.uv[3]}, {p.uv[0], p.uv[1]}, {p.uv[2], p.uv[1]}, {p.uv[2], p.uv[3]}};
                const core::Vec3 nn = normalizeOrZero(n);
                const f32 life = std::max(0.0f, (p.age - kStep) * p.invLife);
                for (int k = 0; k < 4; k++) {
                    ParticleVertex v;
                    v.position[0] = corners[k].x, v.position[1] = corners[k].y, v.position[2] = corners[k].z;
                    v.uv[0] = uvs[k][0], v.uv[1] = uvs[k][1];
                    v.normal[0] = nn.x, v.normal[1] = nn.y, v.normal[2] = nn.z;
                    v.life = life;
                    for (int c = 0; c < 4; c++) v.color[c] = u8((p.color >> (8 * c)) & 0xFF);
                    vertices.push_back(v);
                }
            }
            b.vertexCount = u32(vertices.size()) - b.firstVertex;
            if (b.vertexCount) batches.push_back(b);
        }
    }
}

}  // namespace vfx
