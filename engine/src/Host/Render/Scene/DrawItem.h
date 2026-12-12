#pragma once

// The draw item every pass collects and sorts, and the helpers that read a draw's volume, matrix and stencil.
//
// A DrawItem is one part of one mesh with its material, its uniforms (DrawUniforms: what the G-buffer shaders read),
// its bounding sphere or box for the culling, the keys that say where it comes from (ZD_PICK, the .vii, the object),
// and the render instance's flags that the view collection tests (0x47D820). Visual items (VisualItems.mm) and the
// scene (Scene.cpp) fill them; the G-buffer, the forward pass, the shadow passes and the projectors read them.

#include "Render/MetalForPlainCpp.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "Gear/Types.h"
#include "Gear/Math/Math.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "K3D/Visual/Visual.h"
#include "K3D/VolumeTest.h"
#include "Particles/ParticleSystem.h"
#include "Render/Constants/GpuTypes.h"
#include "Render/Resources/Materials.h"

namespace Host::Render {
namespace detail {

// The defaults of a draw item's masks and its transparent list
constexpr u8 kDrawItemAllLightsMask = 0xFF;    // every light may reach it (DrawItem::lightMask)
constexpr u32 kDrawItemAllViewports = 0xFFFF;  // it shows in every viewport (DrawItem::viewports)
constexpr u8 kDrawItemDefaultZList = 3;        // DrawItem::zList

// A render instance without a volume has no view distance limit (DrawItem::viewDistance)
constexpr f32 kDrawItemNoViewDistance = 10000;

// The G-buffer's stencil reference of a draw (DrawItem::stencil, gbufferStencilOf): 0x01 for a plain draw
// (depth-stencil state 2), 0x81 for an instance draw mask with bit 0x1000000, which the texture projectors test
// (state 3)
constexpr u32 kDrawMaskProjectable = 0x1000000;
constexpr u8 kStencilReferencePlain = 0x01;
constexpr u8 kStencilReferenceProjectable = 0x81;

// One part of a mesh to draw, with everything the passes need to cull, sort, light and draw it
struct DrawItem {
    const GpuMesh* mesh;
    const LyN::K3D::MeshPart* part;
    const GpuMaterial* material;
    id<MTLTexture> lightmap;  // nil: SH or ambient only; an RNM set's RNM1 (stage 9)
    DrawUniforms uniforms;
    Gear::Vec3 center;  // for back-to-front sorting of blended draws
    f32 radius = 0;  // bounding sphere around the world box, for frustum culling
    u32 objectKey = 0;  // where it comes from (ZD_PICK)
    u32 mtaKey = 0;
    int layer = 0;
    u8 zList = kDrawItemDefaultZList;  // the .vii's u8_ZList: the transparent list sorts by it first
    u8 cull = 0;  // 0 none, 1 back faces, 2 back faces of a mirrored instance (0x5A8540)
    u8 mirrorAxes = 0;  // .vii bits 1, 2 and 4, reapplied when a scene item moves
    u8 lightMask = kDrawItemAllLightsMask;  // the .vii's light mask, for picking forward lights
    bool castsShadow = true;  // the .vii's draw mask 0x400000
    u8 spotShadow = 0;  // how it reaches the spot shadow maps: 0 not, 1 the mesh's depth batch, 2 its material

    // the geometry's bounding sphere (0xB66420: the farthest vertex from the box centre), which the forward pick
    // uses unscaled (0xB669F0); 0: use radius
    f32 bvRadius = 0;

    i32 lodGroup = -1;  // a level of a LOD set's instance (Renderer lodGroups), drawn when it's the one picked
    u8 lodLevel = 0;
    u32 sectors = 0;  // its object's sectors: index into Impl::sectorLists (0: sector 0)

