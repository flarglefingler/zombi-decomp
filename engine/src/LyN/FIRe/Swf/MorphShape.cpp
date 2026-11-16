#include "FIRe/Swf/MorphShape.h"

namespace LyN::FIRe {

namespace {

// MORPHFILLSTYLE (the colours RGBA)
MorphFillStyle readMorphFill(TagReader& r) {
    MorphFillStyle f;
    f.type = r.u8_();

    if (f.type == FillStyle::kSolid) {
        f.startColor = r.rgba();
        f.endColor = r.rgba();
    } else if (f.type == FillStyle::kLinearGradient || f.type == FillStyle::kRadialGradient) {
        BitReader bits(r.data(), r.pos());
        f.startMatrix = readMatrix(bits);
        bits.align();
        f.endMatrix = readMatrix(bits);
        r.seek(bits.bytePos());
        const u32 n = r.u8_();  // MORPHGRADIENT
        for (u32 i = 0; i < n; i++) {
            GradientRecord s, e;
            s.ratio = r.u8_();
            s.color = r.rgba();
            e.ratio = r.u8_();
            e.color = r.rgba();
            f.startGradient.records.push_back(s);
            f.endGradient.records.push_back(e);
        }
    } else if (f.type >= FillStyle::kRepeatingBitmap && f.type <= FillStyle::kNonSmoothedClippedBitmap) {
        f.bitmapId = r.u16_();
        BitReader bits(r.data(), r.pos());
        f.startMatrix = readMatrix(bits);
        bits.align();
        f.endMatrix = readMatrix(bits);
        r.seek(bits.bytePos());
    } else {
        throw Gear::LoadError(Gear::format("fire: morph fill style type %#x", f.type));
    }

    return f;
}

// SHAPE: the records as edges (the style indices kept when `styles`); a morph shape's records
// bring no new styles
void readEdges(std::span<const u8> payload, size_t pos, std::vector<Edge>& out, bool styles) {
    BitReader bits(payload, pos);
    const u32 fillBits = bits.ub(4), lineBits = bits.ub(4);
    u32 fill0 = 0, fill1 = 0, line = 0;
    f32 x = 0, y = 0;
    while (true) {
        if (bits.ub(1) == 0) {
            const u32 flags = bits.ub(5);
            if (flags == 0) break;  // EndShapeRecord
            if (flags & 0x01) {
                const u32 n = bits.ub(5);
                x = f32(bits.sb(n));
                y = f32(bits.sb(n));
            }

            if (flags & 0x02) fill0 = bits.ub(fillBits);
            if (flags & 0x04) fill1 = bits.ub(fillBits);
            if (flags & 0x08) line = bits.ub(lineBits);
            if (flags & 0x10) throw Gear::LoadError("fire: a morph shape's records bring new styles");

            continue;
        }

        Edge e;
        e.x0 = x;
        e.y0 = y;
        if (styles) {
            e.fill0 = fill0;
            e.fill1 = fill1;
            e.line = line;
        }

        if (bits.ub(1)) {
            const u32 n = bits.ub(4) + 2;
            if (bits.ub(1)) {
                x += f32(bits.sb(n));
                y += f32(bits.sb(n));
            } else if (bits.ub(1)) {
                y += f32(bits.sb(n));
            } else {
                x += f32(bits.sb(n));
            }
        } else {
            const u32 n = bits.ub(4) + 2;
            e.curve = true;
            e.cx = x + f32(bits.sb(n));
            e.cy = y + f32(bits.sb(n));
            x = e.cx + f32(bits.sb(n));
            y = e.cy + f32(bits.sb(n));
        }

        e.x1 = x;
        e.y1 = y;
        out.push_back(e);
    }
}

f32 lerp(f32 a, f32 b, f32 t) { return a + (b - a) * t; }

u8 lerp8(u8 a, u8 b, f32 t) { return u8(f32(a) + (f32(b) - f32(a)) * t + 0.5f); }

Rgba lerp(const Rgba& a, const Rgba& b, f32 t) {
    return {lerp8(a.r, b.r, t), lerp8(a.g, b.g, t), lerp8(a.b, b.b, t), lerp8(a.a, b.a, t)};
}

Matrix lerp(const Matrix& a, const Matrix& b, f32 t) {
    Matrix m;
    m.a = i32(std::lround(lerp(f32(a.a), f32(b.a), t)));
    m.b = i32(std::lround(lerp(f32(a.b), f32(b.b), t)));
    m.c = i32(std::lround(lerp(f32(a.c), f32(b.c), t)));
    m.d = i32(std::lround(lerp(f32(a.d), f32(b.d), t)));
    m.tx = i32(std::lround(lerp(f32(a.tx), f32(b.tx), t)));
    m.ty = i32(std::lround(lerp(f32(a.ty), f32(b.ty), t)));

    return m;
}

// A straight edge as a curve: its control point at its middle
void asCurve(Edge& e) {
    if (e.curve) return;
    e.curve = true;
    e.cx = (e.x0 + e.x1) * 0.5f;
    e.cy = (e.y0 + e.y1) * 0.5f;
}

}  // namespace

MorphShape parseMorphShape(u16 tagCode, std::span<const u8> payload) {
    if (tagCode != 46) throw Gear::LoadError(Gear::format("fire: morph shape tag %u isn't read", tagCode));
    MorphShape m;
    TagReader r(payload);
    m.id = r.u16_();
    {
        BitReader bits(payload, r.pos());
        m.startBounds = readRect(bits);
        bits.align();
        m.endBounds = readRect(bits);
        r.seek(bits.bytePos());
    }

    const u32 offset = r.u32_();  // to the end edges, from after this field
    const size_t endEdges = r.pos() + offset;
    u32 n = r.u8_();

    if (n == 0xFF) n = r.u16_();
    for (u32 i = 0; i < n; i++) m.fills.push_back(readMorphFill(r));
    n = r.u8_();
    if (n == 0xFF) n = r.u16_();
    for (u32 i = 0; i < n; i++) {
        MorphLineStyle l;
        l.startWidth = r.u16_();
        l.endWidth = r.u16_();
        l.startColor = r.rgba();
        l.endColor = r.rgba();
        m.lines.push_back(l);
    }

    readEdges(payload, r.pos(), m.startEdges, true);
    if (endEdges < payload.size()) readEdges(payload, endEdges, m.endEdges, false);
    if (m.endEdges.size() != m.startEdges.size())
        throw Gear::LoadError(Gear::format("fire: morph shape %u has %zu start edges and %zu end edges", m.id,
                                           m.startEdges.size(), m.endEdges.size()));

    return m;
}

Shape MorphShape::at(u16 ratio) const {
    const f32 t = f32(ratio) / 65535.0f;
    Shape s;
    s.id = id;
    s.version = 3;
    s.bounds = {i32(lerp(f32(startBounds.xMin), f32(endBounds.xMin), t)),
                i32(lerp(f32(startBounds.xMax), f32(endBounds.xMax), t)),
                i32(lerp(f32(startBounds.yMin), f32(endBounds.yMin), t)),
                i32(lerp(f32(startBounds.yMax), f32(endBounds.yMax), t))};
    for (const MorphFillStyle& mf : fills) {
        FillStyle f;
        f.type = mf.type;
        f.color = lerp(mf.startColor, mf.endColor, t);
        f.matrix = lerp(mf.startMatrix, mf.endMatrix, t);
        f.bitmapId = mf.bitmapId;
        for (size_t i = 0; i < mf.startGradient.records.size(); i++) {
            const GradientRecord& a = mf.startGradient.records[i];
            const GradientRecord& b = mf.endGradient.records[i];
            f.gradient.records.push_back({lerp8(a.ratio, b.ratio, t), lerp(a.color, b.color, t)});
        }

        s.fills.push_back(f);
    }

    for (const MorphLineStyle& ml : lines) {
        LineStyle l;
        l.width = u16(lerp(f32(ml.startWidth), f32(ml.endWidth), t) + 0.5f);
        l.color = lerp(ml.startColor, ml.endColor, t);
        s.lines.push_back(l);
    }

    s.layers.push_back({0, 0});
    for (size_t i = 0; i < startEdges.size(); i++) {
        Edge a = startEdges[i], b = endEdges[i];
        if (a.curve != b.curve) {
            asCurve(a);
            asCurve(b);
        }

        Edge e = a;
        e.x0 = lerp(a.x0, b.x0, t);
        e.y0 = lerp(a.y0, b.y0, t);
        e.x1 = lerp(a.x1, b.x1, t);
        e.y1 = lerp(a.y1, b.y1, t);
        if (e.curve) {
            e.cx = lerp(a.cx, b.cx, t);
            e.cy = lerp(a.cy, b.cy, t);
        }

        s.edges.push_back(e);
    }

    return s;
}

}  // namespace LyN::FIRe
