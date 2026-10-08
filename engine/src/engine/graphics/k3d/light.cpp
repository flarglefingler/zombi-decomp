#include "k3d/light.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace k3d {

namespace {

core::Vec3 readVec3(res::Reader& r) {
    core::Vec3 v;
    v.x = r.readF32();
    v.y = r.readF32();
    v.z = r.readF32();
    return v;
}

// pt_Direct / pt_Omni: t_Near.f32_Radius, t_Far.f32_Radius
void readRadii(res::Reader& r, Light& l) {
    l.nearRadius = r.readF32();
    l.farRadius = r.readF32();
}

// Environment light data shared by types 6-8 (0x507160), in file order.
void readEnv(res::Reader& r, Light& l) {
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
ProbeCloud readProbeCloud(res::Reader& r, u32 version) {
    if (version < 9) throw core::LoadError(core::format("probe cloud version %u not supported", version));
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
            if (i >= count) throw core::LoadError("probe cloud tetrahedron references a missing probe");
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
    if (first > listCount) throw core::LoadError("probe cloud grid overruns its tetrahedron list");
    return c;
}

// Influence volume and probes (0x514C20).
void readInfluence(res::Reader& r, Light& l) {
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
        if (v > 9) r.readU8();
        if (v > 3) l.probeCloud = readProbeCloud(r, v);
    }
    r.readU32();
    r.readU32();
    r.readU32();                            // optional .tex
}

}  // namespace

ModifierHeader readModifierHeader(res::Reader& r) {
    if (r.readU32() != 0xC0DEC0DE) throw core::LoadError("modifier without 0xC0DEC0DE header");
    ModifierHeader h;
    h.mdfVersion = r.readU16();
    if (h.mdfVersion == 3) r.skip(2);
    h.flags = r.readU32();
    h.type = r.readU16();
    h.id = r.readU16();
    r.readU32();  // reference slot, resolved through the reference table
    return h;
}

Light parseLight(const res::Resource& resource) {
    resource.expectTag("LIG");
    res::Reader r(resource.data());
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
    if (l.version < 0x10) throw core::LoadError(core::format("light version %u not supported", l.version));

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
            l.sunMaxShadowDist = r.readF32();  // f_MaxShadowDist
            l.sunCascadeFactor = r.readF32();  // f_CascadeFactor
            if (l.version >= 4) {
                r.readU8();
                r.readU8();
            }
            if (l.version >= 0x13) r.readU8();
            if (l.version > 0x18) r.readU8();
            if (l.version >= 5) {
                readVec3(r);  // t_SunVolumMin
                readVec3(r);  // t_SunVolumMax
            }
            if (l.version >= 0xC) l.sunThresholdFarCulling = r.readF32();
            if (l.version >= 0x18) {
                r.skip(4 * 16);  // f_ShwBiasBaseVP, f_ShwBiasSlopeVP, f_ShwBiasDistVP, f_CascadeVP
            } else if (l.version >= 0xF) {
                throw core::LoadError("old sun light layout not supported");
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
        if (type >= 6 && type <= 8) l.flags &= ~0x2000000u;
        else l.flags |= 0x2000000;
    }
    if (l.version < 0x17) l.flags &= ~0x4000000u;
    if (r.remaining() != 0) throw core::LoadError(core::format("%zu bytes left after the light", r.remaining()));
    return l;
}

bool ProbeCloud::sample(core::Vec3 p, f32 out[16]) const {
    if (probes.empty()) return false;
    auto weigh = [&](const std::array<u16, 4>& t, f32 w[4]) {
        core::Vec3 a = probes[t[0]].position, b = probes[t[1]].position, c = probes[t[2]].position,
                   d = probes[t[3]].position;
        core::Vec3 ab = b - a, ac = c - a, ad = d - a, ap = p - a;
        f32 det = core::dot(ab, core::cross(ac, ad));
        if (std::fabs(det) < 1e-12f) return false;
        w[1] = core::dot(ap, core::cross(ac, ad)) / det;
        w[2] = core::dot(ab, core::cross(ap, ad)) / det;
        w[3] = core::dot(ab, core::cross(ac, ap)) / det;
        w[0] = 1 - w[1] - w[2] - w[3];
        return true;
    };

    // Tetrahedra overlapping p's grid cell; take the one p is most inside of.
    const std::array<u16, 4>* best = nullptr;
    f32 bestW[4], bestScore = -std::numeric_limits<f32>::infinity();
    if (gridX && gridY && gridMax.x > gridMin.x && gridMax.y > gridMin.y) {
        int cx = int((p.x - gridMin.x) / (gridMax.x - gridMin.x) * gridX);
        int cy = int((p.y - gridMin.y) / (gridMax.y - gridMin.y) * gridY);
        cx = std::clamp(cx, 0, int(gridX) - 1);
        cy = std::clamp(cy, 0, int(gridY) - 1);
        size_t cell = size_t(cy) * gridX + cx;
        for (u32 i = 0; i < cellCounts[cell]; i++) {
            u16 ti = cellTetras[cellFirst[cell] + i];
            if (ti >= tetras.size()) continue;
            f32 w[4];
            if (!weigh(tetras[ti], w)) continue;
            f32 score = std::min({w[0], w[1], w[2], w[3]});
            if (score > bestScore) {
                bestScore = score;
                best = &tetras[ti];
                std::copy(w, w + 4, bestW);
            }
        }
    }
    std::fill(out, out + 16, 0.0f);
    if (best && bestScore > -0.25f) {
        f32 sum = 0;
        for (f32& w : bestW) sum += (w = std::max(w, 0.0f));
        for (int k = 0; k < 4; k++) {
            for (int j = 0; j < 16; j++) out[j] += probes[(*best)[k]].sh[j] * bestW[k] / sum;
        }
        return true;
    }
    const ShProbe* nearest = &probes[0];
    f32 nearestDist = std::numeric_limits<f32>::infinity();
    for (const ShProbe& pr : probes) {
        f32 d = core::length(pr.position - p);
        if (d < nearestDist) nearestDist = d, nearest = &pr;
    }
    std::copy(nearest->sh, nearest->sh + 16, out);
    return true;
}

}  // namespace k3d
