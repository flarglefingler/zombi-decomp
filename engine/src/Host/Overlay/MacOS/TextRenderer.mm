// The text renderer: our plain text and flat rectangles over the finished frame (the status overlay's text, and the
// developer menus' text).
//
// - nextChar() and atlasChars(): which characters there are (UTF-8, or Latin-1 for a byte that is not UTF-8), and
//   which ones the glyph atlas holds.
// - kShaderSource: the small Metal pipeline of its own, compiled from this string at first use (it is ours, so it
//   stays out of the game's shaders/ folder). The text of the shader is not touched.
// - TextRenderer::Impl: the monospace system font (SF Mono, through AppKit and CoreText) measured at begin(), drawn
//   once into an 8-bit glyph atlas by CoreText, and the batch of quads (the rectangles and the glyphs).
// - TextRenderer: the public interface of the header, and draw(), which encodes the batch over the frame's texture.
//
// Was: TextRenderer.mm (one file; the header is Overlay/TextRenderer.h).
// Specified by docs/engine.md, The status overlay.
#include "Overlay/TextRenderer.h"

#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "Gear/Logging/Log.h"

namespace Host::Overlay {

namespace {

// UTF-8: the first byte of a sequence says how long it is. Bytes below 0x80 are ASCII; 0xC2 to 0xDF start a
// two-byte sequence, 0xE0 to 0xEF three bytes, 0xF0 to 0xF4 four bytes (0xC0, 0xC1 and above 0xF4 never start one)
constexpr int kAsciiLimit = 0x80;
constexpr int kTwoByteFirst = 0xC2;
constexpr int kTwoByteLast = 0xDF;
constexpr int kThreeByteFirst = 0xE0;
constexpr int kThreeByteLast = 0xEF;
constexpr int kFourByteFirst = 0xF0;
constexpr int kFourByteLast = 0xF4;

// The payload bits of a sequence's first byte (by its length) and of a continuation byte, and the marker of a
// continuation byte (10xxxxxx)
constexpr int kContinuationMask = 0xC0;
constexpr int kContinuationMarker = 0x80;
constexpr int kContinuationPayload = 0x3F;
constexpr int kTwoBytePayload = 0x1F;
constexpr int kThreeBytePayload = 0x0F;
constexpr int kFourBytePayload = 0x07;

// The characters of the atlas: printable ASCII (32 to 126), Latin-1 from the no-break space (160 to 255), and the
// symbols below
constexpr u32 kFirstAtlasAscii = 32;
constexpr u32 kEndAtlasAscii = 127;
constexpr u32 kFirstAtlasLatin1 = 160;
constexpr u32 kEndAtlasLatin1 = 256;

// The glyph atlas: 32 cells to a row; cell 0 is solid (the rectangles), the characters follow
constexpr u32 kAtlasColumns = 32;

// The font: the size when begin() was not called yet, the least size begin() allows, and the share of the size
// added to a cell's height to make the line height
constexpr f32 kDefaultFontPixels = 13;
constexpr f32 kMinimumFontPixels = 6.0f;
constexpr f32 kLineGapRatio = 0.15f;

// The atlas image: 8 bits to a pixel
constexpr size_t kAtlasBitsPerComponent = 8;

const char* const kShaderSource = R"(
#include <metal_stdlib>
using namespace metal;
struct TextVertex {
    packed_float2 position;  // pixels from the top left
    packed_float2 uv;        // the atlas's pixels
    uchar4 color;
};
struct TextOut {
    float4 position [[position]];
    float2 uv;
    float4 color;
};
vertex TextOut vs_Text(const device TextVertex* v [[buffer(0)]], constant float2& size [[buffer(1)]],
                             uint id [[vertex_id]]) {
    TextOut o;
    const float2 p = float2(v[id].position);
    o.position = float4(p.x / size.x * 2.0 - 1.0, 1.0 - p.y / size.y * 2.0, 0.0, 1.0);
    o.uv = float2(v[id].uv);
    o.color = float4(v[id].color) / 255.0;
    return o;
}
fragment float4 ps_Text(TextOut in [[stage_in]], texture2d<float> atlas [[texture(0)]]) {
    constexpr sampler s(filter::nearest, coord::pixel);
    return float4(in.color.rgb, in.color.a * atlas.sample(s, in.uv).r);
}
)";

struct Vertex {
    f32 position[2];
    f32 uv[2];
    u8 color[4];
};

static_assert(sizeof(Vertex) == 20, "matches TextVertex");

struct Glyph {
    f32 u = 0, v = 0;
};

// The next character of s from byte i: a valid UTF-8 sequence, or the byte as Latin-1
u32 nextChar(const std::string& s, size_t& i) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(s.data());
    const unsigned char first = bytes[i];

    // (kept as ternaries: an if chain compiles to other instructions in the callers that inline this)
    const size_t length = first < kAsciiLimit                                     ? 1
                          : (first >= kTwoByteFirst && first <= kTwoByteLast)     ? 2
                          : (first >= kThreeByteFirst && first <= kThreeByteLast) ? 3
                          : (first >= kFourByteFirst && first <= kFourByteLast)   ? 4
                                                                                  : 0;
    bool valid = length != 0 && i + length <= s.size();

