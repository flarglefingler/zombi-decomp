// Material (.mat / .mta) parser and helpers: the loader of each material class (K3D_material_<name>::Load), the UV
// mapper's draw-time matrix, and the PostProcessMask layer's draw setup. The types are in Material.h; the formats and
// the addresses of the loaders are in docs/formats/material.md.
#include "K3D/Material.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace LyN::K3D {
namespace {

// The loaders' sizes and gates. A name says what the number is at its use; the version gates that are small decimal
// numbers stay in the readers, next to the field they gate (they follow each loader).

// Skipped words and the fixed strings (shared by the readers)
constexpr size_t kWordSize = 4;  // one skipped u32

// a layer's class name (0x54CAF0) and a UV modifier's name below version 7 (0x4ED1E0)
constexpr size_t kFixedNameSize = 0x40;

// .mat (zd_MAT_Load 0x54B2B0)
constexpr u16 kMatMarker = 0xFFFF;  // the u16 after the flags
constexpr u16 kMatOldestVersion = 4;  // older lists are not supported

// .mta (zd_MTA_Load 0x54CAF0)
constexpr u32 kMtaVersion = 6;  // the inner version of every .mta in the game

// UV modifiers and mappers (0x4ED1E0)
constexpr size_t kModifierBaseSize = 8;  // every modifier's data starts with the 8-byte base 0x549B70: u32, u32

// the data of K3D_UVModifier_TileAnimationFixedDT, which the loader skips
constexpr size_t kFixedDeltaTimeModifierSize = 0x14;
constexpr u32 kMapperHasNoModifiersVersion = 5;  // up to this version a mapper holds only its version word
constexpr u32 kMapperFixedNamesBelowVersion = 7;  // below it a modifier's name is a fixed string, else a length string

// BasicRabbids (0x500400)
constexpr u32 kBasicRabbidsOldestVersion = 17;  // older layouts throw
constexpr u32 kBasicRabbidsFlagFixupBelowVersion = 0xF;  // below it the loader clears kBasicRabbidsLegacyFlag
constexpr u32 kBasicRabbidsLegacyFlag = 0x2;  // [I] the bit the loader's fix-up clears; its meaning is not traced
constexpr u32 kBasicRabbidsBoxEnvBelowVersion = 0x12;  // below it the loader sets BasicRabbidsFlags::kBoxEnv
constexpr u32 kBasicRabbidsAlphaThresholdAfterVersion = 0x12;  // after it the file holds the alpha threshold (+0x60)
constexpr u32 kBasicRabbidsFiveSlotsVersion = 3;  // from it the layer has 5 texture slots, else 4
constexpr int kBasicRabbidsOldSlotCount = 4;
constexpr int kBasicRabbidsSlotCount = 5;
constexpr u32 kBasicRabbidsSlotIntensityVersion = 6;  // from it each slot holds an intensity
constexpr size_t kBasicRabbidsObjectSize = 20;  // +0x100 object (0x515A90): vec4, u32

// SplashRabbids (0x5028F0)
constexpr u32 kSplashDefaultFlagsBelowVersion = 0x11;  // below it the loader adds SplashFlags::kSmogAndFog
constexpr u32 kSplashSpriteLightingAfterVersion = 0x11;  // after it the file holds the sprite lighting (+0x64)
constexpr int kSplashSlotCount = 5;  // all the layer's texture slots: diffuse, normal, _ENC, refraction 1 and 2
constexpr int kSplashSlotsOldest = 2;  // the slots a version below 7 reads
constexpr int kSplashSlotsMiddle = 3;  // the slots a version below 13 reads
constexpr int kSplashLayerBlendSlot = 4;  // the slot whose alpha is the layer blend (+0xEC)

// Refraction (0x4F4BC0), Projector (0x4FE480), SimpleSprite (0x4D7FA0), VertexLitTransparency (0x4F6E00)
constexpr int kRefractionSlotCount = 2;  // the distortion map and the mask
constexpr int kProjectorSlotCount = 2;  // the diffuse and the normal map
constexpr int kSimpleSpriteSlotCount = 2;  // the diffuse and the second texture
constexpr int kVertexTransparencySlotCount = 3;
constexpr size_t kVertexTransparencyDetailSize = 48;  // +0x19C..+0x210, optional detail and light parameters
constexpr size_t kVertexTransparencyTailSize = 16;  // +0x194, +0x20C, +0x210, +0x218
constexpr size_t kVertexTransparencyVersion8Size = 4;  // +0x198 (version 8)

// SkyMat (0x4D7A00)
constexpr int kSkyTextureCount = 4;  // the dome's textures (and the maximum of its layers)
constexpr int kSkyLayersFull = 4;  // the layers of the params block from version 7
constexpr int kSkyLayersHalf = 2;  // the layers of params version 6

// SmogRabbids (0x4FD000)
constexpr size_t kSmogOldVersionSize = 24;  // [I] the bytes a class version below 3 holds after the noise fields

// CrackDirt (0x4F0530)
constexpr int kCrackDirtSlotCount = 5;
constexpr int kCrackDirtDiffuseSlot = 0;
constexpr int kCrackDirtMaskSlot = 1;
constexpr int kCrackDirtSpecularSlot = 2;
constexpr int kCrackDirtBumpSlot = 3;
constexpr int kCrackDirtNoiseSlot = 4;
constexpr size_t kCrackDirtSpecularColorSize = 20;  // +0x13C..+0x130 colour, +0x140
constexpr size_t kCrackDirtBlock160Size = 16;  // +0x16C..+0x160
constexpr size_t kCrackDirtBlock14CSize = 20;  // +0x158, +0x154, +0x14C, +0x150, +0x15C
constexpr size_t kCrackDirtBlock190Size = 8;  // +0x190, +0x194
constexpr size_t kCrackDirtBlock178Size = 12;  // +0x178..+0x180

// BasicOpaque (0x49B100): the diffuse and detail reader 0x4EEC20 reads these 22 words, of which the layer uses 6
constexpr u32 kBasicOpaqueVersion = 20;  // the shipped class version
constexpr int kBasicOpaqueDiffuseWordCount = 22;
constexpr int kDiffuseKeyWord = 1;  // the texture key
constexpr int kDiffuseEnabledWord = 2;  // the slot's enable flag
constexpr int kDiffuseColor0Word = 7;  // the colour in reverse order: component 0, 1, 2, 3 are words 7, 6, 5, 4
constexpr int kDiffuseColor1Word = 6;
constexpr int kDiffuseColor2Word = 5;
constexpr int kDiffuseColor3Word = 4;
constexpr int kDiffuseIntensityWord = 8;  // the intensity every colour component is multiplied by
constexpr size_t kReader4EEB90Size = 2 * kWordSize;  // 0x4EEB90
constexpr size_t kReader4EF3A0Size = 8 * kWordSize;  // 0x4EF3A0, shipped subversion 2
constexpr size_t kReader4EE970Size = 7 * kWordSize;  // 0x4EE970
constexpr size_t kReader4EF2D0Size = 2 * kWordSize;  // 0x4EF2D0
constexpr size_t kReader4EE880Size = 3 * kWordSize;  // 0x4EE880
constexpr size_t kBasicOpaqueBlock210Size = 4 * kWordSize;  // +0x210, +0x21C, +0x220, +0x214

// SelfIllum (0x4F5980)
constexpr u32 kSelfIllumVersion = 3;  // the shipped class version

// PostProcessMask (0x4F3F70)
constexpr int kPostProcessMaskVersionDeriving = 2;  // version 2 reads four words and derives the two channel modes

// PixelLitTransparency (0x4F2D30)
constexpr int kPixelLitSlotCount = 6;  // the six texture groups

// the groups read with a counted list of words (the sixth holds one flags word)
constexpr int kPixelLitCountedGroups = 5;

// The channel values of the PostProcessMask draw setup (0x4F3C20): mode178 / mode174 (x, y) and mode17C (z, w)
constexpr u32 kChannelOne = 1;  // mode178 / mode174: the channel is written 1.0
constexpr u32 kChannelZero = 2;  // mode178 / mode174: the channel is written 0.0
constexpr u32 kBlueOne = 1;  // mode17C: writes B = 1.0
constexpr u32 kBlueZero = 2;  // mode17C: writes B = 0.0
constexpr u32 kAlphaOne = 3;  // mode17C: writes A = 1.0
constexpr u32 kDestColorBlend = 4;  // mode17C: its own blend state, DestColor / InvDestColor, B only

// MaterialLayer::MaskDraw::writeBits: the channels the draw writes
constexpr u32 kWriteRed = 1;
constexpr u32 kWriteGreen = 2;
constexpr u32 kWriteBlue = 4;
constexpr u32 kWriteAlpha = 8;

// The view's mask bits (view80+0x8) 0x4F42C0 sets: R = 1 / 0, G = 1 / 0, B = 1 / 0 / 0.5
constexpr u32 kViewRedOne = 1;
constexpr u32 kViewRedZero = 2;
constexpr u32 kViewGreenOne = 4;
constexpr u32 kViewGreenZero = 8;
constexpr u32 kViewBlueOne = 0x10;
constexpr u32 kViewBlueZero = 0x20;
constexpr u32 kViewBlueHalf = 0x40;

// The UV matrix (0x5A4BC0): modifier flags, planes and the world gizmo
constexpr u32 kAnimateU = 1;  // Translation flags: animate u
constexpr u32 kAnimateV = 2;  // Translation flags: animate v
constexpr u32 kAnimate = 1;  // Scale and Rotation flags: animate
constexpr u8 kPlaneMask = 0xF0;  // the high nibble of UvMapper::axis: the plane
constexpr u8 kPlaneXZ = 0x10;
constexpr u8 kPlaneXY = 0x20;
constexpr u8 kPlaneDiagonal = 0x30;  // else y/z
constexpr f32 kInverseSqrt2 = 0.70710677f;  // the diagonal plane's s axis
constexpr f32 kInverseSqrt3 = 0.57735026f;  // the diagonal plane's t axis
constexpr int kRowFloats = 4;  // a row of the planar UV matrix, and the stride of the model matrix's columns
constexpr int kModelTranslation = 12;  // the model matrix's translation: model[12..14]

// K3D_material_BasicRabbids::Load (0x500400), versions 17-19 shipped (older layouts
// throw). Alpha rules from its shader-key builder (0x4FFDC0). Every shipped material
// ends exactly where this reader stops.
void readBasicRabbids(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    layer.classVersion = reader.readU32();
    layer.classFlags = reader.readU32();
    if (layer.classVersion < kBasicRabbidsFlagFixupBelowVersion) {
        layer.classFlags &= ~kBasicRabbidsLegacyFlag;  // the loader's fix-ups
    }

    if (layer.classVersion < kBasicRabbidsBoxEnvBelowVersion) {
        layer.classFlags |= BasicRabbidsFlags::kBoxEnv;
    }

    int slots =
        layer.classVersion >= kBasicRabbidsFiveSlotsVersion ? kBasicRabbidsSlotCount : kBasicRabbidsOldSlotCount;
    for (int i = 0; i < slots; i++) {
        layer.textureSlots.push_back(reader.readU32());
        MaterialLayer::SlotParams slotParams;
        for (f32& component : slotParams.color) {
            component = reader.readF32();
        }

        if (layer.classVersion >= kBasicRabbidsSlotIntensityVersion) {
            slotParams.intensity = reader.readF32();
        }

        slotParams.enabled = reader.readU32();
        layer.slotParams.push_back(slotParams);
    }

    u32 transparency = layer.classVersion != 0 ? reader.readU32() : 0;  // +0x58
    layer.blendMode = transparency;
    if (transparency != 0) {
        layer.alpha = AlphaMode::Blend;
    } else if (layer.classFlags & BasicRabbidsFlags::kAlphaTest) {
        layer.alpha = AlphaMode::Mask;
    }

    if (layer.classVersion < kBasicRabbidsOldestVersion) {
        throw Gear::LoadError(Gear::format("BasicRabbids version %u not supported", layer.classVersion));
    }

    layer.rgbaoMode = reader.readU32();  // +0x5C
    for (f32& value : layer.rim) {
        value = reader.readF32();  // +0xF0..+0xFC
    }

    reader.skip(kBasicRabbidsObjectSize);  // +0x100 object (0x515A90): vec4, u32
    for (f32& value : layer.params104) {
        value = reader.readF32();  // +0x104
    }

    if (layer.classVersion > kBasicRabbidsAlphaThresholdAfterVersion) {
        layer.alphaThreshold = reader.readF32();  // +0x60
    }
}

// One UV modifier's data (its Load, vtable +0x1C). Returns false for a class whose data isn't
// known, since the list has no lengths.
bool readUvModifier(LyN::Resource::Reader& reader, const std::string& name, UvModifier& modifier) {
    // the class name and the modifier type it is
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
    modifier.type = 0;
    for (const auto& entry : kTypes) {
        if (name == entry.name) {
            modifier.type = entry.type;
        }
    }

    if (!modifier.type) return false;

    reader.skip(kModifierBaseSize);  // base class (0x549B70): u32, u32
    const u32 version = modifier.version = reader.readU32();
    switch (modifier.type) {
        case UvModifier::kTranslation:  // 0x54A2D0
            modifier.value[0] = reader.readF32();
            modifier.value[1] = reader.readF32();
            modifier.flags = reader.readU32();
            break;
        case UvModifier::kScale:  // 0x549D00
            modifier.value[0] = reader.readF32();
            modifier.value[1] = reader.readF32();
            if (version > 1) {
                modifier.center[0] = reader.readF32();
                modifier.center[1] = reader.readF32();
            }

            if (version > 2) modifier.flags = reader.readU32();
            break;
        case UvModifier::kRotation:  // 0x549BF0
            modifier.value[0] = reader.readF32();
            if (version > 1) {
                modifier.center[0] = reader.readF32();
                modifier.center[1] = reader.readF32();
            }

            modifier.flags = reader.readU32();
            break;
        case UvModifier::kTileAnimation:  // 0x54A1F0
            modifier.columns = reader.readU16();
            modifier.rows = reader.readU16();
            modifier.rate = reader.readF32();
            if (version == 1) modifier.rate = 1.0f / modifier.rate;

            break;
        case UvModifier::kSinus:  // 0x54A0D0: amplitude u (+0x10), frequency u, amplitude v, frequency v
            modifier.value[0] = reader.readF32();
            modifier.freq[0] = reader.readF32();
            modifier.value[1] = reader.readF32();
            modifier.freq[1] = reader.readF32();

            break;
        case UvModifier::kSinusRotation:  // 0x549E50: amplitude (+0x10), frequency, centre
            modifier.value[0] = reader.readF32();
            modifier.freq[0] = reader.readF32();
            modifier.center[0] = reader.readF32();
            modifier.center[1] = reader.readF32();

            break;
        case UvModifier::kSinusScale:  // 0x549F60
            for (f32& rawValue : modifier.raw) {
                rawValue = reader.readF32();
            }

            break;
    }

    return true;
}

// A UV mapper (0x4ED1E0). Returns false when a modifier's data can't be read.
bool readUvMapper(LyN::Resource::Reader& reader, UvMapper& mapper) {
    mapper.version = reader.readU32();
    if (mapper.version <= kMapperHasNoModifiersVersion) return true;

    mapper.type = reader.readU8();
    mapper.axis = reader.readU8();
    mapper.byte36 = reader.readU8();
    const u8 count = reader.readU8();
    for (u8 i = 0; i < count; i++) {
        const std::string name = mapper.version < kMapperFixedNamesBelowVersion ? reader.readFixedString(kFixedNameSize)
                                                                                : reader.readString();
        if (name == "K3D_UVModifier_TileAnimationFixedDT") {
            reader.skip(kFixedDeltaTimeModifierSize);
            continue;
        }

        UvModifier modifier;
        if (!readUvModifier(reader, name, modifier)) return false;

        mapper.modifiers.push_back(modifier);
    }

    return true;
}

// K3D_material_SplashRabbids::Load (0x5028F0), version 18 shipped (the version gates follow the
// loader). Every shipped layer reads exactly to its end. Returns false when a UV modifier can't
// be read.
bool readSplashRabbids(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    SplashParams& splash = layer.splash;
    const u32 version = layer.classVersion = reader.readU32();
    splash.flags = reader.readU32();
    if (version < kSplashDefaultFlagsBelowVersion) splash.flags |= SplashFlags::kSmogAndFog;

    int slots = kSplashSlotCount;
    if (version < 7) {
        slots = kSplashSlotsOldest;
    } else if (version < 13) {
        slots = kSplashSlotsMiddle;
    }

    layer.textureSlots.assign(kSplashSlotCount, 0);
    layer.slotParams.assign(kSplashSlotCount, MaterialLayer::SlotParams{});
    layer.slotParams[kSplashLayerBlendSlot].color[3] = 0.5f;  // +0xEC default
    for (int i = 0; i < slots; i++) {  // +0x68 + 0x1C i: {key, colour +0x70.., enabled +0x6C}
        layer.textureSlots[i] = reader.readU32();
        for (f32& component : layer.slotParams[i].color) {
            component = reader.readF32();
        }

        layer.slotParams[i].enabled = reader.readU32();
    }

    if (version != 0) {
        for (SplashParams::Curve& curve : splash.curves) {  // loaded through 0xB619F0
            curve.key = reader.readU32();
            curve.value = reader.readF32();
        }
    }

    splash.blendMode = reader.readU32();  // +0x60
    if (version > kSplashSpriteLightingAfterVersion) splash.spriteLighting = reader.readU32();  // +0x64
    if (version > 1) {
        splash.period = reader.readF32();  // +0x54
        reader.skip(kWordSize);
    }

    if (version > 2) splash.depthFactor = reader.readF32();  // +0x128
    if (version > 3) {
        splash.specIntensity = reader.readF32();  // +0x114
        splash.specPower = reader.readF32();  // +0x118
        splash.selfIllum = reader.readF32();  // +0x124
    }

    if (version > 4) {
        splash.animSpeed = reader.readF32();  // +0x134
        splash.animColumns = reader.readF32();  // +0x138
        if (version > 10) splash.animLines = reader.readF32();  // +0x13C
    }

    if (version > 5 && !readUvMapper(reader, splash.uv[0])) return false;  // +0x160

    if (version < 8 && splash.blendMode != 0 && !(splash.flags & SplashFlags::kDiffuseLighting)) splash.selfIllum = 1;
    if (version > 8) {
        splash.cubeIntensity = reader.readF32();  // +0x11C
        splash.cubeBlur = reader.readF32();  // +0x120
    }

    if (version > 9) {
        for (f32& intensity : splash.noiseIntensity) {
            intensity = reader.readF32();  // +0x1C4
        }

        for (f32& scale : splash.noiseScale) {
            scale = reader.readF32();  // +0x1D0
        }

        for (f32& speed : splash.noiseSpeed) {
            speed = reader.readF32();  // +0x1DC
        }
    }

    if (version > 12) {
        splash.refractionIntensity = reader.readF32();  // +0x2A0
        if (!readUvMapper(reader, splash.uv[1])) return false;  // +0x1F0

        if (!readUvMapper(reader, splash.uv[2])) return false;  // +0x248

        if (version > 13) splash.onlyRefract = reader.readU32();  // +0x2A4
        if (version > 14) splash.refractionMask = reader.readU32();  // +0x2A8
    }

    if (version > 11) splash.uv2Details = reader.readU32();  // +0x1BC
    if (version > 15) {
        splash.nearFade = reader.readF32();  // +0x12C
        splash.angularFade = reader.readF32();  // +0x130
    }

    if (splash.blendMode == 0) {
        splash.flags &= ~(SplashFlags::kSmog | SplashFlags::kFog | SplashFlags::kDepthTransparency);
    }

    layer.classFlags = splash.flags;

    // Blend mode 0 is tech_GBuffer (alpha-tested with flag 0x40); the others are forward
    // (USE_ALPHABLEND, 0x501F4E).
    layer.alpha = splash.blendMode != 0                      ? AlphaMode::Blend
                  : (splash.flags & SplashFlags::kAlphaTest) ? AlphaMode::Mask
                                                             : AlphaMode::Opaque;

    return true;
}

// K3D_material_Refraction::Load (0x4F4BC0), version 4 shipped; every layer the parser reaches
// (33 of the 34) ends exactly. Returns false when a UV modifier can't be read.
bool readRefraction(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    MaterialLayer::Refraction& refraction = layer.refraction;
    const u32 version = layer.classVersion = reader.readU32();
    layer.textureSlots.assign(kRefractionSlotCount, 0);
    layer.slotParams.assign(kRefractionSlotCount, MaterialLayer::SlotParams{});
    layer.slotParams[1].enabled = 0;  // +0x10C default
    if (version == 0) return true;

    layer.textureSlots[0] = reader.readU32();  // +0x100
    layer.slotParams[0].enabled = reader.readU32();  // +0x108 (default 1)
    if (version > 3) refraction.alphaMask = reader.readU32();  // +0x110
    refraction.intensity = reader.readF32();  // +0x114
    for (f32& unusedValue : refraction.unused) {
        unusedValue = reader.readF32();  // +0x118, +0x11C, +0x120
    }

    if (!readUvMapper(reader, refraction.uv[0])) return false;  // +0x50

    if (version > 1) {
        if (!readUvMapper(reader, refraction.uv[1])) return false;  // +0xA8

        layer.textureSlots[1] = reader.readU32();  // +0x104
        layer.slotParams[1].enabled = reader.readU32();  // +0x10C
    }

    if (version > 2) {
        refraction.animFlags = reader.readU32();  // +0x124
        refraction.animColumns = reader.readF32();  // +0x128
        refraction.animSpeed = reader.readF32();  // +0x12C
    }

    return true;
}

// K3D_material_Projector::Load (0x4FE480), version 1 shipped (both layers read to their end): the
// version, the flags (bit 2 cleared), and, for a version other than 0, two texture slots ({key,
// colour, enable}: the diffuse +0x54, the normal map +0x70), the threshold, the blend state, the
// specular intensity and power, the self-illumination, the cube map's blur and intensity and the UV
// mapper (0x4ED1E0). Returns false when a UV modifier can't be read.
bool readProjector(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    MaterialLayer::Projector& projector = layer.projector;
    const u32 version = layer.classVersion = reader.readU32();
    projector.flags = reader.readU32() & ~ProjectorFlags::kForce;  // +0x50
    layer.classFlags = projector.flags;
    layer.textureSlots.assign(kProjectorSlotCount, 0);
    layer.slotParams.assign(kProjectorSlotCount, MaterialLayer::SlotParams{});
    for (MaterialLayer::SlotParams& slotParams : layer.slotParams) {
        slotParams.enabled = 0;  // +0x58, +0x74 (0x4FDCB0)
    }

    if (version == 0) return true;

    for (int i = 0; i < kProjectorSlotCount; i++) {
        layer.textureSlots[i] = reader.readU32();
        for (f32& component : layer.slotParams[i].color) {
            component = reader.readF32();
        }

        layer.slotParams[i].enabled = reader.readU32();
    }

    projector.threshold = reader.readF32();  // +0x8C
    projector.blendState = reader.readU32();  // +0x3E0
    projector.specIntensity = reader.readF32();  // +0x3E4
    projector.specPower = reader.readF32();  // +0x3E8
    projector.selfIllum = reader.readF32();  // +0x3F4
    projector.envBlur = reader.readF32();  // +0x3F0
    projector.envIntensity = reader.readF32();  // +0x3EC

    // (the draw is the forward pass's, its alpha the projections': Blend)
    layer.alpha = AlphaMode::Blend;
    return readUvMapper(reader, projector.uv);  // +0x3F8
}

// K3D_material_SkyMat::Load (0x4D7A00), class version 9 shipped; the params block is
// 0x4D6EB0. Top-level colours are stored reversed (w, z, y, x); layer colours in order.
void readSkyMat(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    MaterialLayer::Sky& sky = layer.sky;
    const u32 version = layer.classVersion = reader.readU32();
    auto readReversedColour = [&](f32 colour[4]) {
        for (int i = 3; i >= 0; i--) {
            colour[i] = reader.readF32();
        }
    };

    if (version > 2) {
        const u32 paramsVersion = version > 5 ? reader.readU32() : 0;
        readReversedColour(sky.colorUp);
        readReversedColour(sky.colorDown);
        readReversedColour(sky.sunColor);
        readReversedColour(sky.haloColor);
        sky.sunPower = reader.readF32();
        sky.haloPower = reader.readF32();
        sky.sunIntensity = reader.readF32();
        sky.haloIntensity = reader.readF32();
        sky.slope[0] = reader.readF32();
        sky.slope[1] = reader.readF32();
        sky.sunHardness = reader.readF32();
        readReversedColour(sky.colorBack);
        sky.backPower = reader.readF32();

        int layerCount = 0;
        if (paramsVersion >= 7) {
            layerCount = kSkyLayersFull;
        } else if (paramsVersion == 6) {
            layerCount = kSkyLayersHalf;
        }

        for (int i = 0; i < layerCount; i++) {
            MaterialLayer::Sky::Layer& skyLayer = sky.layers[i];
            skyLayer.speed[0] = reader.readF32();
            skyLayer.speed[1] = reader.readF32();
            skyLayer.scale[0] = reader.readF32();
            skyLayer.scale[1] = reader.readF32();
            for (f32& component : skyLayer.color) {
                component = reader.readF32();
            }
        }

        if (paramsVersion > 7) {
            sky.sunHaloEnable = reader.readU32();
            sky.backEnable = reader.readU32();
        }
    }

    if (version > 5) {
        for (int i = 0; i < kSkyTextureCount; i++) {
            sky.textures[i] = reader.readU32();
            sky.textureEnable[i] = reader.readU32();
        }
    }

    if (version < 9) sky.layers[0].color[3] = 0;
    for (int i = 0; i < kSkyTextureCount; i++) {
        layer.textureSlots.push_back(sky.textureEnable[i] ? sky.textures[i] : 0);
    }
}

// K3D_material_SmogRabbids::Load (0x4FD000): a closed volume drawn into the smog buffer
// (rabbids/smog.fx tech_3D). Defaults from 0x4FCCC0.
void readSmogRabbids(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    layer.classVersion = reader.readU32();
    layer.classFlags = reader.readU32();  // +0x50
    MaterialLayer::Smog& smog = layer.smog;
    if (layer.classVersion != 0) smog.mode = reader.readU32();  // +0x54

    layer.textureSlots.push_back(reader.readU32());  // +0x58: density map (unused by tech_3D)
    for (f32& value : smog.params60) {
        value = reader.readF32();  // +0x60..+0x6C: no reader found
    }

    smog.param5C = reader.readF32();  // +0x5C
    if (layer.classVersion > 1) {
        smog.noiseSpeed = reader.readF32();  // +0x78
        smog.noiseIntensity = reader.readF32();  // +0x7C
        if (layer.classVersion < 3) reader.skip(kSmogOldVersionSize);
    }

    if (layer.classVersion > 2) smog.noiseScale = reader.readF32();  // +0x80
    layer.alpha = AlphaMode::Blend;
}

// K3D_material_CrackDirt::Load (0x4F0530), version 10 shipped. crackDirt.fx is a decal
// blended into the G-buffer. Returns false when the data couldn't be read to its end.
bool readCrackDirt(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    layer.classVersion = reader.readU32();
    layer.alpha = AlphaMode::Blend;
    if (layer.classVersion < 7) return false;

    auto& crackDirt = layer.crackDirt;
    layer.classFlags = reader.readU32();  // +0x74: USE_UV2DETAILS
    layer.textureSlots.assign(kCrackDirtSlotCount, 0);
    layer.slotParams.assign(kCrackDirtSlotCount, MaterialLayer::SlotParams{});
    auto readSlot = [&](int i) {
        layer.textureSlots[i] = reader.readU32();
        layer.slotParams[i].enabled = reader.readU32();
    };

    readSlot(kCrackDirtDiffuseSlot);
    MaterialLayer::SlotParams& diffuse = layer.slotParams[0];
    for (int component = 3; component >= 0; component--) {
        diffuse.color[component] = reader.readF32();  // +0x104 down to +0xF8
    }

    diffuse.intensity = reader.readF32();  // +0x108
    readSlot(kCrackDirtMaskSlot);
    readSlot(kCrackDirtSpecularSlot);
    reader.skip(kCrackDirtSpecularColorSize);  // +0x13C..+0x130 colour, +0x140
    reader.skip(kCrackDirtBlock160Size);  // +0x16C..+0x160
    readSlot(kCrackDirtBumpSlot);
    if (layer.classVersion > 7) reader.skip(kCrackDirtBlock14CSize);  // +0x158, +0x154, +0x14C, +0x150, +0x15C

    crackDirt.alpha = reader.readF32();
    reader.skip(kCrackDirtBlock190Size);  // +0x190, +0x194
    crackDirt.blendMode = reader.readU32();
    crackDirt.fadeNear = reader.readF32();
    crackDirt.fadeFar = reader.readF32();
    UvMapper mapper;
    if (!readUvMapper(reader, mapper)) return false;

    for (const UvModifier& modifier : mapper.modifiers) {  // 3 shipped decals have a Scale modifier
        if (modifier.type != UvModifier::kScale) continue;

        crackDirt.uvScale[0] = modifier.value[0];
        crackDirt.uvScale[1] = modifier.value[1];
    }

    if (layer.classVersion > 8) reader.skip(kCrackDirtBlock178Size);  // +0x178..+0x180

    if (layer.classVersion > 9) {
        crackDirt.hardnessCenter = reader.readF32();
        crackDirt.hardnessWidth = reader.readF32();
        crackDirt.noiseScale = reader.readF32();
        readSlot(kCrackDirtNoiseSlot);
        crackDirt.noiseStrength = reader.readF32();
        crackDirt.noiseOffset = reader.readF32();
    }

    return true;
}

// K3D_material_VertexLitTransparency::Load 0x4F6E00. Version 8 is shipped in
// VFX_Trail.mat; the fixed fields below follow that loader up to both UV mappers.
bool readVertexTransparency(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    layer.classVersion = reader.readU32();
    if (layer.classVersion != 8) return false;

    layer.textureSlots.assign(kVertexTransparencySlotCount, 0);
    layer.slotParams.assign(kVertexTransparencySlotCount, MaterialLayer::SlotParams{});
    layer.textureSlots[0] = reader.readU32();  // +0x1AC
    layer.slotParams[0].enabled = reader.readU32();  // +0x1B0

    // 0x4F6E00 reads B, G, R, A (+0x1C0..+0x1B4), then intensity (+0x1C4).
    // The omitted alpha was the parser's four-byte stop before the next layer.
    const f32 blue = reader.readF32();
    const f32 green = reader.readF32();
    const f32 red = reader.readF32();
    const f32 alpha = reader.readF32();
    const f32 intensity = reader.readF32();

    layer.vertexTransparency.color[0] = red * intensity;
    layer.vertexTransparency.color[1] = green * intensity;
    layer.vertexTransparency.color[2] = blue * intensity;
    layer.vertexTransparency.color[3] = alpha * intensity;
    layer.textureSlots[1] = reader.readU32();
    layer.slotParams[1].enabled = reader.readU32();
    layer.textureSlots[2] = reader.readU32();
    layer.slotParams[2].enabled = reader.readU32();
    reader.readF32();  // +0x1E4, unused alpha
    layer.vertexTransparency.selfIllum[2] = reader.readF32();  // +0x1E0 blue
    layer.vertexTransparency.selfIllum[1] = reader.readF32();  // +0x1DC green
    layer.vertexTransparency.selfIllum[0] = reader.readF32();  // +0x1D8 red
    reader.skip(kVertexTransparencyDetailSize);  // +0x19C..+0x210, optional detail and light parameters
    if (!readUvMapper(reader, layer.vertexTransparency.uv[0]) ||
        !readUvMapper(reader, layer.vertexTransparency.uv[1])) {
        return false;
    }

    // +0x190; 0x4F6930 selects the no-lighting technique when set
    layer.vertexTransparency.noLighting = reader.readU32();
    reader.skip(kVertexTransparencyTailSize);  // +0x194, +0x20C, +0x210, +0x218
    layer.vertexTransparency.blendState = reader.readU32();  // +0x214
    reader.skip(kVertexTransparencyVersion8Size);  // +0x198 (version 8)
    layer.alpha = AlphaMode::Blend;

    return true;
}

// K3D_material_BasicOpaque::Load 0x49B100, shipped version 20. The version >= 16
// branch delegates to seven component readers (0x4EEC20, 0x4EEB90, 0x4EF3A0,
// 0x4EE970, 0x4EF2D0, 0x4EF1C0, 0x4EE880); each read is kept in its serialized
// order so the next layer starts at its actual header.
bool readBasicOpaque(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    layer.classVersion = reader.readU32();
    if (layer.classVersion != kBasicOpaqueVersion) return false;

    auto& basicOpaque = layer.basicOpaque;
    u32 diffuse[kBasicOpaqueDiffuseWordCount];
    for (u32& word : diffuse) {
        word = reader.readU32();  // 0x4EEC20, diffuse and detail
    }

    layer.textureSlots.push_back(diffuse[kDiffuseKeyWord]);
    layer.slotParams.push_back({});
    layer.slotParams[0].enabled = diffuse[kDiffuseEnabledWord];
    auto asFloat = [](u32 bits) { return std::bit_cast<f32>(bits); };
    basicOpaque.color[0] = asFloat(diffuse[kDiffuseColor0Word]) * asFloat(diffuse[kDiffuseIntensityWord]);
    basicOpaque.color[1] = asFloat(diffuse[kDiffuseColor1Word]) * asFloat(diffuse[kDiffuseIntensityWord]);

    basicOpaque.color[2] = asFloat(diffuse[kDiffuseColor2Word]) * asFloat(diffuse[kDiffuseIntensityWord]);
    basicOpaque.color[3] = asFloat(diffuse[kDiffuseColor3Word]) * asFloat(diffuse[kDiffuseIntensityWord]);
    if (!readUvMapper(reader, basicOpaque.uv[0])) return false;

    reader.skip(kReader4EEB90Size);  // 0x4EEB90
    if (!readUvMapper(reader, basicOpaque.uv[1])) return false;

    reader.skip(kReader4EF3A0Size);  // 0x4EF3A0, shipped subversion 2
    reader.skip(kReader4EE970Size);  // 0x4EE970
    reader.skip(kReader4EF2D0Size);  // 0x4EF2D0
    if (!readUvMapper(reader, basicOpaque.uv[2])) return false;

    reader.readU32();  // 0x4EF1C0 version
    for (f32& lightParam : basicOpaque.lightParams) {
        lightParam = reader.readF32();
    }

    reader.skip(kReader4EE880Size);  // 0x4EE880
    basicOpaque.color2Mod = reader.readU32();  // +0x20C, 0x49AB40: USE_COLOR2_MOD
    reader.skip(kBasicOpaqueBlock210Size);  // +0x210, +0x21C, +0x220, +0x214
    basicOpaque.xyzMapping = reader.readU32();  // +0x218, m_isLevelDesignMaterial: USE_XYZ_MAPPING in 0x49AB40

    return true;
}

// K3D_material_SelfIllum::Load 0x4F5980, shipped version 3. The 0x4F5570
// constructor supplies defaults; the second layer of Cinescreen_RoomGuard follows
// immediately after this UV mapper.
bool readSelfIllum(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    layer.classVersion = reader.readU32();
    if (layer.classVersion != kSelfIllumVersion) return false;

    auto& selfIllum = layer.selfIllum;
    selfIllum.intensity = reader.readF32();  // +0x58
    selfIllum.blendState = reader.readU32();  // +0x54 (0 -> 0x1B, 1 -> 0x1D, etc.)
    selfIllum.field5C = reader.readU32();  // +0x5C, gates the opacity test at 0x4F5843
    layer.textureSlots.push_back(reader.readU32());  // +0x60
    layer.slotParams.push_back({});
    layer.slotParams[0].enabled = reader.readU32();  // +0x64
    for (int i = 3; i >= 0; --i) {
        selfIllum.diffuseColor[i] = reader.readF32();  // +0x74..+0x68
    }

    for (int i = 3; i >= 0; --i) {
        selfIllum.maskColor[i] = reader.readF32();  // +0x98..+0x8C
    }

    selfIllum.maskIntensity = reader.readF32();  // +0x9C
    selfIllum.colorMultiplier = reader.readF32();  // +0xA0
    selfIllum.opacityMask = reader.readU32();  // +0x7C; 0x4F5841 gates b_UseOpacityMask
    selfIllum.opacityThreshold = reader.readF32();  // +0x80
    layer.textureSlots.push_back(reader.readU32());  // +0x84
    layer.slotParams.push_back({});
    layer.slotParams[1].enabled = reader.readU32();  // +0x88

    return readUvMapper(reader, selfIllum.uv);  // +0xA4
}

// K3D_material_GPUSprite::Load 0x4FC000 (vt+0x64), over the defaults of 0x4FB760. Every field
// whatever the version (the shipped four are version 0); its sampler is the diffuse's.
bool readGpuSprite(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    layer.classVersion = reader.readU32();
    auto& gpuSprite = layer.gpuSprite;
    gpuSprite.flags = reader.readU32();  // +0x54
    layer.classFlags = gpuSprite.flags;
    layer.textureSlots.push_back(reader.readU32());  // +0x60 (zd_TEX_LoadCallback)
    for (f32& component : gpuSprite.color) {
        component = reader.readF32();  // +0x68..+0x74
    }

    layer.slotParams.push_back({});
    layer.slotParams[0].enabled = reader.readU32();  // +0x64
    gpuSprite.blend = reader.readU32();  // +0x5C
    gpuSprite.depthTransparency = reader.readF32();  // +0x80
    gpuSprite.selfIllum = reader.readF32();  // +0x7C
    gpuSprite.nearFade = reader.readF32();  // +0x84
    gpuSprite.extrusion = reader.readU32();  // +0x88

    gpuSprite.subSprites[0] = reader.readU32();  // +0x8C
    gpuSprite.subSprites[1] = reader.readU32();  // +0x90
    gpuSprite.animTiles[0] = reader.readU32();  // +0x94
    gpuSprite.animTiles[1] = reader.readU32();  // +0x98
    gpuSprite.animSpeed = reader.readF32();  // +0x9C
    gpuSprite.lifetime = reader.readF32();  // +0xA0
    gpuSprite.spriteScale[0] = reader.readF32();  // +0xA4
    gpuSprite.spriteScale[1] = reader.readF32();
    gpuSprite.scaleSpeed[0] = reader.readF32();  // +0xAC
    gpuSprite.scaleSpeed[1] = reader.readF32();
    gpuSprite.fadeOut = reader.readF32();  // +0xB4
    gpuSprite.fadeIn = reader.readF32();  // +0xB8
    gpuSprite.rotationSpeed = reader.readF32();  // +0xBC
    for (f32& component : gpuSprite.acceleration) {
        component = reader.readF32();  // +0xC0
    }

    gpuSprite.extent = reader.readF32();  // +0xCC
    layer.alpha = AlphaMode::Blend;  // always USE_ALPHABLEND (0x4FB98E)

    return true;
}

// K3D_material_LDRBloom::Load 0x4F15C0 (vt+0x64), version 2 shipped (4 layers): the colour in memory
// order (+0x174..+0x180), the intensity (+0x184) from version 1, the UV mapper (+0xDC) and, from
// version 2, the texture's use flag (+0x188). The texture (+0xD8) is read before them, as its key.
bool readLdrBloom(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    const u32 version = layer.classVersion = reader.readU32();
    auto& bloom = layer.ldrBloom;
    layer.textureSlots.assign(1, reader.readU32());  // +0xD8 (samp_Bloom)
    layer.slotParams.assign(1, MaterialLayer::SlotParams{});
    for (f32& component : bloom.color) {
        component = reader.readF32();  // +0x174, +0x178, +0x17C, +0x180
    }

    if (version != 0) bloom.intensity = reader.readF32();  // +0x184
    if (!readUvMapper(reader, bloom.uv)) return false;  // +0xDC

    if (version > 1) bloom.useTexture = reader.readU32();  // +0x188
    layer.slotParams[0].color[0] = bloom.color[0];
    layer.slotParams[0].color[1] = bloom.color[1];
    layer.slotParams[0].color[2] = bloom.color[2];
    layer.slotParams[0].color[3] = bloom.color[3];
    layer.slotParams[0].intensity = bloom.intensity;
    layer.slotParams[0].enabled = bloom.useTexture;

    return true;
}

// A channel mode derived from two words of a version-2 PostProcessMask: the first non-zero word picks one or zero.
u32 deriveChannelMode(u32 oneWord, u32 zeroWord) {
    if (oneWord != 0) return kChannelOne;
    if (zeroWord != 0) return kChannelZero;

    return 0;
}

// K3D_material_PostProcessMask::Load 0x4F3F70, version 4 shipped (68 layers): the mask texture (+0xD8),
// the two channel modes (+0x178, +0x174; version 2 reads four words and derives them), from version 4
// the third (+0x17C), and the UV mapper (+0xDC).
bool readPostProcessMask(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    const u32 version = layer.classVersion = reader.readU32();
    auto& mask = layer.postProcessMask;
    layer.textureSlots.assign(1, reader.readU32());  // +0xD8
    layer.slotParams.assign(1, MaterialLayer::SlotParams{});
    layer.slotParams[0].enabled = 0;  // +0x1C8: the constructor clears it and the loader never sets it
    if (version == kPostProcessMaskVersionDeriving) {
        const u32 firstWord = reader.readU32();
        const u32 secondWord = reader.readU32();
        const u32 thirdWord = reader.readU32();
        const u32 fourthWord = reader.readU32();

        mask.mode178 = deriveChannelMode(firstWord, secondWord);
        mask.mode174 = deriveChannelMode(thirdWord, fourthWord);
    } else {
        mask.mode178 = reader.readU32();  // +0x178
        mask.mode174 = reader.readU32();  // +0x174
    }

    if (version > 3) mask.mode17C = reader.readU32();  // +0x17C
    return readUvMapper(reader, mask.uv);  // +0xDC
}

// K3D_material_SimpleSprite::Load 0x4D7FA0, version 7 shipped (17 layers); nothing is read below
// version 6. Texture 0 (+0x1C0, enabled by +0x1C8), the colour (+0x1DC first: the file stores the
// memory order reversed) and intensity (+0x1E0), the UV mapper (+0x168), the blend state (+0x1E4)
// and, from version 7, texture 1 (+0x1C4, enabled by +0x1CC).
bool readSimpleSprite(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    const u32 version = layer.classVersion = reader.readU32();
    auto& sprite = layer.simpleSprite;
    layer.textureSlots.assign(kSimpleSpriteSlotCount, 0);
    layer.slotParams.assign(kSimpleSpriteSlotCount, MaterialLayer::SlotParams{});
    layer.slotParams[1].enabled = 0;
    layer.alpha = AlphaMode::Blend;  // the transparency list (pass mask 8)
    if (version < 6) return true;

    layer.textureSlots[0] = reader.readU32();  // +0x1C0
    layer.slotParams[0].enabled = reader.readU32();  // +0x1C8
    for (int i = 3; i >= 0; --i) {
        layer.slotParams[0].color[i] = reader.readF32();  // +0x1DC..+0x1D0
    }

    layer.slotParams[0].intensity = reader.readF32();  // +0x1E0
    if (!readUvMapper(reader, sprite.uv)) return false;  // +0x168

    sprite.blendState = reader.readU32();  // +0x1E4
    if (version > 6) {
        layer.textureSlots[1] = reader.readU32();  // +0x1C4
        layer.slotParams[1].enabled = reader.readU32();  // +0x1CC
    }

    return true;
}

// K3D_material_CastShadowOnly::Load 0x4FB050 (whatever the version, shipped 0: one layer): the
// texture (+0x54), its enable (+0x58), five floats (+0x5C..+0x6C) and the flags (+0x50).
bool readCastShadowOnly(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    layer.classVersion = reader.readU32();
    auto& castShadow = layer.castShadowOnly;
    layer.textureSlots.assign(1, reader.readU32());  // +0x54
    layer.slotParams.assign(1, MaterialLayer::SlotParams{});
    layer.slotParams[0].enabled = reader.readU32();  // +0x58
    for (f32& value : castShadow.values) {
        value = reader.readF32();  // +0x5C..+0x6C
    }

    castShadow.flags = reader.readU32();  // +0x50
    layer.classFlags = castShadow.flags;

    return true;
}

// K3D_material_PixelLitTransparency::Load 0x4F2D30, version 9 shipped (2 layers). Below version 7 the
// loader reads nothing after the version. Every field is kept as read (raw bits), in the loader's
// order; the six texture groups are {key, words}: see MaterialLayer::PixelLit.
bool readPixelLit(LyN::Resource::Reader& reader, MaterialLayer& layer) {
    const u32 version = layer.classVersion = reader.readU32();
    auto& pixelLit = layer.pixelLit;
    layer.textureSlots.assign(kPixelLitSlotCount, 0);
    layer.slotParams.assign(kPixelLitSlotCount, MaterialLayer::SlotParams{});
    for (auto& slotParams : layer.slotParams) {
        slotParams.enabled = 0;
    }

    if (version < 7) return true;

    // {key, words}: +0x22C {+0x230, +0x240, +0x23C, +0x238, +0x234, +0x244}, +0x248 {+0x24C},
    // +0x250 {+0x254}, +0x258 {+0x25C, +0x26C, +0x268, +0x264, +0x260, +0x270..+0x288}, +0x28C {+0x290}
    // (the words each of the first five groups holds)
    static const int kWordCounts[kPixelLitCountedGroups] = {6, 1, 1, 12, 1};
    for (int group = 0; group < kPixelLitCountedGroups; group++) {
        layer.textureSlots[group] = reader.readU32();
        for (int i = 0; i < kWordCounts[group]; i++) {
            pixelLit.groupWords[group].push_back(reader.readU32());
        }
    }

    for (u32& word : pixelLit.words294) {
        word = reader.readU32();  // +0x2A0, +0x29C, +0x298, +0x294
    }

    layer.textureSlots[5] = reader.readU32();  // +0x2A8
    pixelLit.groupWords[5].push_back(reader.readU32());  // its flags word: +0x2AC = bit 0, +0x2B0 = bit 1
    for (u32& word : pixelLit.words21C) {
        word = reader.readU32();  // +0x21C, +0x220, +0x224, +0x228, +0x2B4..+0x2D0
    }

    for (UvMapper& mapper : pixelLit.uv) {
        if (!readUvMapper(reader, mapper)) return false;
    }

    pixelLit.words208[0] = reader.readU32();  // +0x208
    pixelLit.words208[1] = reader.readU32();  // +0x20C
    if (version > 7) pixelLit.words208[2] = reader.readU32();  // +0x210
    pixelLit.words208[3] = reader.readU32();  // +0x214
    pixelLit.words208[4] = reader.readU32();  // +0x2D4
    if (version > 8) pixelLit.words208[5] = reader.readU32();  // +0x218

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

    return std::any_of(std::begin(kNames), std::end(kNames),
                       [&](const char* registered) { return name == registered; });
}

}  // namespace