    // The render instance (the exe's item) it belongs to: a view's list draws an item's draw records
    // together (0x480EF0) and sorts the item as one entry (0x4A9F40). The parts and layers of an
    // instance share an id; a mesh particle has none: it belongs to its emitter's mesh item (`system` and
    // `emitterIndex`, `meshItem` the mesh's index + 1), a child of the particle system's item that the lists
    // add after it and key on its own (Particles/ParticleSystem.h, meshItemCentre)
    u32 item = 0;
    const LyN::Particles::ParticleSystem* system = nullptr;
    u32 emitterIndex = 0;
    u32 meshItem = 0;

    // The draw record's mask bit 0x4000 (0x5A6200: the pass's depth-tested state, else the pass's
    // state 0, which compares ALWAYS and writes no depth): clear in one shipped .vii
    // (AsymetricExclusionZone, 0x014E0235)
    bool depthTest = true;

    // The stencil its G-buffer draw writes (the list's begin 0x4BCD00 -> 0x5AF770): depth-stencil
    // state 3, reference 0x81, for an instance draw mask with 0x1000000 (it takes the texture
    // projectors, which test bit 0x80), else state 2, 0x01 (gbufferStencilOf)
    u8 stencil = kStencilReferencePlain;

    // A run-time object's skinned draw (visual_items.mm): its palette (3 float4 per skin bone), nil
    // otherwise; and the viewport's MaxZ it takes (the render instance's +0xBC, draw mask 0x100)
    id<MTLBuffer> palette = nil;
    u32 paletteBytes = 0;  // what of it the draw reads
    f32 maxZ = 1;

    // A run-time object's layer of a material animation instance (K3D/MaterialAnimation/MaterialAnimation.h): its
    // SplashRabbids values (f4_Curves at its own clock, f4_Color.w), which replace the material's
    const LyN::K3D::MatAnimDraw::Layer* matAnim = nullptr;

    // A scene instance's visual and meshes, for the level objects the engine's world runs, whose
    // draws follow them (setObjectPlacements, scene.mm): its .vii, this draw's mesh, its instance's
    // first mesh (where the SH were sampled), whether it takes SH from the probe cloud (a dynamic
    // object without a lightmap), and whether its visual is out of the visibility manager
    // (MDF_ControlRenderSet, or its object not rendered from load: k3d::Scene::hiddenInstances; in
    // no view, like an item of no reached sector)
    u32 viiKey = 0;
    u32 meshKey = 0;
    u32 instanceMeshKey = 0;
    bool dynamicSh = false;
    u64 placedAt = 0;  // placementSeq when setObjectPlacements last moved it: the shadow maps that keep it redraw
    bool hidden = false;

    // Its render instance's viewport bits (+0x1C: the .vii's viewportVisibilityFlags, then its
    // object's OBJ_SetViewportVisibility, setObjectPlacements), which a view's collection tests
    // against the view's masks (0x47D820: viewShown)
    u32 viewports = kDrawItemAllViewports;

    // The settings' precomputed-light group whose factor scales its lightmap's scale and offset or
    // its SH (k3d::DrawInstance::precompGroup; Renderer::Impl::precompFactor)
    u8 precompGroup = 0;

    // Its render instance's bounding volume is a box (a visual's stored box, or the one around its points):
    // the forward light pick tests the lights against that box's world box (0x4CF280, the volume's vt+0x38;
    // boundsMin / boundsMax), not a sphere. A sphere volume or a run-time visual keeps the sphere path.
    bool boxVolume = false;
    Gear::Vec3 boundsMin;
    Gear::Vec3 boundsMax;

    // Its render instance's view distance (+0x64: k3d::cullDistance of its volume, matrix and the .vii's factor
    // +0xA8; 10000 without a volume), which a view with flag 8 caps its far distance at (0x47D820, itemFar)
    f32 viewDistance = kDrawItemNoViewDistance;
    f32 farCullFactor = 1;

