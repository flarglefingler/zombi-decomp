#include "obj/zone.h"

#include "k3d/light.h"  // readModifierHeader

namespace obj {

Zone parseZone(const res::Resource& resource) {
    resource.expectTag("ZDE");
    const u32 version = resource.version();
    res::Reader r(resource.data());
    k3d::readModifierHeader(r);
    Zone z;
    z.config = r.readU32();
    z.shape = r.readU8();
    r.readU8();
    if (version >= 4) r.readU8();
    z.designFlags = r.readU32();
    if (version > 4) z.configIndex = r.readU32();
    auto vec3 = [&] { return core::Vec3{r.readF32(), r.readF32(), r.readF32()}; };
    if (z.shape == 0) {
        z.radius = r.readF32();
        z.center = vec3();
    } else if (z.shape < 4) {
        z.min = vec3();
        z.max = vec3();
        z.center = vec3();
    } else {
        throw core::LoadError(core::format("zone shape %u not supported", z.shape));
    }
    return z;
}

bool Zone::contains(const core::Mat4& objectWorld, core::Vec3 point) const {
    const core::Vec3 p = objectWorld.inverse().transformPoint(point);
    if (shape == 0) return core::length(p - center) <= radius;
    return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y && p.z >= min.z && p.z <= max.z;
}

}  // namespace obj
