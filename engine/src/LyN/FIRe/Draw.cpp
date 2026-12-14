#include "FIRe/Draw.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>
#include <array>
#include <map>

#include "Gear/Logging/Log.h"
#include "FIRe/Swf/Records.h"
#include "FIRe/TextLayout.h"
#include "FIRe/Movie.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/FIRePlayer.h"
#include "FIRe/Interface.h"
#include "FIRe/EdgeShift.h"
#include "FIRe/DisplayList/DisplayObject.h"
#include "FIRe/Tessellation/Fix16Math.h"
#include "FIRe/Swf/Shape.h"
#include "FIRe/Tessellation/Mesh.h"
#include "FIRe/Tessellation/ShapePaths.h"
#include "FIRe/Tessellation/Stroke.h"
#include "FIRe/Tessellation/Strip.h"
#include "FIRe/Tessellation/Sweep.h"

// FIRe's draw pass and its two helpers, in one file:
//   drawPlayer      the display list drawn onto the render device (shapes, text fields, masks)
//   gradientKeyHash, gradientRampSize, makeGradientRamp
//                   the ramp texture of a gradient fill (0xAB51D0, 0xAB52A0, 0xB48650)
//   ShapeMeshes     the shape tessellator's front end: a shape's meshes by scale and matrix (0xB3CCE0, 0xB3D270)
// Was: Draw.cpp, GradientRamp.cpp, Tessellator.cpp (and their headers Draw.h, GradientRamp.h, Tessellator.h).
// Specified by docs/formats/fire.md (8.7 tessellation, 8.8 masks, 8.9 gradients, 8.13 the stage matrix).

namespace LyN::FIRe {

namespace {

// ---- the draw pass

constexpr u8 kFullChannel = 255;                // an opaque white channel
constexpr f32 kColorByteMax = 255.0f;           // a colour byte or an addition to 0-1 (0xC3AAE0)
constexpr f32 kMultiplierUnit = 256.0f;         // the colour transform's 8.8 fixed point one
constexpr i32 kMultiplierShift = 8;             // the same as a shift: each byte x mult >> 8
constexpr f32 kFixedPointScale = 65536.0f;      // the 16.16 matrix elements to floats
constexpr f32 kGradientSquareTwips = 32768.0f;  // the gradient square's twips across the texture (0xB3C4B0)
constexpr f32 kQuarterPixel = 0.25f;            // the device's vertex unit (quarter pixels) in pixels
constexpr i32 kRgbaChannelCount = 4;            // R, G, B, A
constexpr u32 kBlendModeCount = 15;             // the SWF's blend bytes 0 to 14 (0xB0E700)

// the SWF's gradient kinds as the ramp key spells them (GradientKey::mode)
constexpr u8 kRampModeLinear = 0;
constexpr u8 kRampModeRadial = 1;
constexpr u8 kRampModeFocal = 2;

// a bitmap fill's type - kRepeatingBitmap carries the clamp and smoothing flags
constexpr i32 kBitmapClippedBit = 1;      // bit 0: clipped (clamp)
constexpr i32 kBitmapNotSmoothedBit = 2;  // bit 1: not smoothed

constexpr u32 kWarningCodeNotDrawn = 9002;  // the log code of "... not drawn"
constexpr u32 kWarnKeyPointerShift = 32;    // the warned text's pointer sits above the value in the dedup key

// ---- the display sizes of the screen ratios (fireDisplaySize)

constexpr u32 kDisplayWidth = 800;  // the width of ratios 1, 3 and 4
constexpr u32 kDisplayHeightRatio1 = 600;
constexpr u32 kDisplayHeightRatio3 = 450;
constexpr u32 kDisplayHeightRatio4 = 500;
constexpr u32 kDisplayDefaultSize = 512;  // any other ratio: 512 x 512

// ---- the gradient ramp

constexpr u32 kInitialTexel = 0xFF0000FF;  // 0xFF0000FF as FUN_00482130 fills the texture

constexpr u64 kFnvOffsetBasis = 0xCBF29CE484222325ull;  // FNV-1a
constexpr u64 kFnvPrime = 0x100000001B3ull;

constexpr f32 kRatioStepLimit = 256;        // the start of the smallest-step search (DAT_00c69828)
constexpr f32 kFinestStepTexels = 2048.0f;  // 2048 (0xCFC570) over the smallest ratio step
constexpr u32 kTexelsPerStop = 16;          // a fine ramp has at least this many texels a stop
constexpr u32 kTexelsPerStopCoarse = 8;     // a ramp of slow colour changes has this many a stop
constexpr u32 kMaxRampSide = 0x400;         // the largest side of a ramp texture, 1024
constexpr u32 kRampSideRefused = 0x1001;    // 0xAB51D0 refuses a side from here: up to 0x1000
constexpr u32 kRampMinWidth = 2;            // 0xAB51D0: the width at least 2 (0xFFFFFFF4 otherwise)

constexpr u8 kLastRatio = 0xFF;  // a stop after ratio 255 ends the ramp
constexpr u32 kRatioBits = 8;    // a ratio byte's bits: the ramp's steps scale from them

// 9.23 fixed point of the colour steps (0xB48650)
constexpr u32 kColorOne9Dot23 = 0x800000u;   // one colour level
constexpr u32 kColorHalf9Dot23 = 0x400000u;  // a half, added to round
constexpr u32 kColorFractionBits = 23;       // the bits below the colour byte

constexpr u32 kRampTableEntries = 8192;  // [I] the colour table's entries (the ramp has at most 1024 steps)

constexpr i32 kFixedOne16 = 0x10000;   // 1.0 in 16.16: the radial ramp's lengths (0xB04130)
constexpr i32 kRadialIndexShift = 15;  // 16.16 length to a ramp index, doubled

// ---- the shape tessellator

constexpr f32 kInverseFixedOne = 1.5258789e-05f;  // 1 / 65536: the mesh's scale to twips

}  // namespace

// 0xB0E700 (the SWF's blend byte to FIRe's) then 0xC3C4E0 (FIRe's to the device's index)
BlendMode blendModeOf(u8 swf) {
    static constexpr BlendMode kModes[kBlendModeCount] = {
        BlendMode::Normal,  BlendMode::Normal, BlendMode::Layer,      BlendMode::Multiply, BlendMode::Screen,
        BlendMode::Lighten, BlendMode::Darken, BlendMode::Difference, BlendMode::Add,      BlendMode::Subtract,
        BlendMode::Invert,  BlendMode::Alpha,  BlendMode::Erase,      BlendMode::Overlay,  BlendMode::Hardlight,
    };

    return swf < kBlendModeCount ? kModes[swf] : BlendMode::Normal;
}

MaskCoverage& maskCoverage() {
    static MaskCoverage coverage;
    return coverage;
}

namespace {

struct VertexXYUV {
    f32 x, y, u, v;
};

struct Context {
    Player& player;
    RenderDevice& device;

