#pragma once

#include <vector>

#include "Resource/ResourceContainer.h"

// Textures: .tex (tag TEX_, v19) describes a texture and names its pixel data;
// .tdt (tag TDT_) holds the pixels. Format notes: docs/formats/material.md.
namespace LyN::K3D {

// Internal format codes, as converted to D3D9 by zd_K3D_FormatToD3D (0x5BAA60).
enum class PixelFormat : u8 {
    A8R8G8B8 = 0,
    DXT1 = 9,
    DXT3 = 10,
    DXT5 = 11,
    L8 = 18,
    A8L8 = 19,
    BC4 = 31,  // DXT1 on GPUs without ATI1; every Mac GPU here supports BC4
    BC5 = 32,  // DXT5 on GPUs without ATI2; normal maps
};

bool isBlockCompressed(PixelFormat f);
u32 blockBytes(PixelFormat f);     // for block-compressed formats
u32 bytesPerPixel(PixelFormat f);  // for the others
size_t levelSize(PixelFormat f, u32 width, u32 height);

struct TextureLevel {
    u32 width = 0;
    u32 height = 0;
    std::vector<u8> pixels;
};

struct TextureData {
    PixelFormat format = PixelFormat::DXT1;
    u32 faces = 1;                     // 6 for cube maps (.tdt kind 6)
    u32 mips = 0;
    std::vector<TextureLevel> levels;  // face-major: levels[face * mips + mip], largest first
};

struct TextureDesc {
    u32 flags = 0;
    u16 width = 0;
    u16 height = 0;
    u8 format = 0;

    // The texture's address modes, the bytes at +0x4E (U) and +0x4F (V) that 0x54D430 hands to the sampler
    // state's builder 0x54D970: 0 clamp, 1 wrap, 2 mirror, 3 mirror once, 4 border
    u8 addressU = 1;
    u8 addressV = 1;
    f32 colorScale[4] = {1, 1, 1, 1};   // m_colorScaleAndOffset[0]; for lightmaps: PS_LMScale
    f32 colorOffset[4] = {0, 0, 0, 0};  // m_colorScaleAndOffset[1]; for lightmaps: PS_LMOffset
    u32 tdtKey = 0;  // pixel data, streamed in by the engine
    u32 videoKey = 0;  // type-1 animated texture: Bink key (0x54E8E0 -> 0x4DA240)
};

TextureDesc parseTex(const LyN::Resource::Resource& resource);   // throws core::LoadError
TextureData parseTdt(const LyN::Resource::Resource& resource);   // throws core::LoadError

}  // namespace LyN::K3D
