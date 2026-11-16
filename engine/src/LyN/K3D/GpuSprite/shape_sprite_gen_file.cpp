#include "K3D/GpuSprite/shape_sprite_gen_file.h"

namespace LyN::K3D {

namespace {

Gear::Vec3 readVec3(LyN::Resource::Reader& r) {
    Gear::Vec3 v;
    v.x = r.readF32();
    v.y = r.readF32();
    v.z = r.readF32();

    return v;
}

// 0xC15F50: one subsystem, over the defaults of 0xC150B0
ShapeSpriteGenFile::Subsystem readSubsystem(LyN::Resource::Reader& r, u32 version) {
    ShapeSpriteGenFile::Subsystem s;
    s.materialIndex = r.readU8();  // +4
    if (version != 0) {
        s.rate = r.readF32();    // +8 (and +0xC, the current rate)
        s.radius = r.readF32();  // +0x10
        if (version > 2) {
            s.ahead = r.readF32();  // +0x18
            s.fade = r.readF32();   // +0x1C
        }

        if (version > 1) {
            s.flags = r.readU32();                 // +0
            s.positionOffsetMin = readVec3(r);     // "m_positionOffsetMin"
            s.positionOffsetMax = readVec3(r);     // "m_positionOffsetMax"
            s.initSpeedMin = readVec3(r);          // "m_initSpeedMin"
            s.initSpeedMax = readVec3(r);          // "m_initSpeedMax"
            s.lifeMin = r.readF32();               // +0x60
            s.lifeMax = r.readF32();               // +0x64
            s.scaleMin[0] = r.readF32();           // "m_scaleMin"
            s.scaleMin[1] = r.readF32();
            s.scaleMax[0] = r.readF32();           // "m_scaleMax"
            s.scaleMax[1] = r.readF32();
            s.color = r.readU32();                 // +0x6C
        }

        if (version > 4) s.innerRadius = r.readF32();  // +0x14
        if (version > 6) s.id = r.readU32();           // +0x70
    }

    if (version < 6) s.flags |= 8;
    return s;
}

// 0xC15A50: a part's triangles, its area and its box
ShapeSpriteGenFile::Part readPart(LyN::Resource::Reader& r) {
    ShapeSpriteGenFile::Part p;
    p.triangles.resize(r.readU32());
    for (ShapeSpriteGenFile::Triangle& t : p.triangles) {
        t.a = readVec3(r);
        t.b = readVec3(r);
        t.c = readVec3(r);
        t.area = r.readF32();   // +0x24
        t.start = r.readF32();  // +0x28
    }

    p.area = r.readF32();  // +0xC
    p.min = readVec3(r);   // +0x1C
    p.max = readVec3(r);   // +0x28
    return p;
}

}  // namespace

ShapeSpriteGenFile parseShapeSpriteGen(const LyN::Resource::Resource& resource) {
    resource.expectTag("SSG");
    LyN::Resource::Reader r(resource.data());

    // The modifier header (0x6ECC80): magic 0xC0DEC0DE, mu16_MDF_Version 4, mu32_Flags,
    // u16Type 0x56, mu16_ID and the prefab reference
    if (r.readU32() != 0xC0DEC0DEu) throw Gear::LoadError("SSG: no modifier header");
    if (r.readU16() != 4) throw Gear::LoadError("SSG: modifier header version");
    r.skip(4 + 2 + 2 + 4);

    // The visual item's block (u32 0x014E4235, u32 0xFFFF, u16 0x0103, u32 0 in every shipped
    // file; [I] its reader isn't traced, nothing here uses it)
    r.skip(14);

    // 0xC15DF0
    ShapeSpriteGenFile f;
    f.version = r.readU32();
    const size_t materialAt = r.pos();
    f.materialListKey = resource.keyAt(materialAt, r.readU32());  // 0xC16600, +0x14
    const u32 count = f.version < 4 ? 1 : r.readU32();
    for (u32 i = 0; i < count; i++) f.subsystems.push_back(readSubsystem(r, f.version));
    if (f.version != 0) {
        f.shapeKey = resource.keyAt(r.pos(), r.readU32());

        // 0xC15830: the parts, then the shape's box
        f.parts.resize(r.readU32());
        for (ShapeSpriteGenFile::Part& p : f.parts) p = readPart(r);
        f.min = readVec3(r);  // +0x18
        f.max = readVec3(r);  // +0x24
    }

    if (r.remaining()) throw Gear::LoadError(Gear::format("SSG: %zu trailing bytes", r.remaining()));
    return f;
}

}  // namespace LyN::K3D