// 0x5A4BC0 with the modifiers' draw-time data (their copy functions 0x54A7D0, 0x54A660, 0x54A620,
// 0x54A750, 0x54A720, 0x54A6B0). The matrix is 2x3 in row-vector form, M = M * N per modifier,
// so each modifier applies to the result of the ones before it.
void uvMatrix(const UvMapper& mapper, f32 time, f32 out[8]) {
    // m = [[a, b], [c, d]], translation (e, f): u' = u a + v c + e, v' = u b + v d + f
    // a = uToU, b = uToV, c = vToU, d = vToV, e = offsetU, f = offsetV
    f32 uToU = 1;
    f32 uToV = 0;
    f32 vToU = 0;
    f32 vToV = 1;
    f32 offsetU = 0;
    f32 offsetV = 0;

    auto apply = [&](f32 mulUToU, f32 mulUToV, f32 mulVToU, f32 mulVToV, f32 addU, f32 addV) {
        const f32 newUToU = uToU * mulUToU + uToV * mulVToU;
        const f32 newUToV = uToU * mulUToV + uToV * mulVToV;
        const f32 newVToU = vToU * mulUToU + vToV * mulVToU;
        const f32 newVToV = vToU * mulUToV + vToV * mulVToV;
        const f32 newOffsetU = offsetU * mulUToU + offsetV * mulVToU + addU;
        const f32 newOffsetV = offsetU * mulUToV + offsetV * mulVToV + addV;

        uToU = newUToU;
        uToV = newUToV;
        vToU = newVToU;
        vToV = newVToV;
        offsetU = newOffsetU;
        offsetV = newOffsetV;
    };

    // Rotation by `angle` about (cu, cv) (0x5A4820): [[cos, -sin], [sin, cos]]
    auto rotate = [&](f32 angle, f32 centerU, f32 centerV) {
        const f32 cosine = std::cos(angle);
        const f32 sine = std::sin(angle);
        apply(cosine, -sine, sine, cosine, centerU - centerU * cosine - centerV * sine,
              centerV - centerV * cosine + centerU * sine);
    };

    for (const UvModifier& modifier : mapper.modifiers) {
        switch (modifier.type) {
            case UvModifier::kTranslation: {  // offset = ((T - 1) * animated + 1) * speed
                const f32 animatedU = (modifier.flags & kAnimateU) ? 1.0f : 0.0f;
                const f32 animatedV = (modifier.flags & kAnimateV) ? 1.0f : 0.0f;
                apply(1, 0, 0, 1, ((time - 1) * animatedU + 1) * modifier.value[0],
                      ((time - 1) * animatedV + 1) * modifier.value[1]);

                break;
            }
            case UvModifier::kScale: {  // about the centre
                const f32 factor = (time - 1) * ((modifier.flags & kAnimate) ? 1.0f : 0.0f) + 1;
                const f32 scaleU = factor * modifier.value[0];
                const f32 scaleV = factor * modifier.value[1];

                apply(scaleU, 0, 0, scaleV, modifier.center[0] - scaleU * modifier.center[0],
                      modifier.center[1] - scaleV * modifier.center[1]);
                break;
            }
            case UvModifier::kRotation:  // radians here (the CPU Apply 0x548E00 uses degrees)
                rotate(((time - 1) * ((modifier.flags & kAnimate) ? 1.0f : 0.0f) + 1) * modifier.value[0],
                       modifier.center[0], modifier.center[1]);
                break;
            case UvModifier::kTileAnimation: {  // 0x5A4920
                const f32 columns = f32(modifier.columns);
                const f32 rows = f32(modifier.rows);
                const f32 tileCount = columns * rows;
                const f32 cycles = f32(int(modifier.rate * time)) * (1.0f / tileCount);
                const f32 tileX = (tileCount * (cycles - f32(int(cycles))) + (modifier.rate < 0 ? tileCount : 0.0f)) *
                                  (1.0f / columns);
                const f32 tileRow = f32(int(tileX));

                apply(1.0f / columns, 0, 0, 1.0f / rows, tileX - tileRow, 1.0f - (1.0f / rows) * tileRow);
                break;
            }
            case UvModifier::kSinus:
                apply(1, 0, 0, 1, std::sin(modifier.freq[0] * time) * modifier.value[0],
                      std::sin(modifier.freq[1] * time) * modifier.value[1]);
                break;
            case UvModifier::kSinusRotation:
                rotate(std::sin(modifier.freq[0] * time) * modifier.value[0], modifier.center[0], modifier.center[1]);
                break;
            default:  // SinusScale: not shipped, its draw-time copy isn't decoded
                break;
        }
    }

    if (!mapper.planarProjected()) {
        const f32 matrix[8] = {uToU, vToU, 0, offsetU, uToV, vToV, 0, offsetV};
        std::copy(matrix, matrix + 8, out);
        return;
    }

    // Planar (0x5A4BC0 with a gizmo): the plane's projection P (0x5A5340, here on the identity
    // gizmo) gives (s, t) from the position, then the modifiers; the rows uploaded are the columns
    // of G x P x M (0xB6B1C0), which the shader dots with (x, y, z, 1) (ComputeSourceUV). The world
    // gizmo's G is applied per draw (planarWorldGizmo).
    f32 sFromPosition[3] = {};
    f32 tFromPosition[3] = {};
    switch (mapper.axis & kPlaneMask) {
        case kPlaneXZ:  // x, z
            sFromPosition[0] = 1;
            tFromPosition[2] = 1;
            break;
        case kPlaneXY:  // x, y
            sFromPosition[0] = 1;
            tFromPosition[1] = 1;
            break;
        case kPlaneDiagonal:  // the diagonal plane
            sFromPosition[0] = kInverseSqrt2;
            sFromPosition[1] = -kInverseSqrt2;
            tFromPosition[0] = kInverseSqrt3;
            tFromPosition[1] = -kInverseSqrt3;
            tFromPosition[2] = kInverseSqrt3;

            break;
        default:  // y, z
            sFromPosition[1] = 1;
            tFromPosition[2] = 1;
            break;
    }

    const f32 matrix[8] = {
        uToU * sFromPosition[0] + vToU * tFromPosition[0], uToU * sFromPosition[1] + vToU * tFromPosition[1],
        uToU * sFromPosition[2] + vToU * tFromPosition[2], offsetU,
        uToV * sFromPosition[0] + vToV * tFromPosition[0], uToV * sFromPosition[1] + vToV * tFromPosition[1],
        uToV * sFromPosition[2] + vToV * tFromPosition[2], offsetV};
    std::copy(matrix, matrix + 8, out);
}

