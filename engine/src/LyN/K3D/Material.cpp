#include "K3D/Material.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace LyN::K3D {
namespace {

// K3D_material_BasicRabbids::Load (0x500400), versions 17-19 shipped (older layouts
// throw). Alpha rules from its shader-key builder (0x4FFDC0). Every shipped material
// ends exactly where this reader stops.
void readBasicRabbids(LyN::Resource::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    l.classFlags = r.readU32();
    if (l.classVersion < 0xF) l.classFlags &= ~0x2u;  // the loader's fix-ups
    if (l.classVersion < 0x12) l.classFlags |= BasicRabbidsFlags::kBoxEnv;
    int slots = l.classVersion >= 3 ? 5 : 4;
    for (int i = 0; i < slots; i++) {
        l.textureSlots.push_back(r.readU32());
        MaterialLayer::SlotParams sp;
        for (f32& c : sp.color) c = r.readF32();
        if (l.classVersion >= 6) sp.intensity = r.readF32();
        sp.enabled = r.readU32();
        l.slotParams.push_back(sp);
    }

    u32 transparency = l.classVersion != 0 ? r.readU32() : 0;  // +0x58
    l.blendMode = transparency;
    if (transparency != 0) {
        l.alpha = AlphaMode::Blend;
    } else if (l.classFlags & 0x40) {
        l.alpha = AlphaMode::Mask;
    }

    if (l.classVersion < 17)
        throw Gear::LoadError(Gear::format("BasicRabbids version %u not supported", l.classVersion));
    l.rgbaoMode = r.readU32();                                // +0x5C
    for (f32& v : l.rim) v = r.readF32();                     // +0xF0..+0xFC
    r.skip(20);                                               // +0x100 object (0x515A90): vec4, u32
    for (f32& v : l.params104) v = r.readF32();               // +0x104
    if (l.classVersion > 0x12) l.alphaThreshold = r.readF32();  // +0x60
}

// One UV modifier's data (its Load, vtable +0x1C). Returns false for a class whose data isn't
// known, since the list has no lengths.
bool readUvModifier(LyN::Resource::Reader& r, const std::string& name, UvModifier& m) {
    static const struct {
        const char* name;
        u8 type;
    } kTypes[] = {{"K3D_UVModifier_Translation", UvModifier::kTranslation},
                  {"K3D_UVModifier_Scale", UvModifier::kScale},
                  {"K3D_UVModifier_Rotation", UvModifier::kRotation},
                  {"K3D_UVModifier_TileAnimation", UvModifier::kTileAnimation},
                  {"K3D_UVModifier_Sinus", UvModifier::kSinus},
                  {"K3D_UVModifier_SinusRotation", UvModifier::kSinusRotation},
                  {"K3D_UVModifier_SinusScale", UvModifier::kSinusScale}};
    m.type = 0;
    for (const auto& t : kTypes)
        if (name == t.name) m.type = t.type;
    if (!m.type) return false;

    r.skip(8);  // base class (0x549B70): u32, u32
    const u32 v = m.version = r.readU32();
    switch (m.type) {
        case UvModifier::kTranslation:  // 0x54A2D0
            m.value[0] = r.readF32();
            m.value[1] = r.readF32();
            m.flags = r.readU32();
            break;
        case UvModifier::kScale:  // 0x549D00
            m.value[0] = r.readF32();
            m.value[1] = r.readF32();
            if (v > 1) {
                m.center[0] = r.readF32();
                m.center[1] = r.readF32();
            }

            if (v > 2) m.flags = r.readU32();
            break;
        case UvModifier::kRotation:  // 0x549BF0
            m.value[0] = r.readF32();
            if (v > 1) {
                m.center[0] = r.readF32();
                m.center[1] = r.readF32();
            }

            m.flags = r.readU32();
            break;
        case UvModifier::kTileAnimation:  // 0x54A1F0
            m.columns = r.readU16();
            m.rows = r.readU16();
            m.rate = r.readF32();
            if (v == 1) m.rate = 1.0f / m.rate;

            break;
        case UvModifier::kSinus:  // 0x54A0D0: amplitude u (+0x10), frequency u, amplitude v, frequency v
            m.value[0] = r.readF32();
            m.freq[0] = r.readF32();
            m.value[1] = r.readF32();
            m.freq[1] = r.readF32();

            break;
        case UvModifier::kSinusRotation:  // 0x549E50: amplitude (+0x10), frequency, centre
            m.value[0] = r.readF32();
            m.freq[0] = r.readF32();
            m.center[0] = r.readF32();
            m.center[1] = r.readF32();

            break;
        case UvModifier::kSinusScale:  // 0x549F60
            for (f32& f : m.raw) f = r.readF32();
            break;
    }

    return true;
}

// A UV mapper (0x4ED1E0). Returns false when a modifier's data can't be read.
bool readUvMapper(LyN::Resource::Reader& r, UvMapper& mapper) {
    mapper.version = r.readU32();
    if (mapper.version <= 5) return true;
    mapper.type = r.readU8();
    mapper.axis = r.readU8();
    mapper.byte36 = r.readU8();
    const u8 count = r.readU8();
    for (u8 i = 0; i < count; i++) {
        const std::string name = mapper.version < 7 ? r.readFixedString(0x40) : r.readString();
        if (name == "K3D_UVModifier_TileAnimationFixedDT") {
            r.skip(0x14);
            continue;
        }

        UvModifier m;
        if (!readUvModifier(r, name, m)) return false;
        mapper.modifiers.push_back(m);
    }

    return true;
}

// K3D_material_SplashRabbids::Load (0x5028F0), version 18 shipped (the version gates follow the
// loader). Every shipped layer reads exactly to its end. Returns false when a UV modifier can't
// be read.
bool readSplashRabbids(LyN::Resource::Reader& r, MaterialLayer& l) {
    SplashParams& s = l.splash;
    const u32 v = l.classVersion = r.readU32();
    s.flags = r.readU32();
    if (v < 0x11) s.flags |= 0xC;
    const int slots = v < 7 ? 2 : v < 13 ? 3 : 5;
    l.textureSlots.assign(5, 0);
    l.slotParams.assign(5, MaterialLayer::SlotParams{});
    l.slotParams[4].color[3] = 0.5f;  // +0xEC default
    for (int i = 0; i < slots; i++) {  // +0x68 + 0x1C i: {key, colour +0x70.., enabled +0x6C}
        l.textureSlots[i] = r.readU32();
        for (f32& c : l.slotParams[i].color) c = r.readF32();
        l.slotParams[i].enabled = r.readU32();
    }

    if (v != 0) {
        for (SplashParams::Curve& c : s.curves) {  // loaded through 0xB619F0
            c.key = r.readU32();
            c.value = r.readF32();
        }
    }

    s.blendMode = r.readU32();                  // +0x60
    if (v > 0x11) s.spriteLighting = r.readU32();  // +0x64
    if (v > 1) {
        s.period = r.readF32();                 // +0x54
        r.skip(4);
    }

    if (v > 2) s.depthFactor = r.readF32();     // +0x128
    if (v > 3) {
        s.specIntensity = r.readF32();          // +0x114
        s.specPower = r.readF32();              // +0x118
        s.selfIllum = r.readF32();              // +0x124
    }

    if (v > 4) {
        s.animSpeed = r.readF32();              // +0x134
        s.animColumns = r.readF32();            // +0x138
        if (v > 10) s.animLines = r.readF32();  // +0x13C
    }

    if (v > 5 && !readUvMapper(r, s.uv[0])) return false;  // +0x160
    if (v < 8 && s.blendMode != 0 && !(s.flags & SplashFlags::kDiffuseLighting)) s.selfIllum = 1;
    if (v > 8) {
        s.cubeIntensity = r.readF32();          // +0x11C
        s.cubeBlur = r.readF32();               // +0x120
    }

    if (v > 9) {
        for (f32& f : s.noiseIntensity) f = r.readF32();  // +0x1C4
        for (f32& f : s.noiseScale) f = r.readF32();      // +0x1D0
        for (f32& f : s.noiseSpeed) f = r.readF32();      // +0x1DC
    }

    if (v > 12) {
        s.refractionIntensity = r.readF32();    // +0x2A0
        if (!readUvMapper(r, s.uv[1])) return false;  // +0x1F0
        if (!readUvMapper(r, s.uv[2])) return false;  // +0x248
        if (v > 13) s.onlyRefract = r.readU32();      // +0x2A4
        if (v > 14) s.refractionMask = r.readU32();   // +0x2A8
    }

    if (v > 11) s.uv2Details = r.readU32();     // +0x1BC
    if (v > 15) {
        s.nearFade = r.readF32();               // +0x12C
        s.angularFade = r.readF32();            // +0x130
    }

    if (s.blendMode == 0) s.flags &= ~(SplashFlags::kSmog | SplashFlags::kFog | SplashFlags::kDepthTransparency);
    l.classFlags = s.flags;

    // Blend mode 0 is tech_GBuffer (alpha-tested with flag 0x40); the others are forward
    // (USE_ALPHABLEND, 0x501F4E).
    l.alpha = s.blendMode != 0                      ? AlphaMode::Blend
              : (s.flags & SplashFlags::kAlphaTest) ? AlphaMode::Mask
                                                    : AlphaMode::Opaque;

    return true;
}

// K3D_material_Refraction::Load (0x4F4BC0), version 4 shipped; every layer the parser reaches
// (33 of the 34) ends exactly. Returns false when a UV modifier can't be read.
bool readRefraction(LyN::Resource::Reader& r, MaterialLayer& l) {
    MaterialLayer::Refraction& f = l.refraction;
    const u32 v = l.classVersion = r.readU32();
    l.textureSlots.assign(2, 0);
    l.slotParams.assign(2, MaterialLayer::SlotParams{});
    l.slotParams[1].enabled = 0;  // +0x10C default
    if (v == 0) return true;
    l.textureSlots[0] = r.readU32();                       // +0x100
    l.slotParams[0].enabled = r.readU32();                 // +0x108 (default 1)
    if (v > 3) f.alphaMask = r.readU32();                  // +0x110
    f.intensity = r.readF32();                             // +0x114
    for (f32& x : f.unused) x = r.readF32();               // +0x118, +0x11C, +0x120
    if (!readUvMapper(r, f.uv[0])) return false;           // +0x50
    if (v > 1) {
        if (!readUvMapper(r, f.uv[1])) return false;       // +0xA8
        l.textureSlots[1] = r.readU32();                   // +0x104
        l.slotParams[1].enabled = r.readU32();             // +0x10C
    }

    if (v > 2) {
        f.animFlags = r.readU32();                         // +0x124
        f.animColumns = r.readF32();                       // +0x128
        f.animSpeed = r.readF32();                         // +0x12C
    }

    return true;
}

// K3D_material_Projector::Load (0x4FE480), version 1 shipped (both layers read to their end): the
// version, the flags (bit 2 cleared), and, for a version other than 0, two texture slots ({key,
// colour, enable}: the diffuse +0x54, the normal map +0x70), the threshold, the blend state, the
// specular intensity and power, the self-illumination, the cube map's blur and intensity and the UV
// mapper (0x4ED1E0). Returns false when a UV modifier can't be read.
bool readProjector(LyN::Resource::Reader& r, MaterialLayer& l) {
    MaterialLayer::Projector& p = l.projector;
    const u32 v = l.classVersion = r.readU32();
    p.flags = r.readU32() & ~ProjectorFlags::kForce;  // +0x50
    l.classFlags = p.flags;
    l.textureSlots.assign(2, 0);
    l.slotParams.assign(2, MaterialLayer::SlotParams{});
    for (MaterialLayer::SlotParams& s : l.slotParams) s.enabled = 0;  // +0x58, +0x74 (0x4FDCB0)
    if (v == 0) return true;
    for (int i = 0; i < 2; i++) {
        l.textureSlots[i] = r.readU32();
        for (f32& c : l.slotParams[i].color) c = r.readF32();
        l.slotParams[i].enabled = r.readU32();
    }

    p.threshold = r.readF32();      // +0x8C
    p.blendState = r.readU32();     // +0x3E0
    p.specIntensity = r.readF32();  // +0x3E4
    p.specPower = r.readF32();      // +0x3E8
    p.selfIllum = r.readF32();      // +0x3F4
    p.envBlur = r.readF32();        // +0x3F0
    p.envIntensity = r.readF32();   // +0x3EC

    // (the draw is the forward pass's, its alpha the projections': Blend)
    l.alpha = AlphaMode::Blend;
    return readUvMapper(r, p.uv);   // +0x3F8
}

// K3D_material_SkyMat::Load (0x4D7A00), class version 9 shipped; the params block is
// 0x4D6EB0. Top-level colours are stored reversed (w, z, y, x); layer colours in order.
void readSkyMat(LyN::Resource::Reader& r, MaterialLayer& l) {
    MaterialLayer::Sky& s = l.sky;
    const u32 v = l.classVersion = r.readU32();
    auto colour = [&](f32 c[4]) {
        for (int i = 3; i >= 0; i--) c[i] = r.readF32();
    };

    if (v > 2) {
        const u32 pv = v > 5 ? r.readU32() : 0;
        colour(s.colorUp);
        colour(s.colorDown);
        colour(s.sunColor);
        colour(s.haloColor);
        s.sunPower = r.readF32();
        s.haloPower = r.readF32();
        s.sunIntensity = r.readF32();
        s.haloIntensity = r.readF32();
        s.slope[0] = r.readF32();
        s.slope[1] = r.readF32();
        s.sunHardness = r.readF32();
        colour(s.colorBack);
        s.backPower = r.readF32();
        const int layerCount = pv >= 7 ? 4 : pv == 6 ? 2 : 0;
        for (int i = 0; i < layerCount; i++) {
            MaterialLayer::Sky::Layer& layer = s.layers[i];
            layer.speed[0] = r.readF32();
            layer.speed[1] = r.readF32();
            layer.scale[0] = r.readF32();
            layer.scale[1] = r.readF32();
            for (f32& c : layer.color) c = r.readF32();
        }

        if (pv > 7) {
            s.sunHaloEnable = r.readU32();
            s.backEnable = r.readU32();
        }
    }

    if (v > 5) {
        for (int i = 0; i < 4; i++) {
            s.textures[i] = r.readU32();
            s.textureEnable[i] = r.readU32();
        }
    }

    if (v < 9) s.layers[0].color[3] = 0;
    for (int i = 0; i < 4; i++) l.textureSlots.push_back(s.textureEnable[i] ? s.textures[i] : 0);
}

// K3D_material_CrackDirt::Load (0x4F0530), version 10 shipped. crackDirt.fx is a decal
// blended into the G-buffer. Returns false when the data couldn't be read to its end.
// K3D_material_SmogRabbids::Load (0x4FD000): a closed volume drawn into the smog buffer
// (rabbids/smog.fx tech_3D). Defaults from 0x4FCCC0.
void readSmogRabbids(LyN::Resource::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    l.classFlags = r.readU32();                            // +0x50
    MaterialLayer::Smog& s = l.smog;
    if (l.classVersion != 0) s.mode = r.readU32();         // +0x54
    l.textureSlots.push_back(r.readU32());                 // +0x58: density map (unused by tech_3D)
    for (f32& v : s.params60) v = r.readF32();             // +0x60..+0x6C: no reader found
    s.param5C = r.readF32();                               // +0x5C
    if (l.classVersion > 1) {
        s.noiseSpeed = r.readF32();                        // +0x78
        s.noiseIntensity = r.readF32();                    // +0x7C
        if (l.classVersion < 3) r.skip(24);
    }

    if (l.classVersion > 2) s.noiseScale = r.readF32();    // +0x80
    l.alpha = AlphaMode::Blend;
}

bool readCrackDirt(LyN::Resource::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    l.alpha = AlphaMode::Blend;
    if (l.classVersion < 7) return false;
    auto& cd = l.crackDirt;
    l.classFlags = r.readU32();  // +0x74: USE_UV2DETAILS
    l.textureSlots.assign(5, 0);
    l.slotParams.assign(5, MaterialLayer::SlotParams{});
    auto slot = [&](int i) {
        l.textureSlots[i] = r.readU32();
        l.slotParams[i].enabled = r.readU32();
    };

    slot(0);  // diffuse
    MaterialLayer::SlotParams& diffuse = l.slotParams[0];
    for (int c = 3; c >= 0; c--) diffuse.color[c] = r.readF32();  // +0x104 down to +0xF8
    diffuse.intensity = r.readF32();                              // +0x108
    slot(1);  // mask
    slot(2);  // specular
    r.skip(20);  // +0x13C..+0x130 colour, +0x140
    r.skip(16);  // +0x16C..+0x160
    slot(3);  // bump
    if (l.classVersion > 7) r.skip(20);  // +0x158, +0x154, +0x14C, +0x150, +0x15C
    cd.alpha = r.readF32();
    r.skip(8);  // +0x190, +0x194
    cd.blendMode = r.readU32();
    cd.fadeNear = r.readF32();
    cd.fadeFar = r.readF32();
    UvMapper mapper;
    if (!readUvMapper(r, mapper)) return false;
    for (const UvModifier& m : mapper.modifiers) {  // 3 shipped decals have a Scale modifier
        if (m.type != UvModifier::kScale) continue;
        cd.uvScale[0] = m.value[0];
        cd.uvScale[1] = m.value[1];
    }

    if (l.classVersion > 8) r.skip(12);  // +0x178..+0x180
    if (l.classVersion > 9) {
        cd.hardnessCenter = r.readF32();
        cd.hardnessWidth = r.readF32();
        cd.noiseScale = r.readF32();
        slot(4);  // noise
        cd.noiseStrength = r.readF32();
        cd.noiseOffset = r.readF32();
    }

    return true;
}

// K3D_material_VertexLitTransparency::Load 0x4F6E00. Version 8 is shipped in
// VFX_Trail.mat; the fixed fields below follow that loader up to both UV mappers.
bool readVertexTransparency(LyN::Resource::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    if (l.classVersion != 8) return false;
    l.textureSlots.assign(3, 0);
    l.slotParams.assign(3, MaterialLayer::SlotParams{});
    l.textureSlots[0] = r.readU32();  // +0x1AC
    l.slotParams[0].enabled = r.readU32();  // +0x1B0

    // 0x4F6E00 reads B, G, R, A (+0x1C0..+0x1B4), then intensity (+0x1C4).
    // The omitted alpha was the parser's four-byte stop before the next layer.
    const f32 b = r.readF32(), g = r.readF32(), red = r.readF32(), a = r.readF32(), intensity = r.readF32();
    l.vertexTransparency.color[0] = red * intensity;
    l.vertexTransparency.color[1] = g * intensity;
    l.vertexTransparency.color[2] = b * intensity;
    l.vertexTransparency.color[3] = a * intensity;
    l.textureSlots[1] = r.readU32();
    l.slotParams[1].enabled = r.readU32();
    l.textureSlots[2] = r.readU32();
    l.slotParams[2].enabled = r.readU32();
    r.readF32();  // +0x1E4, unused alpha
    l.vertexTransparency.selfIllum[2] = r.readF32();  // +0x1E0 blue
    l.vertexTransparency.selfIllum[1] = r.readF32();  // +0x1DC green
    l.vertexTransparency.selfIllum[0] = r.readF32();  // +0x1D8 red
    r.skip(48);  // +0x19C..+0x210, optional detail and light parameters
    if (!readUvMapper(r, l.vertexTransparency.uv[0]) || !readUvMapper(r, l.vertexTransparency.uv[1])) return false;
    l.vertexTransparency.noLighting = r.readU32();  // +0x190; 0x4F6930 selects the no-lighting technique when set
    r.skip(16);  // +0x194, +0x20C, +0x210, +0x218
    l.vertexTransparency.blendState = r.readU32();  // +0x214
    r.skip(4);  // +0x198 (version 8)
    l.alpha = AlphaMode::Blend;

    return true;
}

// K3D_material_BasicOpaque::Load 0x49B100, shipped version 20. The version >= 16
// branch delegates to seven component readers (0x4EEC20, 0x4EEB90, 0x4EF3A0,
// 0x4EE970, 0x4EF2D0, 0x4EF1C0, 0x4EE880); each read is kept in its serialized
// order so the next layer starts at its actual header.
bool readBasicOpaque(LyN::Resource::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    if (l.classVersion != 20) return false;
    auto& p = l.basicOpaque;
    u32 diffuse[22];
    for (u32& v : diffuse) v = r.readU32();  // 0x4EEC20, diffuse and detail
    l.textureSlots.push_back(diffuse[1]);
    l.slotParams.push_back({});
    l.slotParams[0].enabled = diffuse[2];
    auto asFloat = [](u32 bits) { return std::bit_cast<f32>(bits); };
    p.color[0] = asFloat(diffuse[7]) * asFloat(diffuse[8]);
    p.color[1] = asFloat(diffuse[6]) * asFloat(diffuse[8]);

    p.color[2] = asFloat(diffuse[5]) * asFloat(diffuse[8]);
    p.color[3] = asFloat(diffuse[4]) * asFloat(diffuse[8]);
    if (!readUvMapper(r, p.uv[0])) return false;
    r.skip(2 * 4);                       // 0x4EEB90
    if (!readUvMapper(r, p.uv[1])) return false;
    r.skip(8 * 4);                       // 0x4EF3A0, shipped subversion 2
    r.skip(7 * 4);                       // 0x4EE970
    r.skip(2 * 4);                       // 0x4EF2D0
    if (!readUvMapper(r, p.uv[2])) return false;
    r.readU32();                         // 0x4EF1C0 version
    for (f32& x : p.lightParams) x = r.readF32();
    r.skip(3 * 4);                       // 0x4EE880
    p.color2Mod = r.readU32();           // +0x20C, 0x49AB40: USE_COLOR2_MOD
    r.skip(4 * 4);                       // +0x210, +0x21C, +0x220, +0x214
    p.xyzMapping = r.readU32();          // +0x218, m_isLevelDesignMaterial: USE_XYZ_MAPPING in 0x49AB40

    return true;
}

// K3D_material_SelfIllum::Load 0x4F5980, shipped version 3. The 0x4F5570
// constructor supplies defaults; the second layer of Cinescreen_RoomGuard follows
// immediately after this UV mapper.
bool readSelfIllum(LyN::Resource::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    if (l.classVersion != 3) return false;
    auto& p = l.selfIllum;
    p.intensity = r.readF32();            // +0x58
    p.blendState = r.readU32();           // +0x54 (0 -> 0x1B, 1 -> 0x1D, etc.)
    p.field5C = r.readU32();              // +0x5C, gates the opacity test at 0x4F5843
    l.textureSlots.push_back(r.readU32());  // +0x60
    l.slotParams.push_back({});
    l.slotParams[0].enabled = r.readU32();  // +0x64
    for (int i = 3; i >= 0; --i) p.diffuseColor[i] = r.readF32();  // +0x74..+0x68
    for (int i = 3; i >= 0; --i) p.maskColor[i] = r.readF32();     // +0x98..+0x8C
    p.maskIntensity = r.readF32();        // +0x9C
    p.colorMultiplier = r.readF32();      // +0xA0
    p.opacityMask = r.readU32();          // +0x7C; 0x4F5841 gates b_UseOpacityMask
    p.opacityThreshold = r.readF32();    // +0x80
    l.textureSlots.push_back(r.readU32());  // +0x84
    l.slotParams.push_back({});
    l.slotParams[1].enabled = r.readU32();  // +0x88

    return readUvMapper(r, p.uv);          // +0xA4
}

// K3D_material_GPUSprite::Load 0x4FC000 (vt+0x64), over the defaults of 0x4FB760. Every field
// whatever the version (the shipped four are version 0); its sampler is the diffuse's.
bool readGpuSprite(LyN::Resource::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    auto& g = l.gpuSprite;
    g.flags = r.readU32();                      // +0x54
    l.classFlags = g.flags;
    l.textureSlots.push_back(r.readU32());      // +0x60 (zd_TEX_LoadCallback)
    for (f32& c : g.color) c = r.readF32();     // +0x68..+0x74
    l.slotParams.push_back({});
    l.slotParams[0].enabled = r.readU32();      // +0x64
    g.blend = r.readU32();                      // +0x5C
    g.depthTransparency = r.readF32();          // +0x80
    g.selfIllum = r.readF32();                  // +0x7C
    g.nearFade = r.readF32();                   // +0x84
    g.extrusion = r.readU32();                  // +0x88

    g.subSprites[0] = r.readU32();              // +0x8C
    g.subSprites[1] = r.readU32();              // +0x90
    g.animTiles[0] = r.readU32();               // +0x94
    g.animTiles[1] = r.readU32();               // +0x98
    g.animSpeed = r.readF32();                  // +0x9C
    g.lifetime = r.readF32();                   // +0xA0
    g.spriteScale[0] = r.readF32();             // +0xA4
    g.spriteScale[1] = r.readF32();
    g.scaleSpeed[0] = r.readF32();              // +0xAC
    g.scaleSpeed[1] = r.readF32();
    g.fadeOut = r.readF32();                    // +0xB4
    g.fadeIn = r.readF32();                     // +0xB8
    g.rotationSpeed = r.readF32();              // +0xBC
    for (f32& a : g.acceleration) a = r.readF32();  // +0xC0
    g.extent = r.readF32();                     // +0xCC
    l.alpha = AlphaMode::Blend;                 // always USE_ALPHABLEND (0x4FB98E)

    return true;
}

// K3D_material_LDRBloom::Load 0x4F15C0 (vt+0x64), version 2 shipped (4 layers): the colour in memory
// order (+0x174..+0x180), the intensity (+0x184) from version 1, the UV mapper (+0xDC) and, from
// version 2, the texture's use flag (+0x188). The texture (+0xD8) is read before them, as its key.
bool readLdrBloom(LyN::Resource::Reader& r, MaterialLayer& l) {
    const u32 v = l.classVersion = r.readU32();
    auto& b = l.ldrBloom;
    l.textureSlots.assign(1, r.readU32());  // +0xD8 (samp_Bloom)
    l.slotParams.assign(1, MaterialLayer::SlotParams{});
    for (f32& c : b.color) c = r.readF32();  // +0x174, +0x178, +0x17C, +0x180
    if (v != 0) b.intensity = r.readF32();   // +0x184
    if (!readUvMapper(r, b.uv)) return false;  // +0xDC
    if (v > 1) b.useTexture = r.readU32();   // +0x188
    l.slotParams[0].color[0] = b.color[0];
    l.slotParams[0].color[1] = b.color[1];
    l.slotParams[0].color[2] = b.color[2];
    l.slotParams[0].color[3] = b.color[3];
    l.slotParams[0].intensity = b.intensity;
    l.slotParams[0].enabled = b.useTexture;

    return true;
}

// K3D_material_PostProcessMask::Load 0x4F3F70, version 4 shipped (68 layers): the mask texture (+0xD8),
// the two channel modes (+0x178, +0x174; version 2 reads four words and derives them), from version 4
// the third (+0x17C), and the UV mapper (+0xDC).
bool readPostProcessMask(LyN::Resource::Reader& r, MaterialLayer& l) {
    const u32 v = l.classVersion = r.readU32();
    auto& p = l.postProcessMask;
    l.textureSlots.assign(1, r.readU32());  // +0xD8
    l.slotParams.assign(1, MaterialLayer::SlotParams{});
    l.slotParams[0].enabled = 0;  // +0x1C8: the constructor clears it and the loader never sets it
    if (v == 2) {
        const u32 a = r.readU32(), b = r.readU32(), c = r.readU32(), d = r.readU32();
        p.mode178 = a != 0 ? 1 : (b != 0 ? 2 : 0);
        p.mode174 = c != 0 ? 1 : (d != 0 ? 2 : 0);
    } else {
        p.mode178 = r.readU32();  // +0x178
        p.mode174 = r.readU32();   // +0x174
    }

    if (v > 3) p.mode17C = r.readU32();  // +0x17C
    return readUvMapper(r, p.uv);        // +0xDC
}

// K3D_material_SimpleSprite::Load 0x4D7FA0, version 7 shipped (17 layers); nothing is read below
// version 6. Texture 0 (+0x1C0, enabled by +0x1C8), the colour (+0x1DC first: the file stores the
// memory order reversed) and intensity (+0x1E0), the UV mapper (+0x168), the blend state (+0x1E4)
// and, from version 7, texture 1 (+0x1C4, enabled by +0x1CC).
bool readSimpleSprite(LyN::Resource::Reader& r, MaterialLayer& l) {
    const u32 v = l.classVersion = r.readU32();
    auto& s = l.simpleSprite;
    l.textureSlots.assign(2, 0);
    l.slotParams.assign(2, MaterialLayer::SlotParams{});
    l.slotParams[1].enabled = 0;
    l.alpha = AlphaMode::Blend;  // the transparency list (pass mask 8)
    if (v < 6) return true;
    l.textureSlots[0] = r.readU32();               // +0x1C0
    l.slotParams[0].enabled = r.readU32();         // +0x1C8
    for (int i = 3; i >= 0; --i) l.slotParams[0].color[i] = r.readF32();  // +0x1DC..+0x1D0
    l.slotParams[0].intensity = r.readF32();       // +0x1E0
    if (!readUvMapper(r, s.uv)) return false;      // +0x168
    s.blendState = r.readU32();                    // +0x1E4
    if (v > 6) {
        l.textureSlots[1] = r.readU32();           // +0x1C4
        l.slotParams[1].enabled = r.readU32();     // +0x1CC
    }

    return true;
}

// K3D_material_CastShadowOnly::Load 0x4FB050 (whatever the version, shipped 0: one layer): the
// texture (+0x54), its enable (+0x58), five floats (+0x5C..+0x6C) and the flags (+0x50).
bool readCastShadowOnly(LyN::Resource::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    auto& c = l.castShadowOnly;
    l.textureSlots.assign(1, r.readU32());      // +0x54
    l.slotParams.assign(1, MaterialLayer::SlotParams{});
    l.slotParams[0].enabled = r.readU32();      // +0x58
    for (f32& x : c.values) x = r.readF32();    // +0x5C..+0x6C
    c.flags = r.readU32();                      // +0x50
    l.classFlags = c.flags;

    return true;
}

// K3D_material_PixelLitTransparency::Load 0x4F2D30, version 9 shipped (2 layers). Below version 7 the
// loader reads nothing after the version. Every field is kept as read (raw bits), in the loader's
// order; the six texture groups are {key, words}: see MaterialLayer::PixelLit.
bool readPixelLit(LyN::Resource::Reader& r, MaterialLayer& l) {
    const u32 v = l.classVersion = r.readU32();
    auto& p = l.pixelLit;
    l.textureSlots.assign(6, 0);
    l.slotParams.assign(6, MaterialLayer::SlotParams{});
    for (auto& s : l.slotParams) s.enabled = 0;
    if (v < 7) return true;

    // {key, words}: +0x22C {+0x230, +0x240, +0x23C, +0x238, +0x234, +0x244}, +0x248 {+0x24C},
    // +0x250 {+0x254}, +0x258 {+0x25C, +0x26C, +0x268, +0x264, +0x260, +0x270..+0x288}, +0x28C {+0x290}
    static const int kCounts[5] = {6, 1, 1, 12, 1};
    for (int g = 0; g < 5; g++) {
        l.textureSlots[g] = r.readU32();
        for (int i = 0; i < kCounts[g]; i++) p.groupWords[g].push_back(r.readU32());
    }

    for (u32& w : p.words294) w = r.readU32();      // +0x2A0, +0x29C, +0x298, +0x294
    l.textureSlots[5] = r.readU32();                // +0x2A8
    p.groupWords[5].push_back(r.readU32());         // its flags word: +0x2AC = bit 0, +0x2B0 = bit 1
    for (u32& w : p.words21C) w = r.readU32();      // +0x21C, +0x220, +0x224, +0x228, +0x2B4..+0x2D0
    for (UvMapper& m : p.uv)
        if (!readUvMapper(r, m)) return false;
    p.words208[0] = r.readU32();                    // +0x208
    p.words208[1] = r.readU32();                    // +0x20C
    if (v > 7) p.words208[2] = r.readU32();         // +0x210
    p.words208[3] = r.readU32();                    // +0x214
    p.words208[4] = r.readU32();                    // +0x2D4
    if (v > 8) p.words208[5] = r.readU32();         // +0x218

    return true;
}

// The classes the exe registers (the K3D_material_<name> factories: strings 0xC6AA94..0xC70710). A
// layer of any other name makes zd_MTA_Load (0x54CAF0) stop: the factory (0xD9428C vt+0x14) returns
// null for it. "BasicTransparent" is renamed to PixelLitTransparency before the lookup.
bool registeredClass(const std::string& name) {
    static const char* const kNames[] = {"SimpleSprite",
                                         "BasicOpaque",
                                         "SkyMat",
                                         "CrackDirt",
                                         "LDRBloom",
                                         "PixelLitTransparency",
                                         "PostProcessMask",
                                         "Refraction",
                                         "SelfIllum",
                                         "VertexLitTransparency",
                                         "SphericalBillboard",
                                         "AnimLayers",
                                         "CastShadowOnly",
                                         "GPUSprite",
                                         "SmogRabbids",
                                         "Projector",
                                         "BasicRabbids",
                                         "SplashRabbids",
                                         "BasicTransparent"};

    return std::any_of(std::begin(kNames), std::end(kNames), [&](const char* n) { return name == n; });
}

}  // namespace

