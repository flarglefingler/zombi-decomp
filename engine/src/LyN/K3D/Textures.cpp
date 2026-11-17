#include "K3D/Textures.h"

#include <algorithm>
#include <cmath>

// Textures (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   texture.cpp                        (no class of its own)
//   lightmap.cpp                       (no class of its own)
//   texture_projector.cpp              (no class of its own)
//   texture_projector_manager.cpp      (no class of its own)

namespace LyN::K3D {

bool isBlockCompressed(PixelFormat f) {
    switch (f) {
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

u32 blockBytes(PixelFormat f) { return (f == PixelFormat::DXT1 || f == PixelFormat::BC4) ? 8 : 16; }

u32 bytesPerPixel(PixelFormat f) {
    switch (f) {
        case PixelFormat::A8R8G8B8:
            return 4;
        case PixelFormat::A8L8:
            return 2;
        case PixelFormat::L8:
            return 1;
        default:
            return 0;
    }
}

size_t levelSize(PixelFormat f, u32 w, u32 h) {
    if (isBlockCompressed(f)) return size_t(std::max(1u, (w + 3) / 4)) * std::max(1u, (h + 3) / 4) * blockBytes(f);
    return size_t(w) * h * bytesPerPixel(f);
}

static bool knownFormat(u8 code) {
    switch (code) {
        case 0:
        case 9:
        case 10:
        case 11:
        case 18:
        case 19:
        case 31:
        case 32:
            return true;
        default:
            return false;
    }
}

// zd_TEX_Load (0x54E8E0) + zd_TEX_LoadImageDesc (0x54E730), the paths of versions 16 to 19 (16: without
// the fifth skipped u32; the shipped version-16 textures: FONTS.mat's RGH page, HUD_Scan_DA.tex, whose
// glyphs the minimap's sonar dots draw)
TextureDesc parseTex(const LyN::Resource::Resource& resource) {
    resource.expectTag("TEX_");
    u32 version = resource.version();
    if (version < 16) throw Gear::LoadError(Gear::format("texture version %u not supported", version));
    LyN::Resource::Reader r(resource.data());
    TextureDesc d;
    d.flags = r.readU32();
    r.skip(2);  // two u8 sampler settings (version >= 16)
    d.width = r.readU16();
    d.height = r.readU16();
    d.format = r.readU8();
    r.skip(1 + 1 + 1);  // u8, skipped byte, skipped byte (version > 12)

    d.addressU = r.readU8();  // +0x4E
    d.addressV = r.readU8();  // +0x4F
    r.skip(4 + 4 + 2);  // optional key (callback 0x54EFF0), u32, u16
    r.skip(16 + (version > 16 ? 4 : 0));  // four skipped u32, plus one more for version > 16
    if (d.flags & 0x1) r.skip(5);
    if (d.flags & 0x8) {
        // 0x54E8E0 calls the registered animation class's vt+0x14. The type-1 loader
        // at 0x4DA240 reads version 3, the resolved Bink reference, and two float4s.
        u32 kind = r.readU32();
        if (kind != 1) throw Gear::LoadError("animated texture type not supported");
        u32 animationVersion = r.readU32();
        if (animationVersion < 3) throw Gear::LoadError("old animated texture version not supported");
        d.videoKey = r.readU32();
        r.skip(32);  // the type-1 animation's two float4s
    }

    if (d.flags & 0x1000000) r.skip(8);
    for (f32& v : d.colorScale) v = r.readF32();
    for (f32& v : d.colorOffset) v = r.readF32();
    d.tdtKey = r.readU32();

    return d;
}

// Layout worked out from all 25,306 .tdt files (see tools/zombi/texture.py).
TextureData parseTdt(const LyN::Resource::Resource& resource) {
    resource.expectTag("TDT_");
    LyN::Resource::Reader r(resource.data());
    r.skip(4);  // always 2
    u8 format = r.readU8();
    u8 mips = r.readU8();
    r.skip(2);
    r.skip(1);  // format again
    u8 kind = r.readU8();
    u32 w = r.readU16();
    u32 h = r.readU16();

    if (!knownFormat(format)) throw Gear::LoadError(Gear::format("texture format %u not supported", format));
    if (kind != 1 && kind != 6) throw Gear::LoadError(Gear::format("texture kind %u not supported", kind));

    // Every level after the first carries its size, including each cube face's first level.
    TextureData t;
    t.format = PixelFormat(format);
    t.faces = kind == 6 ? 6 : 1;
    t.mips = mips;
    for (u32 face = 0; face < t.faces; face++) {
        for (u8 i = 0; i < mips; i++) {
            if (face > 0 || i > 0) {
                w = r.readU16();
                h = r.readU16();
            }

            size_t size = levelSize(t.format, w, h);
            const u8* p = r.take(size);
            t.levels.push_back({w, h, std::vector<u8>(p, p + size)});
        }
    }

    if (r.remaining() != 0) throw Gear::LoadError("unparsed bytes after texture levels");
    return t;
}

// Header: the 18-byte modifier header, u32 entry count. Entries are variable-length:
// {u32 .vii key, u16 texture count (1 lightmap, 3 RNM), u16 width, u16 height,
//  count x {u16 slot, u32 .tex key}}. Every .vii and .tex key is also in the reference table.
LightmapList parseLightmapList(const LyN::Resource::Resource& resource) {
    resource.expectTag("LML");
    LyN::Resource::Reader r(resource.data());
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError("lightmap list without 0xC0DEC0DE header");
    r.skip(14);
    u32 count = r.readU32();
    LightmapList list;
    for (u32 i = 0; i < count; i++) {
        u32 vii = r.readU32();
        LightmapEntry entry;
        entry.type = r.readU16();
        entry.width = r.readU16();
        entry.height = r.readU16();
        if (entry.type != 1 && entry.type != 3) {
            throw Gear::LoadError(Gear::format("lightmap entry %u: %u textures", i, entry.type));
        }

        // The slot is the visual instance's lightmap table index (0x4D2360): 0 for a plain lightmap, 1 to 3
        // for the RNM set, listed in the file in either order of the first two
        u32 seen = 0;
        for (u16 t = 0; t < entry.type; t++) {
            const u16 slot = r.readU16();
            const u32 tex = r.readU32();
            if (entry.type == 1) {
                entry.textureKey = tex;
                continue;
            }

            if (slot < 1 || slot > 3 || (seen & (1u << slot)))
                throw Gear::LoadError(Gear::format("lightmap entry %u: RNM slot %u", i, slot));
            seen |= 1u << slot;
            entry.rnmKeys[slot - 1] = tex;
        }

        if (entry.type == 3) entry.textureKey = entry.rnmKeys[0];
        list[vii] = entry;
    }

    if (r.remaining() != 0) throw Gear::LoadError(Gear::format("%zu bytes after the lightmap entries", r.remaining()));
    return list;
}

namespace {

Gear::Vec3 unit(Gear::Vec3 v) {  // 0x498B70 / 0x498C00: a zero vector stays zero
    const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (l == 0.0f) return {};
    const f32 inv = 1.0f / l;
    return {v.x * inv, inv * v.y, v.z * inv};
}

Gear::Vec3 crossRows(Gear::Vec3 a, Gear::Vec3 b) {  // 0x498B10: a × b
    return {a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
}

// A 4x4 in the DLL's rows (m[4 i + j]: row i, column j), in double
struct Rows {
    double m[16];
};

Rows mul(const Rows& a, const Rows& b) {
    Rows r{};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            double s = 0;
            for (int k = 0; k < 4; k++) s += a.m[4 * i + k] * b.m[4 * k + j];
            r.m[4 * i + j] = s;
        }

    return r;
}

// 0x478470: the general inverse (the identity when the determinant is 0)
Rows inverse(const Rows& a) {
    const double* m = a.m;
    double inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
             m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
             m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
             m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
              m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
             m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
             m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
             m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
              m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] +
             m[13] * m[2] * m[7] - m[13] * m[3] * m[6];

    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
             m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
              m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
              m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] -
             m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] +
             m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] -
              m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] -
              m[8] * m[2] * m[5];
    const double det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    Rows r{};
    if (det == 0.0) {
        for (int i = 0; i < 4; i++) r.m[5 * i] = 1;
        return r;
    }

    for (int i = 0; i < 16; i++) r.m[i] = inv[i] / det;
    return r;
}

}  // namespace

