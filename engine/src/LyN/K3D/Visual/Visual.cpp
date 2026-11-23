// Visual loader (.geo / .lod, tag VISU), the visual instance loader (.vii, tag VIS) and the render
// meshes built from a loaded mesh: parseVisual (the type, then a mesh or a LOD set), parseVisualInstance
// (one placement's draw settings), buildRenderMesh / buildSkinnedRenderMesh (GPU vertices decoded to
// floats, or the CPU mesh unwelded), meshVolume (the bounding volume) and cullDistance (a render
// instance's view distance).
// Built WITHOUT -ffp-contract=off: the fused multiply-adds of buildFromGpu (the compressed positions)
// and cullDistance stay as they compile, so every expression there keeps its shape.
// Was: visual.h / visual.cpp (only renamed; one class file, nothing merged; the skin is Skin.cpp).
// Specified in docs/formats/visual.md (Skinned meshes) and docs/formats/lighting.md (the GPU part).
#include "K3D/Visual/Visual.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>

#include "K3D/Lights.h"  // readModifierHeader

namespace LyN::K3D {
namespace {

// The mesh file (zd_K3D_geometric_Load, 0x528190)
constexpr u32 kMeshMagic = 0xC0DEC0DE;
constexpr u32 kMinMeshVersion = 0x2D;
constexpr u32 kMeshNamedElementAboveVersion = 0x2A;  // above it each element has its name
constexpr u32 kMeshDepthBatchAboveVersion = 0x24;    // above it the tail ends with the depth batch bytes
constexpr u32 kMeshFlagFaceNormals = 0x4000;         // the element face normals are stored (collision meshes, COB)
constexpr u16 kElementFlagTriangleBytes = 0x80;      // [I] one byte per triangle follows, skipped
constexpr u16 kElementFlagTriangleWords = 0x20;      // [I] three u16 per triangle follow, skipped
constexpr size_t kElementTriangleWordBytes = 6;      // [I] the bytes per triangle under kElementFlagTriangleWords
constexpr size_t kTriangleRecordBytes = 0x12;        // a triangle's 18-byte record (the face tags are its last 4)
constexpr int kFaceTagLowOffset = 14;                // the record's u16 low half
constexpr int kFaceTagHighOffset = 16;               // the record's u16 high half
constexpr int kU16Bits = 16;                         // a u16's bits, to put one u16 above another
constexpr size_t kStreamHeaderBytes = 0x20;          // [I] a vertex stream's bytes before its values, skipped
constexpr size_t kStreamTrailerBytes = 8;            // [I] a vertex stream's bytes after its values, skipped

// The data after the CPU mesh (zd_K3D_geometric_Load, 0x528190)
constexpr u32 kModifierListEnd = 0xFFFFFFFF;         // ends the mesh modifier list (0x54ABA0)
constexpr size_t kNormalBlendParamBytes = 400;       // the normal blend params, skipped
constexpr u32 kBufferMarkerBase =
    // a GPU buffer marker; above it a vertex buffer has 12 more header bytes and an index buffer a restart value
    0xC0DE0000;
constexpr u32 kBufferMarkerNext = 0xC0DE0001;  // above it a vertex buffer has 4 more header bytes
constexpr size_t kVertexBufferHeaderBytes = 12;  // [I] vertex buffer header bytes above kBufferMarkerBase
constexpr size_t kVertexBufferHeaderBytes2 = 4;  // [I] vertex buffer header bytes above kBufferMarkerNext
constexpr u32 kIndexMarkerNewLayoutMask = 0xF000;  // an index block marker with these bits: newer layout
constexpr u32 kGroupElementMaterial = 0xFFFFFFFF;  // a group's material id in the file: the element's material
constexpr u32 kIndexSize16 = 2;  // 16-bit indices
constexpr u32 kIndexSize32 = 4;  // 32-bit indices

// The bounding volume of a mesh's GPU part (0x528190)
constexpr u32 kBoundsTypeSphere = 0;  // 0xB654A0, loaded by 0xB66F70
constexpr u32 kBoundsTypeBox = 1;  // 0xB6EF90, loaded by 0xB72400
constexpr size_t kBoundsHeaderBytes = 12;  // u32_Version, mu32_Flags (0xB6CCD0), u32_Version
constexpr size_t kDepthBatchByteCount = 4;  // the depth batch bytes +0x90..+0x93
constexpr size_t kMeshTailMinBytes = 6;  // a u16 node count and the depth batch bytes
constexpr int kBatchFlag = 0;  // +0x90
constexpr int kBatchCountFirst = 1;  // +0x91, summed with the next
constexpr int kBatchCountSecond = 2;  // +0x92
constexpr int kBatchGroupIndex = 3;  // +0x93
constexpr u16 kOctreeNodeKindMask = 3;  // a node's info & 3: 0 leaf
constexpr int kOctreeNodeListShift = 2;  // a leaf's list count is info >> 2

// The visual file (zd_VISU_LoadCallback, 0x54ABC0; LOD set 0x5379E0)
constexpr size_t kVisualBoundingVolumeBytes = 0x28;  // 0x548740: t_Min, t_Max, t_Center, 4 bytes

// The vertex format ID's bits (vertex format builder 0x4C51F0, type table 0x5BA940)
constexpr u32 kFormatPosition = 0x1;
constexpr u32 kFormatUv0 = 0x2;
constexpr u32 kFormatUv1 = 0x4;
constexpr u32 kFormatColor0 = 0x8;
constexpr u32 kFormatNormal = 0x10;
constexpr u32 kFormatTangent = 0x20;
constexpr u32 kFormatBlend = 0x40;  // the blend weights and indices (K3D/Visual/Skin.h)
constexpr u32 kFormatHalfFloats = 0x800;  // the uvs are half floats, the blend weights UBYTE4N
constexpr u32 kFormatCompressedPosition = 0x4800;  // SHORT4 positions (both bits)
constexpr u32 kFormatColor1 = 0x8000;
constexpr u32 kFormatPackedBlend = 0x40000000;  // the packed blend variant, not in any shipped mesh

// The sizes of the vertex components
constexpr u32 kCompressedPositionBytes = 8;  // SHORT4
constexpr u32 kFloatPositionBytes = 12;  // FLOAT3
constexpr u32 kHalfUvBytes = 4;
constexpr u32 kFloatUvBytes = 8;
constexpr u32 kUbyte4Bytes = 4;  // UBYTE4N colours, normal, tangent and the blend indices
constexpr u32 kFloat4Bytes = 16;  // FLOAT4 blend weights

// The decoding of the vertex components
constexpr f32 kCompressedShortMax = 32767.0f;  // SHORT4 positions: xyz * (w * scale) + center
constexpr f32 kByteMax = 255.0f;  // UBYTE4N: byte / 255
constexpr f32 kByteSignedMid = 127.5f;  // normal and tangent bytes: (byte - 127.5) / 127.5
constexpr int kFloatBytes = 4;  // bytes of a big-endian float

// The half float format
constexpr int kHalfSignShift = 15;
constexpr int kHalfExponentShift = 10;
constexpr u32 kHalfExponentMask = 0x1F;
constexpr u32 kHalfFractionMask = 0x3FF;
constexpr u32 kHalfExponentInfinity = 31;  // the exponent of infinity and NaN
constexpr u32 kHalfImplicitBit = 0x400;  // the leading bit of a normal half's fraction
constexpr int kHalfSubnormalExponent = -24;  // a subnormal's value is fraction * 2^-24
constexpr int kHalfExponentBias = 25;  // the bias of 15 and the 10 fraction bits

// The render mesh keys (buildRenderMesh's unwelded vertices)
constexpr int kKeyUvShift = 16;
constexpr int kKeyNormalShift = 32;
constexpr int kKeyTangentShift = 48;

// The visual instance (zd_VIS_LoadCallback, 0x7DCEB0)
constexpr u32 kVisualInstanceMinVersion = 0x1B;
constexpr u32 kVisualInstanceMaxVersion = 40;
constexpr u32 kInstanceLightmapGroupAboveVersion = 0x26;  // above it the lightmap group byte
constexpr u32 kInstanceDepthFactorAboveVersion = 0x27;  // above it the depth factor (+0xAC)
constexpr u32 kInstanceViewportAboveVersion = 0x23;  // above it viewportVisibilityFlags (+0x88)
constexpr u32 kInstanceOldFieldsBelowVersion = 0x19;  // [I] below it 8 more bytes
constexpr size_t kInstanceOldFieldsBytes = 8;
constexpr size_t kInstanceColorObjectBytes = 4;  // mu32_ColorObject
constexpr size_t kInstanceFloatBytes = 4;  // a float (+0xA4)
constexpr size_t kInstanceLightmapVersionBytes = 4;  // u32_LightmapVersion's payload
constexpr size_t kInstanceSpecBytes = 12;  // f32_Value, mf32_LMMul, mu32_SpecFlags
constexpr size_t kInstanceSortingPlaneBytes = 25;  // useSortingPlane: position, normal, priority
constexpr size_t kInstanceEditorFlagsBytes = 4;  // mu32_EditorDrawFlags
constexpr u32 kInstanceFlagsClearTrigger = 0xEBD008;  // [I] any of these bits in the file's instanceFlags
constexpr u32 kInstanceFlagsKeepMask = 0xFF142FF7;  // [I] keep only these bits
constexpr int kInstanceColorChannelCount = 4;  // RGBA
constexpr int kInstanceColorChannelBits = 8;
constexpr u32 kByteMask = 0xFF;

// The shadow (sdw) block of a visual instance. [I] The fields are named by size only.
constexpr size_t kShadowLeadBytes = 20;
constexpr u32 kShadowExtraAboveVersion = 4;  // above it 4 more bytes
constexpr size_t kShadowExtraBytes = 4;
constexpr size_t kShadowMidBytes = 16;
constexpr u32 kShadowOldBelowVersion = 2;  // below it 2 more bytes
constexpr size_t kShadowOldBytes = 2;
constexpr size_t kShadowWordBytes = 4;
constexpr u32 kShadowVersion3 = 3;  // in version 3 4 more bytes
constexpr size_t kShadowVersion3Bytes = 4;
constexpr size_t kShadowTailBytes = 12;
constexpr size_t kShadowEndBytes = 4;

// cullDistance (0x4D1D70)
constexpr f32 kCullDistanceDefault = 10000.0f;  // 0x4D06D0: +0x64 = 0x461C4000
constexpr f32 kCullDistancePerRadius = 100.0f;  // 0xC6B154
constexpr int kMatrixRowStride = 4;  // floats per row of a Gear::Mat4

// Big-endian reads (the GPU part is stored as on the Wii U)
u16 be16(const u8* bytes) { return u16((bytes[0] << 8) | bytes[1]); }

i16 beS16(const u8* bytes) { return i16(be16(bytes)); }

f32 beF32(const u8* bytes) {
    u32 bits = (u32(bytes[0]) << 24) | (u32(bytes[1]) << 16) | (u32(bytes[2]) << 8) | bytes[3];
    f32 value;
    std::memcpy(&value, &bits, 4);
    return value;
}

f32 halfToFloat(u16 half) {
    u32 sign = (half >> kHalfSignShift) & 1;
    u32 exponent = (half >> kHalfExponentShift) & kHalfExponentMask;
    u32 fraction = half & kHalfFractionMask;
    f32 value;

    if (exponent == 0) {
        value = std::ldexp(f32(fraction), kHalfSubnormalExponent);
    } else if (exponent == kHalfExponentInfinity) {
        value = fraction ? std::numeric_limits<f32>::quiet_NaN() : std::numeric_limits<f32>::infinity();
    } else {
        value = std::ldexp(f32(fraction | kHalfImplicitBit), int(exponent) - kHalfExponentBias);
    }

    return sign ? -value : value;
}

// Vertex layout from the format ID bits, following the engine's vertex format builder
// (0x4C51F0) and its type table (0x5BA940). See tools/zombi/geo_gpu.py.
struct VertexLayout {
    bool ok = false;
    u32 stride = 0;
    int position = -1;
    bool compressedPosition = false;  // SHORT4: xyz * (w * scale) + center (uncompressPos)
    int uv0 = -1, uv1 = -1;
    bool halfUv = false;
    int normal = -1;
    int tangent = -1;
    int color0 = -1;
    int blendWeights = -1, blendIndices = -1;  // bit 0x40 (K3D/Visual/Skin.h)
    bool floatWeights = false;  // FLOAT4 weights (without 0x800), else UBYTE4N
};

VertexLayout layoutFor(u32 formatId) {
    VertexLayout layout;
    u32 offset = 0;
    if (formatId & kFormatPosition) {
        layout.position = int(offset);
        layout.compressedPosition = (formatId & kFormatCompressedPosition) == kFormatCompressedPosition;
        offset += layout.compressedPosition ? kCompressedPositionBytes : kFloatPositionBytes;
    }

    layout.halfUv = (formatId & kFormatHalfFloats) != 0;
    if (formatId & kFormatUv0) {
        layout.uv0 = int(offset);
        offset += layout.halfUv ? kHalfUvBytes : kFloatUvBytes;
    }

    if (formatId & kFormatUv1) {
        layout.uv1 = int(offset);
        offset += layout.halfUv ? kHalfUvBytes : kFloatUvBytes;
    }

    if (formatId & kFormatColor0) {
        layout.color0 = int(offset);
        offset += kUbyte4Bytes;  // UBYTE4N
    }

    if (formatId & kFormatColor1) offset += kUbyte4Bytes;  // color1
    if (formatId & kFormatNormal) {
        layout.normal = int(offset);
        offset += kUbyte4Bytes;
    }

    if (formatId & kFormatTangent) {
        layout.tangent = int(offset);
        offset += kUbyte4Bytes;  // UBYTE4N, * 2 - 1 like the normal
    }

    if (formatId & kFormatBlend) {
        // The blend weights (usage BLENDWEIGHT 0: FLOAT4, or UBYTE4N with 0x800) and indices
        // (BLENDWEIGHT 1, UBYTE4: the shader's int4 f4_Geom1). [I] The packed variant (0x40000000:
        // indices 2 bytes in) isn't in any shipped mesh.
        if (formatId & kFormatPackedBlend) return layout;

        layout.blendWeights = int(offset);
        layout.floatWeights = !(formatId & kFormatHalfFloats);
        offset += layout.floatWeights ? kFloat4Bytes : kUbyte4Bytes;
        layout.blendIndices = int(offset);
        offset += kUbyte4Bytes;
    }

    layout.stride = offset;
    layout.ok = layout.position >= 0;
    return layout;
}

// The rest of the data after the GPU buffers: the vertex declaration, the bounding volume, the
// octree and the depth batch bytes (0x528190).
void readTail(LyN::Resource::Reader& reader, GeometricMesh& mesh, GpuMesh& gpu);

// The data after the CPU mesh (zd_K3D_geometric_Load, 0x528190). Returns false when the
// mesh uses something not handled yet, or has no GPU buffers (collision meshes); the caller then
// renders the CPU mesh instead. The per-triangle game materials and the octree are read either way
// when the layout allows (tailRead).
bool readGpu(LyN::Resource::Reader& reader, GeometricMesh& mesh) {
    // The mesh modifiers (0x54ABA0: the registry's id, then its own load), until 0xFFFFFFFF. Only
    // the skin (K3D/Visual/Skin.h) is read; a mesh with another (Sinus, Gpu Morph, Morphing, Recompute
    // Normals...) isn't drawn from its GPU data yet.
    for (u32 id = reader.readU32(); id != kModifierListEnd; id = reader.readU32()) {
        if (id != kMeshModifierSkin || mesh.skin) return false;

        mesh.skin = std::make_shared<const Skin>(Skin::read(reader));
    }

    if (reader.readU32() != 0) reader.skip(kNormalBlendParamBytes);  // normal blend params

    reader.readU32();  // +0xC0
    reader.skip(4);

    // per-triangle game-material ids (+0x8C, read by 0x511E00)
    if (reader.readU32() != 0) {
        mesh.triangleMaterials.resize(mesh.elements.size());
        for (auto& list : mesh.triangleMaterials) {
            list.resize(reader.readU32());
            for (auto& ids : list) {
                ids.first = reader.readU16();
                ids.second = reader.readU16();
            }
        }
    }

    GpuMesh gpu;
    bool usable = true;  // both GPU blocks present, in a layout read here

    // vertex buffer (0x4A1950)
    if (reader.readU32() != 0) {
        u32 marker = reader.readU32();
        u32 size = reader.readU32();
        if (marker > kBufferMarkerBase) reader.skip(kVertexBufferHeaderBytes);
        if (marker > kBufferMarkerNext) reader.skip(kVertexBufferHeaderBytes2);

        const u8* vertexBytes = reader.take(size);
        gpu.vertices.assign(vertexBytes, vertexBytes + size);
    } else {
        usable = false;
    }

    // index block (0x4A1280)
    if (reader.readU32() != 0) {
        u32 indexMarker = reader.readU32();

        // newer layout, not handled yet
        if (indexMarker & kIndexMarkerNewLayoutMask) return false;

        u32 groupCount = reader.readU32();
        u32 bufferCount = reader.readU32();
        reader.readU32();
        for (u32 i = 0; i < groupCount; i++) {
            GpuMesh::Group group;
            group.indexCount = reader.readU32();
            group.firstIndex = reader.readU32();
            reader.readU32();  // triangle count
            group.materialId = reader.readU32();
            reader.readU32();
            gpu.groups.push_back(group);
        }

        // 0x4A1070
        for (u32 buffer = 0; buffer < bufferCount; buffer++) {
            u32 bufferMarker = reader.readU32();
            u32 elementCount = reader.readU32();
            u32 elementSize = reader.readU32();

            // restart value
            if (bufferMarker > kBufferMarkerBase) reader.readU32();

            u32 vertexCount = reader.readU32();
            const u8* data = reader.take(size_t(elementCount) * elementSize);

            // buffer 1: purpose unknown
            if (buffer != 0) continue;

            if (elementSize != kIndexSize16 && elementSize != kIndexSize32) {
                usable = false;
                continue;
            }

            gpu.vertexCount = vertexCount;
            gpu.indices.resize(elementCount);
            for (u32 i = 0; i < elementCount; i++) {
                const u8* indexBytes = data + size_t(i) * elementSize;
                gpu.indices[i] = elementSize == kIndexSize16
                                     ? be16(indexBytes)
                                     : (u32(be16(indexBytes)) << kU16Bits) | be16(indexBytes + 2);
            }
        }
    } else {
        usable = false;
    }

    if (!usable) {
        // Nothing to draw from; the tail still has the collision octree. A tail that doesn't read
        // costs only the octree (the DYN then tests every triangle).
        try {
            readTail(reader, mesh, gpu);
            mesh.tailRead = true;
        } catch (const Gear::LoadError&) {
            mesh.octree = {};
        }

        mesh.gpu = std::move(gpu);
        return false;
    }

    readTail(reader, mesh, gpu);
    mesh.tailRead = true;
    mesh.gpu = std::move(gpu);
    mesh.hasGpu = true;

    return true;
}

void readTail(LyN::Resource::Reader& reader, GeometricMesh& mesh, GpuMesh& gpu) {
    gpu.vertexFormat = reader.readU32();

    // u16 per vertex (+0xD0), meaning unknown
    reader.skip(size_t(reader.readU32()) * 2);

    reader.readU32();  // +0xC

    // The bounding volume, the visual's +0x10 (which the visual instance shares as its +0x60,
    // 0x7DCB00 -> 0x4D0760, and objects are placed in sectors by): 1 a box (0xB6EF90, loaded by
    // 0xB72400; nearly every mesh), 0 a sphere (0xB654A0, loaded by 0xB66F70; a handful), anything
    // else the constructor's box (0x4CB4F0) fitted to the points (vt+0x60 = 0xB6FCF0), nothing read.
    gpu.boundsType = reader.readU32();
    if (gpu.boundsType == kBoundsTypeSphere) {
        // u32_Version, mu32_Flags (0xB6CCD0), u32_Version
        reader.skip(kBoundsHeaderBytes);

        gpu.boundsCenter = {reader.readF32(), reader.readF32(), reader.readF32()};
        gpu.boundsRadius = reader.readF32();
    } else if (gpu.boundsType == kBoundsTypeBox) {
        // u32_Version, mu32_Flags, version
        reader.skip(kBoundsHeaderBytes);

        gpu.boundsCenter = {reader.readF32(), reader.readF32(), reader.readF32()};
        gpu.boundsHalf = {reader.readF32(), reader.readF32(), reader.readF32()};
        gpu.hasBounds = true;
    }

    // Then (version > 0x1F) a u16 node count and, when it isn't 0, the octree (0x52AF40: m_Min,
    // m_Max, then per node 3 + 3 quantised bytes and a u16 whose low bits 0 give info >> 2 lists
    // of {u16 element, u16 n, n x u16 triangle}); then (version > 0x24) the depth batch bytes
    // +0x90..+0x93: a flag, two counts summed, and the batch's group index.
    if (mesh.version > kMeshDepthBatchAboveVersion && reader.remaining() >= kMeshTailMinBytes) {
        const u16 nodeCount = reader.readU16();
        if (nodeCount != 0) {
            Octree& octree = mesh.octree;
            octree.min = {reader.readF32(), reader.readF32(), reader.readF32()};
            octree.max = {reader.readF32(), reader.readF32(), reader.readF32()};
            octree.nodes.resize(nodeCount);
            for (Octree::Node& node : octree.nodes) {
                for (u8& quantised : node.qmin) quantised = reader.readU8();
                for (u8& quantised : node.qmax) quantised = reader.readU8();

                node.info = reader.readU16();
                node.lists.resize((node.info & kOctreeNodeKindMask) == 0 ? node.info >> kOctreeNodeListShift : 0);
                for (Octree::List& list : node.lists) {
                    list.element = reader.readU16();
                    list.triangles.resize(reader.readU16());
                    for (u16& triangle : list.triangles) triangle = reader.readU16();
                }
            }
        }

        u8 batch[kDepthBatchByteCount];
        for (u8& batchByte : batch) batchByte = reader.readU8();

        // 0x529D70 builds the batch when the flag and +0x92 are set; the flag alone already
        // takes the last group out of the parts
        gpu.hasDepthBatch = batch[kBatchFlag] != 0;
        if (batch[kBatchFlag] && batch[kBatchCountSecond] && batch[kBatchGroupIndex] + 1u == gpu.groups.size()) {
            gpu.depthBatchGroups = u32(batch[kBatchCountFirst]) + batch[kBatchCountSecond];
        }
    }
}

std::vector<Gear::Vec3> readVec3s(LyN::Resource::Reader& reader, u32 count) {
    std::vector<Gear::Vec3> vectors(count);
    for (auto& vector : vectors) vector = {reader.readF32(), reader.readF32(), reader.readF32()};

    return vectors;
}

std::vector<Gear::Vec2> readVec2s(LyN::Resource::Reader& reader, u32 count) {
    std::vector<Gear::Vec2> vectors(count);
    for (auto& vector : vectors) vector = {reader.readF32(), reader.readF32()};

    return vectors;
}

// zd_K3D_geometric_Load (0x528190), versions >= 45 (shipped data is 47).
void readGeometric(LyN::Resource::Reader& reader, GeometricMesh& mesh) {
    if (reader.readU32() != kMeshMagic) throw Gear::LoadError("mesh without 0xC0DEC0DE marker (old format)");

    mesh.version = reader.readU32();
    if (mesh.version < kMinMeshVersion) {
        throw Gear::LoadError(Gear::format("mesh version %u not supported", mesh.version));
    }

    u32 pointCount = reader.readU32();
    u32 normalCount = reader.readU32();
    u32 tangentCount = reader.readU32();
    u32 binormalCount = reader.readU32();
    u32 colorCount = reader.readU32();
    u32 uv1Count = reader.readU32();
    u32 uv2Count = reader.readU32();
    u32 elementCount = reader.readU32();
    u32 streamCount = reader.readU32();

    mesh.flags = reader.readU32();

    mesh.points = readVec3s(reader, pointCount);
    mesh.normals = readVec3s(reader, normalCount);
    mesh.tangents = readVec3s(reader, tangentCount);
    mesh.binormals = readVec3s(reader, binormalCount);
    mesh.colors.resize(colorCount);
    for (u32& color : mesh.colors) color = reader.readU32();

    mesh.uv1 = readVec2s(reader, uv1Count);
    mesh.uv2 = readVec2s(reader, uv2Count);

    mesh.elements.resize(elementCount);
    for (Element& element : mesh.elements) {
        element.materialId = reader.readU16();
        element.field16 = reader.readU16();
        element.flags = reader.readU16();

        u32 triangleCount = reader.readU32();
        if (mesh.version > kMeshNamedElementAboveVersion) element.name = reader.readString();

        element.triangles.resize(triangleCount);
        for (Triangle& triangle : element.triangles) {
            u16* corners[5] = {triangle.point, triangle.uv, triangle.normal, triangle.tangent, triangle.binormal};
            for (u16* attribute : corners) {
                for (int i = 0; i < 3; i++) attribute[i] = reader.readU16();
            }
        }

        // Colour indices and more, skipped by the engine on PC; the last 4 bytes carry the
        // sound-field area IDs on SNF meshes.
        element.faceTags.resize(triangleCount);
        for (u32& tag : element.faceTags) {
            const u8* record = reader.take(kTriangleRecordBytes);
            tag = u32(Gear::readU16(record + kFaceTagLowOffset)) |
                  (u32(Gear::readU16(record + kFaceTagHighOffset)) << kU16Bits);
        }

        // collision meshes (COB)
        if (mesh.flags & kMeshFlagFaceNormals) element.faceNormals = readVec3s(reader, triangleCount);

        if (element.flags & kElementFlagTriangleBytes) reader.skip(triangleCount);
        if (element.flags & kElementFlagTriangleWords) {
            reader.skip(size_t(triangleCount) * kElementTriangleWordBytes);
        }
    }

    // zd_K3D_geometric_LoadStream (0x5250F0)
    for (u32 i = 0; i < streamCount; i++) {
        VertexStream stream;
        if (reader.readU32() != 0) stream.type = reader.readU32();

        reader.skip(kStreamHeaderBytes);
        stream.values.resize(pointCount);
        for (u32& value : stream.values) value = reader.readU32();

        reader.skip(kStreamTrailerBytes);
        mesh.streams.push_back(std::move(stream));
    }

    readGpu(reader, mesh);
}

// skinned: the blend weights and indices too (RenderMesh::blend), for a mesh with a skin.
bool buildFromGpu(const GeometricMesh& mesh, RenderMesh& out, bool skinned = false) {
    const GpuMesh& gpu = mesh.gpu;
    VertexLayout layout = layoutFor(gpu.vertexFormat);
    if (!layout.ok || size_t(layout.stride) * gpu.vertexCount != gpu.vertices.size()) return false;
    if (skinned && layout.blendWeights < 0) return false;
    if (layout.compressedPosition && !gpu.hasBounds && mesh.points.empty()) return false;

    // VS_CompressedPosParam: the centre and largest half extent of the box around the CPU points.
    // The stored bounding volume is that box for 10,365 of the 10,522 compressed meshes; the other
    // 157 (VFX and gore pieces: VFX_Neon_Metal's is a 3 m box around its glow) only decode to their
    // points with the points' own box.
    Gear::Vec3 center = gpu.boundsCenter, half = gpu.boundsHalf;
    if (!mesh.points.empty()) {
        Gear::Vec3 lowest = mesh.points[0], highest = mesh.points[0];
        for (const Gear::Vec3& point : mesh.points) {
            lowest = {std::min(lowest.x, point.x), std::min(lowest.y, point.y), std::min(lowest.z, point.z)};
            highest = {std::max(highest.x, point.x), std::max(highest.y, point.y), std::max(highest.z, point.z)};
        }

        center = (lowest + highest) * 0.5f;
        half = (highest - lowest) * 0.5f;
    }

    f32 scale = std::max({half.x, half.y, half.z}) / (kCompressedShortMax * kCompressedShortMax);

    out.vertices.resize(gpu.vertexCount);
    if (skinned) out.blend.resize(gpu.vertexCount);

    out.hasColor = layout.color0 >= 0;
    for (u32 i = 0; i < gpu.vertexCount; i++) {
        const u8* vertexBytes = gpu.vertices.data() + size_t(i) * layout.stride;
        Vertex& vertex = out.vertices[i];
        const u8* positionBytes = vertexBytes + layout.position;

        if (layout.compressedPosition) {
            f32 w = f32(beS16(positionBytes + 6)) * scale;
            vertex.position[0] = center.x + f32(beS16(positionBytes)) * w;
            vertex.position[1] = center.y + f32(beS16(positionBytes + 2)) * w;
            vertex.position[2] = center.z + f32(beS16(positionBytes + 4)) * w;
        } else {
            for (int c = 0; c < 3; c++) vertex.position[c] = beF32(positionBytes + kFloatBytes * c);
        }

        if (layout.normal >= 0) {
            for (int c = 0; c < 3; c++) {
                vertex.normal[c] = (f32(vertexBytes[layout.normal + c]) - kByteSignedMid) / kByteSignedMid;
            }
        } else {
            vertex.normal[2] = 1;
        }

        if (layout.tangent >= 0) {
            for (int c = 0; c < 4; c++) {
                vertex.tangent[c] = (f32(vertexBytes[layout.tangent + c]) - kByteSignedMid) / kByteSignedMid;
            }

            vertex.tangent[3] = vertex.tangent[3] < 0 ? -1.0f : 1.0f;
        } else {
            vertex.tangent[0] = 1;
            vertex.tangent[3] = 1;
        }

        for (int c = 0; c < 4; c++) {
            vertex.color[c] = layout.color0 >= 0 ? f32(vertexBytes[layout.color0 + c]) / kByteMax : 1.0f;
        }

        if (skinned) {
            // UBYTE4N weights are byte / 255, FLOAT4 ones big-endian floats (0x4C4AA0 swaps them, not
            // the bytes); the indices are the bytes as stored
            BlendVertex& blendVertex = out.blend[i];
            for (int c = 0; c < 4; c++) {
                blendVertex.weights[c] = layout.floatWeights ? beF32(vertexBytes + layout.blendWeights + 4 * c)
                                                             : f32(vertexBytes[layout.blendWeights + c]) / kByteMax;
                blendVertex.indices[c] = vertexBytes[layout.blendIndices + c];
            }
        }

        int uvOffsets[2] = {layout.uv0, layout.uv1};
        f32* uvDestinations[2] = {vertex.uv0, vertex.uv1};
        for (int u = 0; u < 2; u++) {
            if (uvOffsets[u] < 0) continue;

            const u8* uvBytes = vertexBytes + uvOffsets[u];
            uvDestinations[u][0] = layout.halfUv ? halfToFloat(be16(uvBytes)) : beF32(uvBytes);
            uvDestinations[u][1] = layout.halfUv ? halfToFloat(be16(uvBytes + 2)) : beF32(uvBytes + 4);
        }
    }

    for (u32 index : gpu.indices) {
        if (index >= gpu.vertexCount) return false;
    }

    out.indices = gpu.indices;

    // With a depth batch the last group is the batch, not a part (0x529D70)
    const size_t groupCount = gpu.hasDepthBatch && !gpu.groups.empty() ? gpu.groups.size() - 1 : gpu.groups.size();
    for (size_t i = 0; i < groupCount; i++) {
        const auto& group = gpu.groups[i];
        if (size_t(group.firstIndex) + group.indexCount > out.indices.size()) return false;

        MeshPart part;
        part.firstIndex = group.firstIndex;
        part.indexCount = group.indexCount;

        // The loader replaces 0xFFFFFFFF with the element's material ID (last element if
        // there are more groups than elements).
        if (group.materialId != kGroupElementMaterial) {
            part.materialId = u16(group.materialId);
        } else if (!mesh.elements.empty()) {
            part.materialId = mesh.elements[std::min(i, mesh.elements.size() - 1)].materialId;
        }

        part.depthBatch = i < gpu.depthBatchGroups;
        if (part.indexCount) out.parts.push_back(part);
    }

    return true;
}

}  // namespace

Visual parseVisual(const LyN::Resource::Resource& resource) {
    resource.expectTag("VISU");
    LyN::Resource::Reader reader(resource.data());
    Visual visual;
    u32 type = reader.readU32();

    if (type == u32(VisualType::Lod)) {
        visual.type = VisualType::Lod;
        reader.readU16();  // mu16_VISFlags

        // bounding volume (0x548740: t_Min, t_Max, t_Center, 4 bytes), zero in every file
        reader.skip(kVisualBoundingVolumeBytes);

        // 0x5379E0: u8, then (when it isn't 0) six {f32 distance, visual reference}
        visual.lod.hasLevels = reader.readU8() != 0;
        if (visual.lod.hasLevels) {
            for (int i = 0; i < kLodSetLevelCount; i++) {
                visual.lod.distances[i] = reader.readF32();
                visual.lod.levels[i] = reader.readU32();
            }
        }

        if (!visual.lod.hasLevels || !visual.lod.levels[0]) throw Gear::LoadError("LOD set without a first level");

        return visual;
    }

    if (type != u32(VisualType::Mesh)) throw Gear::LoadError(Gear::format("visual type %u not supported", type));

    visual.mesh.visFlags = reader.readU16();
    reader.skip(kVisualBoundingVolumeBytes);  // bounding volume
    readGeometric(reader, visual.mesh);

    return visual;
}

// The visual's bounding volume (0x528190, +0x10): the stored box or sphere, else the box around
// the points (0xB6FCF0). A mesh whose GPU part isn't read here (readGpu gave up before the volume)
// gets the points' box too, which is what the stored box is for nearly every mesh.
RenderMesh::Volume meshVolume(const GeometricMesh& mesh) {
    RenderMesh::Volume volume;
    if (mesh.hasGpu && mesh.gpu.boundsType == kBoundsTypeBox) {
        volume.center = mesh.gpu.boundsCenter;
        volume.half = mesh.gpu.boundsHalf;
        return volume;
    }

    if (mesh.hasGpu && mesh.gpu.boundsType == kBoundsTypeSphere) {
        volume.sphere = true;
        volume.center = mesh.gpu.boundsCenter;
        volume.radius = mesh.gpu.boundsRadius;
        return volume;
    }

    if (mesh.points.empty()) return volume;

    Gear::Vec3 lowest = mesh.points[0], highest = mesh.points[0];
    for (const Gear::Vec3& point : mesh.points) {
        lowest = {std::min(lowest.x, point.x), std::min(lowest.y, point.y), std::min(lowest.z, point.z)};
        highest = {std::max(highest.x, point.x), std::max(highest.y, point.y), std::max(highest.z, point.z)};
    }

    volume.center = (lowest + highest) * 0.5f;
    volume.half = highest - volume.center;
    return volume;
}

RenderMesh buildRenderMesh(const GeometricMesh& mesh) {
    RenderMesh out;
    constexpr f32 infinity = std::numeric_limits<f32>::infinity();
    out.boundsMin = {infinity, infinity, infinity};
    out.boundsMax = {-infinity, -infinity, -infinity};

    // A skinned mesh is drawn from its CPU mesh here, as before the skins were read (the exe draws
    // one no skeleton bound with an identity palette, 0x5198C0, at its object's matrix: the same
    // bind pose); buildSkinnedRenderMesh is the skinned draws' (docs/formats/visual.md)
    if (mesh.hasGpu && !mesh.skin && buildFromGpu(mesh, out)) {
        for (const Vertex& vertex : out.vertices) {
            out.boundsMin = {std::min(out.boundsMin.x, vertex.position[0]),
                             std::min(out.boundsMin.y, vertex.position[1]),
                             std::min(out.boundsMin.z, vertex.position[2])};
            out.boundsMax = {std::max(out.boundsMax.x, vertex.position[0]),
                             std::max(out.boundsMax.y, vertex.position[1]),
                             std::max(out.boundsMax.z, vertex.position[2])};
        }

        out.volume = meshVolume(mesh);
        return out;
    }

    out = RenderMesh{};
    out.boundsMin = {infinity, infinity, infinity};
    out.boundsMax = {-infinity, -infinity, -infinity};
    out.volume = meshVolume(mesh);

    for (const Element& element : mesh.elements) {
        std::unordered_map<u64, u32> remap;
        MeshPart part;
        part.firstIndex = u32(out.indices.size());
        part.materialId = element.materialId;
        for (const Triangle& triangle : element.triangles) {
            for (int c = 0; c < 3; c++) {
                u16 pointIndex = triangle.point[c];
                u16 uvIndex = mesh.uv1.empty() ? 0 : triangle.uv[c];
                u16 normalIndex = mesh.normals.empty() ? 0 : triangle.normal[c];

                if (pointIndex >= mesh.points.size() || (!mesh.uv1.empty() && uvIndex >= mesh.uv1.size()) ||
                    (!mesh.normals.empty() && normalIndex >= mesh.normals.size())) {
                    throw Gear::LoadError("triangle index out of range");
                }

                u16 tangentIndex = mesh.tangents.empty() ? 0 : triangle.tangent[c];
                u16 binormalIndex = mesh.binormals.empty() ? 0 : triangle.binormal[c];
                u64 key = u64(pointIndex) | (u64(uvIndex) << kKeyUvShift) | (u64(normalIndex) << kKeyNormalShift) |
                          (u64(tangentIndex) << kKeyTangentShift);
                auto [entry, inserted] = remap.try_emplace(key, u32(out.vertices.size()));

                if (inserted) {
                    Vertex vertex{};
                    Gear::Vec3 position = mesh.points[pointIndex];
                    vertex.position[0] = position.x;
                    vertex.position[1] = position.y;
                    vertex.position[2] = position.z;

                    Gear::Vec3 normal = mesh.normals.empty() ? Gear::Vec3{0, 0, 1} : mesh.normals[normalIndex];
                    vertex.normal[0] = normal.x;
                    vertex.normal[1] = normal.y;
                    vertex.normal[2] = normal.z;
                    vertex.tangent[0] = 1;
                    vertex.tangent[3] = 1;
                    if (tangentIndex < mesh.tangents.size()) {
                        Gear::Vec3 tangent = mesh.tangents[tangentIndex];
                        vertex.tangent[0] = tangent.x;
                        vertex.tangent[1] = tangent.y;
                        vertex.tangent[2] = tangent.z;
                        if (binormalIndex < mesh.binormals.size()) {
                            vertex.tangent[3] =
                                Gear::dot(Gear::cross(normal, tangent), mesh.binormals[binormalIndex]) < 0 ? -1.0f
                                                                                                           : 1.0f;
                        }
                    }

                    if (!mesh.uv1.empty()) {
                        vertex.uv0[0] = mesh.uv1[uvIndex].x;
                        vertex.uv0[1] = mesh.uv1[uvIndex].y;
                    }

                    out.vertices.push_back(vertex);
                    out.boundsMin = {std::min(out.boundsMin.x, position.x), std::min(out.boundsMin.y, position.y),
                                     std::min(out.boundsMin.z, position.z)};
                    out.boundsMax = {std::max(out.boundsMax.x, position.x), std::max(out.boundsMax.y, position.y),
                                     std::max(out.boundsMax.z, position.z)};
                }

                out.indices.push_back(entry->second);
            }
        }

        part.indexCount = u32(out.indices.size()) - part.firstIndex;
        if (part.indexCount) out.parts.push_back(part);
    }

    return out;
}

RenderMesh buildSkinnedRenderMesh(const GeometricMesh& mesh) {
    RenderMesh out;
    if (!mesh.skin || !mesh.hasGpu || !buildFromGpu(mesh, out, true)) return RenderMesh{};

    constexpr f32 infinity = std::numeric_limits<f32>::infinity();
    out.boundsMin = {infinity, infinity, infinity};
    out.boundsMax = {-infinity, -infinity, -infinity};
    for (const Vertex& vertex : out.vertices) {
        out.boundsMin = {std::min(out.boundsMin.x, vertex.position[0]), std::min(out.boundsMin.y, vertex.position[1]),
                         std::min(out.boundsMin.z, vertex.position[2])};
        out.boundsMax = {std::max(out.boundsMax.x, vertex.position[0]), std::max(out.boundsMax.y, vertex.position[1]),
                         std::max(out.boundsMax.z, vertex.position[2])};
    }

    out.volume = meshVolume(mesh);
    return out;
}

// zd_VIS_LoadCallback (0x7DCEB0). Every .vii in the game is version 40 and reads to its end.
VisualInstance parseVisualInstance(const LyN::Resource::Resource& resource) {
    resource.expectTag("VIS");
    const u32 version = resource.version();
    if (version < kVisualInstanceMinVersion || version > kVisualInstanceMaxVersion) {
        throw Gear::LoadError(Gear::format("visual instance version %u not supported", version));
    }

    LyN::Resource::Reader reader(resource.data());
    VisualInstance instance;
    instance.modifierFlags = readModifierHeader(reader).flags;  // zd_FileHeader
    instance.drawMask = reader.readU32();
    instance.visualKey = reader.readU32();
    instance.materialListKey = reader.readU32();
    instance.zList = reader.readU8();
    instance.lightMask = reader.readU8();  // mu8_LightMask
    instance.postRenderMask = reader.readU8();  // mu8_PostRenderMask
    if (version > kInstanceLightmapGroupAboveVersion) instance.lightmapGroup = reader.readU8();

    reader.skip(kInstanceColorObjectBytes + kInstanceFloatBytes);  // mu32_ColorObject, a float (+0xA4)
    instance.farCullFactor = reader.readF32();  // +0xA8 mf32_AutoFarCullDistFactor
    if (version > kInstanceDepthFactorAboveVersion) instance.depthFactor = reader.readF32();  // +0xAC

    // viewportVisibilityFlags (+0x88)
    if (version > kInstanceViewportAboveVersion) instance.viewportVisibility = reader.readU32();

    if (version < kInstanceOldFieldsBelowVersion) reader.skip(kInstanceOldFieldsBytes);

    // u32_LightmapVersion
    if (reader.readU32() != 0) reader.skip(kInstanceLightmapVersionBytes);

    reader.skip(kInstanceSpecBytes);  // f32_Value, mf32_LMMul, mu32_SpecFlags

    // useSortingPlane: position, normal, priority
    if (reader.readU32() != 0) reader.skip(kInstanceSortingPlaneBytes);

    // sdw
    if (reader.readU32() != 0) {
        u32 shadowVersion = reader.readU32();
        if (shadowVersion != 0) {
            reader.skip(kShadowLeadBytes);
            if (shadowVersion > kShadowExtraAboveVersion) reader.skip(kShadowExtraBytes);

            reader.skip(kShadowMidBytes);
            if (shadowVersion < kShadowOldBelowVersion) reader.skip(kShadowOldBytes);

            reader.skip(kShadowWordBytes);
            if (shadowVersion == kShadowVersion3) reader.skip(kShadowVersion3Bytes);

            reader.skip(kShadowTailBytes);
        }

        reader.skip(kShadowEndBytes);
    }

    instance.instanceFlags = reader.readU32();
    if (instance.instanceFlags & kInstanceFlagsClearTrigger) instance.instanceFlags &= kInstanceFlagsKeepMask;

    reader.skip(kInstanceEditorFlagsBytes);  // mu32_EditorDrawFlags
    for (f32& extra : instance.extra) extra = reader.readF32();

    instance.instanceColor = reader.readU32();
    instance.colors[0] = reader.readU32();
    instance.colors[1] = reader.readU32();

    // Then (version > 0x1A) the extension list; no shipped .vii has one.
    return instance;
}

f32 cullDistance(const RenderMesh::Volume* volume, const Gear::Mat4& itemMatrix, f32 factor) {
    // The exe's products and sums (mulss, addss) each round: no fused multiply-add, which would move a distance by an
    // ulp and the order of two items of nearly one distance with it (the sector arrays sort by it, SectorItems.h)
#pragma clang fp contract(off)
    if (!volume) return kCullDistanceDefault;  // 0x4D1D70: no volume, nothing is made

    const f32 radius = volume->sphere ? volume->radius : Gear::length(volume->half);  // vt+0x44: 0xB70B40
    f32 widest = 0;  // the largest of the three axes' squared lengths, then its root
    for (int axis = 0; axis < 3; axis++) {
        const f32 x = itemMatrix.m[axis * kMatrixRowStride];
        const f32 y = itemMatrix.m[axis * kMatrixRowStride + 1];
        const f32 z = itemMatrix.m[axis * kMatrixRowStride + 2];
        const f32 squared = x * x + y * y + z * z;

        if (widest - squared < 0.0f) widest = squared;
    }

    return std::sqrt(widest) * (radius * kCullDistancePerRadius) * factor;
}

void VisualInstance::instanceColorRgba(f32 out[4]) const {
    for (int c = 0; c < kInstanceColorChannelCount; c++) {
        out[c] = f32((instanceColor >> (kInstanceColorChannelBits * c)) & kByteMask) / kByteMax;
    }
}

}  // namespace LyN::K3D
