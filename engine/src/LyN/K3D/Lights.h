#pragma once

#include <array>
#include <optional>
#include <vector>

#include "Gear/Math/Math.h"
#include "Resource/ResourceContainer.h"

// Lights (.lig, tag LIG): the light file and its types. Loader: the light component's load callback
// (0x7E7530) reads the modifier header, then zd_LIG_Load (0x507600) the light itself; field names are
// the engine's serializer labels.
//   ModifierHeader   the 18 bytes every modifier resource starts with
//   LightType        the type byte at LIG+0x90 (omni, spot, sun, environment, probe cloud...)
//   LightFlags       the bits of the light's flags word (LIG+0xA4)
//   ProbeCloud       the spherical harmonics probes of a type 12 light, sampled by position
//   EnvData          the cubemap light data (types 6-8)
//   Light            one parsed light with its type data
// The light modifier that drives a light on an object is LightModifier.h, a file of its own: it
// includes this one and Scene.h, so merged with this file it would be an include cycle.
// Was: light.h / light.cpp.
// Format notes: docs/formats/lighting.md.
namespace LyN::K3D {

// The header every modifier resource starts with (read by 0x6ECC80).
struct ModifierHeader {
    u16 mdfVersion = 0;  // mu16_MDF_Version
    u32 flags = 0;       // mu32_Flags
    u16 type = 0;        // u16Type
    u16 id = 0;          // mu16_ID
};

// Bit 2 of the header's mu32_Flags: the modifier is rendered from the start (it becomes the modifier's
// render flag, +0xC bit 8, at the object's init 0x63EBC0).
constexpr u32 kModifierFlagRendered = 4;

// The type byte at LIG+0x90. The deferred renderer (0x4AEF60) draws 0, 4, 5 and 9;
// 6-8 are environment (cubemap) lights. 12-14 are never drawn: the probe cloud feeds
// spherical harmonics, and area lights only exist for baking.
enum class LightType : u8 {
    Omni = 0,
    Direct = 3,
    Spot = 4,
    BoxDir = 5,
    BoxEnv = 6,
    SphericEnv = 7,
    InfiniteEnv = 8,
    Sun = 9,
    PointCloud = 12,
    Area = 14,
};

// Bits of the light flags (LIG+0xA4, mt_Params.u32_Flags).
namespace LightFlags {
constexpr u32 kEnabled = 0x1;
constexpr u32 kBakeOnly = 0x4;                // lightmap/probe baking only, never live
constexpr u32 kScaleByWorldFactor = 0x8;      // intensity *= world light factor
constexpr u32 kShadowDistAttenuation = 0x10;  // SHADOW_USE_DIST_ATTENUATION
constexpr u32 kLegacyNoNormalAtt = 0x20;  // below light version 0x22: normalAttFactor 0 (no N.L); cleared on load
constexpr u32 kKeepsInitial = 0x10000;  // keeps a record of its values, restored by the modifier's init
constexpr u32 kCastShadows = 0x40;
constexpr u32 kLightShaft = 0x200;  // with kCastShadows: volumetric shaft
constexpr u32 kVsm = 0x400000;  // m_vsmEpsilon / m_vsmLightBleedingScale follow
constexpr u32 kShadowRelated = 0x800000;  // shadow related (forced on below light version 0x1F)
constexpr u32 kNoSpecular = 0x80000;  // clears USE_SPECULAR
constexpr u32 kNoDiffuse = 0x1000000;  // clears USE_DIFFUSE
constexpr u32 kNoAmbientOcclusion = 0x2000000;  // clears USE_AMBIANT_OCCLUSION
constexpr u32 kNoSelfIllum = 0x4000000;  // clears USE_SELFILLUM
constexpr u32 kDynamicOnly = 0x8000000;  // stencil skips lightmapped pixels (EXCLUDE_LIGHTMAPPED_OBJECTS)
constexpr u32 kSunFullSizeMask = 0x20000;  // a sun: no quarter-size pass for its shadow mask (0x4B5550) [I: the name]
}  // namespace LightFlags

// The render mask bit (mu32_EditableRenderMask, +0xC0) that puts a light in the view's deferred list
// (drawn by 0x4AEF60); the loader ORs it in below light version 0x1D (docs/formats/lighting.md).
constexpr u32 kRenderMaskDeferred = 0x4000;

// Sizes of the light's tables.
constexpr u8 kSunCascadeLimit = 4;  // pt_Sun: at most 4 cascades, and 4 of them redrawn every frame
constexpr u8 kSunFarShadowFull = 0xFF;  // pt_Sun +2: the shadow past the last cascade x 255, 0xFF = full
constexpr int kShaftParamCount = 3;  // f_ShaftScaleModulator, f_ShaftSpeedModulator, f_ShaftIntensity
constexpr int kType10ParamCount = 7;  // type 10 carries 7 floats, not named yet
constexpr int kShCoefficientCount = 16;  // four float4 per probe: c0, c1..c3 (PS_SHData)

// The colour word's bytes (LIG+0xA8: R, G, B, A) and the divisor that makes a channel 0..1.
constexpr u32 kColorChannelMask = 0xFF;
constexpr f32 kColorChannelMax = 255.0f;

// Spherical harmonics probe cloud (type 12): probes, a tetrahedral mesh over them and a
// 2D grid (XY) listing the tetrahedra that overlap each cell.
struct ShProbe {
    Gear::Vec3 position;  // probe.m_pos
    u32 flags = 0;
    f32 sh[kShCoefficientCount];  // four float4: c0 (constant), c1..c3 (x, y, z), as PS_SHData
};

struct ProbeCloud {
    std::vector<ShProbe> probes;
    std::vector<f32> tetraDets;  // m_shTetraDets
    std::vector<std::array<u16, 4>> tetras;  // probe indices
    std::vector<u16> cellTetras;  // concatenated per-cell tetra lists
    u16 gridX = 0;
    u16 gridY = 0;
    Gear::Vec2 gridMin;
    Gear::Vec2 gridMax;
    std::vector<u16> cellCounts;  // gridX * gridY, row-major in Y
    std::vector<u32> cellFirst;  // derived: start of each cell in cellTetras

