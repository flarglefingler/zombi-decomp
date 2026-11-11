#include "fire/draw.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>

#include "core/log.h"
#include "fire/swf/edit_text.h"
#include "fire/font.h"
#include "fire/movie.h"
#include "fire/display_list/movie_clip.h"
#include "fire/player.h"
#include "fire/render_device.h"
#include "fire/display_list/text_field.h"

namespace fire {

// 0xB0E700 (the SWF's blend byte to FIRe's) then 0xC3C4E0 (FIRe's to the device's index)
BlendMode blendModeOf(u8 swf) {
    static constexpr BlendMode kModes[15] = {
        BlendMode::Normal,     BlendMode::Normal,    BlendMode::Layer,   BlendMode::Multiply, BlendMode::Screen,
        BlendMode::Lighten,    BlendMode::Darken,    BlendMode::Difference, BlendMode::Add,    BlendMode::Subtract,
        BlendMode::Invert,     BlendMode::Alpha,     BlendMode::Erase,   BlendMode::Overlay,  BlendMode::Hardlight,
    };
    return swf < 15 ? kModes[swf] : BlendMode::Normal;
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
};

void warnOnce(const char* what, u32 value) {
    static std::unordered_set<u64> seen;
    if (seen.insert(u64(reinterpret_cast<uintptr_t>(what)) << 32 | value).second) LOG_WARN("fire: %s %#x not drawn", what, value);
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

// A matrix's a b c d as the exe's, twips to quarter pixels in 16.16 (the matrices are floats here:
// docs/deviations.md T30 (2))
void fixedElements(const Matrix& m, i32 out[4]) {
    const f32 e[4] = {m.a, m.b, m.c, m.d};
    for (int i = 0; i < 4; i++) {
        const f64 v = std::nearbyint(f64(e[i]) * 4.0 * 65536.0);
        out[i] = i32(std::clamp(v, -2147483648.0, 2147483647.0));
    }
}

void drawShape(Context& ctx, const Shape& shape, const Movie& movie, const Matrix& m, const ColorTransform& cx,
               BlendMode blend) {
    i32 elements[4];
    fixedElements(m, elements);
    const ShapeMesh* mesh = ctx.player.mesh(shape, elements);
    if (!mesh) return;
    std::vector<VertexXYUV> verts;
    for (const ShapeMesh::Batch& b : mesh->batches) {
        DrawState s;
        s.matrix = m;
        s.blend = blend;
        Matrix uv;  // the vertices' UVs, computed here (0xC3BC70: formats 1 and 3)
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
                Matrix scale;
                scale.a = bm->width ? 1.0f / bm->width : 0.0f;
                scale.d = bm->height ? 1.0f / bm->height : 0.0f;
                uv = scale * f.matrix.inverse();
                // fill + 0x70: bit 0 clipped (clamp), bit 1 not smoothed [I: the type - 0x40]; the
                // device smooths every bitmap anyway (0x4BF700, the players' flag 4)
                s.repeat = !((f.type - FillStyle::kRepeatingBitmap) & 1);
                s.smooth = !((f.type - FillStyle::kRepeatingBitmap) & 2);
            } else {
                warnOnce("fill type", f.type);  // gradients: a ramp texture (0xB3C4B0), stage 5
                continue;
            }
        }
        s.uvMatrix = uv;
        // a stroke's vertices are in quarter pixels with the matrix applied: drawn with its translation
        // alone (0xB3DD30)
        const f32 unit = b.line ? 1.0f : mesh->toTwips;
        if (b.line) {
            s.matrix = Matrix{};
            s.matrix.a = s.matrix.d = 0.25f;
            s.matrix.tx = m.tx;
            s.matrix.ty = m.ty;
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
            if (q.font != first.font || q.page != first.page || q.color.r != first.color.r || q.color.g != first.color.g ||
                q.color.b != first.color.b)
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
        s.matrix = m;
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

void drawObject(Context& ctx, const DisplayObject& obj, const Matrix& parent, const ColorTransform& parentCx, BlendMode blend);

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

// Whether a mask has anything to draw into the stencil now: a shape, a morph shape or a text field
// among its children and theirs (visible or not)
bool maskDraws(const DisplayObject& obj) {
    switch (obj.kind()) {
        case DisplayObject::Kind::MovieClip:
            for (const auto& [depth, child] : static_cast<const MovieClip&>(obj).children())
                if (maskDraws(*child)) return true;
            return false;
        default:
            return true;
    }
}

void drawChildren(Context& ctx, const MovieClip& clip, const Matrix& m, const ColorTransform& cx, BlendMode blend) {
    std::vector<u16> clipDepths;  // this clip's masks in force (0xB0B7C0)
    auto popMask = [&]() {
        clipDepths.pop_back();
        ctx.masks.pop_back();
        submitMasks(ctx);
    };
    for (const auto& [depth, child] : clip.children()) {
        while (!clipDepths.empty() && depth > clipDepths.back()) popMask();
        if (child->clipDepth()) {
            // a mask: its triangles mask the siblings up to its clip depth; not drawn itself
            if (ctx.submittingMask) continue;  // [I] masks inside a mask aren't drawn
            // [I] A mask with nothing in it masks nothing: its siblings draw as if it weren't
            // there. Only HUD_MENU's loading title has one (#251, its frame only stop()), and the
            // retail game shows that title (docs/deviations.md T169)
            if (!maskDraws(*child)) continue;
            clipDepths.push_back(child->clipDepth());
            ctx.masks.push_back({child.get(), m});
            submitMasks(ctx);
            continue;
        }
        drawObject(ctx, *child, m, cx, blend);
    }
    while (!clipDepths.empty()) popMask();
}

void drawObject(Context& ctx, const DisplayObject& obj, const Matrix& parent, const ColorTransform& parentCx, BlendMode blend) {
    if (!obj.visible() && !ctx.submittingMask) return;  // [I] +0xDC bit 3 as _visible
    const Matrix m = parent * obj.matrix();
    const ColorTransform cx = parentCx * obj.colorTransform();
    // a subtree whose alpha comes to nothing isn't drawn (0xB0B440: a colour transform that isn't
    // the identity with alpha mult + alpha add <= 0)
    if (!ctx.submittingMask && !cx.isIdentity() && cx.mult[3] + cx.add[3] <= 0) return;
    // [I] the object's own blend mode, else the one it's drawn in (+0xDA, else +0xDB)
    if (obj.blendMode() > 1) blend = blendModeOf(obj.blendMode());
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
            // [I] its shape at the object's ratio (fire/swf/morph_shape.h), drawn as a shape
            const MorphShape& morph = static_cast<const MorphShapeObject&>(obj).morph();
            drawShape(ctx, ctx.player.morphShape(morph, obj.ratio()), obj.movie(), m, cx, blend);
            break;
        }
    }
}

}  // namespace

Matrix stageMatrix(const Rect& stage, u32 width, u32 height) {
    // 0xADF8F0: the stage scaled to the display by the scale mode (root +0xCA8 & 0xF: 0 showAll,
    // which no movie changes), centred, the translation floored to a whole pixel; no safe area
    const f32 sw = (stage.xMax - stage.xMin) / 20.0f, sh = (stage.yMax - stage.yMin) / 20.0f;
    const f32 scale = std::min(width / std::max(sw, 1.0f), height / std::max(sh, 1.0f));
    Matrix m;
    m.a = m.d = scale / 20.0f;
    m.tx = std::floor((width - sw * scale) * 0.5f) - stage.xMin / 20.0f * scale;
    m.ty = std::floor((height - sh * scale) * 0.5f) - stage.yMin / 20.0f * scale;
    return m;
}

void drawPlayer(Player& player, RenderDevice& device) {
    Context ctx{player, device, {}, false};
    u32 w = 0, h = 0;
    device.displaySize(w, h);
    const Matrix stage = stageMatrix(player.movie().stage(), w, h);
    device.beginDisplay();
    drawObject(ctx, player.root(), stage, ColorTransform{}, BlendMode::Normal);
    device.endDisplay();
}

}  // namespace fire
