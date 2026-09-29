#pragma once

#include <string>
#include <vector>

#include "core/math.h"
#include "res/resource.h"

// Visuals (.geo / .lod, tag VISU). Loader zd_VISU_LoadCallback (0x54ABC0): visual type,
// mu16_VISFlags, bounding volume, then the type's Load. Type 1 is a mesh
// (K3D_geometric, zd_K3D_geometric_Load 0x528190); type 2 is a LOD set.
// Format notes: docs/formats/visual.md, tools/zombi/geo.py.
namespace k3d {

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
    bool hasBounds = false;
    core::Vec3 boundsCenter;     // type-1 bounding volume; also the compressed-position center
    core::Vec3 boundsHalf;
};

struct GeometricMesh {
    u16 visFlags = 0;
    u32 version = 0;
    u32 flags = 0;
    std::vector<core::Vec3> points, normals, tangents, binormals;
    std::vector<u32> colors;
    std::vector<core::Vec2> uv1, uv2;
    std::vector<Element> elements;
    std::vector<VertexStream> streams;
    bool hasGpu = false;
    GpuMesh gpu;
};

enum class VisualType : u32 { Mesh = 1, Lod = 2 };

struct Visual {
    VisualType type = VisualType::Mesh;
    GeometricMesh mesh;         // type Mesh
    std::vector<u32> lodKeys;   // type Lod: levels, most detailed first
};

Visual parseVisual(const res::Resource& resource);  // throws core::LoadError

// GPU-ready mesh: one vertex per unique (point, uv, normal) corner.
struct Vertex {
    f32 position[3];
    f32 normal[3];
    f32 uv0[2];
    f32 uv1[2];      // lightmap UVs (zero when the mesh has no GPU data)
    f32 tangent[4];  // xyz, w: binormal sign (binormal = cross(normal, tangent) * w, ComputeBumpVectorVS)
};

struct MeshPart {
    u32 firstIndex = 0;
    u32 indexCount = 0;
    u16 materialId = 0;
};

struct RenderMesh {
    std::vector<Vertex> vertices;
    std::vector<u32> indices;
    std::vector<MeshPart> parts;
    core::Vec3 boundsMin, boundsMax;
};

// Uses the GPU data when present (exact, with lightmap UVs), otherwise unwelds the CPU mesh.
RenderMesh buildRenderMesh(const GeometricMesh& mesh);

}  // namespace k3d
