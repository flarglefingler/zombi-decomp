#pragma once

#include <optional>
#include <span>
#include <vector>

#include "Gear/Types.h"

// Where the pieces of a .tdt lie, so the pack can store each mip level as its own chunk (data-optimiser.md 5.3).
// The layout is the exe's .tdt (FUN_0054ECD0; docs/formats/material.md): the 0x20-byte resource header, then u32
// version, u8 format, u8 mip count, u8 flags (0 on PC), u8, a skipped byte (the format again), u8 face count (1 flat,
// 6 cube), then for each face and level u16 width, u16 height and the pixels; then the rest of the file (the
// reference table). The pack's header piece runs to the first level's pixels, so it holds the first prefix.
// The format codes are the exe's (0x5BAA60), plus the pack's own ASTC codes for the mobile target, which the exe
// never sees: kAstcFormatFirst and up.
// Ours.

namespace Host::DataPack {

constexpr size_t kResourceHeaderBytes = 0x20;
constexpr size_t kTdtHeaderBytes = 14;  // from the version to the first level's height
constexpr u8 kTdtKindFlat = 1;
constexpr u8 kTdtKindCube = 6;

// The exe's texture format codes (LyN::K3D::PixelFormat)
constexpr u8 kFormatA8R8G8B8 = 0;
constexpr u8 kFormatDxt1 = 9;
constexpr u8 kFormatDxt3 = 10;
constexpr u8 kFormatDxt5 = 11;
constexpr u8 kFormatL8 = 18;
constexpr u8 kFormatA8L8 = 19;
constexpr u8 kFormatBc4 = 31;
constexpr u8 kFormatBc5 = 32;

// The pack's ASTC codes (ours, never in retail data): 0x80 + block size for colour, 0x90 + block size for a normal
// map stored in ASTC's normal layout (X in RGB, Y in alpha)
constexpr u8 kAstcFormatFirst = 0x80;
constexpr u8 kAstcNormalFlag = 0x10;

u8 astcFormatCode(u32 blockSize, bool normalLayout);
bool isAstcFormat(u8 format);
u32 astcBlockSize(u8 format);  // 4, 5, 6 or 8
bool isAstcNormal(u8 format);

bool knownTextureFormat(u8 format);
bool isBlockCompressedFormat(u8 format);  // BC formats (4x4 blocks)
size_t textureLevelSize(u8 format, u32 width, u32 height);

struct TextureLevelPiece {
    u32 face = 0;
    u32 level = 0;
    u32 width = 0;
    u32 height = 0;
    size_t offset = 0;        // of the piece in the file (the size prefix when there is one)
    size_t size = 0;          // of the piece (prefix included)
    size_t pixelOffset = 0;   // of the level's pixels in the file
    size_t pixelSize = 0;
};

struct TextureLayout {
    u8 format = 0;
    u8 mips = 0;
    u8 kind = 0;
    u32 faces = 1;
    size_t headerSize = 0;  // the TextureHeader piece: resource header + .tdt header
    std::vector<TextureLevelPiece> levels;  // face-major, largest first
    size_t tailOffset = 0;  // the rest of the file
    size_t tailSize = 0;
};

// nullopt when the bytes are not a .tdt this layout reads (a pack then stores the file whole).
std::optional<TextureLayout> parseTextureLayout(std::span<const u8> file);

// The header piece of a .tdt whose levels are re-encoded: the format bytes changed and the resource header's
// data-section sizes set to `section1Size`.
std::vector<u8> rewriteTextureHeader(std::span<const u8> header, u8 format, u32 section1Size);

// The .bfz writer's held-back top level (data-optimiser.md 13.5): a flat .tdt of two or more levels cut into
//   reduced  the same .tdt without its top level: the mip count one lower, the header's width and height the second
//            level's (whose own size prefix goes), the resource header's section size smaller by what left; a valid .tdt
//            the exe and our loader read as a texture one level smaller
//   mip0     the top level as the .tdt holds every later level: u16 width, u16 height, then its pixels
// joinTopLevel puts the two back together byte for byte.
struct SplitTexture {
    std::vector<u8> reduced;
    std::vector<u8> mip0;
};

std::optional<SplitTexture> splitTopLevel(std::span<const u8> file);  // nullopt: not a flat .tdt of 2+ levels
std::vector<u8> joinTopLevel(std::span<const u8> reduced, std::span<const u8> mip0);  // throws Gear::LoadError

}  // namespace Host::DataPack
