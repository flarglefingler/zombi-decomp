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
