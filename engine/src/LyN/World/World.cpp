#include "World/World.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"

// World (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   World.cpp                         (no class of its own)
//   WorldCallbacks.cpp                (no class of its own)
//   Sector.cpp                        (no class of its own)

namespace LyN::World {

namespace {

// One of the four editor views (0x6151B0). Only version 6 and later are supported:
// version, camMatrix, isoZoom, a float, _pt_View->u32_Flags, _pt_View->u32_DrawGlobalMask.
void skipView(LyN::Resource::Reader& r) {
    u32 version = r.readU32();
    if (version < 6) throw Gear::LoadError(Gear::format("view version %u not supported", version));
    r.skip(16 * 4 + 4 + 4 + 4 + 4);
}

void readVec4(LyN::Resource::Reader& r, f32 out[4]) {
    for (int i = 0; i < 4; i++) out[i] = r.readF32();
}

HdrSettings readHdr(LyN::Resource::Reader& r) {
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
PostProcessSettings readPost(LyN::Resource::Reader& r) {
    PostProcessSettings p;
    u32 v = p.version = r.readU32();
    r.readU32();
    if (v >= 5) p.effects = r.readU32();
    r.skip(8);
    readVec4(r, p.luminanceWeights);
    readVec4(r, p.bloomThreshold);
    p.bloomRadius = r.readF32();         // 0x488A80: +0x90
    if (v >= 9) r.readU32();             //   a .crv animating it (none shipped)
    if (v != 0) {
        p.bloomWeight = r.readF32();
        p.bloomAlphaWeight = r.readF32();
    }

    if (v > 3) {
        p.stars = r.readU32() & 1;
        p.bloomFeedback = r.readU32() & 1;
        r.readU32();                     // +0x10 god rays
        r.skip(16);                      // +0x64 star length, +0x60 star gain, +0x68, +0x6C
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
        r.readF32();                     // +0xF0 (f4_DOFParams2, which no PC shader reads)
        p.dofNear[0] = r.readF32();
        p.dofNear[1] = r.readF32();
        r.readF32();                     // +0xFC (f4_DOFParams2)
        p.dofFar[0] = r.readF32();
        p.dofFar[1] = r.readF32();
        p.dofBlurSpread = r.readF32();
        p.dofBorder = r.readF32();
        if (v > 0x22) r.readU32();       // +0x110, unused by the DOF
    }

    if (v > 2) {
        p.remapEnabled = (r.readU32() & 1) != 0;
        p.effects = (p.effects & ~0x10u) | (p.remapEnabled ? 0x10u : 0u);
        for (u32& c : p.remapCurves) c = r.readU32();
    }

    if (v > 5) p.saturation = r.readF32();
    if (v > 0xE) p.remapMaskDefault = r.readF32();  // +0x128
    if (v > 0x19) p.refractionFlags = r.readU32();  // +0x16C

    // remanence (slot 6): +0x190, +0x194 and +0x1A0 are in the file, +0x198 keeps the constructor's 1 (0x487390)
    if (v > 6) {
        p.remanenceWeight = r.readF32();
        p.remanenceCap = r.readF32();
        r.skip(4);  // +0x1A0: copied by the group's blend (0x6A9260), read by no effect traced
    }

    if (v > 7) p.noise = r.readF32();
    if (v > 0xC) readVec4(r, p.zoomBlur);
    if (v > 0xD) {
        r.skip(8);                       // +0x1E0, +0x1E4
        p.boxBlurMaskDefault = r.readF32();  // +0x1E8: the box blur's mask default (0x4B9D40)
        r.skip(4);                       // +0x1EC
    }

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

    if (v > 0x1D) {                      // fullscreen colour
        p.fullscreenFlags = r.readU32();
        p.fullscreenColor = r.readU32();
        p.fullscreenMaskDefault = r.readF32();
    }

    if (v >= 0x1F) {
        p.depthFog = (r.readU32() & 1) != 0;
        p.fogBloomRange = r.readU32();
        p.fogColorLow = r.readU32();
        p.fogColorHigh = r.readU32();
        p.fogSaturation = r.readF32();
        p.bloomMergeScale = r.readF32();
        p.fogDensity = r.readF32();
        p.fogDepth[0] = r.readF32();
        p.fogDepth[1] = r.readF32();
        if (v > 0x20) p.fogStrength = r.readF32();
    }

    if (v > 0x21) {                      // 0x488A00, on the sub-object at +0x2F0
        r.readU32();
        p.chromaticAberration = r.readF32();
    }

    return p;
}

RenderSettings readSettings(LyN::Resource::Reader& r) {
    RenderSettings s;
    s.version = r.readU32();
    if (s.version < 0x13) throw Gear::LoadError(Gear::format("render settings version %u not supported", s.version));
    r.readU8();                        // +0
    s.priority = r.readU8();
    if (s.version > 0x11) s.layer = r.readU8();  // +4
    s.viewports = r.readU8();
    r.readU8();                        // +3
    s.color9C = r.readU32();
    s.ambient = r.readU32();
    s.colorA4 = r.readU32();
    if (s.version > 0x10) r.skip(1);
    s.lightFactor = r.readF32();
    s.envIntensity = r.readF32();
    s.rimColor = r.readU32();

    // +0xB0..+0xBC (version 0x15 on), above 1 taken as 1 below version 0x17 (0x48A459)
    if (s.version > 0x14)
        for (f32& g : s.precompGroups) {
            g = r.readF32();
            if (s.version < 0x17 && g > 1.0f) g = 1.0f;
        }

    // 0x489B10: version, switch and contrast. The view ignores the last word.
    r.readU32();
    s.ao.enabled = r.readU32();
    s.ao.contrast = r.readF32();
    s.ao.reserved = r.readU32();

    // 0x489DE0: the camera block (+0xD4..+0xF8; group 0x10)
    u32 v = r.readU32();
    s.camera.far = r.readF32();                              // +0xD4
    if (v > 2) s.camera.near = r.readF32();                  // +0xD8
    if (v > 3) s.camera.dc = r.readF32();                    // +0xDC
    s.camera.distanceScale = r.readF32();                    // +0xE0
    s.camera.objectDistance = r.readF32();                   // +0xE4
    r.skip(1 + 1 + 2 + 4 + 4);                               // +0xE8, +0xE9, +0xEC, +0xF0 (0 in every block)
    if (v >= 2) r.skip(8);                                   // +0xF4, +0xF8 (0 in every block)

    // 0x47A650: fog and smog (+0xFC)
    v = r.readU32();
    s.fog.flags = r.readU32();
    s.fog.color = r.readU32();
    if (v < 4) r.skip(8);
    s.fog.density = r.readF32();
    if (v < 4) r.skip(4);
    s.fog.maxFog = r.readF32();
    if (v < 4) r.skip(0x20);
    if (v > 1) {
        if (v < 4) r.skip(8);
        r.readU32();  // an old texture reference, dropped
    }

    if (v < 3) {
        s.fog.color2 = s.fog.color;
        s.fog.smogDensity = s.fog.density;
    } else {
        s.fog.color2 = r.readU32();
        s.fog.smogDensity = r.readF32();
    }

    if (v > 4) s.fog.smogTexture = r.readU32();
    if (v > 5) {
        s.fog.smogTexScale[0] = r.readF32();
        s.fog.smogTexScale[1] = r.readF32();
    }

    if (v > 6) s.fog.smogPower = r.readF32();

    s.hdr = readHdr(r);  // 0x47A920

    // 0x489BF0: anti-aliasing
    v = r.readU32();
    s.aa.enabled = r.readU32() != 0;
    s.aa.flags = r.readU32();
    if (v > 1) {
        for (f32& w : s.aa.weights) w = r.readF32();
        s.aa.threshold = r.readF32();
        s.aa.zWeight = r.readF32();
        s.aa.step = r.readF32();
    }

    // 0x48A040
    v = r.readU32();
    r.readU32();
    if (v < 2)
        r.skip(8);
    else
        r.readU32();
    if (v > 2) r.skip(8);

    s.post = readPost(r);  // 0x4D4180
    if (s.version >= 6) s.groups = r.readU32();
    if (s.version < 0x10) s.groups = ((s.groups >> 1) & 0x7FFF0000) | (s.groups & 0xFFFF);
    if (s.version > 6) {
        s.fadeIn = r.readF32();
        s.fadeOut = r.readF32();
    }

    if (s.version > 0x13) s.groups &= ~0x2000u;  // the HDR group is never overridden
    return s;
}

// The end of 0x48A200 after the groups and fade times: 0x48A170 (a switch, a value when it's
// set, then 0x4D6EB0's block; settings +0x624) and 0x48A720 (two words; +0x1FC), not used yet,
// then, from version 0x16, 0x489B10 again at settings +0x748: the border (group 0x20000000).
// A world's sectors follow it.
void readSettingsTail(LyN::Resource::Reader& r, RenderSettings& s) {
    if (s.version > 0xD) {
        if (r.readU32() != 0) r.skip(4);  // 0x48A170
        const u32 v = r.readU32();        // 0x4D6EB0 (called with version -1: its own version is read)
        r.skip(28 * 4);
        if (v == 6) r.skip(2 * 8 * 4);
        if (v >= 7) r.skip(4 * 8 * 4);
        if (v > 7) r.skip(8);
    }

    if (s.version > 0xE) r.skip(8);  // 0x48A720
    if (s.version > 0x15) {          // 0x489B10 (0x48A6D1)
        r.readU32();                 // the block's own version
        s.border.enabled = r.readU32();
        s.border.size = r.readF32();
        s.border.color = r.readU32();
    }
}

}  // namespace

World parse(u32 key, const LyN::Resource::Resource& resource) {
    resource.expectTag("WOR_");
    World w;
    w.key = key;
    w.refs = resource.refs();
    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.resolvedByLoader()) w.objectKeys.push_back(ref.key);
    }

