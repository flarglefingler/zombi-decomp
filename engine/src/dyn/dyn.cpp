#include "dyn/dyn.h"

#include "core/log.h"

namespace dyn {

Dyn::Dyn() = default;

Dyn Dyn::load(const res::Resource& resource) {
    res::Reader r(resource.data());
    // The modifier header (0x6ECC80): magic, version (3: two more bytes), flags, type, id, prefab key
    if (r.readU32() != 0xC0DEC0DEu) throw core::LoadError(".dyn: no modifier header");
    const u16 mdfVersion = r.readU16();
    if (mdfVersion == 3) r.skip(2);
    r.skip(4 + 2 + 2 + 4);
    const u32 v = resource.version();
    Dyn d;
    if (v >= 1) r.skip(4);
    d.recCount_ = r.readU8();
    r.skip(16);
    d.wallCos_ = r.readF32();
    if (v >= 2) d.maxStep_ = r.readF32();
    r.skip(8);
    const u32 n = v >= 3 ? r.readU32() : 1;
    auto vec3 = [&] {
        core::Vec3 p;
        p.x = r.readF32();
        p.y = r.readF32();
        p.z = r.readF32();
        return p;
    };
    for (u32 i = 0; i < n; i++) {
        Zdm z;
        z.type = Zdm::Type(r.readU8());
        z.flags = r.readU8();
        switch (z.type) {
        case Zdm::Sphere:  // 0x548850
            z.radius = r.readF32();
            z.center = vec3();
            r.skip(4);
            break;
        case Zdm::Box:  // 0x548740
            z.min = vec3();
            z.max = vec3();
            z.center = vec3();
            r.skip(4);
            break;
        case Zdm::Ellipsoid:  // 0x7B8E60
            z.radii = vec3();
            z.center = vec3();
            z.ellipsoidFlags = r.readU32();
            break;
        default: throw core::LoadError(core::format(".dyn: shape type %u", unsigned(z.type)));
        }
        d.zdms_.push_back(z);
    }
    if (v >= 4) d.controlZ_ = r.readU32() != 0;
    return d;
}

const Dyn::Report* Dyn::report(u32 n, u32 typeMask) const {
    for (auto it = reports_.rbegin(); it != reports_.rend(); ++it)
        if (it->flags & typeMask)
            if (n-- == 0) return &*it;
    return nullptr;
}

// TEMPORARY stand-in until the physics work lands (docs/formats/physics.md, 2.3): moves the
// owner by its horizontal speed, with no gravity and no collision, and reports ground.
void Dyn::apply(f32 dt, core::Mat4& owner, const cob::World* world) {
    (void)world;
    owner.at(0, 3) += speed_.x * dt;
    owner.at(1, 3) += speed_.y * dt;
    speed_.z = 0;
    reports_.clear();
    Report ground;
    ground.flags = kGround;
    ground.triangleNormal = ground.responseNormal = {0, 0, 1};
    reports_.push_back(ground);
    reportFlags_ = kGround;
    flags_ |= flag::OnGround;
}

}  // namespace dyn
