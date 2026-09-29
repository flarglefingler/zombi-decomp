#include "k3d/material.h"

namespace k3d {
namespace {

// K3D_material_BasicRabbids::Load (0x500400), versions 17-19 shipped (older layouts
// throw). Alpha rules from its shader-key builder (0x4FFDC0). Every shipped material
// ends exactly where this reader stops.
void readBasicRabbids(res::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    l.classFlags = r.readU32();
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
    if (transparency != 0) {
        l.alpha = AlphaMode::Blend;
    } else if (l.classFlags & 0x40) {
        l.alpha = AlphaMode::Mask;
    }
    if (l.classVersion < 17) throw core::LoadError(core::format("BasicRabbids version %u not supported", l.classVersion));
    l.rgbaoMode = r.readU32();                                // +0x5C
    for (f32& v : l.rim) v = r.readF32();                     // +0xF0..+0xFC
    r.skip(20);                                               // +0x100 object (0x515A90): vec4, u32
    for (f32& v : l.params104) v = r.readF32();               // +0x104
    if (l.classVersion > 0x12) l.alphaThreshold = r.readF32();  // +0x60
}

// K3D_material_SplashRabbids::Load (0x5028F0), version 18 shipped.
// Its shader key always has USE_ALPHABLEND (0x501F4E).
void readSplashRabbids(res::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    l.classFlags = r.readU32();
    int slots = l.classVersion < 7 ? 2 : l.classVersion < 13 ? 3 : 5;
    for (int i = 0; i < slots; i++) {
        l.textureSlots.push_back(r.readU32());
        r.skip(20);
    }
    l.alpha = AlphaMode::Blend;
}

// K3D_material_SkyMat::Load (0x4D7A00), class version 9 shipped; the params block is
// 0x4D6EB0. Top-level colours are stored reversed (w, z, y, x); layer colours in order.
void readSkyMat(res::Reader& r, MaterialLayer& l) {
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

// The UV mapper's modifier list (0x4ED1E0). Only K3D_UVModifier_Scale is decoded (its
// Load, 0x549D00); returns false for any other modifier, whose data length is unknown.
bool readUvModifiers(res::Reader& r, MaterialLayer& l) {
    u32 version = r.readU32();
    if (version <= 5) return true;
    r.skip(3);
    u8 count = r.readU8();
    for (u8 i = 0; i < count; i++) {
        std::string name = version < 7 ? r.readFixedString(0x40) : r.readString();
        if (name == "K3D_UVModifier_TileAnimationFixedDT") {
            r.skip(0x14);
        } else if (name == "K3D_UVModifier_Scale") {
            r.skip(8);  // base class (0x549B70)
            u32 v = r.readU32();
            l.crackDirt.uvScale[0] = r.readF32();
            l.crackDirt.uvScale[1] = r.readF32();
            if (v > 1) r.skip(8);
            if (v > 2) r.skip(4);
        } else {
            return false;
        }
    }
    return true;
}

// K3D_material_CrackDirt::Load (0x4F0530), version 10 shipped. crackDirt.fx is a decal
// blended into the G-buffer. Returns false when the data couldn't be read to its end.
bool readCrackDirt(res::Reader& r, MaterialLayer& l) {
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
    if (!readUvModifiers(r, l)) return false;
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

}  // namespace

u32 Material::diffuseKey() const {
    if (layers.empty() || layers[0].textureSlots.empty()) return 0;
    return layers[0].textureSlots[0];
}

void MaterialLayer::diffuseMultiplier(f32 out[4]) const {
    SlotParams s = slotParams.empty() ? SlotParams{} : slotParams[0];
    for (int i = 0; i < 4; i++) out[i] = s.color[i] * s.intensity;
}

u32 Material::normalMapKey() const {
    const MaterialLayer* b = basicRabbids();
    if (!b || b->textureSlots.size() < 2 || !b->slotParams[1].enabled) return 0;
    return b->textureSlots[1];
}

u32 Material::rgbaoKey() const {
    const MaterialLayer* b = basicRabbids();
    if (!b || b->rgbaoMode == 0 || b->textureSlots.size() < 4 || !b->slotParams[3].enabled) return 0;
    return b->textureSlots[3];
}

const MaterialLayer* Material::basicRabbids() const {
    if (layers.empty() || layers[0].className != "BasicRabbids" || !layers[0].classDecoded) return nullptr;
    return &layers[0];
}

const MaterialLayer* Material::sky() const {
    const MaterialLayer* firstActive = nullptr;
    for (const MaterialLayer& l : layers) {
        if (!l.inactive) {
            firstActive = &l;
            break;
        }
    }
    if (firstActive && firstActive->className == "SkyMat" && firstActive->classDecoded) return firstActive;
    const bool drawable = firstActive && (firstActive->className == "BasicRabbids" || firstActive->className == "CrackDirt");
    if (!drawable) {
        for (const MaterialLayer& l : layers)
            if (l.className == "SkyMat" && l.classDecoded) return &l;
    }
    return nullptr;
}

const MaterialLayer* Material::crackDirt() const {
    if (layers.empty() || layers[0].className != "CrackDirt" || layers[0].classVersion < 7) return nullptr;
    return &layers[0];
}

u32 Material::uv1ParamsKey() const {
    const MaterialLayer* b = basicRabbids();
    if (!b || b->textureSlots.size() < 3 || !b->slotParams[2].enabled) return 0;
    return b->textureSlots[2];
}

// zd_MAT_Load (0x54B2B0).
std::vector<u32> parseMaterialList(const res::Resource& resource) {
    resource.expectTag("MAT_");
    res::Reader r(resource.data());
    r.readU16();  // flags
    u16 marker = r.readU16();
    u16 version = r.readU16();
    u16 count = r.readU16();
    if (marker != 0xFFFF || version < 4) {
        throw core::LoadError(core::format("material list version %u not supported", version));
    }
    std::vector<u32> keys(count);
    for (u32& k : keys) k = r.readU32();
    return keys;
}

// zd_MTA_Load (0x54CAF0), inner version 6.
Material parseMaterial(const res::Resource& resource) {
    resource.expectTag("MTA");
    res::Reader r(resource.data());
    u32 version = r.readU32();
    if (version != 6) throw core::LoadError(core::format("material version %u not supported", version));
    r.readU16();
    r.skip(16);
    u16 layerCount = r.readU16();

    Material m;
    for (u16 i = 0; i < layerCount; i++) {
        MaterialLayer l;
        l.className = r.readFixedString(0x40);
        l.inactive = (r.readU32() & 1) != 0;
        r.skip(4);
        l.name = r.readString();
        l.subMaterialKey = r.readU32();
        r.skip(4);
        bool complete = false;  // class data read to its end, so the next layer can be read
        if (l.className == "BasicRabbids") {
            readBasicRabbids(r, l);
            complete = true;
        } else if (l.className == "SplashRabbids") {
            readSplashRabbids(r, l);
        } else if (l.className == "CrackDirt") {
            complete = readCrackDirt(r, l);
        } else if (l.className == "SkyMat") {
            readSkyMat(r, l);
            complete = true;
        } else {
            m.layers.push_back(std::move(l));
            break;  // unknown class data length: can't reach the next layer
        }
        l.classDecoded = true;
        m.layers.push_back(std::move(l));
        if (!complete) break;
    }
    return m;
}

}  // namespace k3d
