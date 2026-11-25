#include "Particles/ParticleSystem.h"

#include <algorithm>
#include <cmath>

#include "Particles/ParticleSimulation.h"

// The particles' geometry: what the renderer draws from the emitters' live particles.
//   quadsBuild    camera-facing (or axis-bound) quads, four vertices per quad, one batch per emitter and material
//                 (FUN_00491010 / 0x492830 with the axes of FUN_00494300).
//   meshesBuild   one 3x4 matrix per live particle of a mesh emitter (FUN_004E6330).
// Was: particles.cpp (part 3 of 3: the old file's lines 1057 to the end). The file was split in wave 5 into
// ParticleSystem.cpp (the definitions' cache, the system and the world), ParticleSimulation.cpp (the emitter's step)
// and this file.
// Docs: docs/formats/vfx.md.

namespace LyN::Particles {
namespace {

// The .pam's renderType (+0x5C): 2 is meshes, quads are built for the others.
constexpr u8 kRenderTypeMeshes = 2;

// A .pam with at least this many quad points draws one quad per point (0x492830), unless ParFlags::kSinglePoint.
constexpr size_t kMinMultiQuadPoints = 2;

// The .pam's orientation (+0x60): which axes the quad's right, up and normal come from.
constexpr u8 kOrientationCameraFacing = 0;
constexpr u8 kOrientationEmitterX = 1;                        // right = Y, up = Z, normal = X
constexpr u8 kOrientationEmitterY = 2;                        // right = -X, up = Z, normal = Y
constexpr u8 kOrientationEmitterZ = 3;                        // right = X, up = Y, normal = Z
constexpr u8 kOrientationUprightToCamera = 4;  // up = world z, right = the camera's, flat
constexpr u8 kOrientationAxisUpX = 7;  // an emitter axis (X) is up, turned to the camera
constexpr u8 kOrientationAxisUpZ = 8;  // an emitter axis (Z) is up, turned to the camera
constexpr u8 kOrientationAxisUpY = 9;  // an emitter axis (Y) is up, turned to the camera
constexpr u8 kOrientationStretchedAlongVelocity = 10;  // up = the velocity, facing the camera
constexpr u8 kOrientationVelocityInPlaneX = 0xB;  // up = the velocity, normal = X
constexpr u8 kOrientationVelocityInPlaneY = 0xC;  // up = the velocity, normal = Y
constexpr u8 kOrientationVelocityInPlaneZ = 0xD;  // up = the velocity, normal = Z
constexpr u8 kOrientationFacingMotion = 0xE;  // facing along the motion
constexpr u8 kOrientationWorldAxes = 0xF;  // the world's x, y, z as right, up, normal
constexpr u8 kOrientationRandomAxes = 0x10;  // the particle's two random unit vectors: normal, up, up x normal

// Orientation 0xE builds right and up from the motion only when its x or y squared reaches this; below it the quad
// takes the world's x and y. [I] where the value comes from is untraced.
constexpr f32 kFacingMotionMinSquare = 0.0002f;

// A quad's own angle turns it only when it exceeds this, and the rotate offset moves it only when it exceeds the other.
// [I] where the values come from is untraced.
constexpr f32 kAngleEpsilon = 0.001f;
constexpr f32 kRotateOffsetEpsilon = 0.01f;

// A quad point's flags (QuadPoint::flags): 1 mirrors U, 2 mirrors V.
constexpr u32 kQuadMirrorU = 1;
constexpr u32 kQuadMirrorV = 2;

// Colours are four bytes R, G, B, A packed in a u32.
constexpr int kColorChannels = 4;
constexpr int kBitsPerByte = 8;
constexpr u32 kByteMask = 0xFF;
constexpr f32 kByteMax = 255.0f;

// A quad has four corners (the vertices it adds).
constexpr size_t kQuadCorners = 4;

// PARFlags of a mesh emitter (0xE00): which tumbling angles it applies, about x, y and z.
constexpr u32 kMeshTumbleX = 0x200;
constexpr u32 kMeshTumbleY = 0x400;
constexpr u32 kMeshTumbleZ = 0x800;

}  // namespace

// FUN_00491010 / 0x492830 with the axes of FUN_00494300.
void quadsBuild(const std::vector<const ParticleSystem*>& systems, Gear::Vec3 cameraPosition, Gear::Vec3 cameraRight,
                Gear::Vec3 cameraUp, Gear::Vec3 cameraForward, std::vector<ParticleVertex>& vertices,
                std::vector<ParticleBatch>& batches) {
    const Gear::Vec3 toCamera = cameraForward * -1.0f;

    // (the vertices this call adds, counted first: the list grows once instead of by doubling)
    size_t quads = 0;
    for (const ParticleSystem* systemPointer : systems) {
        for (const Emitter& emitter : systemPointer->emitters) {
            if (emitter.particles.empty() || !emitter.materialKey || emitter.def->renderType == kRenderTypeMeshes) {
                continue;
            }

            const EmitterDef& definition = *emitter.def;

            // several quads per particle: the .pam has quad points and does not ask for a single one (a helper function
            // for this test changed the registers of the compiled code, so it is written out in both places)
            const bool multi =
                definition.quadPoints.size() >= kMinMultiQuadPoints && !(definition.parFlags & ParFlags::kSinglePoint);
            quads += emitter.particles.size() * (multi ? definition.quadPoints.size() : 1);
        }
    }

    if (quads) vertices.reserve(vertices.size() + kQuadCorners * quads);

    // (the particles of one emitter in drawing order: kept between calls)
    static thread_local std::vector<const Particle*> order;
    for (const ParticleSystem* systemPointer : systems) {
        const ParticleSystem& system = *systemPointer;
        for (const Emitter& emitter : system.emitters) {
            if (emitter.particles.empty() || !emitter.materialKey || emitter.def->renderType == kRenderTypeMeshes) {
                continue;
            }

            const EmitterDef& definition = *emitter.def;
            ParticleBatch batch;
            batch.emitter = &emitter;
            batch.system = &system;
            batch.mtaKey = emitter.materialKey;
            batch.firstVertex = u32(vertices.size());

            // Each emitter is its own render instance, walked in element order (0x5381E0), all of the system's
            // item; the sort keys the item (itemCentre), the batches share it, which keeps the elements' order
            // inside a system. The centre kept here is the system's position, where the forward lights are picked
            // ([I] the exe's pick for the item isn't traced).
            batch.center = system.position;
            order.clear();
            order.reserve(emitter.particles.size());
            for (const Particle& particle : emitter.particles) {
                order.push_back(&particle);
            }

            if (definition.parFlags & ParFlags::kSort) {  // back to front
                std::stable_sort(order.begin(), order.end(), [&](const Particle* first, const Particle* second) {
                    const bool local = (emitter.element.flags & ElementFlags::kEmitterSpace) != 0;
                    const Gear::Vec3 firstPosition = local ? emitter.matrix.transformPoint(first->pos) : first->pos;
                    const Gear::Vec3 secondPosition = local ? emitter.matrix.transformPoint(second->pos) : second->pos;

                    return Gear::length(firstPosition - cameraPosition) > Gear::length(secondPosition - cameraPosition);
                });
            }

            const Gear::Vec3 axisX = emitter.axes[0];
            const Gear::Vec3 axisY = emitter.axes[1];
            const Gear::Vec3 axisZ = emitter.axes[2];

            // Multi-point quads (0x492830): several quads per particle, offset in world axes
            static const QuadPoint kSingleQuad;

            // several quads per particle: the .pam has quad points and does not ask for a single one (a helper function
            // for this test changed the registers of the compiled code, so it is written out in both places)
            const bool multi =
                definition.quadPoints.size() >= kMinMultiQuadPoints && !(definition.parFlags & ParFlags::kSinglePoint);
            const QuadPoint* points = multi ? definition.quadPoints.data() : &kSingleQuad;
            const size_t pointCount = multi ? definition.quadPoints.size() : 1;

            for (const Particle* particlePointer : order) {
                const Particle& particle = *particlePointer;

                // The .par's global colour, per byte (0x492859)
                u32 color = particle.color;
                if (system.globalColor != ParticleSystem::kNoGlobalColor) {
                    color = 0;
                    for (int channel = 0; channel < kColorChannels; channel++) {
                        const u32 particleByte = (particle.color >> (kBitsPerByte * channel)) & kByteMask;
                        const u32 globalByte = (system.globalColor >> (kBitsPerByte * channel)) & kByteMask;
                        color |= u32(std::lround(f32(particleByte * globalByte) / kByteMax))
                                 << (kBitsPerByte * channel);
                    }
                }

                for (size_t pointIndex = 0; pointIndex < pointCount; pointIndex++) {
                    const QuadPoint& quadPoint = points[pointIndex];
                    const f32 scaledWidth = particle.size[0] * emitter.scale * quadPoint.sizeMul[0];
                    const f32 scaledHeight = particle.size[1] * emitter.scale * quadPoint.sizeMul[1];
                    const f32 angle = particle.angle + quadPoint.angle;
                    Gear::Vec3 right, up, normal;

                    switch (definition.orientation) {
                        case kOrientationEmitterX:
                            right = axisY;
                            up = axisZ;
                            normal = axisX;
                            break;
                        case kOrientationEmitterY:
                            up = axisZ;
                            normal = axisY;
                            right = axisX * -1.0f;
                            break;
                        case kOrientationEmitterZ:
                            right = axisX;
                            up = axisY;
                            normal = axisZ;
                            break;
                        case kOrientationUprightToCamera:
                            right = normalizeOrZero({cameraRight.x, cameraRight.y, 0});
                            up = {0, 0, 1};
                            normal = {right.y, -right.x, 0};
                            break;
                        case kOrientationAxisUpX:
                        case kOrientationAxisUpZ:
                        case kOrientationAxisUpY:  // an emitter axis, turned to the camera
                            normal = toCamera;
                            up = definition.orientation == kOrientationAxisUpX   ? axisX
                                 : definition.orientation == kOrientationAxisUpZ ? axisZ
                                                                                 : axisY;
                            right = normalizeOrZero(Gear::cross(up, normal));

                            break;
                        case kOrientationStretchedAlongVelocity:  // up = the velocity, facing the camera
                            normal = toCamera;
                            up = particle.dir;
                            right = normalizeOrZero(Gear::cross(up, normal));
                            break;
                        case kOrientationVelocityInPlaneX:
                        case kOrientationVelocityInPlaneY:
                        case kOrientationVelocityInPlaneZ:  // the velocity within an emitter plane
                            normal = definition.orientation == kOrientationVelocityInPlaneX   ? axisX
                                     : definition.orientation == kOrientationVelocityInPlaneY ? axisY
                                                                                              : axisZ;
                            up = particle.dir;
                            right = Gear::cross(up, normal);

                            break;
                        case kOrientationFacingMotion:  // facing along the motion
                            normal = particle.dir;
                            if (normal.x * normal.x >= kFacingMotionMinSquare ||
                                normal.y * normal.y >= kFacingMotionMinSquare) {
                                right = normalizeOrZero(Gear::cross({0, 0, -1}, normal));
                                up = Gear::cross(right, normal);
                            } else {
                                right = {1, 0, 0};
                                up = {0, 1, 0};
                            }

                            break;
                        case kOrientationWorldAxes:
                            right = {1, 0, 0};
                            up = {0, 1, 0};
                            normal = {0, 0, 1};
                            break;
                        case kOrientationRandomAxes:  // 0x494300: the spawn's vectors (0x4E12A0), the right left as is
                            normal = particle.fixedNormal;
                            up = particle.fixedUp;
                            right = Gear::cross(up, normal);
                            break;
                        case kOrientationCameraFacing:
                        default:
                            right = cameraRight;
                            up = cameraUp;
                            normal = toCamera;
                            break;  // 0: camera-facing
                    }

                    right = right * scaledWidth;
                    up = up * scaledHeight;
                    const Gear::Vec3 worldPosition = (emitter.element.flags & ElementFlags::kEmitterSpace)
                                                         ? emitter.matrix.transformPoint(particle.pos)
                                                         : particle.pos;
                    Gear::Vec3 position =
                        worldPosition + Gear::Vec3{quadPoint.offset[0], quadPoint.offset[1], quadPoint.offset[2]};

                    if (std::fabs(angle) > kAngleEpsilon) {
                        const Gear::Vec3 axis = normalizeOrZero(normal);
                        if (definition.rotateOffset > kRotateOffsetEpsilon) {
                            position =
                                position + normalizeOrZero(rotateAbout(up, axis, -angle)) * definition.rotateOffset;
                        }

                        right = rotateAbout(right, axis, angle);
                        up = rotateAbout(up, axis, angle);
                    }

                    const f32 pivotX = definition.localPivot[0];
                    const f32 pivotY = definition.localPivot[1];
                    position = position + normal * definition.localPivot[2];
                    const f32 cornerLeft = -(1.0f + pivotX);
                    const f32 cornerRight = 1.0f - pivotX;
                    const f32 cornerBottom = -(1.0f + pivotY);
                    const f32 cornerTop = 1.0f - pivotY;

                    // Corners and their UVs as the builder writes them: (-r, +u) u0 v1, (-r, -u) u0 v0,
                    // (+r, -u) u1 v0, (+r, +u) u1 v1.
                    const Gear::Vec3 corners[kQuadCorners] = {position + right * cornerLeft + up * cornerTop,
                                                              position + right * cornerLeft + up * cornerBottom,
                                                              position + right * cornerRight + up * cornerBottom,
                                                              position + right * cornerRight + up * cornerTop};
                    f32 u0 = particle.uv[0];
                    f32 v0 = particle.uv[1];
                    f32 u1 = particle.uv[2];
                    f32 v1 = particle.uv[3];

                    if (quadPoint.flags & kQuadMirrorU) std::swap(u0, u1);
                    if (quadPoint.flags & kQuadMirrorV) std::swap(v0, v1);
                    const f32 uvs[kQuadCorners][2] = {{u0, v1}, {u0, v0}, {u1, v0}, {u1, v1}};
                    const Gear::Vec3 unitNormal = normalizeOrZero(normal);
                    const f32 life = std::max(0.0f, (particle.age - system.lastStep) * particle.invLife);

                    for (int corner = 0; corner < int(kQuadCorners); corner++) {
                        ParticleVertex vertex;
                        vertex.position[0] = corners[corner].x;
                        vertex.position[1] = corners[corner].y;
                        vertex.position[2] = corners[corner].z;
                        vertex.uv[0] = uvs[corner][0];
                        vertex.uv[1] = uvs[corner][1];
                        vertex.normal[0] = unitNormal.x;
                        vertex.normal[1] = unitNormal.y;
                        vertex.normal[2] = unitNormal.z;
                        vertex.life = life;
                        for (int channel = 0; channel < kColorChannels; channel++) {
                            vertex.color[channel] = u8((color >> (kBitsPerByte * channel)) & kByteMask);
                        }

                        vertices.push_back(vertex);
                    }
                }
            }

            batch.vertexCount = u32(vertices.size()) - batch.firstVertex;
            if (batch.vertexCount) batches.push_back(batch);
        }
    }
}

// FUN_004E6330: per live particle, a 3x4 matrix: the position, and the three sizes as the axes'
// lengths, turned by the tumbling angles (0xB629A0) when PARFlags 0xE00 has their bits. The Euler
// order isn't traced; any order looks the same on tumbling debris.
void meshesBuild(const std::vector<const ParticleSystem*>& systems, std::vector<MeshParticle>& out) {
    for (const ParticleSystem* systemPointer : systems) {
        for (const Emitter& emitter : systemPointer->emitters) {
            const EmitterDef& definition = *emitter.def;
            if (definition.renderType != kRenderTypeMeshes || definition.meshes.empty()) continue;

            for (const Particle& particle : emitter.particles) {
                const f32 angleX = (definition.parFlags & kMeshTumbleX) ? particle.angle : 0.0f;
                const f32 angleY = (definition.parFlags & kMeshTumbleY) ? particle.tumble[0] : 0.0f;
                const f32 angleZ = (definition.parFlags & kMeshTumbleZ) ? particle.tumble[1] : 0.0f;
                const f32 cosX = std::cos(angleX), sinX = std::sin(angleX);
                const f32 cosY = std::cos(angleY), sinY = std::sin(angleY);
                const f32 cosZ = std::cos(angleZ), sinZ = std::sin(angleZ);

                const f32 rotation[3][3] = {
                    {cosZ * cosY, cosZ * sinY * sinX - sinZ * cosX, cosZ * sinY * cosX + sinZ * sinX},
                    {sinZ * cosY, sinZ * sinY * sinX + cosZ * cosX, sinZ * sinY * cosX - cosZ * sinX},
                    {-sinY, cosY * sinX, cosY * cosX}};  // Rz * Ry * Rx
                MeshParticle meshParticle;

                meshParticle.system = systemPointer;
                meshParticle.emitter = &emitter;
                meshParticle.mesh = particle.mesh;
                meshParticle.color = particle.color;
                meshParticle.transform = Gear::Mat4::identity();
                for (int row = 0; row < 3; row++) {
                    for (int col = 0; col < 3; col++) {
                        meshParticle.transform.at(row, col) = rotation[row][col] * particle.size[col] * emitter.scale;
                    }
                }

                meshParticle.transform.at(0, 3) = particle.pos.x;
                meshParticle.transform.at(1, 3) = particle.pos.y;
                meshParticle.transform.at(2, 3) = particle.pos.z;
                out.push_back(meshParticle);
            }
        }
    }
}

}  // namespace LyN::Particles
