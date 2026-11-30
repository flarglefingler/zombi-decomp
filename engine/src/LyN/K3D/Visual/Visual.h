#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/Visual/Skin.h"
#include "Resource/ResourceContainer.h"

// Visuals (.geo / .lod, tag VISU). Loader zd_VISU_LoadCallback (0x54ABC0): visual type,
// mu16_VISFlags, bounding volume, then the type's Load. Type 1 is a mesh
// (K3D_geometric, zd_K3D_geometric_Load 0x528190); type 2 is a LOD set.
// Format notes: docs/formats/visual.md, tools/zombi/geo.py.
//
// What is here: the loaded visual (Visual: a GeometricMesh with its elements, triangles, octree and GPU
// part, or a LodSet), the visual instance (VisualInstance, .vii: one placement's draw settings), and
// the render-side mesh built from them (RenderMesh with Vertex, BlendVertex, MeshPart, Volume) with
// cullDistance, meshVolume, buildRenderMesh and buildSkinnedRenderMesh.
// Was: visual.h / visual.cpp (only renamed; the skin lives in Skin.h, built with other float flags).
// Specified in docs/formats/visual.md (Skinned meshes) and docs/formats/lighting.md (the GPU part).
namespace LyN::K3D {

constexpr u32 kGpuMeshBoundsNone = ~0u;  // GpuMesh::boundsType before a bounding volume is read
constexpr u32 kVisualInstanceDefaultColor = 0xFFFFFFFF;  // +0xE4 before the file's: opaque white RGBA

// Each attribute has its own index per corner (like Wavefront OBJ).
struct Triangle {
    u16 point[3];
    u16 uv[3];
    u16 normal[3];
    u16 tangent[3];
    u16 binormal[3];
};

struct Element {
    u16 materialId = 0;  // index into the mesh's .mat list (element+4)
    u16 field16 = 0;     // element+0x16
    u16 flags = 0;       // element+6
    std::string name;    // "elementName"
    std::vector<Triangle> triangles;

    // The last 4 bytes of each triangle's 18-byte record (skipped by the PC K3D loader):
    // u16 low, u16 high. Sound-field meshes (SNF, docs/formats/sound.md) keep the triangle's
    // area UID for layer 0 in the low half and layer 1 in the high half.
    std::vector<u32> faceTags;

    // Per-triangle face normals (element+0xC), stored when the mesh flags have 0x4000: collision
    // meshes (COB, docs/formats/physics.md 1.3). Empty otherwise.
    std::vector<Gear::Vec3> faceNormals;
};

// K3D_geometric_Octree (geo+0x84, loaded by 0x52AF40 after the GPU data): a box and nodes whose
// boxes are quantised in it. Collision meshes carry one; the DYN and the ray walk it.
struct Octree {
    Gear::Vec3 min, max;  // m_Min, m_Max
    struct List {         // a leaf's triangles of one element
        u16 element = 0;
        std::vector<u16> triangles;
    };

    struct Node {
        u8 qmin[3] = {}, qmax[3] = {};  // × (max − min) / 255 + min (0x5121C0, 0x512120)
        u16 info = 0;                   // & 3: 0 leaf, 1 / 2 / 3: 2 / 4 / 8 children from node info >> 2
        std::vector<List> lists;        // a leaf's (info >> 2 of them)
    };

    std::vector<Node> nodes;
};

struct VertexStream {  // per-point u32 data, probably baked lighting (RLI)
    u32 type = 0;
    std::vector<u32> values;
};

// The GPU part of a mesh (the data after the CPU mesh). Stored big-endian, as on
// Wii U; the PC loader byte-swaps it for mesh version > 46. See docs/formats/lighting.md.
struct GpuMesh {
    u32 vertexFormat = 0;        // declaration ID: component bitmask (vertex format builder 0x4C51F0)
    u32 vertexCount = 0;
    std::vector<u8> vertices;    // raw, big-endian
    struct Group {
        u32 indexCount = 0;
        u32 firstIndex = 0;
        u32 materialId = 0;      // 0xFFFFFFFF in the file = the element's material
    };

    std::vector<Group> groups;
    std::vector<u32> indices;    // buffer 0: GPU vertex indices
    u32 boundsType =
        kGpuMeshBoundsNone;  // the stored bounding volume: 1 box, 0 sphere, else none (fitted to the points)
    bool hasBounds = false;
    Gear::Vec3 boundsCenter;     // type-1 bounding volume (positions decode against the points' box instead)
    Gear::Vec3 boundsHalf;
    f32 boundsRadius = 0;        // type 0

