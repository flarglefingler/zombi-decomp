#include "K3D/ObjectVolume.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "K3D/EffectModifier.h"
#include "K3D/LensFlare.h"
#include "K3D/Lights.h"
#include "K3D/Scene.h"
#include "Objects/Object.h"
#include "Gear/Logging/DebugSwitches.h"

// An object's bounding volume: how a volume is boxed and merged, what each kind of component gives (a light, a lens
// flare, an effect, ...), the object's volume from its components, and its placement in the sectors. See
// ObjectVolume.h.
// Was: object_volume.cpp.

namespace LyN::K3D {

namespace {
// The light type that has an infinite volume besides LightType::InfiniteEnv (8): "types 2 and 8" (0x50A3D0). The
// type isn't in LightType.
constexpr u8 kLightTypeInfinite = 2;

// The particle modifier's flags bit that says its object has been applied (the header's apply bit)
constexpr u32 kParticleModifierApplied = 1;
}  // namespace

void ObjectVolume::box(Gear::Vec3& boxMin, Gear::Vec3& boxMax) const {
    if (kind == Kind::Sphere) {
        boxMin = center - Gear::Vec3{half.x, half.x, half.x};
        boxMax = center + Gear::Vec3{half.x, half.x, half.x};
    } else if (kind == Kind::Cone) {  // the cone's box about +Y (see coneBox)
        const f32 radius = far * std::sin(angle);
        boxMin = {-radius, 0, -radius};
        boxMax = {radius, far, radius};
    } else {
        boxMin = center - half;
        boxMax = center + half;
    }
}

void ObjectVolume::add(const ObjectVolume& other) {
    if (kind == Kind::None) {
        *this = other;
        return;
    }

    if (kind == Kind::Infinite) return;

    if (other.kind == Kind::Infinite) {  // only replaces a merged box (0x63DB30)
        if (merged) *this = other;
        return;
    }

    Gear::Vec3 ownMin, ownMax, otherMin, otherMax;
    box(ownMin, ownMax);
    other.box(otherMin, otherMax);
    ownMin = {std::min(ownMin.x, otherMin.x), std::min(ownMin.y, otherMin.y), std::min(ownMin.z, otherMin.z)};
    ownMax = {std::max(ownMax.x, otherMax.x), std::max(ownMax.y, otherMax.y), std::max(ownMax.z, otherMax.z)};
    kind = Kind::Box;
    center = (ownMin + ownMax) * 0.5f;
    half = ownMax - center;
    merged = true;
}

WorldBox coneBox(Gear::Vec3 apex, Gear::Vec3 axis, f32 length, f32 angle) {
    axis = Gear::normalize(axis);

    // The cone's two discs: the one at far·cos(a) along the axis, and the one at the far end
    const f32 shoulderRadius = length * std::sin(angle);
    const f32 shoulderDistance = length * std::cos(angle);
    const f32 endRadius = angle <= 1e-7f ? 0.0f : shoulderRadius - (length - shoulderDistance) / std::tan(angle);
    const Gear::Vec3 span{std::sqrt(std::max(0.0f, 1.0f - axis.x * axis.x)),
                          std::sqrt(std::max(0.0f, 1.0f - axis.y * axis.y)),
                          std::sqrt(std::max(0.0f, 1.0f - axis.z * axis.z))};
    Gear::Vec3 boxMin = apex;
    Gear::Vec3 boxMax = apex;
    const std::pair<f32, f32> discs[2] = {{shoulderDistance, shoulderRadius}, {length, endRadius}};

    for (auto [distance, radius] : discs) {
        const Gear::Vec3 discCenter = apex + axis * distance;
        boxMin = {std::min(boxMin.x, discCenter.x - span.x * radius),
                  std::min(boxMin.y, discCenter.y - span.y * radius),
                  std::min(boxMin.z, discCenter.z - span.z * radius)};
        boxMax = {std::max(boxMax.x, discCenter.x + span.x * radius),
                  std::max(boxMax.y, discCenter.y + span.y * radius),
                  std::max(boxMax.z, discCenter.z + span.z * radius)};
    }

    return {(boxMin + boxMax) * 0.5f, (boxMax - boxMin) * 0.5f};
}

Gear::Vec3 volumeCenter(const ObjectVolume& volume, const Gear::Mat4& matrix) {
    if (volume.kind == ObjectVolume::Kind::Cone) {
        return Gear::Vec3{matrix.m[12], matrix.m[13], matrix.m[14]} +
               Gear::Vec3{matrix.m[4], matrix.m[5], matrix.m[6]} * (volume.far * 0.5f);
    }

    return matrix.transformPoint(volume.center);
}

WorldBox worldBox(const ObjectVolume& volume, const Gear::Mat4& matrix) {
    if (volume.kind == ObjectVolume::Kind::Cone) {
        return coneBox({matrix.m[12], matrix.m[13], matrix.m[14]}, {matrix.m[4], matrix.m[5], matrix.m[6]}, volume.far,
                       volume.angle);
    }

    const Gear::Vec3 center = matrix.transformPoint(volume.center);
    if (volume.kind == ObjectVolume::Kind::Sphere) {
        return {center, {volume.half.x, volume.half.x, volume.half.x}, volume.half.x};
    }

    // The box: |M| x half-size, with the matrix's axes scaled by the half-size for the tree's plane tests
    const Gear::Vec3 halfSize = volume.half;
    WorldBox box{center,
                 {std::fabs(matrix.at(0, 0)) * halfSize.x + std::fabs(matrix.at(0, 1)) * halfSize.y +
                      std::fabs(matrix.at(0, 2)) * halfSize.z,
                  std::fabs(matrix.at(1, 0)) * halfSize.x + std::fabs(matrix.at(1, 1)) * halfSize.y +
                      std::fabs(matrix.at(1, 2)) * halfSize.z,
                  std::fabs(matrix.at(2, 0)) * halfSize.x + std::fabs(matrix.at(2, 1)) * halfSize.y +
                      std::fabs(matrix.at(2, 2)) * halfSize.z}};

    box.axes = {Gear::Vec3{matrix.m[0], matrix.m[1], matrix.m[2]} * halfSize.x,
                Gear::Vec3{matrix.m[4], matrix.m[5], matrix.m[6]} * halfSize.y,
                Gear::Vec3{matrix.m[8], matrix.m[9], matrix.m[10]} * halfSize.z};
    box.oriented = true;

    return box;
}

ObjectVolume lightVolume(const Light& light) {
    ObjectVolume volume;
    switch (u8(light.type)) {
        case u8(LightType::Omni):
        case u8(LightType::Direct):
            volume.kind = ObjectVolume::Kind::Sphere;
            volume.half = {light.farRadius, light.farRadius, light.farRadius};
            break;
        case u8(LightType::Spot):
            volume.kind = ObjectVolume::Kind::Cone;
            volume.far = light.farRadius;
            volume.angle = light.bigAlpha;
            break;
        case u8(LightType::BoxEnv):
            volume.kind = ObjectVolume::Kind::Box;
            volume.half = light.boxFar;
            break;
        case u8(LightType::SphericEnv):  // 0x506800 case 7: a sphere (+0x54, taken as the far radius)
            volume.kind = ObjectVolume::Kind::Sphere;
            volume.half = {light.farRadius, light.farRadius, light.farRadius};
            break;
        case u8(LightType::PointCloud):  // 0x506800 case 12: the influence box (+0x60)
            volume.kind = ObjectVolume::Kind::Box;
            volume.half = light.boxHalfSize;
            break;
        case kLightTypeInfinite:
        case u8(LightType::InfiniteEnv):
            volume.kind = ObjectVolume::Kind::Infinite;
            break;
        default:
            break;
    }

    return volume;
}

ObjectVolume volumeObjectAsMade() {
    ObjectVolume volume;  // 0xB6EF90: +0x10 and +0x20 both (0, 0, 0, 1)
    volume.kind = ObjectVolume::Kind::Box;

    return volume;
}

ObjectVolume lensFlareVolume(const LensFlare& flare) {
    // 0x8342A0 (version above 4): the render instance's volume box (0xB6ECF0, min +0x10, max +0x20)
    const Gear::Vec3 boxMin{flare.boxMin[0], flare.boxMin[1], flare.boxMin[2]};
    const Gear::Vec3 boxMax{flare.boxMax[0], flare.boxMax[1], flare.boxMax[2]};
    ObjectVolume volume;

    volume.kind = ObjectVolume::Kind::Box;
    volume.center = (boxMin + boxMax) * 0.5f;
    volume.half = (boxMax - boxMin) * 0.5f;

    return volume;
}

ObjectVolume objectVolume(Assets& assets, const LyN::Objects::Object& object, bool prepared) {
    ObjectVolume volume;
    for (const LyN::Resource::Ref& ref : object.refs) {
        if (!ref.resolvedByLoader()) continue;

        if (ref.role == LyN::Objects::kComponentVisual) {
            auto visualInstance = assets.visualInstance(ref.key);
            auto mesh = visualInstance && visualInstance->visualKey ? assets.mesh(visualInstance->visualKey) : nullptr;
            if (!mesh) continue;

            const RenderMesh::Volume& meshVolume = mesh->render.volume;
            ObjectVolume visual;
            visual.kind = meshVolume.sphere ? ObjectVolume::Kind::Sphere : ObjectVolume::Kind::Box;
            visual.center = meshVolume.center;
            visual.half = meshVolume.sphere ? Gear::Vec3{meshVolume.radius, meshVolume.radius, meshVolume.radius}
                                            : meshVolume.half;

            volume.add(visual);
        } else if (ref.role == LyN::Objects::kComponentLight) {
            if (auto light = assets.light(ref.key)) {
                const ObjectVolume lightBox = lightVolume(*light);
                if (lightBox.kind != ObjectVolume::Kind::None) volume.add(lightBox);
            }
        } else if (ref.role == LyN::Objects::kComponentLensFlare) {
            if (auto flare = assets.lensFlare(ref.key)) volume.add(lensFlareVolume(*flare));
        } else if (ref.role == kComponentOccluder) {
            if (auto occluder = assets.occluder(ref.key)) volume.add(occluder->volume());
        } else if (ref.role == kComponentEffect) {
            // The effect's volume (vt+0x4C 0x818E30: the modifier's +0xF0, the volume object its item shares with the
            // object, made by 0xB6EF90): the item hands it its box in the render's update (0x4DB480), after the object's
            // first placement (the render follows the flush, 0x63BC00), so it places the object as made, a point.
            // [I] Later placements of a moved effect use that box (the item's +0x38 / +0x44), not mirrored.
            volume.add(volumeObjectAsMade());
        } else if (ref.role == LyN::Objects::kComponentParticles) {
            // The particle system's volume (+0xD0, vt+0x4C 0x7E9BE0; Particles/ParticleVolume.h): the item's box once
            // the object pass has prepared the modifier (0x63B9C0 -> 0x63D8B0 -> vt+0x3C 0x7E9B60: its flags have
            // 0x2002, the header's apply bit and the always-set 0x2000 of 0x75A120, and its object is
            // applied), which the object's first flush (0x610AE0: 0x63DB30's flag 4, then 0x63E1E0) follows; else
            // the volume object as it was made (0xB6EF90), a box of no size at the origin.
            // The scene's placement is made once, as that first flush leaves it (which objects the pass has
            // prepared by then is BuildActivity's, K3D/Scene.h; deviations.md T350).
            // (ZD_NO_PARTICLE_VOLUMES=1: every system as made, as the engine placed them before 2026-11-13)
            static const bool asMade = Gear::switchGet("ZD_NO_PARTICLE_VOLUMES") != nullptr;

            if (auto data = assets.particleVolume(ref.key)) {
                volume.add(!asMade && prepared && (data->modifierFlags & kParticleModifierApplied)
                               ? LyN::Particles::boxVolume(data->box)
                               : LyN::Particles::initialVolume());
            }
        }
    }

    return volume;
}

SectorPlacement placeObject(const SectorSystem& sectors, const ObjectVolume& volume, u32 controlFlags, u8 sectoMask,
                            const std::vector<u16>& exceptions, const Gear::Mat4& world) {
    SectorPlacement placement;
    const Gear::Vec3 position{world.m[12], world.m[13], world.m[14]};
    placement.point = position;
    if (sectors.empty() && exceptions.empty()) return placement;

    placement.infinite = volume.kind == ObjectVolume::Kind::Infinite;
    placement.hasVolume = volume.kind != ObjectVolume::Kind::None && !placement.infinite;
    placement.box = placement.hasVolume ? worldBox(volume, world) : WorldBox{};
    placement.byCenter = placement.hasVolume && (controlFlags & LyN::Objects::kControlSectoByCenter);
    if (placement.byCenter) placement.point = volumeCenter(volume, world);

    const WorldBox* queryBox = placement.hasVolume && !placement.byCenter ? &placement.box : nullptr;
    placement.sectors =
        sectors.objectSectors(sectoMask, exceptions, queryBox, placement.infinite, placement.point, &placement.outside);

    return placement;
}

}  // namespace LyN::K3D
