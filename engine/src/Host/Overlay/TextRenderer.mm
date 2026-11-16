#include "Overlay/TextRenderer.h"

#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#import <Metal/Metal.h>

#include <cmath>
#include <unordered_map>
#include <vector>

#include "Gear/Logging/Log.h"

namespace Host::Overlay {

namespace {

// The next character of s from byte i: a valid UTF-8 sequence, or the byte as Latin-1
u32 nextChar(const std::string& s, size_t& i) {
    const auto* b = reinterpret_cast<const unsigned char*>(s.data());
    const unsigned char c = b[i];
    const size_t n = c < 0x80                   ? 1
                     : (c >= 0xC2 && c <= 0xDF) ? 2
                     : (c >= 0xE0 && c <= 0xEF) ? 3
                     : (c >= 0xF0 && c <= 0xF4) ? 4
                                                : 0;
    bool valid = n != 0 && i + n <= s.size();

    for (size_t k = 1; valid && k < n; k++) valid = (b[i + k] & 0xC0) == 0x80;
    if (!valid) {
        i++;
        return c;
    }

    u32 cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
    for (size_t k = 1; k < n; k++) cp = (cp << 6) | (b[i + k] & 0x3F);
    i += n;
    return cp;
}

// The characters in the atlas: ASCII, Latin-1 and the symbols the engine's log prints
std::vector<u32> atlasChars() {
    std::vector<u32> out;
    for (u32 c = 32; c < 127; c++) out.push_back(c);
    for (u32 c = 160; c < 256; c++) out.push_back(c);
    for (u32 c : {0x2192u, 0x2190u, 0x2191u, 0x2193u, 0x2212u, 0x2026u, 0x2264u, 0x2265u, 0x2260u, 0x2248u, 0x221Au,
                  0x221Eu, 0x2013u, 0x2014u, 0x2018u, 0x2019u, 0x201Cu, 0x201Du, 0x2022u, 0x03B1u, 0x03B2u, 0x03B8u,
                  0x03C0u, 0x0394u, 0x2080u, 0x2081u, 0x2082u, 0x00B2u, 0x2070u, 0x25B2u, 0x25BCu, 0x2588u})
        out.push_back(c);

    return out;
}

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
    f32 fontPixels = 13;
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

    bool ensurePipeline(id<MTLDevice> dev);
    void measure();
    void buildAtlas();
    void quad(f32 x, f32 y, f32 w, f32 h, const Glyph& g, f32 gw, f32 gh, Color c) {
        const f32 x1 = x + w, y1 = y + h, u1 = g.u + gw, v1 = g.v + gh;
        const Vertex a{{x, y}, {g.u, g.v}, {c.r, c.g, c.b, c.a}}, b{{x1, y}, {u1, g.v}, {c.r, c.g, c.b, c.a}},
            cc{{x1, y1}, {u1, v1}, {c.r, c.g, c.b, c.a}}, d{{x, y1}, {g.u, v1}, {c.r, c.g, c.b, c.a}};

        vertices.insert(vertices.end(), {a, b, cc, a, cc, d});
    }
};

bool TextRenderer::Impl::ensurePipeline(id<MTLDevice> dev) {
    if (pipeline) return true;
    if (device) return false;  // failed before
    device = dev;
    NSError* error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:@(kShaderSource) options:nil error:&error];
    if (!library) {
        LOG_ERROR("overlay: text shader: %s", error.localizedDescription.UTF8String);
        return false;
    }

    MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = [library newFunctionWithName:@"vs_Text"];
    pd.fragmentFunction = [library newFunctionWithName:@"ps_Text"];
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;  // render::Renderer::kColorFormat
    pd.colorAttachments[0].blendingEnabled = YES;
    pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    pd.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
    pd.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
    pipeline = [device newRenderPipelineStateWithDescriptor:pd error:&error];
    if (!pipeline) LOG_ERROR("overlay: text pipeline: %s", error.localizedDescription.UTF8String);

    return pipeline != nil;
}