    // 0x4CF790 / 0x4CF8D0: the first tetrahedron containing the point, or no SH.
    bool sample(Gear::Vec3 position, f32 out[kShCoefficientCount]) const;
};

// The environment lights' data (types 6-8, read by 0x507160 into the type data; offsets are
// the type data's). Without a cubemap the renderer captures one at run time (0x4B13C0: the
// capture position, culling distance and background, then the filter and copy parameters).
struct EnvData {
    u32 cubemap = 0;  // +0x28: the .tex (0: captured at run time)
    f32 twist = 0;  // +0x00: the diffuse normal's bend towards the light (f4_LightInfo.z)
    f32 filter = 0;  // +0x04: blur of the captured levels, x 0.02 x 2^level (tech_EnvFilter)
    f32 contrast = 0;  // +0x08: f4_ContSat.x = 1 + contrast
    f32 contrastPivot = 0;  // +0x0C: f4_ContSat.y = -pivot x contrast
    f32 saturation = 0;  // +0x10: f4_ContSat.z = 1 + saturation
    Gear::Vec3 offset;  // +0x14: t_OffsetRendering, the capture position's offset
    f32 cullDistance = 0;  // +0x20: the capture's object distance (view +0x358)
    u32 background = 0;  // +0x24: the capture's background colour (view +0x290), bytes R, G, B, A
};

struct Light {
    ModifierHeader header;
    u32 version = 0;  // low 20 bits of the 0x56xxxxxx marker (35 in shipped data)
    LightType type = LightType::Omni;
    u8 b91 = 0;  // LIG+0x91
    u8 lightMask = 0;  // LIG+0xAC (u16_LightMask in JD4)
    u8 bAD = 0;  // LIG+0xAD
    u8 b92 = 0;  // LIG+0x92
    u8 b94 = 0;  // LIG+0x94
    u32 flags = 0;  // LIG+0xA4, see LightFlags
    u32 color = 0;  // LIG+0xA8, bytes R, G, B, A
    f32 multiplier = 0;  // LIG+0xB0 (f32_MulFactor); negative = subtractive light
    f32 normalAttFactor = 1;  // mt_Params.m_normalAttFactor: <=0 no N.L, (0,1) lerp, >=1 N.L
    f32 shadowLodDist = 0;  // mf_ShadowLodDist
    u32 editableRenderMask = 0;  // mu32_EditableRenderMask
    u32 viewportVisibility = 0;  // m_viewportVisibilityInitValue
    f32 vsmEpsilon = 0;
    f32 vsmLightBleedingScale = 0;
    u32 textures[2] = {};  // two optional .tex refs (projection)
    f32 shadowParams[2] = {};  // LIG+0x9C (spot shadow blur), +0xA0 (shadow distance attenuation power)