    if (resource.version() >= 2) {
        try {
            LyN::Resource::Reader r(resource.data());
            for (int i = 0; i < 4; i++) skipView(r);
            w.settings = readSettings(r);

            // zd_WOR_Load (0x6A39BA): the sectors follow when the settings have a version (0x6EA230)
            try {
                readSettingsTail(r, *w.settings);
                w.sectors = readSectors(r);
            } catch (const Gear::LoadError& e) {
                Gear::logCoded("WORld", Gear::Severity::Warning, 9005, "world $k%08X: sectors not read: %s", key,
                               e.what());
            }
        } catch (const Gear::LoadError& e) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9006, "world $k%08X: render settings not read: %s", key,
                           e.what());
        }
    }

    return w;
}

RenderParams parseRenderParams(const LyN::Resource::Resource& resource) {
    resource.expectTag("RDP");
    auto data = resource.data();
    LyN::Resource::Reader r(data);
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError("render parameters without 0xC0DEC0DE header");
    u16 mdfVersion = r.readU16();
    if (mdfVersion == 3) r.skip(2);
    const u32 flags = r.readU32();  // mu32_Flags
    r.skip(8);                      // type, id, reference slot
    RenderParams p;
    p.applied = (flags & 1) != 0;
    p.settings = readSettings(r);
    readSettingsTail(r, p.settings);
    if (mdfVersion > 1) {
        // The boxes are the last 24 bytes.
        if (data.size() < r.pos() + 24) throw Gear::LoadError("render parameters too short for their boxes");
        const u8* box = data.data() + data.size() - 24;
        for (int i = 0; i < 3; i++) {
            p.boxNear[i] = Gear::readF32(box + 4 * i);
            p.boxFar[i] = Gear::readF32(box + 12 + 4 * i);
        }

        p.hasBox = true;
    }

    return p;
}