    // The masks in force, outermost first, with their matrices: submitted as a chain each time it
    // changes (0xAD8050)
    struct Mask {
        const DisplayObject* object;
        Matrix parent;  // its parent's matrix to the display
        Anchor anchor;  // the HUD element it belongs to (the widescreen setting, EdgeAnchors.h)
    };

    std::vector<Mask> masks;
    bool submittingMask = false;
    Matrix stage;  // the stage's matrix to the display (0xADF8F0), under every object

    // The widescreen setting's tag: the device stamps the anchor of the element being drawn on its draws
    // (EdgeShift.h); `anchor` is the element's, kept here for the masks' redraws. Nothing in the exe
    AnchorTagDevice* tag = nullptr;
    Anchor anchor = Anchor::None;
    u32 depth = 0;  // how deep in the display list the clip being drawn is (the table's names are at depth 1 and 2)
};

// The widescreen table's names are looked up for the root's children and their children (EdgeAnchors.h)
constexpr u32 kAnchorDepth = 2;

// Draws `object` as part of the element `anchor` (the draws it makes are tagged with it)
struct AnchorScope {
    Context& context;
    Anchor saved;

    AnchorScope(Context& scopeContext, Anchor anchor) : context(scopeContext), saved(scopeContext.anchor) {
        context.anchor = anchor;
        if (context.tag) context.tag->anchorSet(anchor);
    }