// The layout, at begin() (before the atlas exists: the batch's quads take their cells from it):
// one cell per character the font has, a monospace font's advance wide and its ascent and descent
// (and a row) high, 32 to a row; cell 0 is solid, for rectangles
void TextRenderer::Impl::measure() {
    metricsPixels = fontPixels;
    NSFont* font = [NSFont monospacedSystemFontOfSize:fontPixels weight:NSFontWeightRegular];
    CTFontRef ct = (__bridge CTFontRef)font;
    UniChar m = 'M';
    CGGlyph mg = 0;

    CTFontGetGlyphsForCharacters(ct, &m, &mg, 1);
    CGSize advance{};
    CTFontGetAdvancesForGlyphs(ct, kCTFontOrientationHorizontal, &mg, &advance, 1);
    ascent = f32(CTFontGetAscent(ct));
    cellW = std::ceil(f32(advance.width));
    cellH = std::ceil(ascent + f32(CTFontGetDescent(ct))) + 1;
    lineH = cellH + std::round(fontPixels * 0.15f);
    const std::vector<u32> chars = atlasChars();
    const u32 cols = 32, rows = u32(chars.size() + 1 + cols - 1) / cols;
    atlasW = u32(cellW) * cols;
    atlasH = u32(cellH) * rows;
    auto cellOrigin = [&](u32 index) { return Glyph{f32(index % cols) * cellW, f32(index / cols) * cellH}; };
    solid = cellOrigin(0);
    solid.u += 0.5f * cellW;  // its middle: a rectangle samples one texel
    solid.v += 0.5f * cellH;
    glyphs.clear();
    placed.clear();
    for (size_t i = 0; i < chars.size(); i++) {
        UniChar u = UniChar(chars[i]);
        CGGlyph g = 0;
        if (!CTFontGetGlyphsForCharacters(ct, &u, &g, 1) || !g) continue;
        const Glyph cell = cellOrigin(u32(i + 1));
        glyphs[chars[i]] = cell;
        placed.push_back({g, cell.u, cell.v});
    }

    missing = glyphs.count('?') ? glyphs['?'] : solid;
}

// The atlas: the layout's glyphs drawn by CoreText into an 8-bit coverage image
void TextRenderer::Impl::buildAtlas() {
    atlasPixels = metricsPixels;
    NSFont* font = [NSFont monospacedSystemFontOfSize:metricsPixels weight:NSFontWeightRegular];
    CTFontRef ct = (__bridge CTFontRef)font;
    const u32 w = atlasW, h = atlasH;
    std::vector<u8> pixels(size_t(w) * h, 0);
    CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
    CGContextRef ctx = CGBitmapContextCreate(pixels.data(), w, h, 8, w, gray, kCGImageAlphaNone);

    CGColorSpaceRelease(gray);
    CGContextSetGrayFillColor(ctx, 1, 1);
    CGContextSetShouldSmoothFonts(ctx, false);
    CGContextSetShouldAntialias(ctx, !crisp);

    // (CoreGraphics' y goes up from the image's last row)
    CGContextFillRect(ctx, CGRectMake(0, f32(h) - cellH, cellW, cellH));
    for (const Placed& p : placed) {
        const CGPoint at = CGPointMake(p.x, f32(h) - p.y - 1 - ascent);  // the baseline
        CTFontDrawGlyphs(ct, &p.glyph, &at, 1, ctx);
    }

    CGContextRelease(ctx);
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                 width:w
                                                                                height:h
                                                                             mipmapped:NO];

    d.usage = MTLTextureUsageShaderRead;
    atlas = [device newTextureWithDescriptor:d];
    [atlas replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:pixels.data() bytesPerRow:w];
}

TextRenderer::TextRenderer(bool crisp) : impl_(std::make_unique<Impl>()) { impl_->crisp = crisp; }
TextRenderer::~TextRenderer() = default;

void TextRenderer::begin(u32 width, u32 height, f32 fontPixels) {
    impl_->width = width;
    impl_->height = height;
    impl_->fontPixels = std::max(6.0f, std::round(fontPixels));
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
            const Glyph& g = it != impl_->glyphs.end() ? it->second : impl_->missing;
            impl_->quad(x, y, impl_->cellW, impl_->cellH, g, impl_->cellW, impl_->cellH, color);
        }

        x += impl_->cellW;
    }

    return x;
}

void TextRenderer::draw(void* commandBuffer, void* texture) {
    Impl& m = *impl_;
    if (m.vertices.empty()) return;
    id<MTLCommandBuffer> cb = (__bridge id<MTLCommandBuffer>)commandBuffer;
    id<MTLTexture> target = (__bridge id<MTLTexture>)texture;
    if (!m.ensurePipeline(cb.device)) return;
    if (!m.atlas || m.atlasPixels != m.metricsPixels) m.buildAtlas();  // begin()'s layout
    MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
    p.colorAttachments[0].texture = target;
    p.colorAttachments[0].loadAction = MTLLoadActionLoad;
    p.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:p];
    enc.label = @"overlay text";
    [enc setRenderPipelineState:m.pipeline];

    // A buffer of its own per frame: offscreen sequences commit frames back to back without waiting
    id<MTLBuffer> vb = [m.device newBufferWithBytes:m.vertices.data()
                                             length:m.vertices.size() * sizeof(Vertex)
                                            options:MTLResourceStorageModeShared];
    const f32 size[2] = {f32(m.width), f32(m.height)};

    [enc setVertexBuffer:vb offset:0 atIndex:0];
    [enc setVertexBytes:size length:sizeof(size) atIndex:1];
    [enc setFragmentTexture:m.atlas atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:NSUInteger(m.vertices.size())];
    [enc endEncoding];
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