Gear::Mat4 projectorMatrix(const TextureProjectorDesc& d) {
    Gear::Mat4 matrix;
    const Gear::Vec3 dir = unit(d.direction);
    if (d.matrix[15] == 0.0f) {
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
        const Gear::Vec3 a = unit({x.x * dir.x + x.y * dir.y + x.z * dir.z, y.x * dir.x + y.y * dir.y + y.z * dir.z,
                                   z.x * dir.x + z.y * dir.y + z.z * dir.z});
        const f32 h = d.roll * 0.5f;
        const f32 s = std::sin(h), c = std::cos(h);
        const f32 qx = a.x * s, qy = a.y * s, qz = a.z * s;
        const f32 r[9] = {1.0f - (qy * qy * 2.0f + qz * qz * 2.0f), qx * qy * 2.0f + c * qz * 2.0f,
                          qx * qz * 2.0f - c * qy * 2.0f,           qx * qy * 2.0f - c * qz * 2.0f,
                          1.0f - (qx * qx * 2.0f + qz * qz * 2.0f), qy * qz * 2.0f + c * qx * 2.0f,
                          qx * qz * 2.0f + c * qy * 2.0f,           qy * qz * 2.0f - c * qx * 2.0f,
                          1.0f - (qx * qx * 2.0f + qy * qy * 2.0f)};
        const Gear::Vec3 axes[3] = {x, y, z};

        for (int i = 0; i < 3; i++) {
            const Gear::Vec3 row = axes[0] * r[3 * i] + axes[1] * r[3 * i + 1] + axes[2] * r[3 * i + 2];
            matrix.m[4 * i] = row.x;
            matrix.m[4 * i + 1] = row.y;
            matrix.m[4 * i + 2] = row.z;
            matrix.m[4 * i + 3] = 0;
        }

        matrix.m[12] = d.origin.x;
        matrix.m[13] = d.origin.y;
        matrix.m[14] = d.origin.z;
        matrix.m[15] = 1;
    } else {
        for (int i = 0; i < 16; i++) matrix.m[i] = d.matrix[i];
    }

    return matrix;
}