    // Its render instance's +0xB8 (the .vii's +0xA4): the factor the spot shadow pass multiplies into the push and the
    // slope-scaled bias of its draw (0x5A6580 -> 0x5A8770); the draw program's own entry float, which the exe
    // multiplies in for the solid layers, is taken as 1 [I] (docs/deviations.md T379)
    f32 spotShadowBiasFactor = 1;

    // Its render instance's bounding volume with the instance's matrix, as the view's collection tests it (0x47D820 ->
    // the volume class's vt+0x24: K3D/VolumeTest.h); kind None for a draw that has none, which is tested as its sphere
    // (center, radius)
    LyN::K3D::CullVolume cullVolume;

    // An RNM lightmap set's RNM2 and RNM3 (stages 10 and 11; `lightmap` is RNM1 and the uniforms' lmScale.w is 2),
    // nil for a plain lightmap
    id<MTLTexture> lightmapRnm[2] = {nil, nil};
};

// A box volume's world box under a matrix (0xB70350, the volume's vt+0x38): its centre through the matrix, its
// half-extents the box's half-size through the absolute values of the matrix's rows.
inline void volumeWorldBox(const Gear::Mat4& matrix, const LyN::K3D::RenderMesh::Volume& volume, Gear::Vec3& lo,
                           Gear::Vec3& hi) {
    const Gear::Vec3 center = matrix.transformPoint(volume.center);
    const Gear::Vec3 halfExtent{std::fabs(matrix.m[0]) * volume.half.x + std::fabs(matrix.m[4]) * volume.half.y +
                                    std::fabs(matrix.m[8]) * volume.half.z,
                                std::fabs(matrix.m[1]) * volume.half.x + std::fabs(matrix.m[5]) * volume.half.y +
                                    std::fabs(matrix.m[9]) * volume.half.z,
                                std::fabs(matrix.m[2]) * volume.half.x + std::fabs(matrix.m[6]) * volume.half.y +
                                    std::fabs(matrix.m[10]) * volume.half.z};

    lo = center - halfExtent;
    hi = center + halfExtent;
}

// A mesh volume (a visual's stored box or sphere) under a matrix, as the collection tests it (0x47D820: the box's
// 0xB70D30, the sphere's 0xB65A20)
inline LyN::K3D::CullVolume cullVolumeOf(const Gear::Mat4& matrix, const LyN::K3D::RenderMesh::Volume& volume) {
    return volume.sphere ? LyN::K3D::CullVolume::sphere(matrix, volume.center, volume.radius)
                         : LyN::K3D::CullVolume::box(matrix, volume.center, volume.half);
}

// The 16 floats of a matrix, row after row, into a uniform block's array
inline void copyMatrix(const Gear::Mat4& matrix, f32 out[16]) {
    std::copy(std::begin(matrix.m), std::end(matrix.m), out);
}

// The G-buffer's stencil reference for an instance's draw mask (DrawItem::stencil). The draw's
// flags are the view's mask (0x47F5E0: (mask | 0xFEB9BDCA) & renderer +0x270 | mask & 0xFEB9BDCA;
// +0x270 is 0x014E4235, 0x475BE0), which keeps bit 0x1000000 as the instance's; with it the G-buffer
// list's draw takes depth-stencil state 3 (reference 0x81) over state 2 (0x01): 0x5AF770 picks the
// list's +0x228 / +0x22C over +0x220 / +0x224 by DAT_00D9B558 = 0x1000000 (0x475BE0), and the
// list's begin (0x4BCD00) sets those to states 3 and 2. Level geometry has the bit (25,401 of the
// 27,446 .vii, 0x014E4235); characters, the first-person arms, the held weapons, the gore pieces
// and the physics props don't (0x004E4235, 0x000E4335), and the puppets clear it on their own
// visuals (rabbids::Puppet::puppetReset).
inline u8 gbufferStencilOf(u32 drawMask) {
    return (drawMask & kDrawMaskProjectable) ? kStencilReferenceProjectable : kStencilReferencePlain;
}

}  // namespace detail
}  // namespace Host::Render
