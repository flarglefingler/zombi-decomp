#include "K3D/Textures.h"

#include <algorithm>
#include <cmath>

// Textures (source): the parsers of the .tex / .tdt / .lml files, the pixel format helpers, the texture projector's
// frame and texture matrix, and the projector manager's commands (the parts below, in this order).
// Was: texture.h / texture.cpp, lightmap.h / lightmap.cpp, texture_projector.h / texture_projector.cpp,
// texture_projector_manager.h / texture_projector_manager.cpp.
// Specified in docs/formats/material.md, docs/formats/lighting.md and docs/gameplay/gore.md 6.3.

namespace LyN::K3D {

namespace {

// Block-compressed formats: texels in blocks of 4 x 4, DXT1 and BC4 at 8 bytes a block, the others at 16
constexpr u32 kBlockEdgeTexels = 4;
constexpr u32 kSmallBlockBytes = 8;
constexpr u32 kLargeBlockBytes = 16;

// Bytes a texel takes in the formats that are not block-compressed
constexpr u32 kA8R8G8B8BytesPerPixel = 4;
constexpr u32 kA8L8BytesPerPixel = 2;
constexpr u32 kL8BytesPerPixel = 1;

// The .tex file (tag TEX_) of zd_TEX_Load (0x54E8E0)
constexpr const char* kTexTag = "TEX_";
constexpr u32 kTexMinVersion = 16;  // the oldest shipped version (FONTS.mat's RGH page, HUD_Scan_DA.tex)
constexpr u32 kTexFifthSkippedWordVersion = 16;  // versions above it have one more skipped u32
constexpr size_t kTexSamplerSettingsBytes = 2;  // two u8 sampler settings (version >= 16)
constexpr size_t kTexSkippedBytesAfterFormat = 1 + 1 + 1;  // u8, skipped byte, skipped byte (version > 12)
constexpr size_t kTexOptionalKeyBytes = 4 + 4 + 2;  // optional key (callback 0x54EFF0), u32, u16
constexpr size_t kTexSkippedWordsBytes = 16;  // four skipped u32, plus one more for version > 16
constexpr size_t kTexFifthSkippedWordBytes = 4;  // the fifth, for version > 16

// [I] Flags of a .tex whose meaning is untraced: the loader skips the bytes they bring
constexpr u32 kTexFlagSkipsFiveBytes = 0x1;
constexpr size_t kTexFlagSkipsFiveBytesSize = 5;
constexpr u32 kTexFlagSkipsEightBytes = 0x1000000;
constexpr size_t kTexFlagSkipsEightBytesSize = 8;

// The animated texture (flag 0x8): the registered animation class's loader, type 1 at 0x4DA240
constexpr u32 kTexFlagAnimated = 0x8;
constexpr u32 kAnimationTypeVideo = 1;  // the only type supported: a Bink reference
constexpr u32 kAnimationMinVersion = 3;  // the type-1 loader reads version 3
constexpr size_t kAnimationTwoFloat4Bytes = 32;  // the type-1 animation's two float4s

// The .tdt file (tag TDT_): the layout was worked out from all the shipped files
constexpr const char* kTdtTag = "TDT_";
constexpr size_t kTdtLeadingWordBytes = 4;  // always 2
constexpr size_t kTdtSkippedBytes = 2;
constexpr size_t kTdtRepeatedFormatBytes = 1;  // the format again
constexpr u8 kTdtKindFlat = 1;  // one face
constexpr u8 kTdtKindCube = 6;  // a cube map: six faces
constexpr u32 kCubeFaces = 6;

// The lightmap list (.lml, tag LML): the 18-byte modifier header, then the entry count
constexpr const char* kLmlTag = "LML";
constexpr u32 kModifierHeaderMagic = 0xC0DEC0DE;
constexpr size_t kModifierHeaderRestBytes = 14;  // the header's bytes after the magic

// The RNM lightmaps' slots, the visual instance's lightmap table index (0x4D2360): 1 to 3
constexpr u16 kFirstRnmSlot = 1;
constexpr u16 kLastRnmSlot = 3;

// Matrices as the DLL keeps them: 16 elements in four rows; the identity has its ones every fifth element
constexpr int kMatrixElements = 16;
constexpr int kDiagonalStride = 5;

// A projector's lookup in the sectors (0x4A2EC0): every layer of sectors, mask 0xFF
constexpr u8 kAllSectorLayers = 0xFF;

// The stored format code of every format this loader knows (the PixelFormat values)
bool knownFormat(u8 code) {
    switch (code) {
        case u8(PixelFormat::A8R8G8B8):
        case u8(PixelFormat::DXT1):
        case u8(PixelFormat::DXT3):
        case u8(PixelFormat::DXT5):
        case u8(PixelFormat::L8):
        case u8(PixelFormat::A8L8):
        case u8(PixelFormat::BC4):
        case u8(PixelFormat::BC5):
            return true;
        default:
            return false;
    }
}

Gear::Vec3 unit(Gear::Vec3 vector) {  // 0x498B70 / 0x498C00: a zero vector stays zero
    const f32 length = std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
    if (length == 0.0f) return {};
    const f32 inverseLength = 1.0f / length;
    return {vector.x * inverseLength, inverseLength * vector.y, vector.z * inverseLength};
}

Gear::Vec3 crossRows(Gear::Vec3 lhs, Gear::Vec3 rhs) {  // 0x498B10: lhs × rhs
    return {lhs.y * rhs.z - rhs.y * lhs.z, rhs.x * lhs.z - lhs.x * rhs.z, rhs.y * lhs.x - lhs.y * rhs.x};
}

// A 4x4 in the DLL's rows (m[4 i + j]: row i, column j), in double
struct Rows {
    double m[kMatrixElements];
};

Rows mul(const Rows& lhs, const Rows& rhs) {
    Rows product{};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            double sum = 0;
            for (int k = 0; k < 4; k++) sum += lhs.m[4 * i + k] * rhs.m[4 * k + j];
            product.m[4 * i + j] = sum;
        }