void TextureProjector::fill(const TextureProjectorDesc& d) {
    // 0x523F20
    matrix = projectorMatrix(d);
    texture = d.texture;  // 0x523370 (the texture object, resolved by key)
    halfWidth = d.width * 0.5f;
    halfHeight = d.height * 0.5f;
    nearPlane = d.nearPlane;
    farPlane = d.farPlane;
    fadeFraction = d.fadeFraction;
    lifetime = d.lifetime;
    fadeTime = d.fadeTime;
    spotAttenuation = d.spotAttenuation;
    spotId = d.spotId;
    alpha = d.alpha;
    textureMatrixBuild();  // 0x5233D0
}

void TextureProjector::textureMatrixBuild() {
    // 0x522920: inverse(matrix) (0x478470) × the box's orthographic projection (0xB63A40) × the
    // bias (u = 0.5x + 0.5, v = 0.5y + 0.5, w = 2z − 1), in rows (0x478AA0)
    Rows world{};
    for (int i = 0; i < 16; i++) world.m[i] = matrix.m[i];
    const double l = -halfWidth, r = halfWidth, b = -halfHeight, t = halfHeight, n = nearPlane, f = farPlane;
    Rows ortho{};
    ortho.m[0] = 2.0 / (r - l);
    ortho.m[5] = 2.0 / (t - b);
    ortho.m[10] = 1.0 / (f - n);
    ortho.m[12] = (l + r) / (l - r);
    ortho.m[13] = (t + b) / (b - t);
    ortho.m[14] = n / (n - f);
    ortho.m[15] = 1.0;
    Rows bias{};
    bias.m[0] = 0.5;
    bias.m[5] = 0.5;
    bias.m[10] = 2.0;
    bias.m[12] = 0.5;
    bias.m[13] = 0.5;
    bias.m[14] = -1.0;
    bias.m[15] = 1.0;
    const Rows w2t = mul(mul(inverse(world), ortho), bias);
    for (int i = 0; i < 16; i++) worldToTexture.m[i] = f32(w2t.m[i]);
}