void WorldCallbacks::add(LyN::Objects::Modifier* aiModifier, u32 list, u32 event, ai::ModifierCallback callback) {
    // 0x60C860: a record pushed at the head of the list
    if (list >= 64 || !aiModifier || !callback) return;
    lists_[list].insert(lists_[list].begin(), {event, aiModifier, callback});
}

void WorldCallbacks::remove(const LyN::Objects::Modifier* aiModifier) {
    // 0x6059A0
    for (std::vector<Callback>& list : lists_)
        list.erase(
            std::remove_if(list.begin(), list.end(), [&](const Callback& c) { return c.aiModifier == aiModifier; }),
            list.end());
}

void WorldCallbacks::run(u32 event) const {
    // 0x6056B0; each record's function (0x706220) calls the class's callback on the modifier's
    // instance. For events 1, 2 and 6 only while the modifier applies (+0xC & 2) and (unless its
    // +0xC & 0x40) its object is active (0x602FE0, as the object pass reads it: applied (0x400) and
    // not 0x20000000, every sector taken as active; [I] and not destroyed); +0xC & 0x40 isn't
    // mirrored; a modifier without an object (a world's own) runs
    for (const std::vector<Callback>& list : lists_)
        for (const Callback& c : list) {
            if (c.event != event) continue;
            if (event == 1 || event == 2 || event == 6) {
                if (!c.aiModifier->applied()) continue;
                const LyN::Objects::GameObject* o = c.aiModifier->owner();
                if (o && (!(o->control & LyN::Objects::GameObject::kControlApplied) || (o->control & 0x20000000u) ||
                          o->destroyed))
                    continue;
            }

            if (ai::Model* m = c.aiModifier->model()) c.callback(m);
        }
}

