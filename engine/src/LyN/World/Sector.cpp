#include "World/Sector.h"

namespace wor {

namespace {

core::Vec3 readVec3(res::Reader& r) {
    const f32 x = r.readF32(), y = r.readF32(), z = r.readF32();
    return {x, y, z};
}

}  // namespace

// 0x6EA230, the "u_NbrUsedSector" branch (versions 12 and later): per sector its index and the
// pt_Sec fields, then the portals. The older branch (a fixed table of tmpMaxSecto sectors) isn't
// in the shipped data.
SectorBlock readSectors(res::Reader& r, core::Vec3 offset) {
    SectorBlock b;
    b.version = r.readU32();
    if (b.version < 0xC) throw core::LoadError(core::format("sector block version %u not supported", b.version));
    const u32 count = r.readU32();  // u_NbrUsedSector

    for (u32 i = 0; i < count; i++) {
        Sector s;
        s.index = r.readU16();  // u_SectorIndex
        if (s.index >= 0x100) throw core::LoadError(core::format("sector index %u out of range", s.index));
        s.name = r.readFixedString(0x40);
        s.flags = r.readU32();
        s.level = r.readU8();
        s.hierarchy = r.readU8();
        s.volumeType = r.readU8();
        s.meshHeight = r.readF32();
        if (s.hierarchy == 1) r.skip(12);  // t_GridDesc: f_SubSectorSizeX, f_SubSectorSizeY, b_WorldAlign
        if (s.hierarchy == 2) r.skip(4);   // t_KDTreeDesc.f_MinWidth
        u32 n = r.readU32();
        if (n > 0x40) throw core::LoadError(core::format("sector %u: %u visible entries", s.index, n));
        for (u32 k = 0; k < n; k++) {
            const u32 v = r.readU32();  // au32_Visible[j]: a sector index, 0 for an empty slot
            if (v) s.visible.push_back(u16(v));
        }

        n = r.readU32();
        if (n > 0x40) throw core::LoadError(core::format("sector %u: %u active entries", s.index, n));
        for (u32 k = 0; k < n; k++) {
            const u32 v = r.readU32();  // au32_Actif[j]
            if (v) s.active.push_back(u16(v));
        }

        if (s.volumeType == 0 || s.volumeType == 2) {
            // getAABox() / getOOBox().t_Box (0x548740): t_Min, t_Max, t_Center, then 4 bytes skipped
            const core::Vec3 lo = readVec3(r), hi = readVec3(r);
            const core::Vec3 center = readVec3(r) + offset;  // the loader moves the centre by the world's offset
            r.skip(4);
            s.boxMin = center + lo;
            s.boxMax = center + hi;
            if (s.volumeType == 2) r.skip(16 * 4);  // getOOBox().at_Matrix
        } else if (s.volumeType == 1) {
            for (core::Vec3& p : s.convex) p = readVec3(r) + offset;  // getConvex().at_Points
        } else {
            throw core::LoadError(core::format("sector %u: volume type %u", s.index, s.volumeType));
        }

        b.sectors.push_back(std::move(s));
    }

    const u32 portals = r.readU32();  // mu32_NumPortals
    for (u32 i = 0; i < portals; i++) {
        Portal p;
        p.name = r.readFixedString(0x40);
        p.sector1 = r.readU32();
        p.sector2 = r.readU32();
        p.flags = r.readU32();
        for (core::Vec3& v : p.vertices) v = readVec3(r) + offset;
        b.portals.push_back(std::move(p));
    }

    return b;
}

}  // namespace wor
