#include "NavigationModifier/NavFile.h"

#include "Gear/Logging/Log.h"

namespace LyN::NavigationModifier {

namespace {

Gear::Vec3 readVec3(LyN::Resource::Reader& r) {
    Gear::Vec3 v;
    v.x = r.readF32();
    v.y = r.readF32();
    v.z = r.readF32();

    return v;
}

}  // namespace

NavFile parse(const LyN::Resource::Resource& resource) {
    resource.expectTag("NAV_");
    NavFile f;
    f.version = u16(resource.version());
    const u16 v = f.version;
    if (v < 6) throw Gear::LoadError(Gear::format(".nav version %u isn't read (none shipped)", v));
    LyN::Resource::Reader r(resource.data());

    // the modifier header (0x6ECBB0): 0xC0DEC0DE, u16 4, u32 flags, u16 type 0x50, u16 id, u32 prefab
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError(".nav: no modifier header");
    r.skip(2 + 4 + 2 + 2 + 4);

    // maxNbLayers, then each layer's generation descriptor (0x76AFF8..0x76B639): skipped
    const u8 layers = r.readU8();
    for (u8 i = 0; i < layers; i++) {
        r.skip(27 * 4);           // useThisLayer .. useWall
        if (v > 8) {
            r.skip(5 * 4);        // numberOfwalls .. minNavmeshEdgeLength
            if (v < 0x11) r.skip(4);  // dummy
            r.skip(4);            // maxConvexAngle
        }

        r.skip(0x20);             // the layer's name
        if (v > 7) r.skip(4);     // generateCoverInfo
        if (v > 10) r.skip(4);    // useUNTR
    }

    r.skip(4 * 4);  // tileSize, mergeTiledMeshWhenPossible, usePhysicsModifiers, useColmapModifiers
    r.skip(4);      // the settings template (a reference from v7, m_settingsTemplateFileKey below)
    if (v > 6) {
        r.skip(4);  // m_updateCapturedNavmeshGeometryAfterNavmeshBuilding
        const u8 n = r.readU8();
        r.skip(size_t(n) * 4);  // the captured geometry's references
        r.skip(4 + 4);          // m_includeMovingNavmeshInCapturedNavmeshGeometry, the surface filter
    }

    if (v > 9) {
        const size_t at = r.pos();
        f.owner = resource.keyAt(at, r.readU32());  // big_RefSerializer → +0x44
    }

    r.skip(4 + 4 + 4);  // m_NavLinkDefaultParams.uniDirectional, .type, mb_nextNavLinkId

    // the LyN navlinks (0x76B89E..0x76B9FC), kept when their layer is below 8
    for (u32 n = r.readU32(); n; n--) {
        navigation::LinkDescriptor d;
        d.id = u64(r.readU32());
        d.id |= u64(r.readU32()) << 32;
        d.kind = v > 8 ? r.readU32() : 0;
        d.type = r.readU32();
        d.uniDirectional = r.readU32();
        d.layer = v > 1 ? r.readU8() : 0;
        for (auto& e : d.extremities) {
            e.surfaceType = r.readU32();
            e.position = readVec3(r);
            if (v > 8) e.position2 = readVec3(r);
            e.normal = readVec3(r);
        }

        if (d.layer < 8) f.navlinks.push_back(d);
    }

    if (v > 10)
        for (u32 n = r.readU32(); n; n--) r.skip(12 + 12 + 4);  // untraversable pins
    if (v > 11) f.master = r.readU32();
    if (v > 13) {
        const u8 n = r.readU8();
        r.skip(size_t(n) * 0x20);  // the area names
    }

    if (v > 2) f.timeSlice = r.readF32();
    f.available = r.readU32();
    f.blobOffset = r.pos();
    return f;
}

}  // namespace LyN::NavigationModifier
