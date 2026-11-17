#include "K3D/Lights.h"

#include <algorithm>
#include <cmath>

namespace LyN::K3D {

namespace {

// The modifier header's first word (0x6ECC80).
constexpr u32 kModifierMagic = 0xC0DEC0DE;
constexpr u16 kModifierVersionWithPadding = 3;  // [I] mdfVersion 3 carries 2 more bytes after the version
constexpr size_t kModifierVersionPaddingBytes = 2;

// The light's version marker: a versioned file starts its light with 0x56 in the top byte and the
// version in the low 20 bits, then the type byte; an unversioned file stores the type in the low byte.
constexpr u32 kVersionMarkerTag = 0x56;
constexpr u32 kVersionMask = 0xFFFFF;
constexpr u32 kMarkerTagShift = 24;

// The light type ids as u8 for the loader's switch (0x507600); type 1 and type 10 have no LightType enumerator.
constexpr u8 kTypeOmniAlias = 1;  // type 1 loads as an omni
constexpr u8 kTypeOmni = u8(LightType::Omni);
constexpr u8 kTypeDirect = u8(LightType::Direct);
constexpr u8 kTypeSpot = u8(LightType::Spot);
constexpr u8 kTypeBoxDir = u8(LightType::BoxDir);
constexpr u8 kTypeBoxEnv = u8(LightType::BoxEnv);
constexpr u8 kTypeSphericEnv = u8(LightType::SphericEnv);
constexpr u8 kTypeInfiniteEnv = u8(LightType::InfiniteEnv);
constexpr u8 kTypeSun = u8(LightType::Sun);
constexpr u8 kTypeUnnamed10 = 10;  // 7 floats, not drawn

// Light file versions at which a field appeared or changed (0x507600; every shipped file is 0x23).
// The comparison (above, from, below) stays the one the loader makes.
constexpr u32 kVersionOldestSupported = 0x10;
constexpr u32 kVersionInfiniteEnv = 0x11;            // below it a type 8 loads as an omni
constexpr u32 kVersionLightMaskPadding = 0x12;       // below it 2 bytes follow the mask
constexpr u32 kVersionShadowRelatedFlag = 0x1F;      // below it flag 0x800000 is forced on
constexpr u32 kVersionNormalAttFactor = 0x22;        // from it normalAttFactor is stored; below, flag 0x20 is 0
constexpr u32 kVersionShadowLodDist = 0x1D;          // above it mf_ShadowLodDist is stored
constexpr u32 kVersionRenderMask = 0xB;              // from it mu32_EditableRenderMask is stored
constexpr u32 kVersionRenderMaskDeferred = 0x1D;     // below it the render mask gets kRenderMaskDeferred
constexpr u32 kVersionViewportVisibility = 0x1F;     // above it m_viewportVisibilityInitValue is stored
constexpr u32 kVersionTextures = 8;                  // above it the two .tex refs are stored
constexpr u32 kVersionSpotShaft = 9;                 // from it a spot stores its shaft modulators
constexpr u32 kVersionBoxDirShaft = 10;              // from it a box direction light stores its shaft modulators
constexpr u32 kVersionShadowParams = 0x20;           // above it a shadow caster stores the 2 shadow parameters
constexpr u32 kVersionInfluence = 0x1A;              // above it the influence block follows
constexpr u32 kVersionInfluenceVersion = 0x1B;       // above it the influence block's own version is stored
constexpr u32 kVersionEnvNoAmbientOcclusion = 0x15;  // below it the AO flag is set (cleared for environment lights)
constexpr u32 kVersionNoSelfIllum = 0x17;            // below it USE_SELFILLUM is cleared

// The environment data (0x507160).
constexpr u32 kVersionEnvCubemap = 0x19;  // above it the cubemap ref is stored
constexpr u32 kVersionEnvFilter = 5;      // above it filter, contrast, pivot and saturation are stored

// The sun (0x507600 case 9).
constexpr u32 kVersionSunFarShadow = 4;               // from it +2 and +0 (the cascades) are stored
constexpr u32 kVersionSunBiasTables = 0x18;  // below it the far shadow is full; from it the bias tables follow
constexpr u32 kVersionSunEveryFrame = 0x13;  // from it +1 is stored
constexpr u32 kVersionSunMode = 0x18;  // above it +3 is stored
constexpr u32 kVersionSunVolume = 5;  // from it the volume is stored
constexpr u32 kVersionSunThresholdSkipped = 0xC;  // from it a float is read (and dropped below 0xD)
constexpr u32 kVersionSunThreshold = 0xD;  // from it f_ThresholdFarCulling is stored
constexpr u32 kVersionSunOldLayout = 0xF;  // from 0xF to 0x17 the layout is not supported (none shipped)
constexpr f32 kSunDefaultThresholdFarCulling = 7.0f;  // f_ThresholdFarCulling below version 0xD

// The influence block (0x514C20), by its own version.
constexpr u32 kInfluenceVersionFlags = 2;  // above it a flags word starts the block
constexpr int kInfluenceWordsBeforeEntries = 5;  // 5 words
constexpr u32 kInfluenceVersionExtraWord = 7;  // above it one more word
constexpr size_t kInfluenceEntryBytes = 16;  // {u32, 12 bytes} entries
constexpr u32 kInfluenceVersionShGroup = 9;  // above it a point cloud stores its SH group (+0x39)
constexpr u32 kInfluenceVersionProbeCloud = 3;  // above it a point cloud stores its probes
constexpr u32 kProbeCloudMinVersion = 9;  // only the tetrahedral format is read (it is the one shipped)

// ProbeCloud::sample
constexpr f32 kMinTetrahedronDeterminant = 1e-12f;  // a flatter tetrahedron has no barycentric coordinates

Gear::Vec3 readVec3(LyN::Resource::Reader& reader) {
    Gear::Vec3 vec;
    vec.x = reader.readF32();
    vec.y = reader.readF32();
    vec.z = reader.readF32();

    return vec;
}

// pt_Direct / pt_Omni: t_Near.f32_Radius, t_Far.f32_Radius
void readRadii(LyN::Resource::Reader& reader, Light& light) {
    light.nearRadius = reader.readF32();
    light.farRadius = reader.readF32();
}

// Environment light data shared by types 6-8 (0x507160), in file order.
void readEnv(LyN::Resource::Reader& reader, Light& light) {
    EnvData& env = light.env;
    if (light.version > kVersionEnvCubemap) env.cubemap = reader.readU32();  // +0x28
    env.twist = reader.readF32();  // +0x00
    env.offset = readVec3(reader);  // +0x14 t_OffsetRendering
    env.cullDistance = reader.readF32();  // +0x20
    env.background = reader.readU32();  // +0x24
    if (light.version > kVersionEnvFilter) {
        env.filter = reader.readF32();  // +0x04
        env.contrast = reader.readF32();  // +0x08
        env.contrastPivot = reader.readF32();  // +0x0C
        env.saturation = reader.readF32();  // +0x10
    }
}

// SH probes (the point cloud branch of 0x514C20). Only the tetrahedral format
// (influence version >= 9) is implemented; it's the only one shipped.
ProbeCloud readProbeCloud(LyN::Resource::Reader& reader, u32 version) {
    if (version < kProbeCloudMinVersion) {
        throw Gear::LoadError(Gear::format("probe cloud version %u not supported", version));
    }

    ProbeCloud cloud;
    u32 count = reader.readU32();
    cloud.probes.resize(count);
    for (ShProbe& probe : cloud.probes) {
        probe.position = readVec3(reader);  // probe.m_pos
        probe.flags = reader.readU32();
        for (f32& coefficient : probe.sh) coefficient = reader.readF32();
    }

    u32 tetraCount = reader.readU32();
    cloud.tetraDets.resize(tetraCount);
    for (f32& det : cloud.tetraDets) det = reader.readF32();  // m_shTetraDets
    cloud.tetras.resize(tetraCount);
    for (auto& tetra : cloud.tetras) {
        for (u16& probeIndex : tetra) {
            probeIndex = reader.readU16();
            if (probeIndex >= count) throw Gear::LoadError("probe cloud tetrahedron references a missing probe");
        }
    }

    u32 listCount = reader.readU32();
    cloud.cellTetras.resize(listCount);
    for (u16& tetra : cloud.cellTetras) tetra = reader.readU16();
    cloud.gridX = reader.readU16();
    cloud.gridY = reader.readU16();
    cloud.gridMin = {reader.readF32(), reader.readF32()};
    cloud.gridMax = {reader.readF32(), reader.readF32()};
    cloud.cellCounts.resize(size_t(cloud.gridX) * cloud.gridY);
    u32 first = 0;
    for (u16& cellCount : cloud.cellCounts) {
        cellCount = reader.readU16();
        cloud.cellFirst.push_back(first);
        first += cellCount;
    }

    if (first > listCount) throw Gear::LoadError("probe cloud grid overruns its tetrahedron list");

    return cloud;
}

// Influence volume and probes (0x514C20).
void readInfluence(LyN::Resource::Reader& reader, Light& light) {
    u32 influenceVersion = light.influenceVersion;
    if (influenceVersion > kInfluenceVersionFlags) reader.readU32();  // flags (bit 0 cleared on load)
    for (int i = 0; i < kInfluenceWordsBeforeEntries; i++) reader.readU32();
    if (influenceVersion > kInfluenceVersionExtraWord) reader.readU32();
    u32 entryCount = reader.readU32();
    reader.skip(size_t(entryCount) * kInfluenceEntryBytes);  // {u32, 12 bytes} entries
    if (influenceVersion == 0) return;
    reader.readU32();
    light.boxHalfSize = readVec3(reader);  // m_boxHalfSize
    if (light.type == LightType::PointCloud) {
        if (influenceVersion > kInfluenceVersionShGroup) light.shGroup = reader.readU8();  // +0x39
        if (influenceVersion > kInfluenceVersionProbeCloud) light.probeCloud = readProbeCloud(reader, influenceVersion);
    }

    reader.readU32();
    reader.readU32();
    reader.readU32();  // optional .tex
}

// The version marker and the type byte (0x507600); returns the type as the renderer sees it (a type 1 is an omni, and
// below version 0x11 so is a type 8).
u8 readVersionAndType(LyN::Resource::Reader& reader, Light& light) {
    u32 marker = reader.readU32();
    u8 type;
    if ((marker >> kMarkerTagShift) == kVersionMarkerTag) {
        light.version = marker & kVersionMask;
        type = reader.readU8();
    } else {
        type = u8(marker);
    }

    if (type == kTypeOmniAlias) type = kTypeOmni;
    if (light.version < kVersionInfiniteEnv && type == kTypeInfiniteEnv) type = kTypeOmni;
    light.type = LightType(type);
    if (light.version < kVersionOldestSupported) {
        throw Gear::LoadError(Gear::format("light version %u not supported", light.version));
    }

    return type;
}

// The fields every type shares: flags, colour, multiplier, masks, shadow settings and the two textures (0x507600).
void readCommonFields(LyN::Resource::Reader& reader, Light& light) {
    light.b91 = reader.readU8();
    light.lightMask = reader.readU8();
    if (light.version < kVersionLightMaskPadding) reader.skip(2);
    light.flags = reader.readU32();
    light.color = reader.readU32();
    light.multiplier = reader.readF32();
    if (light.version < kVersionShadowRelatedFlag) light.flags |= LightFlags::kShadowRelated;

    light.bAD = reader.readU8();
    light.b92 = reader.readU8();
    light.b94 = reader.readU8();
    if (light.version < kVersionNormalAttFactor) {
        if (light.flags & LightFlags::kLegacyNoNormalAtt) {
            light.flags &= ~LightFlags::kLegacyNoNormalAtt;
            light.normalAttFactor = 0;
        }
    } else {
        light.normalAttFactor = reader.readF32();  // mt_Params.m_normalAttFactor
    }

    if (light.version > kVersionShadowLodDist) light.shadowLodDist = reader.readF32();  // mf_ShadowLodDist
    if (light.version >= kVersionRenderMask) {
        light.editableRenderMask = reader.readU32();  // mu32_EditableRenderMask
        if (light.version < kVersionRenderMaskDeferred) light.editableRenderMask |= kRenderMaskDeferred;
    }

    if (light.version > kVersionViewportVisibility) {
        light.viewportVisibility = reader.readU32();  // m_viewportVisibilityInitValue
    }

    if (light.flags & LightFlags::kVsm) {
        light.vsmEpsilon = reader.readF32();  // m_vsmEpsilon
        light.vsmLightBleedingScale = reader.readF32();  // m_vsmLightBleedingScale
    }

    if (light.version > kVersionTextures) {
        light.textures[0] = reader.readU32();
        light.textures[1] = reader.readU32();
    }
}

// pt_Sun (0x507600 case 9; shipped lights are version 35; the older layouts' defaults as there)
void readSunData(LyN::Resource::Reader& reader, Light& light) {
    light.sunMaxShadowDist = reader.readF32();  // f_MaxShadowDist (+4)
    light.sunCascadeFactor = reader.readF32();  // f_CascadeFactor (+8)
    if (light.version >= kVersionSunFarShadow) {
        light.sunFarShadow = reader.readU8();  // +2
        light.sunCascades = std::min<u8>(reader.readU8(), kSunCascadeLimit);  // +0
        if (light.version < kVersionSunBiasTables) light.sunFarShadow = kSunFarShadowFull;
    }

    if (light.version >= kVersionSunEveryFrame) {
        light.sunEveryFrame = std::min<u8>(reader.readU8(), kSunCascadeLimit);  // +1
    }

    if (light.version > kVersionSunMode) light.sunMode = reader.readU8();  // +3
    if (light.version >= kVersionSunVolume) {
        light.sunVolumeMin = readVec3(reader);  // t_SunVolumMin (+0x10)
        light.sunVolumeMax = readVec3(reader);  // t_SunVolumMax (+0x1C)
    }

    light.sunThresholdFarCulling = kSunDefaultThresholdFarCulling;
    if (light.version >= kVersionSunThreshold)
        light.sunThresholdFarCulling = reader.readF32();  // f_ThresholdFarCulling (+0xC)
    else if (light.version >= kVersionSunThresholdSkipped)
        reader.readF32();  // read, then 7 below version 0xD
    if (light.version >= kVersionSunBiasTables) {
        for (f32& bias : light.sunBiasBase) bias = reader.readF32();  // f_ShwBiasBaseVP (+0x28)
        for (f32& bias : light.sunBiasSlope) bias = reader.readF32();  // f_ShwBiasSlopeVP (+0x38)
        for (f32& bias : light.sunBiasDist) bias = reader.readF32();  // f_ShwBiasDistVP (+0x48)
        for (f32& split : light.sunCascadeSplit) split = reader.readF32();  // f_CascadeVP (+0x58)
    } else if (light.version >= kVersionSunOldLayout) {
        throw Gear::LoadError("old sun light layout not supported");
    }
}

// The type data, by type (0x507600's switch).
void readTypeData(LyN::Resource::Reader& reader, Light& light, u8 type) {
    switch (type) {
        case kTypeOmni:  // pt_Omni
        case kTypeDirect:  // pt_Direct
            readRadii(reader, light);
            break;
        case kTypeSpot:  // pt_Spot
            readRadii(reader, light);
            light.littleAlpha = reader.readF32();  // f_LittleAlpha
            light.bigAlpha = reader.readF32();  // f_BigAlpha
            if (light.version >= kVersionSpotShaft) {
                for (f32& shaftParam : light.shaft) shaftParam = reader.readF32();
            } else {
                light.shaft[0] = light.shaft[1] = light.shaft[2] = 1;
            }

            break;
        case kTypeBoxDir:  // pt_BoxDir
            light.boxNear = readVec3(reader);
            light.boxFar = readVec3(reader);
            if (light.version >= kVersionBoxDirShaft) {
                for (f32& shaftParam : light.shaft) shaftParam = reader.readF32();
            } else {
                light.shaft[0] = light.shaft[1] = light.shaft[2] = 1;
            }

            break;
        case kTypeBoxEnv:  // box environment: t_Near, t_Far
            light.boxNear = readVec3(reader);
            light.boxFar = readVec3(reader);
            readEnv(reader, light);
            break;
        case kTypeSphericEnv:  // spheric environment
            light.nearRadius = reader.readF32();
            light.farRadius = reader.readF32();
            readEnv(reader, light);
            break;
        case kTypeInfiniteEnv:  // infinite environment
            readEnv(reader, light);
            break;
        case kTypeSun:  // pt_Sun
            readSunData(reader, light);
            break;
        case kTypeUnnamed10:
            for (f32& param : light.type10Params) param = reader.readF32();
            break;
        default:
            break;  // 12-14: no type data
    }
}

// What follows the type data: the shadow parameters, the influence block and the flags the older versions force
// (0x507600).
void readTrailer(LyN::Resource::Reader& reader, Light& light, u8 type) {
    if (light.version > kVersionShadowParams && (light.flags & LightFlags::kCastShadows)) {
        light.shadowParams[0] = reader.readF32();
        light.shadowParams[1] = reader.readF32();
    }

    if (light.version > kVersionInfluence) {
        light.influenceVersion = light.version > kVersionInfluenceVersion ? reader.readU32() : 0;
        readInfluence(reader, light);
    }

    if (light.version < kVersionEnvNoAmbientOcclusion) {
        if (type >= kTypeBoxEnv && type <= kTypeInfiniteEnv)
            light.flags &= ~LightFlags::kNoAmbientOcclusion;
        else
            light.flags |= LightFlags::kNoAmbientOcclusion;
    }

    if (light.version < kVersionNoSelfIllum) light.flags &= ~LightFlags::kNoSelfIllum;
    if (reader.remaining() != 0) {
        throw Gear::LoadError(Gear::format("%zu bytes left after the light", reader.remaining()));
    }
}

}  // namespace

ModifierHeader readModifierHeader(LyN::Resource::Reader& reader) {
    if (reader.readU32() != kModifierMagic) throw Gear::LoadError("modifier without 0xC0DEC0DE header");
    ModifierHeader header;
    header.mdfVersion = reader.readU16();
    if (header.mdfVersion == kModifierVersionWithPadding) reader.skip(kModifierVersionPaddingBytes);
    header.flags = reader.readU32();
    header.type = reader.readU16();
    header.id = reader.readU16();
    reader.readU32();  // reference slot, resolved through the reference table

    return header;
}

Light parseLight(const LyN::Resource::Resource& resource) {
    resource.expectTag("LIG");
    LyN::Resource::Reader reader(resource.data());
    Light light;
    light.header = readModifierHeader(reader);

    const u8 type = readVersionAndType(reader, light);
    readCommonFields(reader, light);
    readTypeData(reader, light, type);
    readTrailer(reader, light, type);

    return light;
}

bool ProbeCloud::sample(Gear::Vec3 position, f32 out[kShCoefficientCount]) const {
    // 0x4CF790 rejects an out-of-range 64 x 64 XY cell index. Within the cell it tries
    // the cached tetrahedron, then the cell's list in order; 0x4CF8D0 accepts only a tetrahedron
    // containing the point. The caller retains SH coefficients but not a tetrahedron index,
    // so the cell's list alone suffices for sampling.
    if (probes.empty() || !gridX || !gridY || gridMax.x <= gridMin.x || gridMax.y <= gridMin.y) return false;
    const int cellX = int((position.x - gridMin.x) / (gridMax.x - gridMin.x) * gridX);
    const int cellY = int((position.y - gridMin.y) / (gridMax.y - gridMin.y) * gridY);
    if (cellX < 0 || cellY < 0 || cellX >= gridX || cellY >= gridY) return false;
    auto barycentric = [&](const std::array<u16, 4>& tetra, f32 weights[4]) {
        Gear::Vec3 a = probes[tetra[0]].position;
        Gear::Vec3 b = probes[tetra[1]].position;
        Gear::Vec3 c = probes[tetra[2]].position;
        Gear::Vec3 d = probes[tetra[3]].position;
        Gear::Vec3 ab = b - a;
        Gear::Vec3 ac = c - a;
        Gear::Vec3 ad = d - a;
        Gear::Vec3 ap = position - a;
        f32 det = Gear::dot(ab, Gear::cross(ac, ad));

        if (std::fabs(det) < kMinTetrahedronDeterminant) return false;
        weights[1] = Gear::dot(ap, Gear::cross(ac, ad)) / det;
        weights[2] = Gear::dot(ab, Gear::cross(ap, ad)) / det;
        weights[3] = Gear::dot(ab, Gear::cross(ac, ap)) / det;
        weights[0] = 1 - weights[1] - weights[2] - weights[3];

        return std::min({weights[0], weights[1], weights[2], weights[3]}) >= 0.0f;
    };

    const size_t cell = size_t(cellY) * gridX + cellX;
    for (u32 i = 0; i < cellCounts[cell]; i++) {
        const u16 tetraIndex = cellTetras[cellFirst[cell] + i];
        if (tetraIndex >= tetras.size()) continue;
        f32 weights[4];
        const auto& tetra = tetras[tetraIndex];
        if (!barycentric(tetra, weights)) continue;
        for (int j = 0; j < kShCoefficientCount; j++)
            out[j] = probes[tetra[0]].sh[j] * weights[0] + probes[tetra[1]].sh[j] * weights[1] +
                     probes[tetra[2]].sh[j] * weights[2] + probes[tetra[3]].sh[j] * weights[3];

        return true;
    }

    return false;
}

}  // namespace LyN::K3D