// 0x5A4BC0 with the modifiers' draw-time data (their copy functions 0x54A7D0, 0x54A660, 0x54A620,
// 0x54A750, 0x54A720, 0x54A6B0). The matrix is 2x3 in row-vector form, M = M * N per modifier,
// so each modifier applies to the result of the ones before it.
void uvMatrix(const UvMapper& mapper, f32 t, f32 out[8]) {
    // m = [[a, b], [c, d]], translation (e, f): u' = u a + v c + e, v' = u b + v d + f
    f32 a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    auto apply = [&](f32 na, f32 nb, f32 nc, f32 nd, f32 ne, f32 nf) {
        const f32 a2 = a * na + b * nc, b2 = a * nb + b * nd;
        const f32 c2 = c * na + d * nc, d2 = c * nb + d * nd;
        const f32 e2 = e * na + f * nc + ne, f2 = e * nb + f * nd + nf;

        a = a2, b = b2, c = c2, d = d2, e = e2, f = f2;
    };

    // Rotation by `angle` about (cu, cv) (0x5A4820): [[cos, -sin], [sin, cos]]
    auto rotate = [&](f32 angle, f32 cu, f32 cv) {
        const f32 cs = std::cos(angle), sn = std::sin(angle);
        apply(cs, -sn, sn, cs, cu - cu * cs - cv * sn, cv - cv * cs + cu * sn);
    };

    for (const UvModifier& m : mapper.modifiers) {
        switch (m.type) {
            case UvModifier::kTranslation: {  // offset = ((T - 1) * animated + 1) * speed
                const f32 au = (m.flags & 1) ? 1.0f : 0.0f, av = (m.flags & 2) ? 1.0f : 0.0f;
                apply(1, 0, 0, 1, ((t - 1) * au + 1) * m.value[0], ((t - 1) * av + 1) * m.value[1]);
                break;
            }
            case UvModifier::kScale: {  // about the centre
                const f32 k = (t - 1) * ((m.flags & 1) ? 1.0f : 0.0f) + 1;
                const f32 su = k * m.value[0], sv = k * m.value[1];
                apply(su, 0, 0, sv, m.center[0] - su * m.center[0], m.center[1] - sv * m.center[1]);
                break;
            }
            case UvModifier::kRotation:  // radians here (the CPU Apply 0x548E00 uses degrees)
                rotate(((t - 1) * ((m.flags & 1) ? 1.0f : 0.0f) + 1) * m.value[0], m.center[0], m.center[1]);
                break;
            case UvModifier::kTileAnimation: {  // 0x5A4920
                const f32 cols = f32(m.columns), rows = f32(m.rows), n = cols * rows;
                const f32 k = f32(int(m.rate * t)) * (1.0f / n);
                const f32 x = (n * (k - f32(int(k))) + (m.rate < 0 ? n : 0.0f)) * (1.0f / cols);
                const f32 row = f32(int(x));

                apply(1.0f / cols, 0, 0, 1.0f / rows, x - row, 1.0f - (1.0f / rows) * row);
                break;
            }
            case UvModifier::kSinus:
                apply(1, 0, 0, 1, std::sin(m.freq[0] * t) * m.value[0], std::sin(m.freq[1] * t) * m.value[1]);
                break;
            case UvModifier::kSinusRotation:
                rotate(std::sin(m.freq[0] * t) * m.value[0], m.center[0], m.center[1]);
                break;
            default:  // SinusScale: not shipped, its draw-time copy isn't decoded
                break;
        }
    }

    if (!mapper.planarProjected()) {
        const f32 m[8] = {a, c, 0, e, b, d, 0, f};
        std::copy(m, m + 8, out);
        return;
    }

    // Planar (0x5A4BC0 with a gizmo): the plane's projection P (0x5A5340, here on the identity
    // gizmo) gives (s, t) from the position, then the modifiers; the rows uploaded are the columns
    // of G x P x M (0xB6B1C0), which the shader dots with (x, y, z, 1) (ComputeSourceUV). The world
    // gizmo's G is applied per draw (planarWorldGizmo).
    f32 ps[3] = {}, pt[3] = {};
    switch (mapper.axis & 0xF0) {
        case 0x10:
            ps[0] = 1, pt[2] = 1;
            break;  // x, z
        case 0x20:
            ps[0] = 1, pt[1] = 1;
            break;  // x, y
        case 0x30:                               // the diagonal plane
            ps[0] = 0.70710677f, ps[1] = -0.70710677f;
            pt[0] = 0.57735026f, pt[1] = -0.57735026f, pt[2] = 0.57735026f;
            break;
        default:
            ps[1] = 1, pt[2] = 1;
            break;    // y, z
    }

    const f32 m[8] = {a * ps[0] + c * pt[0], a * ps[1] + c * pt[1], a * ps[2] + c * pt[2], e,
                      b * ps[0] + d * pt[0], b * ps[1] + d * pt[1], b * ps[2] + d * pt[2], f};
    std::copy(m, m + 8, out);
}