    ~AnchorScope() {
        context.anchor = saved;
        if (context.tag) context.tag->anchorSet(saved);
    }
};

void warnOnce(const char* what, u32 value) {
    static std::unordered_set<u64> seen;

    if (seen.insert(u64(reinterpret_cast<uintptr_t>(what)) << kWarnKeyPointerShift | value).second)
        Gear::logCoded("FIRe", Gear::Severity::Warning, kWarningCodeNotDrawn, "%s %#x not drawn", what, value);
}

// The draw's colour constants from the colour and the colour transform (FIRe's state flush
// 0xB02B20): with no negative multiplier the colour is multiplied on the CPU (each byte x mult
// >> 8, kept to a byte, no clamp) and the device's multipliers are 1; otherwise the colour goes
// as it is with the multipliers / 256. The additions go / 255 (0xC3AAE0).
void colorConstants(const ColorTransform& transform, const Rgba& color, bool premultiply, DrawState& state) {
    const i32 bytes[kRgbaChannelCount] = {color.r, color.g, color.b, color.a};

    premultiply = premultiply && transform.mult[0] >= 0 && transform.mult[1] >= 0 && transform.mult[2] >= 0 &&
                  transform.mult[3] >= 0;

    for (int i = 0; i < kRgbaChannelCount; i++) {
        if (premultiply) {
            state.color[i] = f32(u8((bytes[i] * transform.mult[i]) >> kMultiplierShift)) / kColorByteMax;
            state.mult[i] = 1.0f;
        } else {
            state.color[i] = bytes[i] / kColorByteMax;
            state.mult[i] = f32(transform.mult[i]) / kMultiplierUnit;
        }

        state.add[i] = f32(transform.add[i]) / kColorByteMax;
    }
}

// The inverse of a fill's matrix as floats, twips of the shape to the fill's own space (a bitmap's
// pixels, the gradient square's twips). [I] The exe inverts the fill matrix concatenated with the
// node's world matrix, both in 16.16, with a snap of a near 1:1 bitmap to exact scale and whole
// pixels (0xAEE230, docs/formats/fire.md 8.13); the UVs here come from the fill matrix alone in
// floats, which the world matrix's own 16.16 doesn't touch (docs/deviations.md T30 (6)).
Affine floatInverse(const Matrix& matrix) {
    const f32 elementA = f32(matrix.a) / kFixedPointScale;
    const f32 elementB = f32(matrix.b) / kFixedPointScale;
    const f32 elementC = f32(matrix.c) / kFixedPointScale;
    const f32 elementD = f32(matrix.d) / kFixedPointScale;
    const f32 translateX = f32(matrix.tx);
    const f32 translateY = f32(matrix.ty);
    const f32 determinant = elementA * elementD - elementB * elementC;
    Affine result;

    if (determinant == 0) {
        result.a = result.d = 0;
        result.tx = -translateX;
        result.ty = -translateY;
        return result;
    }

    const f32 inverseDeterminant = 1.0f / determinant;
    result.a = elementD * inverseDeterminant;
    result.b = -elementB * inverseDeterminant;
    result.c = -elementC * inverseDeterminant;
    result.d = elementA * inverseDeterminant;
    result.tx = -(result.a * translateX + result.c * translateY);
    result.ty = -(result.b * translateX + result.d * translateY);

    return result;
}

// A gradient fill (0xAD7FD0, then 0xB3C4B0 for two stops or more) [V, docs/formats/fire.md 8.9]: up
// to sixteen stops (0xAE7770 takes the count's low nibble and reads no spread or interpolation
// mode, nor a focal point); none is opaque black, one is that stop's colour as a solid fill;
// otherwise the ramp texture (FIRe/Draw.h), the colour white once it's made (0xB07AC0),
// sampled linearly with the wrap sampler (0x4BF660). 0xB3C4B0 sets the texture matrix to the fill
// matrix's inverse (0xAEE230) with its elements x 2^-17 and translation x 2^-23 + 0.5, over the
// vertices x 2^-14: the gradient square's 32768 twips across the texture, from its centre.
void drawGradientFill(Context& context, const FillStyle& fill, const ColorTransform& transform, DrawState& state,
                      Affine& uvMatrix) {
    const std::vector<GradientRecord>& stops = fill.gradient.records;
    const u32 count = u32(std::min<size_t>(stops.size(), GradientKey::kMaxStops));

    if (count < 2) {
        // (the black stays inside the select: a named local for it changes the instructions)
        colorConstants(transform, count ? stops[0].color : Rgba{0, 0, 0, kFullChannel}, true, state);
        return;
    }

    GradientKey key;
    key.count = u8(count);

    // (an if chain here compiles to other instructions than the original's nested select)
    key.mode = fill.type == FillStyle::kLinearGradient   ? kRampModeLinear
               : fill.type == FillStyle::kRadialGradient ? kRampModeRadial
                                                         : kRampModeFocal;

    for (u32 i = 0; i < count; i++) {
        key.ratio[i] = stops[i].ratio;
        key.rgba[i][0] = stops[i].color.r;
        key.rgba[i][1] = stops[i].color.g;
        key.rgba[i][2] = stops[i].color.b;
        key.rgba[i][3] = stops[i].color.a;
    }

    colorConstants(transform, Rgba{kFullChannel, kFullChannel, kFullChannel, kFullChannel}, true, state);
    state.ramp = &context.player.ramp(key);
    state.repeat = true;
    state.smooth = true;

    const Affine inverse = floatInverse(fill.matrix);
    uvMatrix.a = inverse.a / kGradientSquareTwips;
    uvMatrix.b = inverse.b / kGradientSquareTwips;
    uvMatrix.c = inverse.c / kGradientSquareTwips;
    uvMatrix.d = inverse.d / kGradientSquareTwips;
    uvMatrix.tx = inverse.tx / kGradientSquareTwips + 0.5f;
    uvMatrix.ty = inverse.ty / kGradientSquareTwips + 0.5f;
}

// Teammate markers share the player's registration point. Keep the fan in map
// coordinates so the symbol's own scaling doesn't change its reach.
void drawHeading(Context& context, const Matrix& parent, const auto& copy, const ColorTransform& tint,
                 BlendMode blend) {
    constexpr int segments = 14, bands = 5;
    constexpr f32 halfAngle = 0.46f, radius = 46.0f, twips = 20.0f;
    DrawState state;
    state.matrix = deviceMatrix(parent);
    state.blend = blend;
    auto point = [&](int i, f32 distance) {
        const f32 angle = copy.radians + halfAngle * (2.0f * i / segments - 1.0f);
        return VertexXYUV{twips * (copy.x + distance * std::sin(angle)), twips * (copy.y - distance * std::cos(angle)),
                          0, 0};
    };
    // The icon covers most of the inner bands. Keep the exposed end bright
    // against blue rooms and finish it with a thin arc.
    for (int band = 0; band <= bands; ++band) {
        std::array<VertexXYUV, segments * 6> vertices;
        const f32 inner = radius * band / bands;
        const f32 outer = band == bands ? radius + 2.5f : radius * (band + 1) / bands;
        for (int i = 0; i < segments; ++i) {
            const auto a = point(i, inner), b = point(i, outer);
            const auto c = point(i + 1, outer), d = point(i + 1, inner);
            const std::array<VertexXYUV, 6> quad{a, b, c, a, c, d};
            std::copy(quad.begin(), quad.end(), vertices.begin() + 6 * i);
        }
        const Rgba color = band == bands ? Rgba{205, 249, 255, 185} : Rgba{126, 226, 255, u8(168 - band * 22)};
        colorConstants(tint, color, true, state);
        context.device.drawTriangles(state, VertexFormat::XYUV, vertices.data(), u32(vertices.size()));
    }
}

void drawShape(Context& context, const Shape& shape, const Movie& movie, const Matrix& matrix,
               const ColorTransform& transform, BlendMode blend) {
    // the world matrix's elements are the tessellator's scale as they stand (16.16 quarter pixels per twip)
    const i32 elements[4] = {matrix.a, matrix.b, matrix.c, matrix.d};
    const ShapeMesh* mesh = context.player.mesh(shape, elements);
    if (!mesh) return;

    std::vector<VertexXYUV> vertices;

    for (const ShapeMesh::Batch& batch : mesh->batches) {
        DrawState state;
        state.matrix = deviceMatrix(matrix);
        state.blend = blend;

        Affine uvMatrix;  // the vertices' UVs, computed here (0xC3BC70: formats 1 and 3)
        uvMatrix.a = uvMatrix.d = 0;

        if (context.submittingMask) {
            // masks: white, identity
            colorConstants(ColorTransform{}, Rgba{kFullChannel, kFullChannel, kFullChannel, kFullChannel}, true, state);
        } else if (batch.line) {
            const LineStyle& line = shape.lines[batch.style];

            if (line.hasFill) {
                warnOnce("a line style's fill", line.fill.type);
                continue;
            }

            colorConstants(transform, line.color, true, state);
        } else {
            const FillStyle& fill = shape.fills[batch.style];

            if (fill.type == FillStyle::kSolid) {
                // with the default texture
                colorConstants(transform, fill.color, true, state);
            } else if (fill.isBitmap()) {
                const BitmapDef* bitmap = movie.bitmap(fill.bitmapId);

                if (!bitmap) {
                    warnOnce("bitmap fill with character", fill.bitmapId);
                    continue;
                }

                // a loaded texture's colour is white (0xC39CF0)
                colorConstants(transform, Rgba{kFullChannel, kFullChannel, kFullChannel, kFullChannel}, true, state);
                state.texture = bitmap->textureKey;

                // the UVs (0xB3BE40): scale(1 / w, 1 / h) x the fill matrix's inverse, w and h
                // the bitmap's [I: the tag's size; the texture's isn't read on the player's side]
                const Affine inverse = floatInverse(fill.matrix);
                const f32 scaleX = bitmap->width ? 1.0f / bitmap->width : 0.0f;
                const f32 scaleY = bitmap->height ? 1.0f / bitmap->height : 0.0f;

                uvMatrix.a = scaleX * inverse.a;
                uvMatrix.b = scaleY * inverse.b;
                uvMatrix.c = scaleX * inverse.c;
                uvMatrix.d = scaleY * inverse.d;
                uvMatrix.tx = scaleX * inverse.tx;
                uvMatrix.ty = scaleY * inverse.ty;

                // fill + 0x70: bit 0 clipped (clamp), bit 1 not smoothed [I: the type - 0x40]; the
                // device smooths every bitmap anyway (0x4BF700, the players' flag 4)
                state.repeat = !((fill.type - FillStyle::kRepeatingBitmap) & kBitmapClippedBit);
                state.smooth = !((fill.type - FillStyle::kRepeatingBitmap) & kBitmapNotSmoothedBit);
            } else if (fill.isGradient()) {
                drawGradientFill(context, fill, transform, state, uvMatrix);
            } else {
                warnOnce("fill type", fill.type);
                continue;
            }
        }

        state.uvMatrix = uvMatrix;

        // a stroke's vertices are in quarter pixels with the matrix applied: drawn with its translation
        // alone (0xB3DD30)
        const f32 unit = batch.line ? 1.0f : mesh->toTwips;

        if (batch.line) {
            state.matrix = Affine{};
            state.matrix.a = state.matrix.d = kQuarterPixel;
            state.matrix.tx = f32(matrix.tx) / f32(1 << kSubPixelShift);
            state.matrix.ty = f32(matrix.ty) / f32(1 << kSubPixelShift);
        }

        vertices.resize(batch.xy.size() / 2);

        for (size_t i = 0; i < vertices.size(); i++) {
            const f32 x = batch.xy[i * 2] * unit;
            const f32 y = batch.xy[i * 2 + 1] * unit;
            f32 texU;
            f32 texV;

            uvMatrix.apply(x, y, texU, texV);
            vertices[i] = {x, y, texU, texV};
        }

        context.device.drawTriangles(state, VertexFormat::XYUV, vertices.data(), u32(vertices.size()));
    }
}

// Text: a run of glyph quads per atlas page and colour (0xC3E820 -> 0xC3E8B0: six vertices a
// glyph, format 1, the page bound smoothed)
void drawText(Context& context, const TextField& field, const Matrix& matrix, const ColorTransform& transform,
              BlendMode blend) {
    if (context.submittingMask) return;  // [I] a text field as a mask isn't drawn into it

    const TextLayout& layout = context.player.layout(field);
    std::vector<VertexXYUV> vertices;

    for (size_t i = 0; i < layout.quads.size();) {
        const GlyphQuad& first = layout.quads[i];
        vertices.clear();
        size_t j = i;

        for (; j < layout.quads.size(); j++) {
            const GlyphQuad& quad = layout.quads[j];

            if (quad.font != first.font || quad.page != first.page || quad.color.r != first.color.r ||
                quad.color.g != first.color.g || quad.color.b != first.color.b)
                break;

            // 0xC3DD70: (x0 y0 u0 v0) (x1 y0 u1 v0) (x0 y1 u0 v1), (x1 y0 u1 v0) (x1 y1 u1 v1)
            // (x0 y1 u0 v1); a turned glyph's top-right is (u0, v1) and bottom-left (u1, v0)
            const VertexXYUV topLeft{quad.x0, quad.y0, quad.u0, quad.v0};
            const VertexXYUV bottomRight{quad.x1, quad.y1, quad.u1, quad.v1};
            const VertexXYUV topRight = quad.rotated ? VertexXYUV{quad.x1, quad.y0, quad.u0, quad.v1}
                                                     : VertexXYUV{quad.x1, quad.y0, quad.u1, quad.v0};
            const VertexXYUV bottomLeft = quad.rotated ? VertexXYUV{quad.x0, quad.y1, quad.u1, quad.v0}
                                                       : VertexXYUV{quad.x0, quad.y1, quad.u0, quad.v1};

            for (const VertexXYUV& vertex : {topLeft, topRight, bottomLeft, topRight, bottomRight, bottomLeft})
                vertices.push_back(vertex);
        }

        if (first.page >= first.font->pages().size()) {
            i = j;
            continue;
        }

        DrawState state;
        state.matrix = deviceMatrix(matrix);
        state.blend = blend;

        // [I] state +0x2F is the font's +0x4E (0xAD28D0), whose value isn't known: taken as 0, so
        // the colour is premultiplied like a shape's
        colorConstants(transform, first.color, true, state);
        state.texture = first.font->pages()[first.page];
        state.textureBc4 = true;
        state.smooth = true;
        context.device.drawTriangles(state, VertexFormat::XYUV, vertices.data(), u32(vertices.size()));
        i = j;
    }
}

void drawObject(Context& context, const DisplayObject& object, const Matrix& parent,
                const ColorTransform& parentTransform, BlendMode blend);

// The chain of masks in force, submitted again (0xAD8050): the first through BeginSubmitMask, the
// others through NextNestedMask, then EndSubmitMask; none left, DisableMask
void submitMasks(Context& context) {
    if (context.masks.empty()) {
        context.device.disableMask();
        return;
    }

    context.submittingMask = true;

    for (size_t i = 0; i < context.masks.size(); i++) {
        if (i == 0)
            context.device.beginSubmitMask();
        else
            context.device.nextNestedMask();

        const Context::Mask& entry = context.masks[i];
        const AnchorScope anchorScope(context, entry.anchor);
        drawObject(context, *entry.object, entry.parent, ColorTransform{}, BlendMode::Normal);
    }

    context.submittingMask = false;
    context.device.endSubmitMask();
}

// What a mask puts in the stencil, as 0xB0B7C0 -> 0xB0B8F0 find it [V, docs/formats/fire.md 8.8,
// 2026-11-11]: a mask with children (0x98) has its record filled from their subtree (0xB08D40 ->
// 0xB0B270, then 0xB08450 over the children: the shapes, morph shapes and text fields in it, 0xB09980);
// a mask without children is drawn as the node it is (0xB09980 -> its own records), and for a clip
// that is nothing: no record is made (a clip's case 6 there goes to the drawing API's recorder 0xB08E20
// only when the movie drew into it, and no movie does), so the masked siblings are handed back to
// the parent's loop (0xB0B8F0 sets the next-sibling cursor) and draw as if the mask weren't
// there. A record with children but nothing in it stays empty (+0x1C null), and the chain driver
// 0xAD8050 then refuses it: what it masks isn't drawn.
enum class MaskContent { NoRecord, Empty, Draws };

// A shape, a morph shape or a text field among a mask's children and theirs (visible or not)
bool drawsInto(const DisplayObject& object) {
    switch (object.kind()) {
        case DisplayObject::Kind::MovieClip:
            for (const auto& [depth, child] : static_cast<const MovieClip&>(object).children())
                if (drawsInto(*child)) return true;

            return false;
        default:
            return true;
    }
}

MaskContent maskContent(const DisplayObject& object) {
    if (object.kind() != DisplayObject::Kind::MovieClip) return MaskContent::Draws;

    const MovieClip& clip = static_cast<const MovieClip&>(object);
    if (clip.children().empty()) return MaskContent::NoRecord;

    return drawsInto(clip) ? MaskContent::Draws : MaskContent::Empty;
}

void drawChildren(Context& context, const MovieClip& clip, const Matrix& matrix, const ColorTransform& transform,
                  BlendMode blend) {
    std::vector<u16> clipDepths;  // this clip's masks in force (0xB0B7C0)
    u16 emptyUntil = 0;           // the depth up to which an empty mask's siblings aren't drawn

    auto popMask = [&]() {
        clipDepths.pop_back();
        context.masks.pop_back();
        submitMasks(context);
    };

    for (const auto& [depth, child] : clip.children()) {
        while (!clipDepths.empty() && depth > clipDepths.back()) popMask();

        if (depth > emptyUntil) emptyUntil = 0;

        if (child->clipDepth()) {
            // a mask: its triangles mask the siblings up to its clip depth; not drawn itself
            if (context.submittingMask) continue;  // [I] masks inside a mask aren't drawn

            const MaskContent content = maskContent(*child);
            maskCoverage().count[size_t(content)]++;

            if (content == MaskContent::NoRecord) continue;  // docs/deviations.md T169: resolved, the exe does the same

            if (content == MaskContent::Empty) {
                // [I] what the refused chain stops is only these siblings
                emptyUntil = std::max(emptyUntil, child->clipDepth());
                continue;
            }

            clipDepths.push_back(child->clipDepth());
            context.masks.push_back({child.get(), matrix, context.anchor});
            submitMasks(context);
            continue;
        }

        if (emptyUntil) continue;

        // The widescreen setting: an element the movie's table names (the root's children and theirs) carries its edge
        Anchor anchor = context.anchor;
        if (context.tag && context.depth < kAnchorDepth) {
            const Anchor named = edgeAnchorOf(child->name());
            if (named != Anchor::None) anchor = named;
        }

        const AnchorScope anchorScope(context, anchor);
        context.depth++;
        drawObject(context, *child, matrix, transform, blend);
        context.depth--;
    }

    while (!clipDepths.empty()) popMask();
}

// The matrix of a node's parent to the display, as 0xB0CDF0 builds it for a script mask: the
// ancestors' matrices from the outermost, under the stage's
Matrix worldOfParent(const Context& context, const DisplayObject& object) {
    std::vector<const DisplayObject*> chain;

    for (const DisplayObject* ancestor = object.parent(); ancestor; ancestor = ancestor->parent())
        chain.push_back(ancestor);

    Matrix world = context.stage;

    for (size_t i = chain.size(); i-- > 0;) world = world * chain[i]->matrix();

    return world;
}

// Pops the mask a masked node pushed
struct MaskScope {
    Context& context;
    bool on;