WorldBox TextureProjector::worldBox() const {
    const Gear::Vec3 x{matrix.m[0], matrix.m[1], matrix.m[2]}, y{matrix.m[4], matrix.m[5], matrix.m[6]},
        z{matrix.m[8], matrix.m[9], matrix.m[10]}, o{matrix.m[12], matrix.m[13], matrix.m[14]};
    const f32 hd = (farPlane - nearPlane) * 0.5f;
    WorldBox box;

    box.center = o + z * ((nearPlane + farPlane) * 0.5f);
    box.axes = {x * halfWidth, y * halfHeight, z * hd};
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

void TextureProjectorManager::place(TextureProjector& p) const {
    // 0x523970: the visibility manager's vt+0x98 (0x47E350 -> 0x4A2EC0: world 0, mask 0xFF, the box at
    // the projector's transform, at most 8 sectors; none: sector 0), then its vt+0x48 (the item
    // registered in them)
    if (!sectors_ || sectors_->empty()) {
        p.sectors = SectorList{};
        return;
    }

    const WorldBox box = p.worldBox();
    p.sectors = sectors_->objectSectors(0xFF, {}, &box, false, box.center);
}

i32 TextureProjectorManager::create(const TextureProjectorDesc* desc) {
    // 0x5238A0 -> command 0 -> 0x523970: a new projector (0x522330), its creation time (the render's
    // +0x33C), filled (0x523F20), added to the map (0x523450) and registered in its sectors
    const i32 id = next_++;
    if (!desc) return -1;
    TextureProjector p;
    p.id = id;
    p.created = clock_;
    p.fill(*desc);
    place(p);
    projectors_[id] = p;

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
    if (TextureProjector* p = find(id); p && desc) p->fill(*desc);
}

void TextureProjectorManager::sizeSet(i32 id, const f32* size) {
    // command 3 -> 0x523C40: the half sizes, the volume and the texture matrix ([I] the exe writes
    // through a null projector for an unknown id: nothing here)
    TextureProjector* p = find(id);
    if (!p || !size) return;
    p->halfWidth = size[0] * 0.5f;
    p->halfHeight = size[1] * 0.5f;
    p->textureMatrixBuild();
}

void TextureProjectorManager::matrixSet(i32 id, const Gear::Mat4* matrix) {
    // command 4 -> 0x4C2B00: the matrix only; the texture matrix isn't rebuilt
    if (TextureProjector* p = find(id); p && matrix) p->matrix = *matrix;
}

void TextureProjectorManager::farSet(i32 id, f32 farPlane) {
    // command 5 -> 0x523D10: the far plane, the volume and the texture matrix
    if (TextureProjector* p = find(id)) {
        p->farPlane = farPlane;
        p->textureMatrixBuild();
    }
}

void TextureProjectorManager::alphaSet(i32 id, f32 alpha) {
    // command 6 -> 0x523AD0: +0xEC
    if (TextureProjector* p = find(id)) p->alpha = alpha;
}

std::vector<TextureProjector> TextureProjectorManager::projectors() const {
    std::vector<TextureProjector> out;
    out.reserve(projectors_.size());
    for (const auto& [id, p] : projectors_) out.push_back(p);
    return out;
}

}  // namespace LyN::K3D