    // The merged depth batch (bytes +0x90..+0x93 after the bounding volume, 0x528190; used by
    // 0x529D70): the first depthBatchGroups groups are also stored as one more group, the last,
    // which spot shadow maps draw material-less (0x5A6580). That last group isn't a part.
    u32 depthBatchGroups = 0;
    bool hasDepthBatch = false;
};

struct GeometricMesh {
    u16 visFlags = 0;
    u32 version = 0;
    u32 flags = 0;

    // Its Skin mesh modifier (the only mesh modifier read; K3D/Visual/Skin.h), when it's skinned: 267
    // meshes, all with the vertex format 0x487B (docs/formats/visual.md, Skinned meshes).
    std::shared_ptr<const Skin> skin;
    std::vector<Gear::Vec3> points, normals, tangents, binormals;
    std::vector<u32> colors;
    std::vector<Gear::Vec2> uv1, uv2;
    std::vector<Element> elements;
    std::vector<VertexStream> streams;
    bool hasGpu = false;
    GpuMesh gpu;

    // Per-triangle game-material ids (geo+0x8C; read by 0x511E00): per element, per triangle,
    // {layer 0, layer 1}. Empty when the file has none.
    std::vector<std::vector<std::pair<u16, u16>>> triangleMaterials;
    Octree octree;          // no nodes: none
    bool tailRead = false;  // the data after the CPU mesh was read through the octree
};

enum class VisualType : u32 { Mesh = 1, Lod = 2 };

constexpr int kLodSetLevelCount = 6;  // the levels of a LOD set (0x5379E0)

// A LOD set (VISU type 2, .lod; 0x4DB920, load 0x5379E0): up to six levels, each a mesh, most
// detailed first. Every frame the set picks one (0x537810): level i is drawn while the camera's
// measure of the set's box is at most distances[i + 1] or there's no level i + 1, the measure
// being (the distance from the camera to the box centre minus half the box's diagonal, at least
// 0) x the camera's vertical field of view in radians (0x4A0980, camera +0x84). The box is the
// first level's (0x4DBA70); the VISU header's is zero in every file.
struct LodSet {
    bool hasLevels = false;  // the u8 before the levels
    f32 distances[kLodSetLevelCount] = {};  // distances[0] is never read
    u32 levels[kLodSetLevelCount] = {};     // visual keys, 0: none
};

struct Visual {
    VisualType type = VisualType::Mesh;
    GeometricMesh mesh;         // type Mesh
    LodSet lod;                 // type Lod
};

Visual parseVisual(const LyN::Resource::Resource& resource);  // throws core::LoadError

// 0x4D1B70 -> 0x4D11E0: on each new object matrix, the visual's
// instanceFlags bits 1, 2 and 4 negate its local X, Y and Z axes.
inline Gear::Mat4 visualTransform(Gear::Mat4 matrix, u32 instanceFlags) {
    for (int axis = 0; axis < 3; ++axis) {
        if (!(instanceFlags & (1u << axis))) continue;
        for (int row = 0; row < 3; ++row) matrix.at(row, axis) = -matrix.at(row, axis);
    }

    return matrix;
}

// Visual instance (.vii, tag VIS, version 40 everywhere): one placement's draw settings.
// Loader zd_VIS_LoadCallback (0x7DCEB0); format notes in docs/formats/visual.md.
struct VisualInstance {
    // The modifier header's mu32_Flags: bit 0 applied, bit 2 rendered at start (0x63EBC0 makes them
    // the modifier's flags 2 and 8; scripts switch them with MDF_ControlApplySet / RenderSet)
    u32 modifierFlags = 0;
    u32 visualKey = 0;         // .geo / .lod
    u32 materialListKey = 0;   // .mat
    u32 drawMask = 0;          // fileDrawMask

    // +0xAC: with draw mask 0x100, the render instance's viewport MaxZ is 1 - min(0.05 x this,
    // 0.999), the camera's +0x120 when it's 0 (0x4D3E70, 0x497E30; Render/Metal/VisualItems.mm)
    f32 depthFactor = 0;

    // +0xA4: the float after mu32_ColorObject, the render instance's +0xB8 (0x537E73, 0x4D3EF6; 0x5AE200 resets it to 1),
    // which the spot shadow pass multiplies into the casters' depth push and slope bias (0x5A6580 -> 0x5A8770).
    // 1 for 27,285 of the 27,446 .vii, 2 for the other 161
    f32 spotShadowBiasFactor = 1;