// 0x5A51E0 case 3 builds G from the render instance's 3x4 world matrix W (rows: the world x, y, z
// of the position, translation in the fourth column) as its transpose, with W's translation as G's
// fourth row, so (x, y, z, 1) G is the world position. G x (P x M)'s columns are G applied to P x M's.
void planarWorldGizmo(const f32 model[16], f32 rows[8]) {
    for (int r = 0; r < 2; r++) {
        f32* row = rows + 4 * r;
        f32 out[4];
        for (int j = 0; j < 3; j++)  // model[j * 4 + i]: world coordinate i of local axis j
            out[j] = model[j * 4 + 0] * row[0] + model[j * 4 + 1] * row[1] + model[j * 4 + 2] * row[2];
        out[3] = model[12] * row[0] + model[13] * row[1] + model[14] * row[2] + row[3];
        std::copy(out, out + 4, row);
    }
}

u32 Material::diffuseKey() const {
    if (layers.empty() || layers[0].textureSlots.empty()) return 0;
    return layers[0].textureSlots[0];
}

u32 MaterialLayer::slotKey(size_t i) const {
    if (i >= textureSlots.size() || i >= slotParams.size() || !slotParams[i].enabled) return 0;
    return textureSlots[i];
}

void MaterialLayer::diffuseMultiplier(f32 out[4]) const {
    SlotParams s = slotParams.empty() ? SlotParams{} : slotParams[0];
    for (int i = 0; i < 4; i++) out[i] = s.color[i] * s.intensity;
}

