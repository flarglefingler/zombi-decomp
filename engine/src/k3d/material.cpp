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

// K3D_material_CrackDirt::Load (0x4F0530), version 10 shipped. Returned as
// [diffuse, (always empty), ENC, normal map]; the diffuse is identified by texture
// names only (see material.md). crackDirt.fx is a blended decal.
void readCrackDirt(res::Reader& r, MaterialLayer& l) {
    l.classVersion = r.readU32();
    l.alpha = AlphaMode::Blend;
    if (l.classVersion < 7) return;
    l.classFlags = r.readU32();
    u32 a = r.readU32();
    r.skip(24);
    u32 b = r.readU32();
    r.skip(4);
    u32 c = r.readU32();
    r.skip(24 + 16);
    u32 d = r.readU32();
    l.textureSlots = {a, b, c, d};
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
        r.skip(8);
        l.name = r.readString();
        l.subMaterialKey = r.readU32();
        r.skip(4);
        if (l.className == "BasicRabbids") {
            readBasicRabbids(r, l);
        } else if (l.className == "SplashRabbids") {
            readSplashRabbids(r, l);
        } else if (l.className == "CrackDirt") {
            readCrackDirt(r, l);
        } else {
            m.layers.push_back(std::move(l));
            break;  // unknown class data length: can't reach the next layer
        }
        l.classDecoded = true;
        bool complete = l.className == "BasicRabbids";  // the other readers stop early
        m.layers.push_back(std::move(l));
        if (!complete) break;
    }
    return m;
}

}  // namespace k3d