    return product;
}

// 0x478470: the general inverse (the identity when the determinant is 0). `m` is the matrix in rows (m[4 i + j]), the
// formulas are the cofactors of its elements: adjugate[4 i + j] is the cofactor of element (j, i).
Rows inverse(const Rows& matrix) {
    const double* m = matrix.m;
    double adjugate[kMatrixElements];
    adjugate[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
                  m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    adjugate[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
                  m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    adjugate[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
                  m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    adjugate[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
                   m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    adjugate[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
                  m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    adjugate[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
                  m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    adjugate[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
                  m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    adjugate[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
                   m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    adjugate[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] +
                  m[13] * m[2] * m[7] - m[13] * m[3] * m[6];

    adjugate[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
                  m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    adjugate[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
                   m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    adjugate[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
                   m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    adjugate[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] -
                  m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    adjugate[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] +
                  m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    adjugate[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] -
                   m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    adjugate[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] +
                   m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    const double determinant = m[0] * adjugate[0] + m[1] * adjugate[4] + m[2] * adjugate[8] + m[3] * adjugate[12];
    Rows result{};
    if (determinant == 0.0) {
        for (int i = 0; i < 4; i++) result.m[kDiagonalStride * i] = 1;
        return result;
    }

    for (int i = 0; i < kMatrixElements; i++) result.m[i] = adjugate[i] / determinant;
    return result;
}

}  // namespace

bool isBlockCompressed(PixelFormat format) {
    switch (format) {
        case PixelFormat::DXT1:
        case PixelFormat::DXT3:
        case PixelFormat::DXT5:
        case PixelFormat::BC4:
        case PixelFormat::BC5:
            return true;
        default:
            return false;
    }
}

u32 blockBytes(PixelFormat format) {
    return (format == PixelFormat::DXT1 || format == PixelFormat::BC4) ? kSmallBlockBytes : kLargeBlockBytes;
}

u32 bytesPerPixel(PixelFormat format) {
    switch (format) {
        case PixelFormat::A8R8G8B8:
            return kA8R8G8B8BytesPerPixel;
        case PixelFormat::A8L8:
            return kA8L8BytesPerPixel;
        case PixelFormat::L8:
            return kL8BytesPerPixel;
        default:
            return 0;
    }
}

size_t levelSize(PixelFormat format, u32 width, u32 height) {
    if (isBlockCompressed(format)) {
        return size_t(std::max(1u, (width + kBlockEdgeTexels - 1) / kBlockEdgeTexels)) *
               std::max(1u, (height + kBlockEdgeTexels - 1) / kBlockEdgeTexels) * blockBytes(format);
    }

    return size_t(width) * height * bytesPerPixel(format);
}

// zd_TEX_Load (0x54E8E0) + zd_TEX_LoadImageDesc (0x54E730), the paths of versions 16 to 19 (16: without
// the fifth skipped u32; the shipped version-16 textures: FONTS.mat's RGH page, HUD_Scan_DA.tex, whose
// glyphs the minimap's sonar dots draw)
TextureDesc parseTex(const LyN::Resource::Resource& resource) {
    resource.expectTag(kTexTag);
    u32 version = resource.version();
    if (version < kTexMinVersion) throw Gear::LoadError(Gear::format("texture version %u not supported", version));
    LyN::Resource::Reader reader(resource.data());
    TextureDesc desc;
    desc.flags = reader.readU32();
    reader.skip(kTexSamplerSettingsBytes);
    desc.width = reader.readU16();
    desc.height = reader.readU16();
    desc.format = reader.readU8();
    reader.skip(kTexSkippedBytesAfterFormat);

    desc.addressU = reader.readU8();  // +0x4E
    desc.addressV = reader.readU8();  // +0x4F
    reader.skip(kTexOptionalKeyBytes);
    reader.skip(kTexSkippedWordsBytes + (version > kTexFifthSkippedWordVersion ? kTexFifthSkippedWordBytes : 0));
    if (desc.flags & kTexFlagSkipsFiveBytes) reader.skip(kTexFlagSkipsFiveBytesSize);
    if (desc.flags & kTexFlagAnimated) {
        // 0x54E8E0 calls the registered animation class's vt+0x14. The type-1 loader
        // at 0x4DA240 reads version 3, the resolved Bink reference, and two float4s.
        u32 kind = reader.readU32();
        if (kind != kAnimationTypeVideo) throw Gear::LoadError("animated texture type not supported");
        u32 animationVersion = reader.readU32();
        if (animationVersion < kAnimationMinVersion) {
            throw Gear::LoadError("old animated texture version not supported");
        }

        desc.videoKey = reader.readU32();
        reader.skip(kAnimationTwoFloat4Bytes);
    }

    if (desc.flags & kTexFlagSkipsEightBytes) reader.skip(kTexFlagSkipsEightBytesSize);
    for (f32& value : desc.colorScale) value = reader.readF32();
    for (f32& value : desc.colorOffset) value = reader.readF32();
    desc.tdtKey = reader.readU32();

    return desc;
}

// Layout worked out from all 25,306 .tdt files (see tools/zombi/texture.py).
TextureData parseTdt(const LyN::Resource::Resource& resource) {
    resource.expectTag(kTdtTag);
    LyN::Resource::Reader reader(resource.data());
    reader.skip(kTdtLeadingWordBytes);
    u8 format = reader.readU8();
    u8 mips = reader.readU8();
    reader.skip(kTdtSkippedBytes);
    reader.skip(kTdtRepeatedFormatBytes);
    u8 kind = reader.readU8();
    u32 width = reader.readU16();
    u32 height = reader.readU16();

    if (!knownFormat(format)) throw Gear::LoadError(Gear::format("texture format %u not supported", format));
    if (kind != kTdtKindFlat && kind != kTdtKindCube) {
        throw Gear::LoadError(Gear::format("texture kind %u not supported", kind));
    }

    // Every level after the first carries its size, including each cube face's first level.
    TextureData texture;
    texture.format = PixelFormat(format);
    texture.faces = kind == kTdtKindCube ? kCubeFaces : 1;
    texture.mips = mips;
    for (u32 face = 0; face < texture.faces; face++) {
        for (u8 i = 0; i < mips; i++) {
            if (face > 0 || i > 0) {
                width = reader.readU16();
                height = reader.readU16();
            }

            size_t size = levelSize(texture.format, width, height);
            const u8* pixels = reader.take(size);
            texture.levels.push_back({width, height, std::vector<u8>(pixels, pixels + size)});
        }
    }

    if (reader.remaining() != 0) throw Gear::LoadError("unparsed bytes after texture levels");
    return texture;
}

// Header: the 18-byte modifier header, u32 entry count. Entries are variable-length:
// {u32 .vii key, u16 texture count (1 lightmap, 3 RNM), u16 width, u16 height,
//  count x {u16 slot, u32 .tex key}}. Every .vii and .tex key is also in the reference table.
LightmapList parseLightmapList(const LyN::Resource::Resource& resource) {
    resource.expectTag(kLmlTag);
    LyN::Resource::Reader reader(resource.data());
    if (reader.readU32() != kModifierHeaderMagic) throw Gear::LoadError("lightmap list without 0xC0DEC0DE header");
    reader.skip(kModifierHeaderRestBytes);
    u32 count = reader.readU32();
    LightmapList list;
    for (u32 i = 0; i < count; i++) {
        u32 vii = reader.readU32();
        LightmapEntry entry;
        entry.type = reader.readU16();
        entry.width = reader.readU16();
        entry.height = reader.readU16();
        if (entry.type != kLightmapPlainTextures && entry.type != kLightmapRnmTextures) {
            throw Gear::LoadError(Gear::format("lightmap entry %u: %u textures", i, entry.type));
        }

        // The slot is the visual instance's lightmap table index (0x4D2360): 0 for a plain lightmap, 1 to 3
        // for the RNM set, listed in the file in either order of the first two
        u32 seen = 0;
        for (u16 t = 0; t < entry.type; t++) {
            const u16 slot = reader.readU16();
            const u32 textureKey = reader.readU32();
            if (entry.type == kLightmapPlainTextures) {
                entry.textureKey = textureKey;
                continue;
            }

            if (slot < kFirstRnmSlot || slot > kLastRnmSlot || (seen & (1u << slot)))
                throw Gear::LoadError(Gear::format("lightmap entry %u: RNM slot %u", i, slot));
            seen |= 1u << slot;
            entry.rnmKeys[slot - 1] = textureKey;
        }

        if (entry.type == kLightmapRnmTextures) entry.textureKey = entry.rnmKeys[0];
        list[vii] = entry;
    }

    if (reader.remaining() != 0) {
        throw Gear::LoadError(Gear::format("%zu bytes after the lightmap entries", reader.remaining()));
    }

    return list;
}

Gear::Mat4 projectorMatrix(const TextureProjectorDesc& desc) {
    Gear::Mat4 matrix;
    const Gear::Vec3 dir = unit(desc.direction);
    if (desc.matrix[15] == 0.0f) {
        // 0xB63390(dir, (0, 0, 1) DAT_00DB9350): Z the direction, Y up, X = Y × Z (Y.x + 1 when
        // that's within 1e-7 of zero), normalised, Y = Z × X
        const Gear::Vec3 z = dir;
        Gear::Vec3 y{0, 0, 1};
        Gear::Vec3 x = crossRows(y, z);

        if (std::fabs(x.x) <= 1e-7f && std::fabs(x.y) <= 1e-7f && std::fabs(x.z) <= 1e-7f) {
            y.x = y.x + 1.0f;
            x = crossRows(y, z);
        }

        x = unit(x);
        y = crossRows(z, x);

        // 0xB63EA0(roll, dir): the axis in the frame's own axes (0x4792C0, 0x479230), normalised,
        // its quaternion's rotation (0xB62C90) applied before the frame (0x4B0EE0)
        const Gear::Vec3 axis = unit({x.x * dir.x + x.y * dir.y + x.z * dir.z, y.x * dir.x + y.y * dir.y + y.z * dir.z,
                                      z.x * dir.x + z.y * dir.y + z.z * dir.z});
        const f32 halfRoll = desc.roll * 0.5f;
        const f32 sine = std::sin(halfRoll);
        const f32 cosine = std::cos(halfRoll);
        const f32 qx = axis.x * sine;
        const f32 qy = axis.y * sine;
        const f32 qz = axis.z * sine;
        const f32 rotation[9] = {1.0f - (qy * qy * 2.0f + qz * qz * 2.0f), qx * qy * 2.0f + cosine * qz * 2.0f,
                                 qx * qz * 2.0f - cosine * qy * 2.0f,      qx * qy * 2.0f - cosine * qz * 2.0f,
                                 1.0f - (qx * qx * 2.0f + qz * qz * 2.0f), qy * qz * 2.0f + cosine * qx * 2.0f,
                                 qx * qz * 2.0f + cosine * qy * 2.0f,      qy * qz * 2.0f - cosine * qx * 2.0f,
                                 1.0f - (qx * qx * 2.0f + qy * qy * 2.0f)};
        const Gear::Vec3 axes[3] = {x, y, z};

        for (int i = 0; i < 3; i++) {
            const Gear::Vec3 row =
                axes[0] * rotation[3 * i] + axes[1] * rotation[3 * i + 1] + axes[2] * rotation[3 * i + 2];
            matrix.m[4 * i] = row.x;
            matrix.m[4 * i + 1] = row.y;
            matrix.m[4 * i + 2] = row.z;
            matrix.m[4 * i + 3] = 0;
        }

        // The origin row
        matrix.m[12] = desc.origin.x;
        matrix.m[13] = desc.origin.y;
        matrix.m[14] = desc.origin.z;
        matrix.m[15] = 1;
    } else {
        for (int i = 0; i < kMatrixElements; i++) matrix.m[i] = desc.matrix[i];
    }

    return matrix;
}

void TextureProjector::fill(const TextureProjectorDesc& desc) {
    // 0x523F20
    matrix = projectorMatrix(desc);
    texture = desc.texture;  // 0x523370 (the texture object, resolved by key)
    halfWidth = desc.width * 0.5f;
    halfHeight = desc.height * 0.5f;
    nearPlane = desc.nearPlane;
    farPlane = desc.farPlane;
    fadeFraction = desc.fadeFraction;
    lifetime = desc.lifetime;
    fadeTime = desc.fadeTime;
    spotAttenuation = desc.spotAttenuation;
    spotId = desc.spotId;
    alpha = desc.alpha;
    textureMatrixBuild();  // 0x5233D0
}

void TextureProjector::textureMatrixBuild() {
    // 0x522920: inverse(matrix) (0x478470) × the box's orthographic projection (0xB63A40) × the
    // bias (u = 0.5x + 0.5, v = 0.5y + 0.5, w = 2z − 1), in rows (0x478AA0)
    Rows world{};
    for (int i = 0; i < kMatrixElements; i++) world.m[i] = matrix.m[i];

    // The box's edges: x from -halfWidth to halfWidth, y from -halfHeight to halfHeight, z from near to far
    const double left = -halfWidth;
    const double right = halfWidth;
    const double bottom = -halfHeight;
    const double top = halfHeight;
    const double nearDepth = nearPlane;
    const double farDepth = farPlane;
    Rows ortho{};

    ortho.m[0] = 2.0 / (right - left);
    ortho.m[5] = 2.0 / (top - bottom);
    ortho.m[10] = 1.0 / (farDepth - nearDepth);
    ortho.m[12] = (left + right) / (left - right);
    ortho.m[13] = (top + bottom) / (bottom - top);
    ortho.m[14] = nearDepth / (nearDepth - farDepth);
    ortho.m[15] = 1.0;
    Rows bias{};
    bias.m[0] = 0.5;
    bias.m[5] = 0.5;
    bias.m[10] = 2.0;
    bias.m[12] = 0.5;
    bias.m[13] = 0.5;
    bias.m[14] = -1.0;
    bias.m[15] = 1.0;
    const Rows worldToTextureRows = mul(mul(inverse(world), ortho), bias);
    for (int i = 0; i < kMatrixElements; i++) worldToTexture.m[i] = f32(worldToTextureRows.m[i]);
}

WorldBox TextureProjector::worldBox() const {
    const Gear::Vec3 xAxis{matrix.m[0], matrix.m[1], matrix.m[2]};
    const Gear::Vec3 yAxis{matrix.m[4], matrix.m[5], matrix.m[6]};
    const Gear::Vec3 zAxis{matrix.m[8], matrix.m[9], matrix.m[10]};
    const Gear::Vec3 origin{matrix.m[12], matrix.m[13], matrix.m[14]};
    const f32 halfDepth = (farPlane - nearPlane) * 0.5f;
    WorldBox box;

    box.center = origin + zAxis * ((nearPlane + farPlane) * 0.5f);
    box.axes = {xAxis * halfWidth, yAxis * halfHeight, zAxis * halfDepth};
    box.oriented = true;
    box.half = {std::fabs(box.axes[0].x) + std::fabs(box.axes[1].x) + std::fabs(box.axes[2].x),
                std::fabs(box.axes[0].y) + std::fabs(box.axes[1].y) + std::fabs(box.axes[2].y),
                std::fabs(box.axes[0].z) + std::fabs(box.axes[1].z) + std::fabs(box.axes[2].z)};

    return box;
}

TextureProjector* TextureProjectorManager::find(i32 id) {
    auto it = projectors_.find(id);
    return it == projectors_.end() ? nullptr : &it->second;
}

void TextureProjectorManager::place(TextureProjector& projector) const {
    // 0x523970: the visibility manager's vt+0x98 (0x47E350 -> 0x4A2EC0: world 0, mask 0xFF, the box at
    // the projector's transform, at most 8 sectors; none: sector 0), then its vt+0x48 (the item
    // registered in them)
    if (!sectors_ || sectors_->empty()) {
        projector.sectors = SectorList{};
        return;
    }

    const WorldBox box = projector.worldBox();
    projector.sectors = sectors_->objectSectors(kAllSectorLayers, {}, &box, false, box.center);
}

i32 TextureProjectorManager::create(const TextureProjectorDesc* desc) {
    // 0x5238A0 -> command 0 -> 0x523970: a new projector (0x522330), its creation time (the render's
    // +0x33C), filled (0x523F20), added to the map (0x523450) and registered in its sectors
    const i32 id = next_++;
    if (!desc) return -1;
    TextureProjector projector;
    projector.id = id;
    projector.created = clock_;
    projector.fill(*desc);
    place(projector);
    projectors_[id] = projector;

    return desc->lifetime == 0.0f ? id : -1;
}

void TextureProjectorManager::release(i32 id, i32 now) {
    // 0x523D60 (now) / command 1 -> 0x523E20: out of its sectors (the visibility manager's
    // vt+0x48(item, 0, 0)), erased (0x523650), deleted
    (void)now;
    projectors_.erase(id);
}

void TextureProjectorManager::update(i32 id, const TextureProjectorDesc* desc) {
    // command 2: 0x523F20 on the projector when it exists; its sectors stay
    if (TextureProjector* projector = find(id); projector && desc) projector->fill(*desc);
}

void TextureProjectorManager::sizeSet(i32 id, const f32* size) {
    // command 3 -> 0x523C40: the half sizes, the volume and the texture matrix ([I] the exe writes
    // through a null projector for an unknown id: nothing here)
    TextureProjector* projector = find(id);
    if (!projector || !size) return;
    projector->halfWidth = size[0] * 0.5f;
    projector->halfHeight = size[1] * 0.5f;
    projector->textureMatrixBuild();
}

void TextureProjectorManager::matrixSet(i32 id, const Gear::Mat4* matrix) {
    // command 4 -> 0x4C2B00: the matrix only; the texture matrix isn't rebuilt
    if (TextureProjector* projector = find(id); projector && matrix) projector->matrix = *matrix;
}

void TextureProjectorManager::farSet(i32 id, f32 farPlane) {
    // command 5 -> 0x523D10: the far plane, the volume and the texture matrix
    if (TextureProjector* projector = find(id)) {
        projector->farPlane = farPlane;
        projector->textureMatrixBuild();
    }
}

void TextureProjectorManager::alphaSet(i32 id, f32 alpha) {
    // command 6 -> 0x523AD0: +0xEC
    if (TextureProjector* projector = find(id)) projector->alpha = alpha;
}

std::vector<TextureProjector> TextureProjectorManager::projectors() const {
    std::vector<TextureProjector> out;
    out.reserve(projectors_.size());
    for (const auto& [id, projector] : projectors_) out.push_back(projector);
    return out;
}

}  // namespace LyN::K3D
