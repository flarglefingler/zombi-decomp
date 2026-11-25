#pragma once

#include <vector>
#include <unordered_map>
#include <map>
#include <memory>

#include "Resource/ResourceContainer.h"
#include "Abi/TextureProjector.h"
#include "Gear/Math/Math.h"
#include "K3D/Visibility.h"

// Textures: the K3D texture side of the engine, the data and the projectors.
//   PixelFormat, TextureLevel, TextureData: a .tdt's pixels (the internal format codes of 0x5BAA60, the levels
//     face-major, largest first), TextureDesc: a .tex's description (size, format, address modes, colour scale
//     and offset, the key of its pixels), both parsed here (parseTex, parseTdt).
//   LightmapEntry: one visual instance's lightmap (.lml), plain or the three RNM textures.
//   TextureProjector: a texture projected along its Z axis (the K3D item 0x522330) and its texture matrix.
//   TextureProjectorManager: K3D_TextureProjectorManager (0x5233F0), the gamecode's "Interface" in
//     Abi/TextureProjector.h; its virtual members are that header's and keep their names.
// Was: texture.h / texture.cpp, lightmap.h / lightmap.cpp, texture_projector.h / texture_projector.cpp,
// texture_projector_manager.h / texture_projector_manager.cpp.
// Specified in docs/formats/material.md, docs/formats/lighting.md and docs/gameplay/gore.md 6.3.

namespace LyN::K3D {

// Textures: .tex (tag TEX_, v19) describes a texture and names its pixel data;
// .tdt (tag TDT_) holds the pixels. Format notes: docs/formats/material.md.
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

bool isBlockCompressed(PixelFormat format);
u32 blockBytes(PixelFormat format);     // for block-compressed formats
u32 bytesPerPixel(PixelFormat format);  // for the others
size_t levelSize(PixelFormat format, u32 width, u32 height);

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

    // The texture's filter bits, the first of the two sampler bytes after the flags (+0xC; the second, +0xD, is 3
    // for a cube map): bit 0 set takes the linear filters, bit 1 trilinear mips, bit 2 anisotropy (0x54D970)
    u8 filterBits = 1;
    u8 kind = 0;
    f32 colorScale[4] = {1, 1, 1, 1};   // m_colorScaleAndOffset[0]; for lightmaps: PS_LMScale
    f32 colorOffset[4] = {0, 0, 0, 0};  // m_colorScaleAndOffset[1]; for lightmaps: PS_LMOffset
    u32 tdtKey = 0;    // pixel data, streamed in by the engine
    u32 videoKey = 0;  // type-1 animated texture: Bink key (0x54E8E0 -> 0x4DA240)
};

TextureDesc parseTex(const LyN::Resource::Resource& resource);   // throws core::LoadError
TextureData parseTdt(const LyN::Resource::Resource& resource);   // throws core::LoadError

// How many textures a lightmap entry lists: the entry's `type`.
constexpr u16 kLightmapPlainTextures = 1;  // a plain lightmap (USE_LIGHTMAP)
constexpr u16 kLightmapRnmTextures = 3;    // the three RNM lightmaps (USE_RNM)

// Lightmap lists (.lml, tag LML). A world's lighting layer references one through its
// .mdf; it gives each visual instance (.vii) its own lightmap texture.
// Format notes: docs/formats/lighting.md.
struct LightmapEntry {
    // slot 0 (plain) or slot 1 (RNM1): its m_colorScaleAndOffset is the shader's PS_LMScale/PS_LMOffset
    u32 textureKey = 0;
    u16 type = 0;  // number of textures: 1 plain lightmap (USE_LIGHTMAP), 3 RNM (USE_RNM)
    u16 width = 0;
    u16 height = 0;

    // Type 3: the three RNM lightmaps by slot. 0x5297C0 fetches them with 0x4D2360(1), (2), (3) and binds them to
    // stages 9, 10 and 11; rnmKeys[0] is slot 1 (= textureKey), [1] slot 2, [2] slot 3. The file lists the three
    // in either order of its first two (the Nursery's 32 entries: slots 2, 1, 3).
    u32 rnmKeys[kLightmapRnmTextures] = {};
    bool rnm() const { return type == kLightmapRnmTextures; }
};

// .vii key -> lightmap
using LightmapList = std::unordered_map<u32, LightmapEntry>;

LightmapList parseLightmapList(const LyN::Resource::Resource& resource);  // throws core::LoadError

// A texture projector (the K3D item 0x522330, 0x160 bytes, vtable 0xC6F860, type 0x8000000): a
// texture projected along its Z axis onto whatever the G-buffer holds inside its box, painted into
// the albedo and the light parameters after the CrackDirt decals (Render/Metal's texture projection
// pass, core/textureProjection.metal). docs/gameplay/gore.md 6.3.
// A description's matrix, as the projector manager's fill (0x523F20) and the Projector material's
// AddProjDesc (0x4FD980) make it: the explicit one (+0x44) when its +0x80 isn't 0, else Z the
// normalised direction (zero when it's zero), Y up (0, 0, 1) made orthogonal (0xB63390), turned by
// the roll about Z (0xB63EA0), at the origin. Rows X, Y, Z, T (the game's layout, core::Mat4's storage).
Gear::Mat4 projectorMatrix(const TextureProjectorDesc& desc);