    for (size_t k = 1; valid && k < length; k++) valid = (bytes[i + k] & kContinuationMask) == kContinuationMarker;
    if (!valid) {
        i++;
        return first;
    }

    u32 codePoint = length == 1   ? first
                    : length == 2 ? (first & kTwoBytePayload)
                    : length == 3 ? (first & kThreeBytePayload)
                                  : (first & kFourBytePayload);

    for (size_t k = 1; k < length; k++) codePoint = (codePoint << 6) | (bytes[i + k] & kContinuationPayload);
    i += length;
    return codePoint;
}

// The characters in the atlas: ASCII, Latin-1 and the symbols the engine's log prints
std::vector<u32> atlasChars() {
    std::vector<u32> out;
    for (u32 c = kFirstAtlasAscii; c < kEndAtlasAscii; c++) out.push_back(c);
    for (u32 c = kFirstAtlasLatin1; c < kEndAtlasLatin1; c++) out.push_back(c);

    // The symbols, in the order the atlas lays them out: arrows (right, left, up, down), minus, ellipsis,
    // comparisons (<=, >=, !=, ~=), square root, infinity, dashes, quotes, bullet, Greek (alpha, beta, theta, pi,
    // Delta), subscripts 0 to 2, superscript 2 and 0, triangles (up, down) and the full block
    for (u32 c : {0x2192u, 0x2190u, 0x2191u, 0x2193u, 0x2212u, 0x2026u, 0x2264u, 0x2265u, 0x2260u, 0x2248u, 0x221Au,
                  0x221Eu, 0x2013u, 0x2014u, 0x2018u, 0x2019u, 0x201Cu, 0x201Du, 0x2022u, 0x03B1u, 0x03B2u, 0x03B8u,
                  0x03C0u, 0x0394u, 0x2080u, 0x2081u, 0x2082u, 0x00B2u, 0x2070u, 0x25B2u, 0x25BCu, 0x2588u})
        out.push_back(c);

    return out;
}

}  // namespace

struct TextRenderer::Impl {
    id<MTLDevice> device = nil;
    id<MTLRenderPipelineState> pipeline = nil;
    id<MTLTexture> atlas = nil;
    f32 atlasPixels = 0;  // the font size the atlas was drawn at
    f32 cellW = 0, cellH = 0, lineH = 0;
    std::unordered_map<u32, Glyph> glyphs;
    Glyph solid, missing;
    u32 width = 0, height = 0;
    f32 fontPixels = kDefaultFontPixels;
    bool crisp = false;
    std::vector<Vertex> vertices;

    f32 metricsPixels = 0;  // the font size the layout below is of
    u32 atlasW = 0, atlasH = 0;
    f32 ascent = 0;
    struct Placed {
        CGGlyph glyph;
        f32 x, y;  // its cell's top left
    };

    std::vector<Placed> placed;

    bool ensurePipeline(id<MTLDevice> metalDevice);
    void measure();
    void buildAtlas();

    // One textured rectangle: two triangles, from the atlas cell at `glyph` (gw by gh of it) in the colour
    void quad(f32 x, f32 y, f32 w, f32 h, const Glyph& glyph, f32 gw, f32 gh, Color color) {
        const f32 x1 = x + w, y1 = y + h, u1 = glyph.u + gw, v1 = glyph.v + gh;
        const Vertex topLeft{{x, y}, {glyph.u, glyph.v}, {color.r, color.g, color.b, color.a}},
            topRight{{x1, y}, {u1, glyph.v}, {color.r, color.g, color.b, color.a}},
            bottomRight{{x1, y1}, {u1, v1}, {color.r, color.g, color.b, color.a}},
            bottomLeft{{x, y1}, {glyph.u, v1}, {color.r, color.g, color.b, color.a}};

        vertices.insert(vertices.end(), {topLeft, topRight, bottomRight, topLeft, bottomRight, bottomLeft});
    }
};

bool TextRenderer::Impl::ensurePipeline(id<MTLDevice> metalDevice) {
    if (pipeline) return true;
    if (device) return false;  // failed before
    device = metalDevice;
    NSError* error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:@(kShaderSource) options:nil error:&error];
    if (!library) {
        LOG_ERROR("overlay: text shader: %s", error.localizedDescription.UTF8String);
        return false;
    }

    MTLRenderPipelineDescriptor* pipelineDescriptor = [MTLRenderPipelineDescriptor new];
    pipelineDescriptor.vertexFunction = [library newFunctionWithName:@"vs_Text"];
    pipelineDescriptor.fragmentFunction = [library newFunctionWithName:@"ps_Text"];
    pipelineDescriptor.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;  // render::Renderer::kColorFormat
    pipelineDescriptor.colorAttachments[0].blendingEnabled = YES;
    pipelineDescriptor.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    pipelineDescriptor.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    pipelineDescriptor.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
    pipelineDescriptor.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
    pipeline = [device newRenderPipelineStateWithDescriptor:pipelineDescriptor error:&error];
    if (!pipeline) LOG_ERROR("overlay: text pipeline: %s", error.localizedDescription.UTF8String);

    return pipeline != nil;
}