const MaterialLayer* Material::crackDirt() const {
    if (layers.empty() || layers[0].className != "CrackDirt" || layers[0].classVersion < 7) return nullptr;
    return &layers[0];
}

// zd_MAT_Load (0x54B2B0).
std::vector<u32> parseMaterialList(const LyN::Resource::Resource& resource) {
    resource.expectTag("MAT_");
    LyN::Resource::Reader r(resource.data());
    r.readU16();  // flags
    u16 marker = r.readU16();
    u16 version = r.readU16();
    u16 count = r.readU16();

    if (marker != 0xFFFF || version < 4) {
        throw Gear::LoadError(Gear::format("material list version %u not supported", version));
    }

    std::vector<u32> keys(count);
    for (u32& k : keys) k = r.readU32();
    return keys;
}

// zd_MTA_Load (0x54CAF0), inner version 6.
Material parseMaterial(const LyN::Resource::Resource& resource) {
    resource.expectTag("MTA");
    LyN::Resource::Reader r(resource.data());
    u32 version = r.readU32();
    if (version != 6) throw Gear::LoadError(Gear::format("material version %u not supported", version));
    const u16 flags = r.readU16();  // zd_MTA_Load (0x54CAF0)
    r.skip(4);                      // +0x4
    const u32 passFlags = r.readU32();  // +0x18
    r.skip(4);                      // +0x1C
    const u32 soundTypeId = r.readU32();  // +0x20
    u16 layerCount = r.readU16();

    Material m;
    m.flags = flags;
    m.passFlags = passFlags;
    m.soundTypeId = soundTypeId;
    for (u16 i = 0; i < layerCount; i++) {
        MaterialLayer l;
        l.className = r.readFixedString(0x40);
        if (!registeredClass(l.className)) {  // the factory fails: the load stops with the layers before it
            m.unregisteredClass = l.className;
            break;
        }

        l.headerFlags = r.readU32();  // +0x08
        l.inactive = (l.headerFlags & 1) != 0;
        l.groupId = r.readU32();      // +0x14
        l.name = r.readString();
        l.subMaterialKey = r.readU32();
        r.skip(4);                    // +0x18
        bool complete = false;  // class data read to its end, so the next layer can be read
        bool decoded = true;    // the layer's fields are usable

        if (l.className == "BasicRabbids") {
            readBasicRabbids(r, l);
            complete = true;
        } else if (l.className == "SplashRabbids") {
            complete = decoded = readSplashRabbids(r, l);
        } else if (l.className == "CrackDirt") {
            complete = readCrackDirt(r, l);
        } else if (l.className == "SkyMat") {
            readSkyMat(r, l);
            complete = true;
        } else if (l.className == "SmogRabbids") {
            readSmogRabbids(r, l);
            complete = true;
        } else if (l.className == "Refraction") {
            complete = decoded = readRefraction(r, l);
        } else if (l.className == "Projector") {
            complete = decoded = readProjector(r, l);
        } else if (l.className == "VertexLitTransparency") {
            complete = decoded = readVertexTransparency(r, l);
        } else if (l.className == "BasicOpaque") {
            complete = decoded = readBasicOpaque(r, l);
        } else if (l.className == "SelfIllum") {
            complete = decoded = readSelfIllum(r, l);
        } else if (l.className == "GPUSprite") {
            complete = decoded = readGpuSprite(r, l);
        } else if (l.className == "LDRBloom") {
            complete = decoded = readLdrBloom(r, l);
        } else if (l.className == "PostProcessMask") {
            complete = decoded = readPostProcessMask(r, l);
        } else if (l.className == "SimpleSprite") {
            complete = decoded = readSimpleSprite(r, l);
        } else if (l.className == "CastShadowOnly") {
            complete = decoded = readCastShadowOnly(r, l);
        } else if (l.className == "PixelLitTransparency") {
            complete = decoded = readPixelLit(r, l);
        } else {
            decoded = false;  // unknown class data length: can't reach the next layer
        }

        l.classDecoded = decoded;
        m.layers.push_back(std::move(l));
        if (!complete) break;
        if (i + 1 == layerCount) m.allLayersRead = true;
    }

    if (layerCount == 0) m.allLayersRead = true;
    m.trailingBytes = r.remaining();
    return m;
}