// The constructor's (0x522330) defaults of a projector: the far plane +0xE8 and the light parameters' second, +0x104
constexpr f32 kProjectorDefaultFarPlane = 10;
constexpr f32 kProjectorDefaultLightParam = 40;

struct TextureProjector {
    i32 id = -1;
    Gear::Mat4 matrix;  // +0x20..+0x5C: X, Y, Z (the direction) and the origin
    u32 texture = 0;    // +0x90
    f32 halfWidth = 0.5f;                      // +0xDC
    f32 halfHeight = 0.5f;                     // +0xE0
    f32 nearPlane = 0;                         // +0xE4 (the constructor's 0)
    f32 farPlane = kProjectorDefaultFarPlane;  // +0xE8 (the constructor's 10)
    f32 alpha = 1;                             // +0xEC
    f32 fadeFraction = 0.5f;                   // +0xF0
    f32 lifetime = 0;                          // +0xF4
    f32 fadeTime = 0;                          // +0xF8
    f32 created = 0;                           // +0xFC: the render's clock at its creation

    // +0x100..+0x108: the light parameters it paints (the pass's f4_LightParam: x, y × 0.01, z),
    // the constructor's (0x522330) 0, 40, 0
    f32 lightParams[3] = {0, kProjectorDefaultLightParam, 0};
    u8 spotAttenuation = 0;  // +0x10C
    u8 spotId = 0;           // +0x10D

    // +0x9C (0x522920): world to texture, in the DLL's rows (a row vector times it): the inverse
    // of the matrix, the box's off-centre orthographic projection (0xB63A40: x / hw, y / hh, (z -
    // near) / (far - near)) and the bias u = 0.5x + 0.5, v = 0.5y + 0.5, w = 2z - 1
    Gear::Mat4 worldToTexture;
    LyN::K3D::SectorList sectors;      // where it's registered (0x523970), never again

    // 0x523F20: filled from a description: its matrix (an explicit one, or Z the normalised
    // direction, Y up (0, 0, 1) made orthogonal (0xB63390), turned by the roll about Z (0xB63EA0),
    // at the origin), its texture, the half sizes and the rest; then 0x5233D0's volume (0x522860)
    // and texture matrix (0x522920).
    void fill(const TextureProjectorDesc& desc);

    // 0x522920
    void textureMatrixBuild();

    // The box (−hw, −hh, near)..(hw, hh, far) in its frame (0x522860), as a world box for the
    // sectors' queries (0x4A2EC0)
    WorldBox worldBox() const;
};

// K3D_TextureProjectorManager (0x5233F0; instance 0xD30588), the engine's side of the interface the
// gamecode gets as "Interface" (Abi/TextureProjector.h): the projectors by id (a map, 0x523450 /
// 0x523650), each registered in the sectors its box touches when it's made (0x523970); there's no
// cap and no budget (docs/gameplay/gore.md 6.3). The renderer draws them after the CrackDirt
// decals (Renderer::setTextureProjectors). [I] The commands go through the render queue in the exe
// (0x477AF0, run at the next render's start, before the views, so in the frame that made them);
// here they run at once (docs/deviations.md T43).
class TextureProjectorManager final : public K3D_TextureProjectorManager {
public:
    // The loaded sectors, which the projectors are registered in (null or empty: sector 0)
    void setSectors(const SectorSystem* sectors) { sectors_ = sectors; }

    // The render's clock, the projectors' creation time (+0xFC, the render's +0x33C)
    void setClock(f32 seconds) { clock_ = seconds; }

    i32 create(const TextureProjectorDesc* desc) override;
    void release(i32 id, i32 now) override;
    void update(i32 id, const TextureProjectorDesc* desc) override;
    i32 countGet() override { return i32(projectors_.size()); }
    void sizeSet(i32 id, const f32* size) override;
    void matrixSet(i32 id, const Gear::Mat4* matrix) override;
    void farSet(i32 id, f32 farPlane) override;
    void alphaSet(i32 id, f32 alpha) override;

    // The projectors in id order, for the renderer. [I] The view collects them sector by sector
    // (0x4A93C0), in the order its traversal reaches them.
    std::vector<TextureProjector> projectors() const;

    // The world's end: every projector gone (the exe has no clear-all: they leak, [I])
    void clear() { projectors_.clear(); }

private:
    TextureProjector* find(i32 id);  // 0x523710
    void place(TextureProjector& projector) const;  // 0x523970's sector query and registration

    std::map<i32, TextureProjector> projectors_;
    i32 next_ = 0;  // 0xD9505C
    const SectorSystem* sectors_ = nullptr;
    f32 clock_ = 0;
};

}  // namespace LyN::K3D