// The layout, at begin() (before the atlas exists: the batch's quads take their cells from it):
// one cell per character the font has, a monospace font's advance wide and its ascent and descent
// (and a row) high, 32 to a row; cell 0 is solid, for rectangles
void TextRenderer::Impl::measure() {
    metricsPixels = fontPixels;
    NSFont* font = [NSFont monospacedSystemFontOfSize:fontPixels weight:NSFontWeightRegular];
    CTFontRef coreTextFont = (__bridge CTFontRef)font;
    UniChar widest = 'M';
    CGGlyph widestGlyph = 0;

    CTFontGetGlyphsForCharacters(coreTextFont, &widest, &widestGlyph, 1);
    CGSize advance{};
    CTFontGetAdvancesForGlyphs(coreTextFont, kCTFontOrientationHorizontal, &widestGlyph, &advance, 1);
    ascent = f32(CTFontGetAscent(coreTextFont));
    cellW = std::ceil(f32(advance.width));
    cellH = std::ceil(ascent + f32(CTFontGetDescent(coreTextFont))) + 1;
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
    glyphs.clear();
    placed.clear();
    for (size_t i = 0; i < chars.size(); i++) {
        UniChar character = UniChar(chars[i]);
        CGGlyph glyph = 0;
        if (!CTFontGetGlyphsForCharacters(coreTextFont, &character, &glyph, 1) || !glyph) continue;
        const Glyph cell = cellOrigin(u32(i + 1));
        glyphs[chars[i]] = cell;
        placed.push_back({glyph, cell.u, cell.v});
    }

    missing = glyphs.count('?') ? glyphs['?'] : solid;
}

// The atlas: the layout's glyphs drawn by CoreText into an 8-bit coverage image
void TextRenderer::Impl::buildAtlas() {
    atlasPixels = metricsPixels;
    NSFont* font = [NSFont monospacedSystemFontOfSize:metricsPixels weight:NSFontWeightRegular];
    CTFontRef coreTextFont = (__bridge CTFontRef)font;
    const u32 w = atlasW, h = atlasH;
    std::vector<u8> pixels(size_t(w) * h, 0);
    CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
    CGContextRef context =
        CGBitmapContextCreate(pixels.data(), w, h, kAtlasBitsPerComponent, w, gray, kCGImageAlphaNone);

    CGColorSpaceRelease(gray);
    CGContextSetGrayFillColor(context, 1, 1);
    CGContextSetShouldSmoothFonts(context, false);
    CGContextSetShouldAntialias(context, !crisp);

    // (CoreGraphics' y goes up from the image's last row)
    CGContextFillRect(context, CGRectMake(0, f32(h) - cellH, cellW, cellH));
    for (const Placed& placedGlyph : placed) {
        const CGPoint at = CGPointMake(placedGlyph.x, f32(h) - placedGlyph.y - 1 - ascent);  // the baseline
        CTFontDrawGlyphs(coreTextFont, &placedGlyph.glyph, &at, 1, context);
    }

    CGContextRelease(context);
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                          width:w
                                                                                         height:h
                                                                                      mipmapped:NO];

    descriptor.usage = MTLTextureUsageShaderRead;
    atlas = [device newTextureWithDescriptor:descriptor];
    [atlas replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:pixels.data() bytesPerRow:w];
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

void TextRenderer::draw(void* commandBuffer, void* texture) {
    Impl& impl = *impl_;
    if (impl.vertices.empty()) return;
    id<MTLCommandBuffer> metalCommandBuffer = (__bridge id<MTLCommandBuffer>)commandBuffer;
    id<MTLTexture> target = (__bridge id<MTLTexture>)texture;
    if (!impl.ensurePipeline(metalCommandBuffer.device)) return;
    if (!impl.atlas || impl.atlasPixels != impl.metricsPixels) impl.buildAtlas();  // begin()'s layout
    MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    passDescriptor.colorAttachments[0].texture = target;
    passDescriptor.colorAttachments[0].loadAction = MTLLoadActionLoad;
    passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [metalCommandBuffer renderCommandEncoderWithDescriptor:passDescriptor];
    encoder.label = @"overlay text";
    [encoder setRenderPipelineState:impl.pipeline];

    // A buffer of its own per frame: offscreen sequences commit frames back to back without waiting
    id<MTLBuffer> vertexBuffer = [impl.device newBufferWithBytes:impl.vertices.data()
                                                          length:impl.vertices.size() * sizeof(Vertex)
                                                         options:MTLResourceStorageModeShared];
    const f32 size[2] = {f32(impl.width), f32(impl.height)};

    // The shader's buffer(0) is the vertices, buffer(1) the target's size, texture(0) the atlas
    [encoder setVertexBuffer:vertexBuffer offset:0 atIndex:0];
    [encoder setVertexBytes:size length:sizeof(size) atIndex:1];
    [encoder setFragmentTexture:impl.atlas atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:NSUInteger(impl.vertices.size())];
    [encoder endEncoding];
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
