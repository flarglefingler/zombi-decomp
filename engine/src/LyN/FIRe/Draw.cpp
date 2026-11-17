#include "FIRe/Draw.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>
#include <array>
#include <map>

#include "Gear/Logging/Log.h"
#include "FIRe/Swf/EditText.h"
#include "FIRe/TextLayout.h"
#include "FIRe/Movie.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/FIRePlayer.h"
#include "FIRe/Interface.h"
#include "FIRe/DisplayList/TextField.h"
#include "FIRe/Tessellation/trig.h"
#include "FIRe/Swf/SwfShape.h"
#include "FIRe/Tessellation/mesh.h"
#include "FIRe/Tessellation/scale.h"
#include "FIRe/Tessellation/ShapePaths.h"
#include "FIRe/Tessellation/Stroke.h"
#include "FIRe/Tessellation/Strip.h"
#include "FIRe/Tessellation/Sweep.h"

// Draw (source): ShapeMeshes.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Draw.cpp                          (no class of its own)
//   GradientRamp.cpp                  (no class of its own)
//   Tessellator.cpp                   ShapeMeshes

namespace LyN::FIRe {

// 0xB0E700 (the SWF's blend byte to FIRe's) then 0xC3C4E0 (FIRe's to the device's index)
BlendMode blendModeOf(u8 swf) {
    static constexpr BlendMode kModes[15] = {
        BlendMode::Normal,  BlendMode::Normal, BlendMode::Layer,      BlendMode::Multiply, BlendMode::Screen,
        BlendMode::Lighten, BlendMode::Darken, BlendMode::Difference, BlendMode::Add,      BlendMode::Subtract,
        BlendMode::Invert,  BlendMode::Alpha,  BlendMode::Erase,      BlendMode::Overlay,  BlendMode::Hardlight,
    };

    return swf < 15 ? kModes[swf] : BlendMode::Normal;
}

MaskCoverage& maskCoverage() {
    static MaskCoverage c;
    return c;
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
    };

    std::vector<Mask> masks;
    bool submittingMask = false;
    Matrix stage;  // the stage's matrix to the display (0xADF8F0), under every object
};

void warnOnce(const char* what, u32 value) {
    static std::unordered_set<u64> seen;
    if (seen.insert(u64(reinterpret_cast<uintptr_t>(what)) << 32 | value).second)
        Gear::logCoded("FIRe", Gear::Severity::Warning, 9002, "%s %#x not drawn", what, value);
}

// The draw's colour constants from the colour and the colour transform (FIRe's state flush
// 0xB02B20): with no negative multiplier the colour is multiplied on the CPU (each byte x mult
// >> 8, kept to a byte, no clamp) and the device's multipliers are 1; otherwise the colour goes
// as it is with the multipliers / 256. The additions go / 255 (0xC3AAE0).
void colorConstants(const ColorTransform& cx, const Rgba& c, bool premultiply, DrawState& s) {
    const i32 bytes[4] = {c.r, c.g, c.b, c.a};
    premultiply = premultiply && cx.mult[0] >= 0 && cx.mult[1] >= 0 && cx.mult[2] >= 0 && cx.mult[3] >= 0;
    for (int i = 0; i < 4; i++) {
        if (premultiply) {
            s.color[i] = f32(u8((bytes[i] * cx.mult[i]) >> 8)) / 255.0f;
            s.mult[i] = 1.0f;
        } else {
            s.color[i] = bytes[i] / 255.0f;
            s.mult[i] = f32(cx.mult[i]) / 256.0f;
        }

        s.add[i] = f32(cx.add[i]) / 255.0f;
    }
}

