#include "K3D/texture.h"

#include <algorithm>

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

}  // namespace LyN::K3D