// K3D_material_PostProcessMask's draw setup 0x4F3C20, down to the constants and the colour-write bits: x from
// +0x178 and y from +0x174 (1 -> 1.0, 2 -> 0.0, each marking its channel written), z and w from +0x17C: 1 with the
// layer enabled (+0x180) and active writes B = 1.0; 2 writes B = 0.0; 3 writes A = 1.0 and no colour (B's constant 0
// unused); 4 draws x = y = 0.5, z = w = 0 with the layer's own blend state (+0x1C4) over B only; any other value
// leaves z and w at 0.5 and writes nothing for them.
MaterialLayer::MaskDraw MaterialLayer::maskDraw(const PostProcessMask& p, bool active) {
    MaskDraw d;
    if (p.mode178 == 1) {
        d.params[0] = 1.0f;
        d.writeBits |= 1;
    } else if (p.mode178 == 2) {
        d.params[0] = 0.0f;
        d.writeBits |= 1;
    }

    if (p.mode174 == 1) {
        d.params[1] = 1.0f;
        d.writeBits |= 2;
    } else if (p.mode174 == 2) {
        d.params[1] = 0.0f;
        d.writeBits |= 2;
    }

    if (p.mode17C == 1 && p.enabled != 0 && active) {
        d.params[2] = 1.0f;
        d.writeBits |= 4;
    } else if (p.mode17C == 2 || p.mode17C == 3 || p.mode17C == 4) {
        if (p.mode17C == 2) {
            d.writeBits |= 4;
        } else if (p.mode17C == 3) {
            d.params[3] = 1.0f;
            d.writeBits |= 8;
        } else {
            d.params[0] = d.params[1] = 0.5f;
            d.params[3] = 0.0f;
            d.writeBits = 4;
            d.destColorBlend = true;
        }

        d.params[2] = 0.0f;
    }

    return d;
}

// 0x4F42C0: the bits of the view's mask state (view80+8) as one layer leaves them.
u32 MaterialLayer::maskViewBits(const PostProcessMask& p, u32 bits, bool active) {
    if (p.mode178 == 1)
        bits = (bits & ~2u) | 1u;
    else if (p.mode178 == 2)
        bits = (bits & ~1u) | 2u;
    if (p.mode174 == 1)
        bits = (bits & ~8u) | 4u;
    else if (p.mode174 == 2)
        bits = (bits & ~4u) | 8u;
    if (!active) return bits;
    switch (p.mode17C) {
        case 1:
        case 3:
            return (bits & ~0x20u) | 0x10u;
        case 2:
            return (bits & ~0x50u) | 0x20u;
        case 4:
            return (bits & ~0x20u) | 0x40u;
        default:
            return bits;
    }
}

}  // namespace LyN::K3D