// The inverse of a fill's matrix as floats, twips of the shape to the fill's own space (a bitmap's
// pixels, the gradient square's twips). [I] The exe inverts the fill matrix concatenated with the
// node's world matrix, both in 16.16, with a snap of a near 1:1 bitmap to exact scale and whole
// pixels (0xAEE230, docs/formats/fire.md 8.13); the UVs here come from the fill matrix alone in
// floats, which the world matrix's own 16.16 doesn't touch (docs/deviations.md T30 (6)).
Affine floatInverse(const Matrix& m) {
    const f32 a = f32(m.a) / 65536.0f, b = f32(m.b) / 65536.0f, c = f32(m.c) / 65536.0f, d = f32(m.d) / 65536.0f;
    const f32 tx = f32(m.tx), ty = f32(m.ty);
    const f32 det = a * d - b * c;
    Affine r;

    if (det == 0) {
        r.a = r.d = 0;
        r.tx = -tx;
        r.ty = -ty;
        return r;
    }

    const f32 inv = 1.0f / det;
    r.a = d * inv;
    r.b = -b * inv;
    r.c = -c * inv;
    r.d = a * inv;
    r.tx = -(r.a * tx + r.c * ty);
    r.ty = -(r.b * tx + r.d * ty);

    return r;
}

// A gradient fill (0xAD7FD0, then 0xB3C4B0 for two stops or more) [V, docs/formats/fire.md 8.9]: up
// to sixteen stops (0xAE7770 takes the count's low nibble and reads no spread or interpolation
// mode, nor a focal point); none is opaque black, one is that stop's colour as a solid fill;
// otherwise the ramp texture (FIRe/Draw.h), the colour white once it's made (0xB07AC0),
// sampled linearly with the wrap sampler (0x4BF660). 0xB3C4B0 sets the texture matrix to the fill
// matrix's inverse (0xAEE230) with its elements x 2^-17 and translation x 2^-23 + 0.5, over the
// vertices x 2^-14: the gradient square's 32768 twips across the texture, from its centre.
void drawGradientFill(Context& ctx, const FillStyle& f, const ColorTransform& cx, DrawState& s, Affine& uv) {
    const std::vector<GradientRecord>& stops = f.gradient.records;
    const u32 count = u32(std::min<size_t>(stops.size(), 16));
    if (count < 2) {
        colorConstants(cx, count ? stops[0].color : Rgba{0, 0, 0, 255}, true, s);
        return;
    }

    GradientKey key;
    key.count = u8(count);
    key.mode = f.type == FillStyle::kLinearGradient ? 0 : f.type == FillStyle::kRadialGradient ? 1 : 2;
    for (u32 i = 0; i < count; i++) {
        key.ratio[i] = stops[i].ratio;
        key.rgba[i][0] = stops[i].color.r;
        key.rgba[i][1] = stops[i].color.g;
        key.rgba[i][2] = stops[i].color.b;
        key.rgba[i][3] = stops[i].color.a;
    }

    colorConstants(cx, Rgba{255, 255, 255, 255}, true, s);
    s.ramp = &ctx.player.ramp(key);
    s.repeat = true;
    s.smooth = true;
    const Affine inverse = floatInverse(f.matrix);
    uv.a = inverse.a / 32768.0f;
    uv.b = inverse.b / 32768.0f;
    uv.c = inverse.c / 32768.0f;
    uv.d = inverse.d / 32768.0f;
    uv.tx = inverse.tx / 32768.0f + 0.5f;
    uv.ty = inverse.ty / 32768.0f + 0.5f;
}