    ~MaskScope() {
        if (!on) return;

        context.masks.pop_back();
        submitMasks(context);
    }
};

void drawObject(Context& context, const DisplayObject& object, const Matrix& parent,
                const ColorTransform& parentTransform, BlendMode blend) {
    if (!object.visible() && !context.submittingMask) return;  // [I] +0xDC bit 3 as _visible

    // a script mask (MovieClip.setMask, flag +0xDC & 0x40) isn't drawn itself (0xB0B440)
    if (object.isScriptMask() && !context.submittingMask) return;

    const Matrix matrix = parent * object.matrix();
    const ColorTransform transform = parentTransform * object.colorTransform();

    // a subtree whose alpha comes to nothing isn't drawn (0xB0B440: a colour transform that isn't
    // the identity with alpha mult + alpha add <= 0)
    if (!context.submittingMask && !transform.isIdentity() && transform.mult[3] + transform.add[3] <= 0) return;

    // [I] the object's own blend mode, else the one it's drawn in (+0xDA, else +0xDB)
    if (object.blendMode() > 1) blend = blendModeOf(object.blendMode());

    // A masked node (+0xA4 set, 0xB0BE10): the mask's record is made from its subtree under its own
    // global matrix (0xB08D40 with no parent matrix: 0xB0CDF0) and masks this node and everything
    // under it, on top of the masks the ancestors put in force. A mask with nothing to draw masks
    // everything out (8.8). [I] masks inside a mask aren't drawn.
    const DisplayObject* scriptMask = !context.submittingMask ? object.maskPartner() : nullptr;

    if (scriptMask) {
        if (!drawsInto(*scriptMask)) return;

        context.masks.push_back({scriptMask, worldOfParent(context, *scriptMask), context.anchor});
        submitMasks(context);
    }

    const MaskScope maskScope{context, scriptMask != nullptr};

    switch (object.kind()) {
        case DisplayObject::Kind::Shape:
            drawShape(context, static_cast<const ShapeObject&>(object).shape(), object.movie(), matrix, transform,
                      blend);
            break;
        case DisplayObject::Kind::MovieClip: {
            const auto& clip = static_cast<const MovieClip&>(object);
            // Draw extras first so the original stays on top when positions overlap.
            if (!context.submittingMask) {
                constexpr f32 kTwipsPerPixel = 20.0f;
                for (const auto& copy : clip.copies) {
                    ColorTransform tint = transform;
                    tint.mult[3] = i32(f32(tint.mult[3]) * copy.alpha);
                    if (copy.showHeading) drawHeading(context, parent, copy, tint, blend);
                }
                for (const auto& copy : clip.copies) {
                    ScaleRotation pose = scaleRotationOf(object.matrix());
                    pose.rotation = copy.radians * 57.29577951308232;
                    Matrix local = matrixFromScaleRotation(object.matrix(), pose);
                    local.tx = i32(copy.x * kTwipsPerPixel);
                    local.ty = i32(copy.y * kTwipsPerPixel);
                    ColorTransform tint = transform;
                    tint.mult[3] = i32(f32(tint.mult[3]) * copy.alpha);
                    drawChildren(context, clip, parent * local, tint, blend);
                }
            }
            drawChildren(context, clip, matrix, transform, blend);
            break;
        }
        case DisplayObject::Kind::TextField:
            drawText(context, static_cast<const TextField&>(object), matrix, transform, blend);
            break;
        case DisplayObject::Kind::MorphShape: {
            // [I] its shape at the object's ratio (FIRe/Swf/Shape.h), drawn as a shape
            const MorphShape& morph = static_cast<const MorphShapeObject&>(object).morph();
            drawShape(context, context.player.morphShape(morph, object.ratio()), object.movie(), matrix, transform,
                      blend);

            break;
        }
    }
}

}  // namespace

Matrix stageMatrix(const Rect& stage, u32 width, u32 height) {
    // 0xADF8F0: the stage scaled to the display by the scale mode (root +0xCA8 & 0xF: 0 showAll,
    // which no movie changes), centred, the translation floored to a whole pixel, in quarter pixels
    // (the sub-pixel shift +0xC80, 2); the player's own matrix (+0x124) is the identity
    const StageRect twips{stage.xMin, stage.xMax, stage.yMin, stage.yMax};
    const StageRect display{0, i32(width), 0, i32(height)};

    return computeStageMatrix(twips, display, kSubPixelShift, 0, Matrix::identity());
}

Affine stageFit(const Rect& stage, u32 width, u32 height) { return deviceMatrix(stageMatrix(stage, width, height)); }

void fireDisplaySize(u32 ratio, u32 viewportWidth, u32 viewportHeight, u32 targetWidth, u32 targetHeight, u32& width,
                     u32& height) {
    switch (ratio) {
        case 0:
            width = viewportWidth;
            height = viewportHeight;
            break;
        case 1:
            width = kDisplayWidth;
            height = kDisplayHeightRatio1;
            break;
        case 3:
            width = kDisplayWidth;
            height = kDisplayHeightRatio3;
            break;
        case 4:
            width = kDisplayWidth;
            height = kDisplayHeightRatio4;
            break;
        case 6:
            width = targetWidth;
            height = targetHeight;
            break;
        default:
            width = kDisplayDefaultSize;
            height = kDisplayDefaultSize;
            break;
    }
}

void drawPlayer(Player& player, RenderDevice& device) {
    // The widescreen setting's tagging device in front of the recording: with no element in an anchored table the draws
    // pass through untouched
    AnchorTagDevice tag(device);
    Context context{player, tag, {}, false, {}, &tag};

    u32 displayWidth = 0;
    u32 displayHeight = 0;
    device.displaySize(displayWidth, displayHeight);
    player.setDisplay(displayWidth, displayHeight);

    const Matrix stage = stageMatrix(player.movie().stage(), displayWidth, displayHeight);
    context.stage = stage;

    tag.beginDisplay();
    drawObject(context, player.root(), stage, ColorTransform{}, BlendMode::Normal);
    tag.endDisplay();
}

namespace {

// the next power of two by rotating a one up (the exe's loops: `v << 1 | (int)v < 0`)
u32 powerOfTwoAtLeast(u32 value) {
    u32 power = 1;

    while (power < value) power = power << 1 | (i32(power) < 0 ? 1u : 0u);

    return power;
}

u32 pack(const u8* texel, u32 format) {  // texel: R, G, B, A (0xB48650's three layouts)
    const u32 red = texel[0];
    const u32 green = texel[1];
    const u32 blue = texel[2];
    const u32 alpha = texel[3];

    switch (format) {
        case 0:
            return (red << 24) | (green << 16) | (blue << 8) | alpha;
        case 1:
            return (alpha << 24) | (red << 16) | (green << 8) | blue;
        default:
            return (alpha << 24) | (blue << 16) | (green << 8) | red;
    }
}

}  // namespace

u64 gradientKeyHash(const GradientKey& key) {
    u64 hash = kFnvOffsetBasis;

    auto add = [&](u8 byte) {
        hash ^= byte;
        hash *= kFnvPrime;
    };

    for (u32 i = 0; i < key.count && i < GradientKey::kMaxStops; i++) {
        add(key.ratio[i]);

        for (int channel = 0; channel < kRgbaChannelCount; channel++) add(key.rgba[i][channel]);
    }

    add(key.count);
    add(key.mode);

    return hash;
}

void gradientRampSize(const GradientKey& key, u32& width, u32& height) {
    f32 finest = 0;  // fVar1: the largest colour change per ratio step
    f32 smallest = kRatioStepLimit;  // fVar4: the smallest positive ratio step (DAT_00c69828)
    const u32 count = key.count;
    bool fine = false;

    if (count > 1) {
        for (u32 i = 1; i < count; i++) {
            const f32 step = f32(i32(key.ratio[i]) - i32(key.ratio[i - 1]));

            if (0.0f < step) {
                for (int channel = 0; channel < kRgbaChannelCount; channel++) {
                    const i32 colorDifference = std::abs(i32(key.rgba[i][channel]) - i32(key.rgba[i - 1][channel]));
                    const f32 change = f32(colorDifference) / step;

                    if (finest < change) finest = change;
                }

                if (step < smallest) smallest = step;
            }
        }

        fine = 1.0f <= finest;
    }

    if (fine) {
        // 2048 (0xCFC570) over the smallest step, rounded to the nearest, as a power of two; and at
        // least a power of two over 16 a stop
        const u32 wanted = u32(i64(std::nearbyint(kFinestStepTexels / smallest)));

        width = 1;
        if (wanted > 1) width = powerOfTwoAtLeast(wanted);

        const u32 perStop = count * kTexelsPerStop;
        u32 least = 1;
        if (count != 0 && perStop != 1) least = powerOfTwoAtLeast(perStop);

        if (width < least) width = least;
    } else {
        width = 1;
        if (count * kTexelsPerStopCoarse > 1) width = powerOfTwoAtLeast(count * kTexelsPerStopCoarse);
    }

    if (key.mode == kRampModeLinear) {
        height = 1;
    } else {
        height = width * 2;
        width = width * 2;
    }

    if (width > kMaxRampSide) {
        width = kMaxRampSide;

        if (key.mode != kRampModeLinear) height = kMaxRampSide;
    }
}

// Whole on purpose (about 150 lines: the checks, the colour table of 0xB48650, the radial mirror of 0xB04130):
// cut into a table step and a radial step it compiles to other instructions (the radial step is outlined; forced
// inline it still schedules differently), and a pure rewrite keeps the code.
GradientRamp makeGradientRamp(const GradientKey& key, u32 format) {
    GradientRamp ramp;
    ramp.id = gradientKeyHash(key) ^ format;
    gradientRampSize(key, ramp.width, ramp.height);
    ramp.pixels.assign(size_t(ramp.width) * ramp.height, kInitialTexel);

    const u32 width = ramp.width;
    const u32 height = ramp.height;

    // 0xAB51D0's checks: the width at least 2 (0xFFFFFFF4 otherwise), the height at least 1 for a
    // row and 2 for a square, both powers of two up to 0x1000
    const u32 minHeight = (key.mode != kRampModeLinear) + 1;
    auto isPowerOfTwo = [](u32 value) { return (-value & value) == value; };

    if (width < kRampMinWidth || !(minHeight <= height && width < kRampSideRefused && height < kRampSideRefused &&
                                   isPowerOfTwo(width) && isPowerOfTwo(height))) {
        ramp.refused = true;
        return ramp;
    }

    // 0xB48650: the colour at each of N = max(W, H) steps along the ratios, a stop's colour
    // changing linearly to the next in 9.23 fixed point, and the first colour before the first
    // stop, the last after the last
    const u32 stepCount = std::max(width, height);
    u32 log2StepCount = 0;

    for (u32 value = stepCount >> 1; value != 0; value >>= 1) log2StepCount++;

    const u32 stops = std::min<u32>(key.count, stepCount);

    auto toSteps = [&](i32 ratio) -> i32 {  // a ratio byte (a difference) in steps of N
        if (log2StepCount < kRatioBits + 1)
            return log2StepCount < kRatioBits ? ratio >> (kRatioBits - log2StepCount) : ratio;

        return i32(u32(ratio) << (log2StepCount - kRatioBits));
    };

    std::vector<u8> table(size_t(kRgbaChannelCount) * kRampTableEntries, 0);

    auto putColor = [&](u32 index, const u8* color) {
        for (int k = 0; k < kRgbaChannelCount; k++) table[index * kRgbaChannelCount + k] = color[k];
    };

    u32 filled = 0;
    const u32 lead = u32(toSteps(key.ratio[0]));

    for (u32 i = 0; i < lead; i++) putColor(i, key.rgba[0]);

    filled = lead;
    u32 i = 1;

    if (stops > 1) {
        for (; i < stops; i++) {
            if (key.ratio[i - 1] == kLastRatio) break;

            const i32 steps = toSteps(i32(key.ratio[i]) - i32(key.ratio[i - 1]));
            if (steps == 0) continue;

            const u8* fromColor = key.rgba[i - 1];
            const u8* toColor = key.rgba[i];
            i32 level[kRgbaChannelCount];
            i32 rate[kRgbaChannelCount];

            for (int channel = 0; channel < kRgbaChannelCount; channel++) {
                rate[channel] =
                    i32(u32(toColor[channel]) * kColorOne9Dot23 - u32(fromColor[channel]) * kColorOne9Dot23) / steps;
                level[channel] = i32(u32(fromColor[channel]) * kColorOne9Dot23 + kColorHalf9Dot23);
            }

            u8 texel[kRgbaChannelCount];

            for (int channel = 0; channel < kRgbaChannelCount; channel++)
                texel[channel] = u8(level[channel] >> kColorFractionBits);

            putColor(filled++, texel);

            for (i32 k = steps - 1; k > 0; k--) {
                for (int channel = 0; channel < kRgbaChannelCount; channel++) {
                    level[channel] = i32(u32(level[channel]) + u32(rate[channel]));
                    texel[channel] = u8(level[channel] >> kColorFractionBits);
                }

                putColor(filled++, texel);
            }
        }
    }

    // after the loop `i` is the stop past the last one used: the tail is the colour before it
    const u8* tail = key.rgba[i - 1];

    for (u32 k = filled; k < stepCount; k++) putColor(k, tail);

    if (key.mode == kRampModeLinear) {
        for (u32 x = 0; x < width; x++) ramp.pixels[x] = pack(&table[x * kRgbaChannelCount], format);

        return ramp;
    }

    if (key.mode > kRampModeFocal) return ramp;

    // radial: a quarter of the circle by the length from the centre (0xB04130, in 16.16, doubled
    // for the index), mirrored into the other three
    f32 scaleX = 1.0f;
    f32 scaleY = 1.0f;
    if (width != stepCount) scaleX = f32(stepCount) / f32(width);
    if (height != stepCount) scaleY = f32(stepCount) / f32(height);

    const u32 rows = height >> 1;
    const u32 half = width >> 1;
    if (rows == 0) return ramp;

    i32 lower = i32(width * height >> 1);
    i32 upper = lower - i32(width);
    i32 lowerLeft = lower - 1 + i32(half);
    i32 upperLeft = i32(half) - 1 + upper;

    for (u32 row = 1; row <= rows; row++) {
        const i32 y = i32(std::nearbyint(f32(row) * scaleY));
        const i32 yFixed = (y - 1) * kFixedOne16;

        if (half != 0) {
            for (u32 col = 0; col < half; col++) {
                const i32 x = i32(std::nearbyint(scaleX * f32(col + 1)));
                const i32 distance = Tessellation::hypot16(x * kFixedOne16 - kFixedOne16, yFixed);
                const u32 index = u32(distance >> kRadialIndexShift);

                if (stepCount - 1 <= index) {
                    // past the end of the ramp: the rest of the row, outward from here, is its last colour
                    const u32 texel = pack(&table[(stepCount - 1) * kRgbaChannelCount], format);

                    for (u32 k = col; k < half; k++) {
                        ramp.pixels[size_t(lower) + half + k] = texel;
                        ramp.pixels[size_t(lower) + half - k - 1] = texel;
                        ramp.pixels[size_t(upper) + half + k] = texel;
                        ramp.pixels[size_t(upper) + half - k - 1] = texel;
                    }

                    break;
                }

                const u32 texel = pack(&table[index * kRgbaChannelCount], format);
                ramp.pixels[size_t(lower) + half + col] = texel;
                ramp.pixels[size_t(lowerLeft) - col] = texel;
                ramp.pixels[size_t(upper) + half + col] = texel;
                ramp.pixels[size_t(upperLeft) - col] = texel;
            }
        }

        upper -= i32(width);
        upperLeft -= i32(width);
        lower += i32(width);
        lowerLeft += i32(width);
    }

    return ramp;
}

namespace {

// a mesh's batches with the style id they belong to, to put the strokes among the fills
struct IdBatch {
    u32 id = 0;
    ShapeMesh::Batch batch;
};

// The most strokes (one per matrix) a shape keeps
constexpr size_t kMaxStrokeSets = 64;

}  // namespace

struct ShapeMeshes::Impl {
    const Shape& shape;
    Tessellation::ShapePaths paths;  // 0xB3E990: read once
    bool started = false;  // a mesh exists (the list +0x20)
    i32 cachedScale = 0;  // +0x34

