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

namespace LyN::K3D {

void ObjectVolume::box(Gear::Vec3& lo, Gear::Vec3& hi) const {
    if (kind == Kind::Sphere) {
        lo = center - Gear::Vec3{half.x, half.x, half.x};
        hi = center + Gear::Vec3{half.x, half.x, half.x};
    } else if (kind == Kind::Cone) {  // the cone's box about +Y (see coneBox)
        const f32 r = far * std::sin(angle);
        lo = {-r, 0, -r};
        hi = {r, far, r};
    } else {
        lo = center - half;
        hi = center + half;
    }
}

void ObjectVolume::add(const ObjectVolume& v) {
    if (kind == Kind::None) {
        *this = v;
        return;
    }

    if (kind == Kind::Infinite) return;
    if (v.kind == Kind::Infinite) {  // only replaces a merged box (0x63DB30)
        if (merged) *this = v;
        return;
    }

    Gear::Vec3 lo, hi, vlo, vhi;
    box(lo, hi);
    v.box(vlo, vhi);
    lo = {std::min(lo.x, vlo.x), std::min(lo.y, vlo.y), std::min(lo.z, vlo.z)};
    hi = {std::max(hi.x, vhi.x), std::max(hi.y, vhi.y), std::max(hi.z, vhi.z)};
    kind = Kind::Box;
    center = (lo + hi) * 0.5f;
    half = hi - center;
    merged = true;
}

WorldBox coneBox(Gear::Vec3 apex, Gear::Vec3 axis, f32 length, f32 angle) {
    axis = Gear::normalize(axis);
    const f32 r1 = length * std::sin(angle), d1 = length * std::cos(angle);
    const f32 r2 = angle <= 1e-7f ? 0.0f : r1 - (length - d1) / std::tan(angle);
    const Gear::Vec3 span{std::sqrt(std::max(0.0f, 1.0f - axis.x * axis.x)),
                          std::sqrt(std::max(0.0f, 1.0f - axis.y * axis.y)),
                          std::sqrt(std::max(0.0f, 1.0f - axis.z * axis.z))};
    Gear::Vec3 lo = apex, hi = apex;
    const std::pair<f32, f32> discs[2] = {{d1, r1}, {length, r2}};

    for (auto [d, r] : discs) {
        const Gear::Vec3 c = apex + axis * d;
        lo = {std::min(lo.x, c.x - span.x * r), std::min(lo.y, c.y - span.y * r), std::min(lo.z, c.z - span.z * r)};
        hi = {std::max(hi.x, c.x + span.x * r), std::max(hi.y, c.y + span.y * r), std::max(hi.z, c.z + span.z * r)};
    }

    return {(lo + hi) * 0.5f, (hi - lo) * 0.5f};
}

Gear::Vec3 volumeCenter(const ObjectVolume& v, const Gear::Mat4& m) {
    if (v.kind == ObjectVolume::Kind::Cone)
        return Gear::Vec3{m.m[12], m.m[13], m.m[14]} + Gear::Vec3{m.m[4], m.m[5], m.m[6]} * (v.far * 0.5f);
    return m.transformPoint(v.center);
}

WorldBox worldBox(const ObjectVolume& v, const Gear::Mat4& m) {
    if (v.kind == ObjectVolume::Kind::Cone)
        return coneBox({m.m[12], m.m[13], m.m[14]}, {m.m[4], m.m[5], m.m[6]}, v.far, v.angle);
    const Gear::Vec3 c = m.transformPoint(v.center);
    if (v.kind == ObjectVolume::Kind::Sphere) return {c, {v.half.x, v.half.x, v.half.x}, v.half.x};
    const Gear::Vec3 h = v.half;
    WorldBox b{c,
               {std::fabs(m.at(0, 0)) * h.x + std::fabs(m.at(0, 1)) * h.y + std::fabs(m.at(0, 2)) * h.z,
                std::fabs(m.at(1, 0)) * h.x + std::fabs(m.at(1, 1)) * h.y + std::fabs(m.at(1, 2)) * h.z,
                std::fabs(m.at(2, 0)) * h.x + std::fabs(m.at(2, 1)) * h.y + std::fabs(m.at(2, 2)) * h.z}};

    b.axes = {Gear::Vec3{m.m[0], m.m[1], m.m[2]} * h.x, Gear::Vec3{m.m[4], m.m[5], m.m[6]} * h.y,
              Gear::Vec3{m.m[8], m.m[9], m.m[10]} * h.z};
    b.oriented = true;
    return b;
}

ObjectVolume lightVolume(const Light& l) {
    ObjectVolume v;
    switch (u8(l.type)) {
        case u8(LightType::Omni):
        case u8(LightType::Direct):
            v.kind = ObjectVolume::Kind::Sphere;
            v.half = {l.farRadius, l.farRadius, l.farRadius};
            break;
        case u8(LightType::Spot):
            v.kind = ObjectVolume::Kind::Cone;
            v.far = l.farRadius;
            v.angle = l.bigAlpha;
            break;
        case u8(LightType::BoxEnv):
            v.kind = ObjectVolume::Kind::Box;
            v.half = l.boxFar;
            break;
        case u8(LightType::SphericEnv):  // 0x506800 case 7: a sphere (+0x54, taken as the far radius)
            v.kind = ObjectVolume::Kind::Sphere;
            v.half = {l.farRadius, l.farRadius, l.farRadius};
            break;
        case u8(LightType::PointCloud):  // 0x506800 case 12: the influence box (+0x60)
            v.kind = ObjectVolume::Kind::Box;
            v.half = l.boxHalfSize;
            break;
        case 2:
        case u8(LightType::InfiniteEnv):
            v.kind = ObjectVolume::Kind::Infinite;
            break;
        default:
            break;
    }

    return v;
}

ObjectVolume volumeObjectAsMade() {
    ObjectVolume v;  // 0xB6EF90: +0x10 and +0x20 both (0, 0, 0, 1)
    v.kind = ObjectVolume::Kind::Box;
    return v;
}

ObjectVolume lensFlareVolume(const LensFlare& flare) {
    // 0x8342A0 (version above 4): the render instance's volume box (0xB6ECF0, min +0x10, max +0x20)
    const Gear::Vec3 lo{flare.boxMin[0], flare.boxMin[1], flare.boxMin[2]};
    const Gear::Vec3 hi{flare.boxMax[0], flare.boxMax[1], flare.boxMax[2]};
    ObjectVolume v;

    v.kind = ObjectVolume::Kind::Box;
    v.center = (lo + hi) * 0.5f;
    v.half = (hi - lo) * 0.5f;
    return v;
}

ObjectVolume objectVolume(Assets& assets, const LyN::Objects::Object& o, bool prepared) {
    ObjectVolume volume;
    for (const LyN::Resource::Ref& ref : o.refs) {
        if (!ref.resolvedByLoader()) continue;
        if (ref.role == LyN::Objects::kComponentVisual) {
            auto vi = assets.visualInstance(ref.key);
            auto mesh = vi && vi->visualKey ? assets.mesh(vi->visualKey) : nullptr;
            if (!mesh) continue;
            const RenderMesh::Volume& mv = mesh->render.volume;
            ObjectVolume v;
            v.kind = mv.sphere ? ObjectVolume::Kind::Sphere : ObjectVolume::Kind::Box;
            v.center = mv.center;
            v.half = mv.sphere ? Gear::Vec3{mv.radius, mv.radius, mv.radius} : mv.half;
            volume.add(v);
        } else if (ref.role == LyN::Objects::kComponentLight) {
            if (auto light = assets.light(ref.key)) {
                const ObjectVolume v = lightVolume(*light);
                if (v.kind != ObjectVolume::Kind::None) volume.add(v);
            }
        } else if (ref.role == LyN::Objects::kComponentLensFlare) {
            if (auto flare = assets.lensFlare(ref.key)) volume.add(lensFlareVolume(*flare));
        } else if (ref.role == kComponentOccluder) {
            if (auto occ = assets.occluder(ref.key)) volume.add(occ->volume());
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
            if (auto data = assets.particleVolume(ref.key))
                volume.add(!asMade && prepared && (data->modifierFlags & 1) ? LyN::Particles::boxVolume(data->box)
                                                                            : LyN::Particles::initialVolume());
        }
    }

    return volume;
}

SectorPlacement placeObject(const SectorSystem& sectors, const ObjectVolume& volume, u32 controlFlags, u8 sectoMask,
                            const std::vector<u16>& exceptions, const Gear::Mat4& world) {
    SectorPlacement p;
    const Gear::Vec3 position{world.m[12], world.m[13], world.m[14]};
    p.point = position;
    if (sectors.empty() && exceptions.empty()) return p;
    p.infinite = volume.kind == ObjectVolume::Kind::Infinite;
    p.hasVolume = volume.kind != ObjectVolume::Kind::None && !p.infinite;
    p.box = p.hasVolume ? worldBox(volume, world) : WorldBox{};
    p.byCenter = p.hasVolume && (controlFlags & LyN::Objects::kControlSectoByCenter);
    if (p.byCenter) p.point = volumeCenter(volume, world);
    p.sectors = sectors.objectSectors(sectoMask, exceptions, p.hasVolume && !p.byCenter ? &p.box : nullptr, p.infinite,
                                      p.point, &p.outside);

    return p;
}

}  // namespace LyN::K3D
