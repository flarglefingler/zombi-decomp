#include "K3D/Lights.h"

#include <algorithm>
#include <cmath>

namespace LyN::K3D {

namespace {

Gear::Vec3 readVec3(LyN::Resource::Reader& r) {
    Gear::Vec3 v;
    v.x = r.readF32();
    v.y = r.readF32();
    v.z = r.readF32();

    return v;
}

// pt_Direct / pt_Omni: t_Near.f32_Radius, t_Far.f32_Radius
void readRadii(LyN::Resource::Reader& r, Light& l) {
    l.nearRadius = r.readF32();
    l.farRadius = r.readF32();
}

// Environment light data shared by types 6-8 (0x507160), in file order.
void readEnv(LyN::Resource::Reader& r, Light& l) {
    EnvData& e = l.env;
    if (l.version > 0x19) e.cubemap = r.readU32();  // +0x28
    e.twist = r.readF32();                          // +0x00
    e.offset = readVec3(r);                         // +0x14 t_OffsetRendering
    e.cullDistance = r.readF32();                   // +0x20
    e.background = r.readU32();                     // +0x24
    if (l.version > 5) {
        e.filter = r.readF32();         // +0x04
        e.contrast = r.readF32();       // +0x08
        e.contrastPivot = r.readF32();  // +0x0C
        e.saturation = r.readF32();     // +0x10
    }
}

// SH probes (the point cloud branch of 0x514C20). Only the tetrahedral format
// (influence version >= 9) is implemented; it's the only one shipped.
ProbeCloud readProbeCloud(LyN::Resource::Reader& r, u32 version) {
    if (version < 9) throw Gear::LoadError(Gear::format("probe cloud version %u not supported", version));
    ProbeCloud c;
    u32 count = r.readU32();
    c.probes.resize(count);
    for (ShProbe& p : c.probes) {
        p.position = readVec3(r);  // probe.m_pos
        p.flags = r.readU32();
        for (f32& v : p.sh) v = r.readF32();
    }

    u32 tetraCount = r.readU32();
    c.tetraDets.resize(tetraCount);
    for (f32& d : c.tetraDets) d = r.readF32();  // m_shTetraDets
    c.tetras.resize(tetraCount);
    for (auto& t : c.tetras) {
        for (u16& i : t) {
            i = r.readU16();
            if (i >= count) throw Gear::LoadError("probe cloud tetrahedron references a missing probe");
        }
    }

    u32 listCount = r.readU32();
    c.cellTetras.resize(listCount);
    for (u16& t : c.cellTetras) t = r.readU16();
    c.gridX = r.readU16();
    c.gridY = r.readU16();
    c.gridMin = {r.readF32(), r.readF32()};
    c.gridMax = {r.readF32(), r.readF32()};
    c.cellCounts.resize(size_t(c.gridX) * c.gridY);
    u32 first = 0;
    for (u16& n : c.cellCounts) {
        n = r.readU16();
        c.cellFirst.push_back(first);
        first += n;
    }

    if (first > listCount) throw Gear::LoadError("probe cloud grid overruns its tetrahedron list");
    return c;
}

// Influence volume and probes (0x514C20).
void readInfluence(LyN::Resource::Reader& r, Light& l) {
    u32 v = l.influenceVersion;
    if (v > 2) r.readU32();                 // flags (bit 0 cleared on load)
    for (int i = 0; i < 5; i++) r.readU32();
    if (v > 7) r.readU32();
    u32 n = r.readU32();
    r.skip(size_t(n) * 16);                 // {u32, 12 bytes} entries
    if (v == 0) return;
    r.readU32();
    l.boxHalfSize = readVec3(r);            // m_boxHalfSize
    if (l.type == LightType::PointCloud) {
        if (v > 9) l.shGroup = r.readU8();  // +0x39
        if (v > 3) l.probeCloud = readProbeCloud(r, v);
    }

    r.readU32();
    r.readU32();
    r.readU32();                            // optional .tex
}

}  // namespace

ModifierHeader readModifierHeader(LyN::Resource::Reader& r) {
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError("modifier without 0xC0DEC0DE header");
    ModifierHeader h;
    h.mdfVersion = r.readU16();
    if (h.mdfVersion == 3) r.skip(2);
    h.flags = r.readU32();
    h.type = r.readU16();
    h.id = r.readU16();
    r.readU32();  // reference slot, resolved through the reference table

    return h;
}

Light parseLight(const LyN::Resource::Resource& resource) {
    resource.expectTag("LIG");
    LyN::Resource::Reader r(resource.data());
    Light l;
    l.header = readModifierHeader(r);

    u32 marker = r.readU32();
    u8 type;
    if ((marker >> 24) == 0x56) {
        l.version = marker & 0xFFFFF;
        type = r.readU8();
    } else {
        type = u8(marker);
    }

    if (type == 1) type = 0;
    if (l.version < 0x11 && type == 8) type = 0;
    l.type = LightType(type);
    if (l.version < 0x10) throw Gear::LoadError(Gear::format("light version %u not supported", l.version));

    l.b91 = r.readU8();
    l.lightMask = r.readU8();
    if (l.version < 0x12) r.skip(2);
    l.flags = r.readU32();
    l.color = r.readU32();
    l.multiplier = r.readF32();
    if (l.version < 0x1F) l.flags |= 0x800000;

    l.bAD = r.readU8();
    l.b92 = r.readU8();
    l.b94 = r.readU8();
    if (l.version < 0x22) {
        if (l.flags & 0x20) {
            l.flags &= ~0x20u;
            l.normalAttFactor = 0;
        }
    } else {
        l.normalAttFactor = r.readF32();  // mt_Params.m_normalAttFactor
    }

    if (l.version > 0x1D) l.shadowLodDist = r.readF32();  // mf_ShadowLodDist
    if (l.version >= 0xB) {
        l.editableRenderMask = r.readU32();  // mu32_EditableRenderMask
        if (l.version < 0x1D) l.editableRenderMask |= 0x4000;
    }

    if (l.version > 0x1F) l.viewportVisibility = r.readU32();  // m_viewportVisibilityInitValue
    if (l.flags & LightFlags::kVsm) {
        l.vsmEpsilon = r.readF32();             // m_vsmEpsilon
        l.vsmLightBleedingScale = r.readF32();  // m_vsmLightBleedingScale
    }

    if (l.version > 8) {
        l.textures[0] = r.readU32();
        l.textures[1] = r.readU32();
    }

    switch (type) {
        case 0:  // pt_Omni
        case 3:  // pt_Direct
            readRadii(r, l);
            break;
        case 4:  // pt_Spot
            readRadii(r, l);
            l.littleAlpha = r.readF32();  // f_LittleAlpha
            l.bigAlpha = r.readF32();     // f_BigAlpha
            if (l.version >= 9) {
                for (f32& s : l.shaft) s = r.readF32();
            } else {
                l.shaft[0] = l.shaft[1] = l.shaft[2] = 1;
            }

            break;
        case 5:  // pt_BoxDir
            l.boxNear = readVec3(r);
            l.boxFar = readVec3(r);
            if (l.version >= 10) {
                for (f32& s : l.shaft) s = r.readF32();
            } else {
                l.shaft[0] = l.shaft[1] = l.shaft[2] = 1;
            }

            break;
        case 6:  // box environment: t_Near, t_Far
            l.boxNear = readVec3(r);
            l.boxFar = readVec3(r);
            readEnv(r, l);
            break;
        case 7:  // spheric environment
            l.nearRadius = r.readF32();
            l.farRadius = r.readF32();
            readEnv(r, l);
            break;
        case 8:  // infinite environment
            readEnv(r, l);
            break;
        case 9: {  // pt_Sun
            // 0x507600 case 9 (shipped lights are version 35; the older layouts' defaults as there)
            l.sunMaxShadowDist = r.readF32();  // f_MaxShadowDist (+4)
            l.sunCascadeFactor = r.readF32();  // f_CascadeFactor (+8)
            if (l.version >= 4) {
                l.sunFarShadow = r.readU8();                         // +2
                l.sunCascades = std::min<u8>(r.readU8(), 4);         // +0
                if (l.version < 0x18) l.sunFarShadow = 0xFF;
            }

            if (l.version >= 0x13) l.sunEveryFrame = std::min<u8>(r.readU8(), 4);  // +1
            if (l.version > 0x18) l.sunMode = r.readU8();            // +3
            if (l.version >= 5) {
                l.sunVolumeMin = readVec3(r);  // t_SunVolumMin (+0x10)
                l.sunVolumeMax = readVec3(r);  // t_SunVolumMax (+0x1C)
            }

            l.sunThresholdFarCulling = 7.0f;
            if (l.version >= 0xD)
                l.sunThresholdFarCulling = r.readF32();  // f_ThresholdFarCulling (+0xC)
            else if (l.version >= 0xC)
                r.readF32();                       // read, then 7 below version 0xD
            if (l.version >= 0x18) {
                for (f32& v : l.sunBiasBase) v = r.readF32();      // f_ShwBiasBaseVP (+0x28)
                for (f32& v : l.sunBiasSlope) v = r.readF32();     // f_ShwBiasSlopeVP (+0x38)
                for (f32& v : l.sunBiasDist) v = r.readF32();      // f_ShwBiasDistVP (+0x48)
                for (f32& v : l.sunCascadeSplit) v = r.readF32();  // f_CascadeVP (+0x58)
            } else if (l.version >= 0xF) {
                throw Gear::LoadError("old sun light layout not supported");
            }

            break;
        }
        case 10:
            for (f32& p : l.type10Params) p = r.readF32();
            break;
        default:
            break;  // 12-14: no type data
    }

    if (l.version > 0x20 && (l.flags & LightFlags::kCastShadows)) {
        l.shadowParams[0] = r.readF32();
        l.shadowParams[1] = r.readF32();
    }

    if (l.version > 0x1A) {
        l.influenceVersion = l.version > 0x1B ? r.readU32() : 0;
        readInfluence(r, l);
    }

    if (l.version < 0x15) {
        if (type >= 6 && type <= 8)
            l.flags &= ~0x2000000u;
        else
            l.flags |= 0x2000000;
    }

    if (l.version < 0x17) l.flags &= ~0x4000000u;
    if (r.remaining() != 0) throw Gear::LoadError(Gear::format("%zu bytes left after the light", r.remaining()));
    return l;
}

bool ProbeCloud::sample(Gear::Vec3 p, f32 out[16]) const {
    // 0x4CF790 rejects an out-of-range 64 x 64 XY cell index. Within the cell it tries
    // the cached tetrahedron, then the cell's list in order; 0x4CF8D0 accepts only a tetrahedron
    // containing the point. The caller retains SH coefficients but not a tetrahedron index,
    // so the cell's list alone suffices for sampling.
    if (probes.empty() || !gridX || !gridY || gridMax.x <= gridMin.x || gridMax.y <= gridMin.y) return false;
    const int cx = int((p.x - gridMin.x) / (gridMax.x - gridMin.x) * gridX);
    const int cy = int((p.y - gridMin.y) / (gridMax.y - gridMin.y) * gridY);
    if (cx < 0 || cy < 0 || cx >= gridX || cy >= gridY) return false;
    auto weigh = [&](const std::array<u16, 4>& t, f32 w[4]) {
        Gear::Vec3 a = probes[t[0]].position, b = probes[t[1]].position, c = probes[t[2]].position,
                   d = probes[t[3]].position;
        Gear::Vec3 ab = b - a, ac = c - a, ad = d - a, ap = p - a;
        f32 det = Gear::dot(ab, Gear::cross(ac, ad));

        if (std::fabs(det) < 1e-12f) return false;
        w[1] = Gear::dot(ap, Gear::cross(ac, ad)) / det;
        w[2] = Gear::dot(ab, Gear::cross(ap, ad)) / det;
        w[3] = Gear::dot(ab, Gear::cross(ac, ap)) / det;
        w[0] = 1 - w[1] - w[2] - w[3];

        return std::min({w[0], w[1], w[2], w[3]}) >= 0.0f;
    };

    const size_t cell = size_t(cy) * gridX + cx;
    for (u32 i = 0; i < cellCounts[cell]; i++) {
        const u16 ti = cellTetras[cellFirst[cell] + i];
        if (ti >= tetras.size()) continue;
        f32 w[4];
        const auto& t = tetras[ti];
        if (!weigh(t, w)) continue;
        for (int j = 0; j < 16; j++)
            out[j] = probes[t[0]].sh[j] * w[0] + probes[t[1]].sh[j] * w[1] + probes[t[2]].sh[j] * w[2] +
                     probes[t[3]].sh[j] * w[3];

        return true;
    }

    return false;
}

}  // namespace LyN::K3D
