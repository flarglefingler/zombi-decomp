#pragma once

// The post effects' types, used by PostEffects.mm: the lens flares' three constant blocks (the elements drawn, the
// occlusion query and the visibility update: each must match its struct in the shader file named above it), a lens
// flare placed in the scene with its textures, and the refraction effect's constant block (it must match
// shaders/postprocess/refraction_3DPass.hlsl).

#include "Render/MetalForPlainCpp.h"

#include <memory>
#include <vector>

#include "Gear/Types.h"
#include "Gear/Math/Math.h"
#include "K3D/LensFlare.h"

namespace Host::Render {
namespace detail {

// The corners of a lens flare's helper cube, which its occlusion query draws (FlareQuery::box, GpuLensFlare::cube)
constexpr u32 kFlareCubeCorners = 8;

// shaders/lighting/lensFlare.hlsli FlareElement
struct FlareElementUniforms {
    f32 centerHalf[4];
    f32 rotation[4];
    f32 color[4];
    f32 dirt[4];
    u32 flare;  // index into the visibility buffer
    u32 pad[3];  // pads the block to a multiple of 16 bytes
};

// shaders/lighting/lensFlare.hlsl FlareQuery: one flare's occlusion cube (tech_LensFlare_OcclQuery).
struct FlareQueryUniforms {
    f32 box[kFlareCubeCorners][4];  // the helper cube's corners, world space
    u32 flare;
    u32 pad[3];  // pads the block to a multiple of 16 bytes
};

// shaders/zd/lighting/lensFlare.hlsl FlareVisibilityIn: one flare's visibility update (0xC13C60).
struct FlareVisibilityUniforms {
    f32 fade;       // distance fades (flare flags 2 and 4)
    f32 smoothing;  // +0x3C
    f32 intensity;  // +0x4C
    u32 first;      // flag 0x40: take the new value at once
    u32 flare;
    u32 pad[3];  // pads the block to a multiple of 16 bytes
};

// A lens flare placed in the scene, with its element textures.
struct GpuLensFlare {
    std::shared_ptr<const LyN::K3D::LensFlare> flare;
    u32 objectKey = 0;
    u32 lnsKey = 0;

    // Its render instance registered with the visibility manager (0x63F550): an unregistered flare
    // isn't collected, so it's neither queried, eased nor drawn. The scene's at load, then its
    // object's lens flare modifier's (setObjectPlacements)
    bool registered = true;
    f32 intensity = 1;  // +0x4C: the file's, then MDF_Setf 1's (0xC14C90)
    Gear::Vec3 position;

    // The occlusion query's mesh (0xC13AC0): the view's helper cube (view +0x2F48, built by 0x4CE130
    // with side 2: corners at -1 and 1) under the render instance's matrix. World space.
    f32 cube[kFlareCubeCorners][4];

    // The render instance's bounding volume (+0x60, 0x4D0760: the .lns box, -1..1 before version 5)
    // under its matrix: what the view's collection tests (0x47D820 -> the box volume's vt+0x24, 0xB70D30),
    // as the oriented box (the matrix) and its world box around it
    Gear::Mat4 world = Gear::Mat4::identity();
    Gear::Vec3 boundsMin;
    Gear::Vec3 boundsMax;

    // Flag 0x40 (every shipped .lns has it): the first frame it is drawn takes the visibility at
    // once, and clears the flag (0xC13C60)
    bool first = false;
    std::vector<id<MTLTexture>> sprites;
    std::vector<id<MTLTexture>> dirts;
};

// lens_dirt2_D peaks at 20/255; the restore stretches it to the full range (deviations.md #3).
constexpr f32 kLensDirtByteMax = 255.0f;
constexpr f32 kLensDirtPeakByte = 20.0f;
constexpr f32 kLensDirtRestore = kLensDirtByteMax / kLensDirtPeakByte;

// shaders/postprocess/refraction_3DPass.hlsl RefractionUniforms
struct RefractionUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 uvMat[4][4];
    f32 atlas[4];
    f32 bumpParams[4];
    u32 features[4];
};

}  // namespace detail
}  // namespace Host::Render