    struct FillMesh {
        std::vector<IdBatch> batches;
        f32 toTwips = 1.0f;
    };

    std::unordered_map<int, FillMesh> fills;  // by exponent
    std::map<std::array<i32, 4>, std::vector<IdBatch>> strokes;  // by the matrix
    std::map<std::array<i32, 5>, ShapeMesh> composites;  // by the exponent and the matrix
    bool hasLines = false;

    explicit Impl(const Shape& sourceShape) : shape(sourceShape), paths(Tessellation::buildShapePaths(sourceShape)) {
        for (size_t i = 0; i < paths.records.size(); i++)
            if (paths.styles[i].line && !paths.records[i].paths.empty()) hasLines = true;
    }

    // 0xB3D1B0 -> 0xB3CDB0: the fills' meshes at a scale
    FillMesh buildFills(i32 scale) const {
        FillMesh mesh;
        const std::vector<std::vector<f32>> vertices = Tessellation::tessellateFills(paths.records, u32(scale));

        for (size_t i = 0; i < vertices.size(); i++) {
            if (vertices[i].empty() || paths.styles[i].line) continue;

            IdBatch idBatch;
            idBatch.id = u32(i);
            idBatch.batch.style = paths.styles[i].index;
            idBatch.batch.xy = vertices[i];
            mesh.batches.push_back(std::move(idBatch));
        }

        mesh.toTwips = f32(i32(Tessellation::inverseScale(scale))) * kInverseFixedOne;
        return mesh;
    }