namespace {

Gear::Vec3 readVec3(LyN::Resource::Reader& r) {
    const f32 x = r.readF32(), y = r.readF32(), z = r.readF32();
    return {x, y, z};
}

}  // namespace

// 0x6EA230, the "u_NbrUsedSector" branch (versions 12 and later): per sector its index and the
// pt_Sec fields, then the portals. The older branch (a fixed table of tmpMaxSecto sectors) isn't
// in the shipped data.
SectorBlock readSectors(LyN::Resource::Reader& r, Gear::Vec3 offset) {
    SectorBlock b;
    b.version = r.readU32();
    if (b.version < 0xC) throw Gear::LoadError(Gear::format("sector block version %u not supported", b.version));
    const u32 count = r.readU32();  // u_NbrUsedSector

    for (u32 i = 0; i < count; i++) {
        Sector s;
        s.index = r.readU16();  // u_SectorIndex
        if (s.index >= 0x100) throw Gear::LoadError(Gear::format("sector index %u out of range", s.index));
        s.name = r.readFixedString(0x40);
        s.flags = r.readU32();
        s.level = r.readU8();
        s.hierarchy = r.readU8();
        s.volumeType = r.readU8();
        s.meshHeight = r.readF32();
        if (s.hierarchy == 1) r.skip(12);  // t_GridDesc: f_SubSectorSizeX, f_SubSectorSizeY, b_WorldAlign
        if (s.hierarchy == 2) r.skip(4);   // t_KDTreeDesc.f_MinWidth
        u32 n = r.readU32();
        if (n > 0x40) throw Gear::LoadError(Gear::format("sector %u: %u visible entries", s.index, n));
        for (u32 k = 0; k < n; k++) {
            const u32 v = r.readU32();  // au32_Visible[j]: a sector index, 0 for an empty slot
            if (v) s.visible.push_back(u16(v));
        }

        n = r.readU32();
        if (n > 0x40) throw Gear::LoadError(Gear::format("sector %u: %u active entries", s.index, n));
        for (u32 k = 0; k < n; k++) {
            const u32 v = r.readU32();  // au32_Actif[j]
            if (v) s.active.push_back(u16(v));
        }

        if (s.volumeType == 0 || s.volumeType == 2) {
            // getAABox() / getOOBox().t_Box (0x548740): t_Min, t_Max, t_Center, then 4 bytes skipped
            const Gear::Vec3 lo = readVec3(r), hi = readVec3(r);
            const Gear::Vec3 center = readVec3(r) + offset;  // the loader moves the centre by the world's offset
            r.skip(4);
            s.boxMin = center + lo;
            s.boxMax = center + hi;
            if (s.volumeType == 2) r.skip(16 * 4);  // getOOBox().at_Matrix
        } else if (s.volumeType == 1) {
            for (Gear::Vec3& p : s.convex) p = readVec3(r) + offset;  // getConvex().at_Points
        } else {
            throw Gear::LoadError(Gear::format("sector %u: volume type %u", s.index, s.volumeType));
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
        for (Gear::Vec3& v : p.vertices) v = readVec3(r) + offset;
        b.portals.push_back(std::move(p));
    }

    return b;
}

}  // namespace LyN::World
