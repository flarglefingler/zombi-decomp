#include "motion/file.h"

#include "core/log.h"
#include "obj/modifier_header.h"

namespace motion {

core::Mat4 Shape::transform() const {
    return core::Mat4::fromRowAxes(transformInBody,
                                   {transformInBody[12], transformInBody[13], transformInBody[14]});
}

namespace {

Shape readShape(res::Reader& r) {
    // 0x7A7BE0
    Shape s;
    s.type = r.readU32();
    s.gameMaterialId = r.readU32();
    s.soundMaterialId = r.readU32();
    switch (s.type) {  // the type data (vt+0x10)
        case Shape::Sphere: s.radius = r.readF32(); break;  // 0x7A7FC0
        case Shape::Box:                                    // 0x7A7E50
            s.halfExtents.x = r.readF32();
            s.halfExtents.y = r.readF32();
            s.halfExtents.z = r.readF32();
            break;
        case Shape::Capsule:  // 0x7A7EB0
            s.radius = r.readF32();
            s.halfLength = r.readF32();
            break;
        case Shape::Mesh:
        case Shape::Hull: s.geoKey = r.readU32(); break;  // 0x7A7F20
        default: throw core::LoadError(core::format("shape type %u", s.type));
    }
    s.flags = r.readU32();
    s.editorFlags = r.readU32();
    s.collisionGroup = r.readU32();
    s.collisionRules = r.readU32();
    s.collisionRules |= u64(r.readU32()) << 32;
    s.localGroup = r.readU32();
    s.localRules = r.readU32();
    s.queryFlags = r.readU32();
    s.queryFlags |= u64(r.readU32()) << 32;
    for (f32& f : s.transformInBody) f = r.readF32();
    return s;
}

Body readBody(res::Reader& r) {
    // 0x73E250 (the factory by type) -> 0x73F990, then the type's tail (vt+0x14)
    Body b;
    b.type = r.readU32();
    r.skip(5 * 4);  // m_sleepingLinearVelocity, _AngularVelocity, _StillDuration, m_linearDamping, m_angularDamping
    const u32 shapes = r.readU32();
    b.linkedEntityType = r.readU32();
    b.boneChannel = r.readU32();
    r.skip(4);  // m_parentBodyIndex
    r.skip(r.readU32() * 4);  // the children
    r.skip(9 * 4);  // m_mass, m_density, m_localCenterOfMass, the zones' sensibilities (shoot, floating, repulsive, door)
    b.flags = r.readU32();
    r.skip(4);  // m_editorFlags
    for (u32 i = 0; i < shapes; i++) b.shapes.push_back(readShape(r));
    switch (b.type) {
        case 3: {  // floating zone (0x73FE40): the visual effects, the sound effects, eleven floats
            r.skip(r.readU32() * 4);
            r.skip(r.readU32() * 8);
            r.skip(11 * 4);
            break;
        }
        case 4: r.skip(8 * 4); break;  // repulsive zone (0x740140)
        case 5: r.skip(2 * 4); break;  // door zone (0x73FDF0)
        default: break;                // 0x61DAC0: none for 0, 1, 2
    }
    return b;
}

}  // namespace

File parseFile(const res::Resource& resource) {
    // 0x7C8320 (only version 56 ships)
    resource.expectTag("MOTI");
    if (resource.version() != 56) throw core::LoadError(core::format("MOTI version %u", resource.version()));
    obj::readModifierHeader(resource);
    res::Reader r(resource.data());
    r.skip(18);  // the modifier header (0x6ECC80) with its prefab reference
    File f;
    f.gmlKey = r.readU32();  // 0x736F70
    f.matKey = r.readU32();  // zd_MAT_LoadCallback
    r.skip(4);               // m_contactAnalyze
    r.skip(r.readU32() * 4); // m_contactAnalyzeBodies
    r.skip(4 * 4);           // the contact analysis thresholds
    r.skip(4);               // m_soundsOnContacts
    r.skip(3 * 8);           // the sounds and their m_soundFileType
    r.skip(4);               // m_soundImpactStopsOtherSounds
    r.skip(4);               // m_skeletonExtractionPeriod (version > 0x37)
    const u32 bodies = r.readU32();
    for (u32 i = 0; i < bodies; i++) f.bodies.push_back(readBody(r));
    return f;
}

}  // namespace motion