void drawShape(Context& ctx, const Shape& shape, const Movie& movie, const Matrix& m, const ColorTransform& cx,
               BlendMode blend) {
    // the world matrix's elements are the tessellator's scale as they stand (16.16 quarter pixels per twip)
    const i32 elements[4] = {m.a, m.b, m.c, m.d};
    const ShapeMesh* mesh = ctx.player.mesh(shape, elements);
    if (!mesh) return;
    std::vector<VertexXYUV> verts;
    for (const ShapeMesh::Batch& b : mesh->batches) {
        DrawState s;
        s.matrix = deviceMatrix(m);
        s.blend = blend;
        Affine uv;  // the vertices' UVs, computed here (0xC3BC70: formats 1 and 3)
        uv.a = uv.d = 0;
        if (ctx.submittingMask) {
            colorConstants(ColorTransform{}, Rgba{255, 255, 255, 255}, true, s);  // masks: white, identity
        } else if (b.line) {
            const LineStyle& l = shape.lines[b.style];
            if (l.hasFill) {
                warnOnce("a line style's fill", l.fill.type);
                continue;
            }

            colorConstants(cx, l.color, true, s);
        } else {
            const FillStyle& f = shape.fills[b.style];
            if (f.type == FillStyle::kSolid) {
                colorConstants(cx, f.color, true, s);  // with the default texture
            } else if (f.isBitmap()) {
                const BitmapDef* bm = movie.bitmap(f.bitmapId);
                if (!bm) {
                    warnOnce("bitmap fill with character", f.bitmapId);
                    continue;
                }

                // a loaded texture's colour is white (0xC39CF0)
                colorConstants(cx, Rgba{255, 255, 255, 255}, true, s);
                s.texture = bm->textureKey;

                // the UVs (0xB3BE40): scale(1 / w, 1 / h) x the fill matrix's inverse, w and h
                // the bitmap's [I: the tag's size; the texture's isn't read on the player's side]
                const Affine inverse = floatInverse(f.matrix);
                const f32 scaleX = bm->width ? 1.0f / bm->width : 0.0f;
                const f32 scaleY = bm->height ? 1.0f / bm->height : 0.0f;

                uv.a = scaleX * inverse.a;
                uv.b = scaleY * inverse.b;
                uv.c = scaleX * inverse.c;
                uv.d = scaleY * inverse.d;
                uv.tx = scaleX * inverse.tx;
                uv.ty = scaleY * inverse.ty;

                // fill + 0x70: bit 0 clipped (clamp), bit 1 not smoothed [I: the type - 0x40]; the
                // device smooths every bitmap anyway (0x4BF700, the players' flag 4)
                s.repeat = !((f.type - FillStyle::kRepeatingBitmap) & 1);
                s.smooth = !((f.type - FillStyle::kRepeatingBitmap) & 2);
            } else if (f.isGradient()) {
                drawGradientFill(ctx, f, cx, s, uv);
            } else {
                warnOnce("fill type", f.type);
                continue;
            }
        }

        s.uvMatrix = uv;

        // a stroke's vertices are in quarter pixels with the matrix applied: drawn with its translation
        // alone (0xB3DD30)
        const f32 unit = b.line ? 1.0f : mesh->toTwips;
        if (b.line) {
            s.matrix = Affine{};
            s.matrix.a = s.matrix.d = 0.25f;
            s.matrix.tx = f32(m.tx) / f32(1 << kSubPixelShift);
            s.matrix.ty = f32(m.ty) / f32(1 << kSubPixelShift);
        }

        verts.resize(b.xy.size() / 2);
        for (size_t i = 0; i < verts.size(); i++) {
            const f32 x = b.xy[i * 2] * unit, y = b.xy[i * 2 + 1] * unit;
            f32 u, v;
            uv.apply(x, y, u, v);
            verts[i] = {x, y, u, v};
        }

        ctx.device.drawTriangles(s, VertexFormat::XYUV, verts.data(), u32(verts.size()));
    }
}

// Text: a run of glyph quads per atlas page and colour (0xC3E820 -> 0xC3E8B0: six vertices a
// glyph, format 1, the page bound smoothed)
void drawText(Context& ctx, const TextField& field, const Matrix& m, const ColorTransform& cx, BlendMode blend) {
    if (ctx.submittingMask) return;  // [I] a text field as a mask isn't drawn into it
    const TextLayout& layout = ctx.player.layout(field);
    std::vector<VertexXYUV> verts;
    for (size_t i = 0; i < layout.quads.size();) {
        const GlyphQuad& first = layout.quads[i];
        verts.clear();
        size_t j = i;
        for (; j < layout.quads.size(); j++) {
            const GlyphQuad& q = layout.quads[j];
            if (q.font != first.font || q.page != first.page || q.color.r != first.color.r ||
                q.color.g != first.color.g || q.color.b != first.color.b)
                break;

            // 0xC3DD70: (x0 y0 u0 v0) (x1 y0 u1 v0) (x0 y1 u0 v1), (x1 y0 u1 v0) (x1 y1 u1 v1)
            // (x0 y1 u0 v1); a turned glyph's top-right is (u0, v1) and bottom-left (u1, v0)
            const VertexXYUV tl{q.x0, q.y0, q.u0, q.v0}, br{q.x1, q.y1, q.u1, q.v1};
            const VertexXYUV tr = q.rotated ? VertexXYUV{q.x1, q.y0, q.u0, q.v1} : VertexXYUV{q.x1, q.y0, q.u1, q.v0};
            const VertexXYUV bl = q.rotated ? VertexXYUV{q.x0, q.y1, q.u1, q.v0} : VertexXYUV{q.x0, q.y1, q.u0, q.v1};

            for (const VertexXYUV& v : {tl, tr, bl, tr, br, bl}) verts.push_back(v);
        }

        if (first.page >= first.font->pages().size()) {
            i = j;
            continue;
        }

        DrawState s;
        s.matrix = deviceMatrix(m);
        s.blend = blend;

        // [I] state +0x2F is the font's +0x4E (0xAD28D0), whose value isn't known: taken as 0, so
        // the colour is premultiplied like a shape's
        colorConstants(cx, first.color, true, s);
        s.texture = first.font->pages()[first.page];
        s.textureBc4 = true;
        s.smooth = true;
        ctx.device.drawTriangles(s, VertexFormat::XYUV, verts.data(), u32(verts.size()));
        i = j;
    }
}

