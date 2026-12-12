// The text renderer on FreeType: our plain text and flat rectangles over the finished frame (the status overlay's text, and
// the developer menus' text), for the OSes whose text comes from no system font API: Windows and Linux. It is
// Overlay/MacOS/TextRenderer.mm's layout and batch (the same cells, the same quads, the same metrics from the font) with the
// glyphs drawn by FreeType from a font embedded in the program (DejaVu Sans Mono, Overlay/FreeType/FontData.h) into a
// CPU-side RGBA atlas, and the drawing left to the renderer backend through TextBatch.h: draw() hands it the batch and the
// atlas, and the backend draws one textured triangle list with shaders/zd/overlay/text.hlsl.
//
// - TextRenderer::Impl: the font measured at begin() (a cell is a monospace font's advance wide and its ascent and descent
//   plus a row high, 32 cells to a row; cell 0 is solid, for rectangles), the atlas rasterised once per font size, and the batch
//   of quads (the rectangles and the glyphs).
// - TextRenderer: the public interface of Overlay/TextRenderer.h.
// - setTextDrawFunction: the backend's drawing of a batch (TextBatch.h).
//
// Ours, not the original's. Specified by docs/engine.md, The status overlay. Verified on this Mac by compiling this file
// natively against FreeType and checking the atlas (docs/after-finishing/windows-linux-port.md); never drawn on Windows or Linux.

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <atomic>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "Gear/Logging/Log.h"
#include "Overlay/FreeType/FontData.h"
#include "Overlay/TextBatch.h"
#include "Overlay/TextCharacters.h"
#include "Overlay/TextRenderer.h"

namespace Host::Overlay {

namespace {

// The glyph atlas: 32 cells to a row; cell 0 is solid (the rectangles), the characters follow
constexpr u32 kAtlasColumns = 32;

// The font: the size when begin() was not called yet, the least size begin() allows, and the share of the size
// added to a cell's height to make the line height
constexpr f32 kDefaultFontPixels = 13;
constexpr f32 kMinimumFontPixels = 6.0f;
constexpr f32 kLineGapRatio = 0.15f;

// FreeType's 26.6 fixed point: 64 units to a pixel
constexpr f32 kUnitsPerPixel = 64.0f;

// The atlas texel: r, g, b and a in memory order, each the coverage
constexpr u32 kAtlasBytesPerTexel = 4;
constexpr u8 kFullCoverage = 255;

// The mono bitmap FreeType makes for a crisp glyph: one bit a pixel, the leftmost pixel in a byte's top bit
constexpr u32 kBitsPerByte = 8;
constexpr u32 kTopBit = 0x80;

struct Glyph {
    f32 u = 0, v = 0;
};

// The batch's instance numbers: each text renderer's atlas has one, so a backend keeps a texture for each of them
std::atomic<u64> gNextAtlasId{1};

TextDrawFunction& drawFunction() {
    static TextDrawFunction function;
    return function;
}

}  // namespace

void setTextDrawFunction(TextDrawFunction function) { drawFunction() = std::move(function); }

struct TextRenderer::Impl {
    FT_Library library = nullptr;
    FT_Face face = nullptr;
    bool fontFailed = false;  // FreeType or the font could not be opened: the renderer then draws nothing
    u64 atlasId = gNextAtlasId.fetch_add(1);
    u64 atlasVersion = 0;
    f32 atlasPixels = 0;  // the font size the atlas was drawn at
    f32 cellW = 0, cellH = 0, lineH = 0;
    std::unordered_map<u32, Glyph> glyphs;
    Glyph solid, missing;
    u32 width = 0, height = 0;
    f32 fontPixels = kDefaultFontPixels;
    bool crisp = false;
    std::vector<TextVertex> vertices;

    f32 metricsPixels = 0;  // the font size the layout below is of
    u32 atlasW = 0, atlasH = 0;
    f32 ascent = 0;
    struct Placed {
        u32 character;
        f32 x, y;  // its cell's top left
    };

    std::vector<Placed> placed;
    std::vector<u8> atlas;  // RGBA8, atlasW x atlasH

    ~Impl() {
        if (face) FT_Done_Face(face);
        if (library) FT_Done_FreeType(library);
    }

    bool openFont();
    void measure();
    void buildAtlas();

