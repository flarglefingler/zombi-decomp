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

RenderSettings readSettings(res::Reader& r) {
    RenderSettings s;
    s.version = r.readU32();
    if (s.version < 0x13) throw core::LoadError(core::format("render settings version %u not supported", s.version));
    r.skip(2);
    if (s.version > 0x11) r.skip(1);
    r.skip(2);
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

    // 0x489DE0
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

    s.hdr = readHdr(r);  // 0x47A920; the settings continue, not read yet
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

}  // namespace wor