void drawObject(Context& ctx, const DisplayObject& obj, const Matrix& parent, const ColorTransform& parentCx,
                BlendMode blend);

// The chain of masks in force, submitted again (0xAD8050): the first through BeginSubmitMask, the
// others through NextNestedMask, then EndSubmitMask; none left, DisableMask
void submitMasks(Context& ctx) {
    if (ctx.masks.empty()) {
        ctx.device.disableMask();
        return;
    }

    ctx.submittingMask = true;
    for (size_t i = 0; i < ctx.masks.size(); i++) {
        if (i == 0)
            ctx.device.beginSubmitMask();
        else
            ctx.device.nextNestedMask();
        const Context::Mask& mk = ctx.masks[i];
        drawObject(ctx, *mk.object, mk.parent, ColorTransform{}, BlendMode::Normal);
    }

    ctx.submittingMask = false;
    ctx.device.endSubmitMask();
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
bool drawsInto(const DisplayObject& obj) {
    switch (obj.kind()) {
        case DisplayObject::Kind::MovieClip:
            for (const auto& [depth, child] : static_cast<const MovieClip&>(obj).children())
                if (drawsInto(*child)) return true;
            return false;
        default:
            return true;
    }
}

MaskContent maskContent(const DisplayObject& obj) {
    if (obj.kind() != DisplayObject::Kind::MovieClip) return MaskContent::Draws;
    const MovieClip& clip = static_cast<const MovieClip&>(obj);
    if (clip.children().empty()) return MaskContent::NoRecord;
    return drawsInto(clip) ? MaskContent::Draws : MaskContent::Empty;
}

void drawChildren(Context& ctx, const MovieClip& clip, const Matrix& m, const ColorTransform& cx, BlendMode blend) {
    std::vector<u16> clipDepths;  // this clip's masks in force (0xB0B7C0)
    u16 emptyUntil = 0;           // the depth up to which an empty mask's siblings aren't drawn
    auto popMask = [&]() {
        clipDepths.pop_back();
        ctx.masks.pop_back();
        submitMasks(ctx);
    };

    for (const auto& [depth, child] : clip.children()) {
        while (!clipDepths.empty() && depth > clipDepths.back()) popMask();
        if (depth > emptyUntil) emptyUntil = 0;
        if (child->clipDepth()) {
            // a mask: its triangles mask the siblings up to its clip depth; not drawn itself
            if (ctx.submittingMask) continue;  // [I] masks inside a mask aren't drawn
            const MaskContent content = maskContent(*child);
            maskCoverage().count[size_t(content)]++;
            if (content == MaskContent::NoRecord) continue;  // docs/deviations.md T169: resolved, the exe does the same
            if (content == MaskContent::Empty) {
                // [I] what the refused chain stops is only these siblings
                emptyUntil = std::max(emptyUntil, child->clipDepth());
                continue;
            }

            clipDepths.push_back(child->clipDepth());
            ctx.masks.push_back({child.get(), m});
            submitMasks(ctx);
            continue;
        }

        if (emptyUntil) continue;
        drawObject(ctx, *child, m, cx, blend);
    }
    while (!clipDepths.empty()) popMask();
}

// The matrix of a node's parent to the display, as 0xB0CDF0 builds it for a script mask: the
// ancestors' matrices from the outermost, under the stage's
Matrix worldOfParent(const Context& ctx, const DisplayObject& obj) {
    std::vector<const DisplayObject*> chain;
    for (const DisplayObject* p = obj.parent(); p; p = p->parent()) chain.push_back(p);
    Matrix m = ctx.stage;
    for (size_t i = chain.size(); i-- > 0;) m = m * chain[i]->matrix();

    return m;
}

// Pops the mask a masked node pushed
struct MaskScope {
    Context& ctx;
    bool on;
    ~MaskScope() {
        if (!on) return;
        ctx.masks.pop_back();
        submitMasks(ctx);
    }
};

void drawObject(Context& ctx, const DisplayObject& obj, const Matrix& parent, const ColorTransform& parentCx,
                BlendMode blend) {
    if (!obj.visible() && !ctx.submittingMask) return;  // [I] +0xDC bit 3 as _visible

    // a script mask (MovieClip.setMask, flag +0xDC & 0x40) isn't drawn itself (0xB0B440)
    if (obj.isScriptMask() && !ctx.submittingMask) return;
    const Matrix m = parent * obj.matrix();
    const ColorTransform cx = parentCx * obj.colorTransform();

    // a subtree whose alpha comes to nothing isn't drawn (0xB0B440: a colour transform that isn't
    // the identity with alpha mult + alpha add <= 0)
    if (!ctx.submittingMask && !cx.isIdentity() && cx.mult[3] + cx.add[3] <= 0) return;

    // [I] the object's own blend mode, else the one it's drawn in (+0xDA, else +0xDB)
    if (obj.blendMode() > 1) blend = blendModeOf(obj.blendMode());

    // A masked node (+0xA4 set, 0xB0BE10): the mask's record is made from its subtree under its own
    // global matrix (0xB08D40 with no parent matrix: 0xB0CDF0) and masks this node and everything
    // under it, on top of the masks the ancestors put in force. A mask with nothing to draw masks
    // everything out (8.8). [I] masks inside a mask aren't drawn.
    const DisplayObject* scriptMask = !ctx.submittingMask ? obj.maskPartner() : nullptr;
    if (scriptMask) {
        if (!drawsInto(*scriptMask)) return;
        ctx.masks.push_back({scriptMask, worldOfParent(ctx, *scriptMask)});
        submitMasks(ctx);
    }

    const MaskScope maskScope{ctx, scriptMask != nullptr};
    switch (obj.kind()) {
        case DisplayObject::Kind::Shape:
            drawShape(ctx, static_cast<const ShapeObject&>(obj).shape(), obj.movie(), m, cx, blend);
            break;
        case DisplayObject::Kind::MovieClip:
            drawChildren(ctx, static_cast<const MovieClip&>(obj), m, cx, blend);
            break;
        case DisplayObject::Kind::TextField:
            drawText(ctx, static_cast<const TextField&>(obj), m, cx, blend);
            break;
        case DisplayObject::Kind::MorphShape: {
            // [I] its shape at the object's ratio (FIRe/Swf/MorphShape.h), drawn as a shape
            const MorphShape& morph = static_cast<const MorphShapeObject&>(obj).morph();
            drawShape(ctx, ctx.player.morphShape(morph, obj.ratio()), obj.movie(), m, cx, blend);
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
            width = viewportWidth, height = viewportHeight;
            break;
        case 1:
            width = 800, height = 600;
            break;
        case 3:
            width = 800, height = 450;
            break;
        case 4:
            width = 800, height = 500;
            break;
        case 6:
            width = targetWidth, height = targetHeight;
            break;
        default:
            width = 512, height = 512;
            break;
    }
}

void drawPlayer(Player& player, RenderDevice& device) {
    Context ctx{player, device, {}, false, {}};
    u32 w = 0, h = 0;
    device.displaySize(w, h);
    player.setDisplay(w, h);
    const Matrix stage = stageMatrix(player.movie().stage(), w, h);
    ctx.stage = stage;
    device.beginDisplay();
    drawObject(ctx, player.root(), stage, ColorTransform{}, BlendMode::Normal);
    device.endDisplay();
}

namespace {

constexpr u32 kInitialTexel = 0xFF0000FF;  // 0xFF0000FF as FUN_00482130 fills the texture

// the next power of two by rotating a one up (the exe's loops: `v << 1 | (int)v < 0`)
u32 powerOfTwoAtLeast(u32 v) {
    u32 p = 1;
    while (p < v) p = p << 1 | (i32(p) < 0 ? 1u : 0u);
    return p;
}

u32 pack(const u8* t, u32 format) {  // t: R, G, B, A (0xB48650's three layouts)
    const u32 r = t[0], g = t[1], b = t[2], a = t[3];
    switch (format) {
        case 0:
            return (r << 24) | (g << 16) | (b << 8) | a;
        case 1:
            return (a << 24) | (r << 16) | (g << 8) | b;
        default:
            return (a << 24) | (b << 16) | (g << 8) | r;
    }
}

}  // namespace

u64 gradientKeyHash(const GradientKey& key) {
    u64 h = 0xCBF29CE484222325ull;
    auto add = [&](u8 b) {
        h ^= b;
        h *= 0x100000001B3ull;
    };

    for (u32 i = 0; i < key.count && i < 16; i++) {
        add(key.ratio[i]);
        for (int c = 0; c < 4; c++) add(key.rgba[i][c]);
    }

    add(key.count);
    add(key.mode);
    return h;
}

void gradientRampSize(const GradientKey& key, u32& width, u32& height) {
    f32 finest = 0;  // fVar1: the largest colour change per ratio step
    f32 smallest = 256;  // fVar4: the smallest positive ratio step (DAT_00c69828)
    const u32 count = key.count;
    bool fine = false;

    if (count > 1) {
        for (u32 i = 1; i < count; i++) {
            const f32 step = f32(i32(key.ratio[i]) - i32(key.ratio[i - 1]));
            if (0.0f < step) {
                for (int c = 0; c < 4; c++) {
                    const f32 change = f32(std::abs(i32(key.rgba[i][c]) - i32(key.rgba[i - 1][c]))) / step;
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
        const u32 wanted = u32(i64(std::nearbyint(2048.0f / smallest)));
        width = 1;
        if (wanted > 1) width = powerOfTwoAtLeast(wanted);
        const u32 perStop = count * 16;
        u32 least = 1;
        if (count != 0 && perStop != 1) least = powerOfTwoAtLeast(perStop);
        if (width < least) width = least;
    } else {
        width = 1;
        if (count * 8 > 1) width = powerOfTwoAtLeast(count * 8);
    }

    if (key.mode == 0) {
        height = 1;
    } else {
        height = width * 2;
        width = width * 2;
    }

    if (width > 0x400) {
        width = 0x400;
        if (key.mode != 0) height = 0x400;
    }
}

GradientRamp makeGradientRamp(const GradientKey& key, u32 format) {
    GradientRamp ramp;
    ramp.id = gradientKeyHash(key) ^ format;
    gradientRampSize(key, ramp.width, ramp.height);
    ramp.pixels.assign(size_t(ramp.width) * ramp.height, kInitialTexel);
    const u32 W = ramp.width, H = ramp.height;

    // 0xAB51D0's checks: the width at least 2 (0xFFFFFFF4 otherwise), the height at least 1 for a
    // row and 2 for a square, both powers of two up to 0x1000
    const u32 minHeight = (key.mode != 0) + 1;
    auto isPow2 = [](u32 v) { return (-v & v) == v; };
    if (W < 2 || !(minHeight <= H && W < 0x1001 && H < 0x1001 && isPow2(W) && isPow2(H))) {
        ramp.refused = true;
        return ramp;
    }

    // 0xB48650: the colour at each of N = max(W, H) steps along the ratios, a stop's colour
    // changing linearly to the next in 9.23 fixed point, and the first colour before the first
    // stop, the last after the last
    const u32 N = std::max(W, H);
    u32 log2N = 0;
    for (u32 v = N >> 1; v != 0; v >>= 1) log2N++;
    const u32 stops = std::min<u32>(key.count, N);
    auto toSteps = [&](i32 ratio) -> i32 {  // a ratio byte (a difference) in steps of N
        if (log2N < 9) return log2N < 8 ? ratio >> (8 - log2N) : ratio;
        return i32(u32(ratio) << (log2N - 8));
    };
    std::vector<u8> table(size_t(4) * 8192, 0);
    auto putColor = [&](u32 index, const u8* c) {
        for (int k = 0; k < 4; k++) table[index * 4 + k] = c[k];
    };

    u32 filled = 0;
    const u32 lead = u32(toSteps(key.ratio[0]));
    for (u32 i = 0; i < lead; i++) putColor(i, key.rgba[0]);
    filled = lead;
    u32 i = 1;
    if (stops > 1) {
        for (; i < stops; i++) {
            if (key.ratio[i - 1] == 0xFF) break;
            const i32 steps = toSteps(i32(key.ratio[i]) - i32(key.ratio[i - 1]));
            if (steps == 0) continue;
            const u8* p = key.rgba[i - 1];
            const u8* q = key.rgba[i];
            i32 acc[4], rate[4];

            for (int c = 0; c < 4; c++) {
                rate[c] = i32(u32(q[c]) * 0x800000u - u32(p[c]) * 0x800000u) / steps;
                acc[c] = i32(u32(p[c]) * 0x800000u + 0x400000u);
            }

            u8 texel[4];
            for (int c = 0; c < 4; c++) texel[c] = u8(acc[c] >> 23);
            putColor(filled++, texel);
            for (i32 k = steps - 1; k > 0; k--) {
                for (int c = 0; c < 4; c++) {
                    acc[c] = i32(u32(acc[c]) + u32(rate[c]));
                    texel[c] = u8(acc[c] >> 23);
                }

                putColor(filled++, texel);
            }
        }
    }

    // after the loop `i` is the stop past the last one used: the tail is the colour before it
    const u8* tail = key.rgba[i - 1];
    for (u32 k = filled; k < N; k++) putColor(k, tail);

    if (key.mode == 0) {
        for (u32 x = 0; x < W; x++) ramp.pixels[x] = pack(&table[x * 4], format);
        return ramp;
    }

    if (key.mode > 2) return ramp;

    // radial: a quarter of the circle by the length from the centre (0xB04130, in 16.16, doubled
    // for the index), mirrored into the other three
    f32 scaleX = 1.0f, scaleY = 1.0f;
    if (W != N) scaleX = f32(N) / f32(W);
    if (H != N) scaleY = f32(N) / f32(H);
    const u32 rows = H >> 1, half = W >> 1;
    if (rows == 0) return ramp;
    i32 lower = i32(W * H >> 1);
    i32 upper = lower - i32(W);
    i32 lowerLeft = lower - 1 + i32(half);
    i32 upperLeft = i32(half) - 1 + upper;

    for (u32 row = 1; row <= rows; row++) {
        const i32 y = i32(std::nearbyint(f32(row) * scaleY));
        const i32 yFix = (y - 1) * 0x10000;
        if (half != 0) {
            for (u32 col = 0; col < half; col++) {
                const i32 x = i32(std::nearbyint(scaleX * f32(col + 1)));
                const i32 distance = Tessellation::hypot16(x * 0x10000 - 0x10000, yFix);
                const u32 index = u32(distance >> 15);

                if (N - 1 <= index) {
                    // past the end of the ramp: the rest of the row, outward from here, is its last colour
                    const u32 texel = pack(&table[(N - 1) * 4], format);
                    for (u32 k = col; k < half; k++) {
                        ramp.pixels[size_t(lower) + half + k] = texel;
                        ramp.pixels[size_t(lower) + half - k - 1] = texel;
                        ramp.pixels[size_t(upper) + half + k] = texel;
                        ramp.pixels[size_t(upper) + half - k - 1] = texel;
                    }

                    break;
                }

                const u32 texel = pack(&table[index * 4], format);
                ramp.pixels[size_t(lower) + half + col] = texel;
                ramp.pixels[size_t(lowerLeft) - col] = texel;
                ramp.pixels[size_t(upper) + half + col] = texel;
                ramp.pixels[size_t(upperLeft) - col] = texel;
            }
        }

        upper -= i32(W);
        upperLeft -= i32(W);
        lower += i32(W);
        lowerLeft += i32(W);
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

    explicit Impl(const Shape& s) : shape(s), paths(Tessellation::buildShapePaths(s)) {
        for (size_t i = 0; i < paths.records.size(); i++)
            if (paths.styles[i].line && !paths.records[i].paths.empty()) hasLines = true;
    }

    // 0xB3D1B0 -> 0xB3CDB0: the fills' meshes at a scale
    FillMesh buildFills(i32 scale) const {
        FillMesh mesh;
        const std::vector<std::vector<f32>> verts = Tessellation::tessellateFills(paths.records, u32(scale));
        for (size_t i = 0; i < verts.size(); i++) {
            if (verts[i].empty() || paths.styles[i].line) continue;
            IdBatch b;
            b.id = u32(i);
            b.batch.style = paths.styles[i].index;
            b.batch.xy = verts[i];
            mesh.batches.push_back(std::move(b));
        }

        mesh.toTwips = f32(i32(Tessellation::inverseScale(scale))) * 1.5258789e-05f;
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
            IdBatch b;
            b.id = u32(i);
            b.batch.line = true;
            b.batch.style = paths.styles[i].index;
            Tessellation::triangulate(regions, nullptr, b.batch.xy);
            if (!b.batch.xy.empty()) out.push_back(std::move(b));
        }

        return out;
    }
};

ShapeMeshes::ShapeMeshes(const Shape& shape) : impl_(std::make_unique<Impl>(shape)) {}
ShapeMeshes::~ShapeMeshes() = default;
ShapeMeshes::ShapeMeshes(ShapeMeshes&&) noexcept = default;

const ShapeMesh* ShapeMeshes::at(const i32 matrix[4]) {
    Impl& s = *impl_;
    const i64 det = i64(matrix[3]) * i64(matrix[0]) - i64(matrix[2]) * i64(matrix[1]);
    if (det == 0) return nullptr;

    // 0xB3CCE0
    const i32 request = i32(Tessellation::matrixScale(matrix));
    int exponent = 0;
    if (!s.started)
        s.cachedScale = request;
    else
        exponent = Tessellation::scaleExponent(request, s.cachedScale);
    auto fill = s.fills.find(exponent);
    if (fill == s.fills.end()) {
        fill = s.fills.emplace(exponent, s.buildFills(Tessellation::scaleAtExponent(s.cachedScale, exponent))).first;
        s.started = true;
    }

    const std::array<i32, 5> key = {exponent, s.hasLines ? matrix[0] : 0, s.hasLines ? matrix[1] : 0,
                                    s.hasLines ? matrix[2] : 0, s.hasLines ? matrix[3] : 0};
    auto composite = s.composites.find(key);

    if (composite != s.composites.end()) return &composite->second;
    if (s.hasLines && s.composites.size() >= kMaxStrokeSets) s.composites.clear();

    // the fills at their scale, the strokes at the matrix, by style id
    std::vector<IdBatch> lines;
    if (s.hasLines) {
        const std::array<i32, 4> m = {matrix[0], matrix[1], matrix[2], matrix[3]};
        auto it = s.strokes.find(m);
        if (it == s.strokes.end()) {
            if (s.strokes.size() >= kMaxStrokeSets) s.strokes.clear();
            it = s.strokes.emplace(m, s.buildStrokes(matrix)).first;
        }

        lines = it->second;
    }

    ShapeMesh mesh;
    mesh.toTwips = fill->second.toTwips;
    size_t f = 0, l = 0;
    const auto& fb = fill->second.batches;
    while (f < fb.size() || l < lines.size()) {
        if (l >= lines.size() || (f < fb.size() && fb[f].id < lines[l].id))
            mesh.batches.push_back(fb[f++].batch);
        else
            mesh.batches.push_back(lines[l++].batch);
    }

    return &s.composites.emplace(key, std::move(mesh)).first->second;
}

}  // namespace LyN::FIRe