    // 0xB3D270: the strokes' meshes for a matrix, an outline swept with the winding rule
    std::vector<IdBatch> buildStrokes(const i32 matrix[4]) const {
        std::vector<IdBatch> out;

        for (size_t i = 0; i < paths.records.size(); i++) {
            if (!paths.styles[i].line || paths.records[i].paths.empty()) continue;

            Tessellation::Arena arena;
            Tessellation::EdgeNode* edges =
                Tessellation::strokeEdges(arena, matrix, paths.records[i], shape.lines[paths.styles[i].index].width);

            if (!edges) continue;

            Tessellation::RegionList regions;
            if (!Tessellation::sweep(arena, edges, Tessellation::kTolerance, regions)) continue;

            IdBatch idBatch;
            idBatch.id = u32(i);
            idBatch.batch.line = true;
            idBatch.batch.style = paths.styles[i].index;
            Tessellation::triangulate(regions, nullptr, idBatch.batch.xy);

            if (!idBatch.batch.xy.empty()) out.push_back(std::move(idBatch));
        }

        return out;
    }
};

ShapeMeshes::ShapeMeshes(const Shape& shape) : impl_(std::make_unique<Impl>(shape)) {}
ShapeMeshes::~ShapeMeshes() = default;
ShapeMeshes::ShapeMeshes(ShapeMeshes&&) noexcept = default;

const ShapeMesh* ShapeMeshes::at(const i32 matrix[4]) {
    Impl& meshes = *impl_;
    const i64 determinant = i64(matrix[3]) * i64(matrix[0]) - i64(matrix[2]) * i64(matrix[1]);
    if (determinant == 0) return nullptr;

    // 0xB3CCE0
    const i32 request = i32(Tessellation::matrixScale(matrix));
    int exponent = 0;

    if (!meshes.started)
        meshes.cachedScale = request;
    else
        exponent = Tessellation::scaleExponent(request, meshes.cachedScale);

    auto fill = meshes.fills.find(exponent);

    if (fill == meshes.fills.end()) {
        fill = meshes.fills
                   .emplace(exponent, meshes.buildFills(Tessellation::scaleAtExponent(meshes.cachedScale, exponent)))
                   .first;
        meshes.started = true;
    }

    const std::array<i32, 5> key = {exponent, meshes.hasLines ? matrix[0] : 0, meshes.hasLines ? matrix[1] : 0,
                                    meshes.hasLines ? matrix[2] : 0, meshes.hasLines ? matrix[3] : 0};
    auto composite = meshes.composites.find(key);

    if (composite != meshes.composites.end()) return &composite->second;

    if (meshes.hasLines && meshes.composites.size() >= kMaxStrokeSets) meshes.composites.clear();

    // the fills at their scale, the strokes at the matrix, by style id
    std::vector<IdBatch> lines;

    if (meshes.hasLines) {
        const std::array<i32, 4> matrixKey = {matrix[0], matrix[1], matrix[2], matrix[3]};
        auto strokeEntry = meshes.strokes.find(matrixKey);

        if (strokeEntry == meshes.strokes.end()) {
            if (meshes.strokes.size() >= kMaxStrokeSets) meshes.strokes.clear();

            strokeEntry = meshes.strokes.emplace(matrixKey, meshes.buildStrokes(matrix)).first;
        }

        lines = strokeEntry->second;
    }

    ShapeMesh mesh;
    mesh.toTwips = fill->second.toTwips;

    size_t fillIndex = 0;
    size_t lineIndex = 0;
    const auto& fillBatches = fill->second.batches;

    while (fillIndex < fillBatches.size() || lineIndex < lines.size()) {
        if (lineIndex >= lines.size() ||
            (fillIndex < fillBatches.size() && fillBatches[fillIndex].id < lines[lineIndex].id))
            mesh.batches.push_back(fillBatches[fillIndex++].batch);
        else
            mesh.batches.push_back(lines[lineIndex++].batch);
    }

    return &meshes.composites.emplace(key, std::move(mesh)).first->second;
}

}  // namespace LyN::FIRe