    // One textured rectangle: two triangles, from the atlas cell at `glyph` (gw by gh of it) in the colour
    void quad(f32 x, f32 y, f32 w, f32 h, const Glyph& glyph, f32 gw, f32 gh, Color color) {
        const f32 x1 = x + w, y1 = y + h, u1 = glyph.u + gw, v1 = glyph.v + gh;
        const TextVertex topLeft{{x, y}, {glyph.u, glyph.v}, {color.r, color.g, color.b, color.a}},
            topRight{{x1, y}, {u1, glyph.v}, {color.r, color.g, color.b, color.a}},
            bottomRight{{x1, y1}, {u1, v1}, {color.r, color.g, color.b, color.a}},
            bottomLeft{{x, y1}, {glyph.u, v1}, {color.r, color.g, color.b, color.a}};

        vertices.insert(vertices.end(), {topLeft, topRight, bottomRight, topLeft, bottomRight, bottomLeft});
    }
};

// FreeType and the embedded font, opened once
bool TextRenderer::Impl::openFont() {
    if (face) return true;
    if (fontFailed) return false;

    if (FT_Init_FreeType(&library) != 0 ||
        FT_New_Memory_Face(library, kFontData, FT_Long(kFontDataSize), 0, &face) != 0) {
        LOG_ERROR("overlay: FreeType could not open the embedded font; the overlay draws no text");
        fontFailed = true;
        return false;
    }

    return true;
}

// The layout, at begin() (before the atlas exists: the batch's quads take their cells from it):
// one cell per character the font has, a monospace font's advance wide and its ascent and descent
// (and a row) high, 32 to a row; cell 0 is solid, for rectangles
void TextRenderer::Impl::measure() {
    metricsPixels = fontPixels;
    glyphs.clear();
    placed.clear();
    if (!openFont()) {
        cellW = std::ceil(fontPixels * 0.6f);
        cellH = fontPixels + 1;
        lineH = cellH + std::round(fontPixels * kLineGapRatio);
        return;
    }

    FT_Set_Pixel_Sizes(face, 0, FT_UInt(fontPixels));
    f32 advance = 0;
    if (FT_Load_Char(face, 'M', FT_LOAD_DEFAULT) == 0) advance = f32(face->glyph->advance.x) / kUnitsPerPixel;
    ascent = f32(face->size->metrics.ascender) / kUnitsPerPixel;
    const f32 descent = -f32(face->size->metrics.descender) / kUnitsPerPixel;
    cellW = std::ceil(advance);
    cellH = std::ceil(ascent + descent) + 1;
    lineH = cellH + std::round(fontPixels * kLineGapRatio);
    const std::vector<u32> chars = atlasChars();
    const u32 cols = kAtlasColumns;
    const u32 rows = u32(chars.size() + 1 + cols - 1) / cols;  // the solid cell and the characters

    atlasW = u32(cellW) * cols;
    atlasH = u32(cellH) * rows;
    auto cellOrigin = [&](u32 index) { return Glyph{f32(index % cols) * cellW, f32(index / cols) * cellH}; };
    solid = cellOrigin(0);
    solid.u += 0.5f * cellW;  // its middle: a rectangle samples one texel
    solid.v += 0.5f * cellH;
    for (size_t i = 0; i < chars.size(); i++) {
        if (!FT_Get_Char_Index(face, chars[i])) continue;

        const Glyph cell = cellOrigin(u32(i + 1));
        glyphs[chars[i]] = cell;
        placed.push_back({chars[i], cell.u, cell.v});
    }

    missing = glyphs.count('?') ? glyphs['?'] : solid;
}

// The atlas: the layout's glyphs rasterised by FreeType into RGBA8, every channel the coverage. A crisp renderer's glyphs are
// FreeType's monochrome bitmaps (the font's hinted outline, no anti-aliasing: hard pixels).
void TextRenderer::Impl::buildAtlas() {
    atlasPixels = metricsPixels;
    atlasVersion++;
    atlas.clear();
    if (!face || atlasW == 0 || atlasH == 0) return;

    FT_Set_Pixel_Sizes(face, 0, FT_UInt(metricsPixels));
    atlas.assign(size_t(atlasW) * atlasH * kAtlasBytesPerTexel, 0);
    auto put = [&](u32 x, u32 y, u8 coverage) {
        u8* texel = &atlas[(size_t(y) * atlasW + x) * kAtlasBytesPerTexel];
        texel[0] = texel[1] = texel[2] = texel[3] = coverage;
    };

    // Cell 0, solid
    for (u32 y = 0; y < u32(cellH); y++)
        for (u32 x = 0; x < u32(cellW); x++) put(x, y, kFullCoverage);

    const FT_Int32 loadFlags = FT_LOAD_RENDER | (crisp ? FT_LOAD_TARGET_MONO : FT_LOAD_TARGET_NORMAL);
    for (const Placed& placedGlyph : placed) {
        if (FT_Load_Char(face, placedGlyph.character, loadFlags) != 0) continue;

        const FT_GlyphSlot slot = face->glyph;
        const FT_Bitmap& bitmap = slot->bitmap;

        // The cell's top left, and the glyph's origin on the baseline (one row below the cell's top, then the ascent), as the
        // CoreText atlas puts it
        const i32 cellX = i32(placedGlyph.x);
        const i32 cellY = i32(placedGlyph.y);
        const i32 left = cellX + slot->bitmap_left;
        const i32 top = cellY + 1 + i32(ascent) - slot->bitmap_top;
        for (u32 row = 0; row < bitmap.rows; row++) {
            const i32 y = top + i32(row);
            if (y < cellY || y >= cellY + i32(cellH)) continue;

            const u8* line = bitmap.buffer + std::ptrdiff_t(row) * bitmap.pitch;
            for (u32 column = 0; column < bitmap.width; column++) {
                const i32 x = left + i32(column);
                if (x < cellX || x >= cellX + i32(cellW)) continue;

                u8 coverage = 0;
                if (bitmap.pixel_mode == FT_PIXEL_MODE_MONO)
                    coverage = (line[column / kBitsPerByte] & (kTopBit >> (column % kBitsPerByte))) ? kFullCoverage : 0;
                else
                    coverage = line[column];

                if (coverage) put(u32(x), u32(y), coverage);
            }
        }
    }
}

TextRenderer::TextRenderer(bool crisp) : impl_(std::make_unique<Impl>()) { impl_->crisp = crisp; }
TextRenderer::~TextRenderer() = default;

void TextRenderer::begin(u32 width, u32 height, f32 fontPixels) {
    impl_->width = width;
    impl_->height = height;
    impl_->fontPixels = std::max(kMinimumFontPixels, std::round(fontPixels));
    impl_->vertices.clear();
    if (impl_->metricsPixels != impl_->fontPixels) impl_->measure();
}

f32 TextRenderer::charWidth() const { return impl_->cellW; }
f32 TextRenderer::lineHeight() const { return impl_->lineH; }

void TextRenderer::rect(f32 x, f32 y, f32 w, f32 h, Color color) {
    if (w <= 0 || h <= 0) return;
    impl_->quad(std::round(x), std::round(y), std::round(w), std::round(h), impl_->solid, 0, 0, color);
}

f32 TextRenderer::text(f32 x, f32 y, const std::string& s, Color color, size_t maxColumns) {
    x = std::round(x);
    y = std::round(y);
    size_t column = 0;
    for (size_t i = 0; i < s.size() && column < maxColumns; column++) {
        const u32 c = nextChar(s, i);
        if (c != ' ') {
            auto it = impl_->glyphs.find(c == '\t' ? u32(' ') : c);
            const Glyph& glyph = it != impl_->glyphs.end() ? it->second : impl_->missing;
            impl_->quad(x, y, impl_->cellW, impl_->cellH, glyph, impl_->cellW, impl_->cellH, color);
        }

        x += impl_->cellW;
    }

    return x;
}

// Hands the batch to the backend: the atlas is made (again) when the font size changed since it was
void TextRenderer::draw(Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture) {
    Impl& impl = *impl_;
    if (impl.vertices.empty() || !drawFunction()) return;
    if (impl.atlas.empty() || impl.atlasPixels != impl.metricsPixels) impl.buildAtlas();  // begin()'s layout
    if (impl.atlas.empty()) return;

    TextBatch batch;
    batch.targetWidth = impl.width;
    batch.targetHeight = impl.height;
    batch.vertices = impl.vertices.data();
    batch.vertexCount = u32(impl.vertices.size());
    batch.atlasRgba = impl.atlas.data();
    batch.atlasWidth = impl.atlasW;
    batch.atlasHeight = impl.atlasH;
    batch.atlasId = impl.atlasId;
    batch.atlasVersion = impl.atlasVersion;
    drawFunction()(commandBuffer, texture, batch);
}

size_t TextRenderer::columns(const std::string& s) {
    size_t n = 0;
    for (size_t i = 0; i < s.size(); n++) nextChar(s, i);
    return n;
}

size_t TextRenderer::byteOffset(const std::string& s, size_t column) {
    size_t i = 0;
    for (size_t n = 0; i < s.size() && n < column; n++) nextChar(s, i);
    return i;
}

}  // namespace Host::Overlay
