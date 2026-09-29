#include "wor/world.h"

#include "core/log.h"

namespace wor {

namespace {

// One of the four editor views (0x6151B0). Only version 6 and later are supported:
// version, camMatrix, isoZoom, a float, _pt_View->u32_Flags, _pt_View->u32_DrawGlobalMask.
void skipView(res::Reader& r) {
    u32 version = r.readU32();
    if (version < 6) throw core::LoadError(core::format("view version %u not supported", version));
    r.skip(16 * 4 + 4 + 4 + 4 + 4);
}

void readVec4(res::Reader& r, f32 out[4]) {
    for (int i = 0; i < 4; i++) out[i] = r.readF32();
}

HdrSettings readHdr(res::Reader& r) {
    HdrSettings h;
    h.version = r.readU32();
    int n = 0;
    for (int i = 0; i < 6; i++) h.scalars[n++] = r.readF32();
    if (h.version > 5) {
        for (int i = 0; i < 3; i++) h.scalars[n++] = r.readF32();
    }
    h.scalars[n++] = r.readF32();
    readVec4(r, h.blueShiftVector);
    readVec4(r, h.luminanceVector);
    readVec4(r, h.gaussianVector);
    for (int i = 0; i < 7; i++) h.scalars[n++] = r.readF32();
    readVec4(r, h.luminanceControl);
    return h;
}

// The post-process object (0x4D4180). Version-gated in the same order as the engine; every
// world and .rdp in the game checks out against its reference table.
PostProcessSettings readPost(res::Reader& r) {
    PostProcessSettings p;
    u32 v = p.version = r.readU32();
    r.readU32();
    if (v >= 5) p.effects = r.readU32();
    r.skip(8);
    readVec4(r, p.luminanceWeights);
    readVec4(r, p.bloomThreshold);
    r.readU32();                         // 0x488A80
    if (v >= 9) r.readU32();             //   curve reference
    if (v != 0) {
        p.bloomWeight = r.readF32();
        p.bloomAlphaWeight = r.readF32();
    }
    if (v > 3) {
        p.stars = r.readU32();
        p.bloomFeedback = r.readU32();
        r.readU32();                     // +0x10
        r.skip(16);                      // +0x64, +0x60 (star length), +0x68, +0x6C
        p.bloomAspect = r.readF32();
    }
    if (v > 9) {
        p.autoLuminance = r.readU32();
        r.skip(16);                      // +0xA0..+0xAC
    }
    if (v > 10) p.bloomBoosterA = r.readF32();
    if (v > 11) r.skip(v > 0x1F ? 12 : 8);
    if (v > 0x1A) r.skip(24);
    if (v > 1) {
        bool dof = (r.readU32() & 1) != 0;  // the DOF switch sets effects bit 2
        p.effects = (p.effects & ~4u) | (dof ? 4u : 0u);
        r.skip(v > 0x22 ? 36 : 32);
    }
    if (v > 2) {
        p.remapEnabled = (r.readU32() & 1) != 0;
        p.effects = (p.effects & ~0x10u) | (p.remapEnabled ? 0x10u : 0u);
        for (u32& c : p.remapCurves) c = r.readU32();
    }
    if (v > 5) p.saturation = r.readF32();
    if (v > 0xE) r.readF32();            // +0x128
    if (v > 0x19) r.readU32();           // +0x16C
    if (v > 6) r.skip(12);
    if (v > 7) p.noise = r.readF32();
    if (v > 0xC) r.skip(16);
    if (v > 0xD) r.skip(16);
    if (v > 0xF) r.skip(28);
    if (v > 0x11) {
        r.skip(32);
        if (v > 0x12) r.skip(20);        // texture reference, 4 values
        if (v > 0x13) r.skip(20);        // 4 curve references, 1 value
    }
    if (v > 0x14) r.skip(32);
    if (v == 0x16) r.readU32();
    if (v > 0x18) r.skip(16);
    if (v > 0x1B) {
        r.readU32();                     // +0x2C8
        p.vignetteStrength = r.readF32();
        p.vignetteTexture = r.readU32();
    }
    if (v > 0x1C) {
        p.vignetteCenter = r.readF32();
        p.vignetteWidth = r.readF32();
    }
    if (v > 0x1D) r.skip(12);
    if (v >= 0x1F) r.skip(v > 0x20 ? 40 : 36);
    if (v > 0x21) {                      // 0x488A00, on the sub-object at +0x2F0
        r.readU32();
        p.chromaticAberration = r.readF32();
    }
    return p;
}

RenderSettings readSettings(res::Reader& r) {
    RenderSettings s;
    s.version = r.readU32();
    if (s.version < 0x13) throw core::LoadError(core::format("render settings version %u not supported", s.version));
    r.readU8();                        // +0
    s.priority = r.readU8();
    if (s.version > 0x11) r.readU8();  // +4
    s.viewports = r.readU8();
    r.readU8();                        // +3
    s.color9C = r.readU32();
    s.ambient = r.readU32();
    s.colorA4 = r.readU32();
    if (s.version > 0x10) r.skip(1);
    s.lightFactor = r.readF32();
    s.envIntensity = r.readF32();
    s.rimColor = r.readU32();
    if (s.version > 0x14) r.skip(16);  // four floats at +0xB0, clamped to 1 below version 0x17

    // 0x489B10
    r.readU32();
    r.skip(12);

    // 0x489DE0 (fog)
    u32 v = r.readU32();
    r.readU32();
    if (v > 2) r.readU32();
    if (v > 3) r.readU32();
    r.skip(4 + 4 + 1 + 1 + 2 + 4 + 4);
    if (v >= 2) r.skip(8);

    // 0x47A650 (smog)
    v = r.readU32();
    r.skip(8);
    if (v < 4) r.skip(8);
    r.readU32();
    if (v < 4) r.skip(4);
    r.readU32();
    if (v < 4) r.skip(0x20);
    if (v > 1) {
        if (v < 4) r.skip(8);
        r.readU32();  // reference
    }
    if (v >= 3) r.skip(8);
    if (v > 4) r.readU32();  // smog texture reference
    if (v > 5) r.skip(8);    // m_smogTexScale
    if (v > 6) r.readU32();

    s.hdr = readHdr(r);  // 0x47A920

    // 0x489BF0
    v = r.readU32();
    r.skip(8);
    if (v > 1) r.skip(24);

    // 0x48A040
    v = r.readU32();
    r.readU32();
    if (v < 2) r.skip(8);
    else r.readU32();
    if (v > 2) r.skip(8);

    s.post = readPost(r);  // 0x4D4180
    if (s.version >= 6) s.groups = r.readU32();
    if (s.version < 0x10) s.groups = ((s.groups >> 1) & 0x7FFF0000) | (s.groups & 0xFFFF);
    if (s.version > 6) {
        s.fadeIn = r.readF32();
        s.fadeOut = r.readF32();
    }
    if (s.version > 0x13) s.groups &= ~0x2000u;  // the HDR group is never overridden
    // Then 0x48A170, 0x48A720 and 0x489B10, not read yet.
    return s;
}

}  // namespace

World parse(u32 key, const res::Resource& resource) {
    resource.expectTag("WOR_");
    World w;
    w.key = key;
    w.refs = resource.refs();
    for (const res::Ref& ref : resource.refs()) {
        if (ref.resolvedByLoader()) w.objectKeys.push_back(ref.key);
    }
    if (resource.version() >= 2) {
        try {
            res::Reader r(resource.data());
            for (int i = 0; i < 4; i++) skipView(r);
            w.settings = readSettings(r);
        } catch (const core::LoadError& e) {
            LOG_WARN("world %08X: render settings not read: %s", key, e.what());
        }
    }
    return w;
}

RenderParams parseRenderParams(const res::Resource& resource) {
    resource.expectTag("RDP");
    auto data = resource.data();
    res::Reader r(data);
    if (r.readU32() != 0xC0DEC0DE) throw core::LoadError("render parameters without 0xC0DEC0DE header");
    u16 mdfVersion = r.readU16();
    r.skip(12);
    RenderParams p;
    p.settings = readSettings(r);
    if (mdfVersion > 1) {
        // The settings' tail isn't parsed; the boxes are the last 24 bytes.
        if (data.size() < r.pos() + 24) throw core::LoadError("render parameters too short for their boxes");
        const u8* box = data.data() + data.size() - 24;
        for (int i = 0; i < 3; i++) {
            p.boxNear[i] = core::readF32(box + 4 * i);
            p.boxFar[i] = core::readF32(box + 12 + 4 * i);
        }
        p.hasBox = true;
    }
    return p;
}

}  // namespace wor