    // Type data (LIG+0xB8 -> pt_Omni / pt_Spot / ...).
    f32 nearRadius = 0;  // t_Near.f32_Radius
    f32 farRadius = 0;  // t_Far.f32_Radius
    f32 littleAlpha = 0;  // spot inner half-angle, radians
    f32 bigAlpha = 0;  // spot outer half-angle, radians
    f32 shaft[kShaftParamCount] = {};  // f_ShaftScaleModulator, f_ShaftSpeedModulator, f_ShaftIntensity
    Gear::Vec3 boxNear;  // pt_BoxDir->t_Near (also env box lights)
    Gear::Vec3 boxFar;  // pt_BoxDir->t_Far (also env box lights)
    EnvData env;  // types 6-8
    f32 sunMaxShadowDist = 0;  // pt_Sun +0x4
    f32 sunCascadeFactor = 0;  // pt_Sun +0x8
    f32 sunThresholdFarCulling = 0;  // pt_Sun +0xC

    // The rest of pt_Sun (0x507600): +0 the cascades (at most 4), +1 how many of them are redrawn
    // every frame (0x49DA40), +2 the shadow past the last cascade x 255, +3 (1: no cascades); the
    // volume (+0x10, +0x1C) whose half-diagonal sets the cascades' depth range; per cascade the
    // bias base, slope and distance factors (+0x28, +0x38, +0x48) and the split factors (+0x58)
    u8 sunCascades = kSunCascadeLimit;
    u8 sunEveryFrame = kSunCascadeLimit;
    u8 sunFarShadow = kSunFarShadowFull;
    u8 sunMode = 0;
    Gear::Vec3 sunVolumeMin{-10, -10, -10};
    Gear::Vec3 sunVolumeMax{10, 10, 10};
    f32 sunBiasBase[kSunCascadeLimit] = {1, 1, 1, 1};
    f32 sunBiasSlope[kSunCascadeLimit] = {1, 1, 1, 1};
    f32 sunBiasDist[kSunCascadeLimit] = {1, 1, 1, 1};
    f32 sunCascadeSplit[kSunCascadeLimit] = {1, 1, 1, 1};
    f32 type10Params[kType10ParamCount] = {};  // type 10: not named yet

    // Trailing block (0x514C20): influence volume and, for point clouds, the probes.
    u32 influenceVersion = 0;
    Gear::Vec3 boxHalfSize;  // m_boxHalfSize
    std::optional<ProbeCloud> probeCloud;

    // +0x39 of the point cloud's influence (version 10 on): the precomputed-light group of what it
    // lights, which a hit gives the render instance's SH block (0x4D0570: its +0x40), whose factor
    // scales the SH (0x529FF0, 0x5AF630)
    u8 shGroup = 0;

    // The light component's activation test (0x759340 with 0x507140): enabled, and not a
    // baking-only light, except that the probe cloud is always live.
    bool live() const {
        if (!(flags & LightFlags::kEnabled)) return false;
        return type == LightType::PointCloud || (!(flags & LightFlags::kBakeOnly) && b91 != 1);
    }

    Gear::Vec3 rgb() const {
        // bytes R (bits 0-7), G (8-15), B (16-23)
        return {f32(color & kColorChannelMask) / kColorChannelMax,
                f32((color >> 8) & kColorChannelMask) / kColorChannelMax,
                f32((color >> 16) & kColorChannelMask) / kColorChannelMax};
    }
};

ModifierHeader readModifierHeader(LyN::Resource::Reader& reader);  // throws core::LoadError
Light parseLight(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::K3D