// 0x5A51E0 case 3 builds G from the render instance's 3x4 world matrix W (rows: the world x, y, z
// of the position, translation in the fourth column) as its transpose, with W's translation as G's
// fourth row, so (x, y, z, 1) G is the world position. G x (P x M)'s columns are G applied to P x M's.
void planarWorldGizmo(const f32 model[16], f32 rows[8]) {
    for (int rowIndex = 0; rowIndex < 2; rowIndex++) {
        f32* row = rows + kRowFloats * rowIndex;
        f32 transformed[4];
        for (int j = 0; j < 3; j++) {  // model[j * 4 + i]: world coordinate i of local axis j
            transformed[j] = model[j * kRowFloats + 0] * row[0] + model[j * kRowFloats + 1] * row[1] +
                             model[j * kRowFloats + 2] * row[2];
        }

        transformed[3] = model[kModelTranslation] * row[0] + model[kModelTranslation + 1] * row[1] +
                         model[kModelTranslation + 2] * row[2] + row[3];
        std::copy(transformed, transformed + 4, row);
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
    SlotParams diffuseSlot = slotParams.empty() ? SlotParams{} : slotParams[0];
    for (int i = 0; i < 4; i++) {
        out[i] = diffuseSlot.color[i] * diffuseSlot.intensity;
    }
}

const MaterialLayer* Material::crackDirt() const {
    if (layers.empty() || layers[0].className != "CrackDirt" || layers[0].classVersion < 7) return nullptr;

    return &layers[0];
}

// zd_MAT_Load (0x54B2B0).
std::vector<u32> parseMaterialList(const LyN::Resource::Resource& resource) {
    resource.expectTag("MAT_");
    LyN::Resource::Reader reader(resource.data());
    reader.readU16();  // flags
    u16 marker = reader.readU16();
    u16 version = reader.readU16();
    u16 count = reader.readU16();

    if (marker != kMatMarker || version < kMatOldestVersion) {
        throw Gear::LoadError(Gear::format("material list version %u not supported", version));
    }

    std::vector<u32> keys(count);
    for (u32& key : keys) {
        key = reader.readU32();
    }

    return keys;
}

// zd_MTA_Load (0x54CAF0), inner version 6.
Material parseMaterial(const LyN::Resource::Resource& resource) {
    resource.expectTag("MTA");
    LyN::Resource::Reader reader(resource.data());
    u32 version = reader.readU32();
    if (version != kMtaVersion) throw Gear::LoadError(Gear::format("material version %u not supported", version));

    const u16 flags = reader.readU16();  // zd_MTA_Load (0x54CAF0)
    reader.skip(kWordSize);  // +0x4
    const u32 passFlags = reader.readU32();  // +0x18
    reader.skip(kWordSize);  // +0x1C
    const u32 soundTypeId = reader.readU32();  // +0x20
    u16 layerCount = reader.readU16();

    Material material;
    material.flags = flags;
    material.passFlags = passFlags;
    material.soundTypeId = soundTypeId;
    for (u16 i = 0; i < layerCount; i++) {
        MaterialLayer layer;
        layer.className = reader.readFixedString(kFixedNameSize);
        if (!registeredClass(layer.className)) {  // the factory fails: the load stops with the layers before it
            material.unregisteredClass = layer.className;
            break;
        }

        layer.headerFlags = reader.readU32();  // +0x08
        layer.inactive = (layer.headerFlags & 1) != 0;
        layer.groupId = reader.readU32();  // +0x14
        layer.name = reader.readString();
        layer.subMaterialKey = reader.readU32();
        reader.skip(kWordSize);  // +0x18
        bool complete = false;  // class data read to its end, so the next layer can be read
        bool decoded = true;  // the layer's fields are usable

        if (layer.className == "BasicRabbids") {
            readBasicRabbids(reader, layer);
            complete = true;
        } else if (layer.className == "SplashRabbids") {
            complete = decoded = readSplashRabbids(reader, layer);
        } else if (layer.className == "CrackDirt") {
            complete = readCrackDirt(reader, layer);
        } else if (layer.className == "SkyMat") {
            readSkyMat(reader, layer);
            complete = true;
        } else if (layer.className == "SmogRabbids") {
            readSmogRabbids(reader, layer);
            complete = true;
        } else if (layer.className == "Refraction") {
            complete = decoded = readRefraction(reader, layer);
        } else if (layer.className == "Projector") {
            complete = decoded = readProjector(reader, layer);
        } else if (layer.className == "VertexLitTransparency") {
            complete = decoded = readVertexTransparency(reader, layer);
        } else if (layer.className == "BasicOpaque") {
            complete = decoded = readBasicOpaque(reader, layer);
        } else if (layer.className == "SelfIllum") {
            complete = decoded = readSelfIllum(reader, layer);
        } else if (layer.className == "GPUSprite") {
            complete = decoded = readGpuSprite(reader, layer);
        } else if (layer.className == "LDRBloom") {
            complete = decoded = readLdrBloom(reader, layer);
        } else if (layer.className == "PostProcessMask") {
            complete = decoded = readPostProcessMask(reader, layer);
        } else if (layer.className == "SimpleSprite") {
            complete = decoded = readSimpleSprite(reader, layer);
        } else if (layer.className == "CastShadowOnly") {
            complete = decoded = readCastShadowOnly(reader, layer);
        } else if (layer.className == "PixelLitTransparency") {
            complete = decoded = readPixelLit(reader, layer);
        } else {
            decoded = false;  // unknown class data length: can't reach the next layer
        }

        layer.classDecoded = decoded;
        material.layers.push_back(std::move(layer));
        if (!complete) break;

        if (i + 1 == layerCount) material.allLayersRead = true;
    }

    if (layerCount == 0) material.allLayersRead = true;
    material.trailingBytes = reader.remaining();
    return material;
}

// K3D_material_PostProcessMask's draw setup 0x4F3C20, down to the constants and the colour-write bits: x from
// +0x178 and y from +0x174 (1 -> 1.0, 2 -> 0.0, each marking its channel written), z and w from +0x17C: 1 with the
// layer enabled (+0x180) and active writes B = 1.0; 2 writes B = 0.0; 3 writes A = 1.0 and no colour (B's constant 0
// unused); 4 draws x = y = 0.5, z = w = 0 with the layer's own blend state (+0x1C4) over B only; any other value
// leaves z and w at 0.5 and writes nothing for them.
MaterialLayer::MaskDraw MaterialLayer::maskDraw(const PostProcessMask& mask, bool active) {
    MaskDraw draw;
    if (mask.mode178 == kChannelOne) {
        draw.params[0] = 1.0f;
        draw.writeBits |= kWriteRed;
    } else if (mask.mode178 == kChannelZero) {
        draw.params[0] = 0.0f;
        draw.writeBits |= kWriteRed;
    }

    if (mask.mode174 == kChannelOne) {
        draw.params[1] = 1.0f;
        draw.writeBits |= kWriteGreen;
    } else if (mask.mode174 == kChannelZero) {
        draw.params[1] = 0.0f;
        draw.writeBits |= kWriteGreen;
    }

    if (mask.mode17C == kBlueOne && mask.enabled != 0 && active) {
        draw.params[2] = 1.0f;
        draw.writeBits |= kWriteBlue;
    } else if (mask.mode17C == kBlueZero || mask.mode17C == kAlphaOne || mask.mode17C == kDestColorBlend) {
        if (mask.mode17C == kBlueZero) {
            draw.writeBits |= kWriteBlue;
        } else if (mask.mode17C == kAlphaOne) {
            draw.params[3] = 1.0f;
            draw.writeBits |= kWriteAlpha;
        } else {
            draw.params[0] = draw.params[1] = 0.5f;
            draw.params[3] = 0.0f;
            draw.writeBits = kWriteBlue;
            draw.destColorBlend = true;
        }

        draw.params[2] = 0.0f;
    }

    return draw;
}

// 0x4F42C0: the bits of the view's mask state (view80+8) as one layer leaves them.
u32 MaterialLayer::maskViewBits(const PostProcessMask& mask, u32 bits, bool active) {
    if (mask.mode178 == kChannelOne) {
        bits = (bits & ~kViewRedZero) | kViewRedOne;
    } else if (mask.mode178 == kChannelZero) {
        bits = (bits & ~kViewRedOne) | kViewRedZero;
    }

    if (mask.mode174 == kChannelOne) {
        bits = (bits & ~kViewGreenZero) | kViewGreenOne;
    } else if (mask.mode174 == kChannelZero) {
        bits = (bits & ~kViewGreenOne) | kViewGreenZero;
    }

    if (!active) return bits;

    switch (mask.mode17C) {
        case kBlueOne:
        case kAlphaOne:
            return (bits & ~kViewBlueZero) | kViewBlueOne;
        case kBlueZero:
            return (bits & ~(kViewBlueOne | kViewBlueHalf)) | kViewBlueZero;
        case kDestColorBlend:
            return (bits & ~kViewBlueZero) | kViewBlueHalf;
        default:
            return bits;
    }
}

}  // namespace LyN::K3D