    // +0xA8: mf32_AutoFarCullDistFactor, the render instance's own view distance factor
    // (cullDistance below). 1 for 25,278 of the 27,446 .vii, up to 20 for the rest; the item
    // constructor's default is 1 (0x4D0790) for a version without the field.
    f32 farCullFactor = 1;
    u8 zList = 0, lightMask = 0, postRenderMask = 0, lightmapGroup = 0;
    u32 viewportVisibility = 0;  // +0x88: viewportVisibilityFlags (which viewports draw it)
    u32 instanceFlags = 0;
    f32 extra[3] = {};         // +0xD8: f3_ExtraParam (USE_INSTANCECOLOR2 multiplies the vertex colour by it)
    u32 instanceColor = kVisualInstanceDefaultColor;  // +0xE4, RGBA bytes: f4_ExtraColor (USE_INSTANCECOLOR)
    u32 colors[2] = {};        // +0xE8, +0xEC

    void instanceColorRgba(f32 out[4]) const;
};

VisualInstance parseVisualInstance(const LyN::Resource::Resource& resource);  // throws core::LoadError

// GPU-ready mesh: one vertex per unique (point, uv, normal) corner.
struct Vertex {
    f32 position[3];
    f32 normal[3];
    f32 uv0[2];
    f32 uv1[2];      // lightmap UVs (zero when the mesh has no GPU data)
    f32 tangent[4];  // xyz, w: binormal sign (binormal = cross(normal, tangent) * w, ComputeBumpVectorVS)
    f32 color[4];    // colour 0 (f4_Color1 in basic.fx, f4_Col in crackDirt.fx), raw 0..1
};

// A skinned vertex's blend data (the vertex format's bit 0x40): up to four indices into the
// skin's bone list (BLENDWEIGHT1, UBYTE4) and their weights (BLENDWEIGHT0; the shipped meshes'
// UBYTE4N bytes / 255 sum to 1).
struct BlendVertex {
    f32 weights[4];
    u8 indices[4];
};

struct MeshPart {
    u32 firstIndex = 0;
    u32 indexCount = 0;
    u16 materialId = 0;
    bool depthBatch = false;  // in the mesh's merged depth batch (GpuMesh::depthBatchGroups)
};

struct RenderMesh {
    std::vector<Vertex> vertices;
    std::vector<BlendVertex> blend;  // per vertex, for a skinned mesh's skinned draws (buildSkinnedRenderMesh)
    std::vector<u32> indices;
    std::vector<MeshPart> parts;
    Gear::Vec3 boundsMin, boundsMax;
    bool hasColor = false;  // the vertex format has colour 0: shaders get USE_RLI1 (0x4D4070)

    // The visual's bounding volume (+0x10), which its instances share (+0x60) and objects are
    // placed in sectors by (0x63DB30 flag 4): a box for nearly every mesh, a few spheres.
    struct Volume {
        bool sphere = false;
        Gear::Vec3 center, half;  // mesh space; a box's half-size
        f32 radius = 0;           // a sphere's
    } volume;
};

// The render instance's view distance (item +0x64), made by the visual instance's vt+0x24
// (0x4D1D70, run for the object's update flag 0x10: at its first update, and OBJ_UpdateCullingDistance):
// with a volume, the largest axis length of the item's matrix (+0x20 rows) x the volume's
// bounding-sphere radius (the box's half-size length, unscaled, 0xB70B40; a sphere's radius [I])
// x 100 (0xC6B154) x the instance's factor (+0xA8). Without a volume the item keeps the default
// 10000 (0x4D06D0), and with the K3D's auto far culling off (DAT_00D93CA0 +0x350, which 0x475BE0
// sets and nothing clears) 100000.
f32 cullDistance(const RenderMesh::Volume* volume, const Gear::Mat4& itemMatrix, f32 factor);

// A mesh's bounding volume (its +0x10, 0x528190): the stored box or sphere, else the box around
// its points (0xB6FCF0); a mesh without stored volume or kept points gets an empty box.
RenderMesh::Volume meshVolume(const GeometricMesh& mesh);

// Uses the GPU data when present (exact, with lightmap UVs), otherwise unwelds the CPU mesh. A
// skinned mesh gets its CPU mesh (its bind pose, as an unbound skin draws).
RenderMesh buildRenderMesh(const GeometricMesh& mesh);

// A skinned mesh's GPU vertices with their blend data, for the draws a skeleton poses; empty when
// the mesh has no skin or its GPU data isn't read.
RenderMesh buildSkinnedRenderMesh(const GeometricMesh& mesh);

}  // namespace LyN::K3D
