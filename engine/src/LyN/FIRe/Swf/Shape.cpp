#include "FIRe/Swf/SwfShape.h"

namespace LyN::FIRe {

namespace {

// FILLSTYLEARRAY / FILLSTYLE (the SWF specification; the colours are RGBA from DefineShape3 on)
FillStyle readFillStyle(TagReader& r, u8 version) {
    FillStyle f;
    f.type = r.u8_();
    if (f.type == FillStyle::kSolid) {
        f.color = version >= 3 ? r.rgba() : r.rgb();
    } else if (f.isGradient()) {
        BitReader bits(r.data(), r.pos());
        f.matrix = readMatrix(bits);
        r.seek(bits.bytePos());
        const u8 g = r.u8_();
        f.gradient.spreadMode = g >> 6;
        f.gradient.interpolationMode = (g >> 4) & 3;
        const u32 n = g & 0x0F;
        for (u32 i = 0; i < n; i++) {
            GradientRecord rec;
            rec.ratio = r.u8_();
            rec.color = version >= 3 ? r.rgba() : r.rgb();
            f.gradient.records.push_back(rec);
        }

        if (f.type == FillStyle::kFocalGradient) f.gradient.focalPoint = f32(i16(r.u16_())) / 256.0f;
    } else if (f.isBitmap()) {
        f.bitmapId = r.u16_();
        BitReader bits(r.data(), r.pos());
        f.matrix = readMatrix(bits);
        r.seek(bits.bytePos());
    } else {
        throw Gear::LoadError(Gear::format("fire: fill style type %#x", f.type));
    }

    return f;
}

void readFillStyles(TagReader& r, u8 version, std::vector<FillStyle>& out) {
    u32 n = r.u8_();
    if (n == 0xFF && version >= 2) n = r.u16_();
    for (u32 i = 0; i < n; i++) out.push_back(readFillStyle(r, version));
}

void readLineStyles(TagReader& r, u8 version, std::vector<LineStyle>& out) {
    u32 n = r.u8_();
    if (n == 0xFF) n = r.u16_();
    for (u32 i = 0; i < n; i++) {
        LineStyle l;
        l.width = r.u16_();
        if (version == 4) {
            l.flags = r.u16_();

            // the first byte: start cap (2 bits), join (2), has fill, no h scale, no v scale,
            // pixel hinting; the second: 5 reserved bits, no close, end cap (2)
            const u32 join = (l.flags >> 4) & 3;
            if (join == 2) l.miterLimit = r.u16_();
            l.hasFill = (l.flags >> 3) & 1;
            if (l.hasFill)
                l.fill = readFillStyle(r, version);
            else
                l.color = r.rgba();
        } else {
            l.color = version >= 3 ? r.rgba() : r.rgb();
        }

        out.push_back(l);
    }
}

}  // namespace

Shape parseShape(u16 tagCode, std::span<const u8> payload) {
    Shape s;
    switch (tagCode) {
        case 2:
            s.version = 1;
            break;
        case 22:
            s.version = 2;
            break;
        case 32:
            s.version = 3;
            break;
        case 83:
            s.version = 4;
            break;
        default:
            throw Gear::LoadError(Gear::format("fire: tag %u isn't a shape", tagCode));
    }

    TagReader r(payload);
    s.id = r.u16_();
    {
        BitReader bits(payload, r.pos());
        s.bounds = readRect(bits);
        if (s.version == 4) s.edgeBounds = readRect(bits);
        r.seek(bits.bytePos());
    }

    if (s.version == 4) s.flags = r.u8_();
    readFillStyles(r, s.version, s.fills);
    readLineStyles(r, s.version, s.lines);
    s.layers.push_back({0, 0});

    // SHAPE records: style changes (with moves and new styles) and edges
    BitReader bits(payload, r.pos());
    u32 fillBits = bits.ub(4), lineBits = bits.ub(4);
    u32 fillBase = 0, lineBase = 0;  // where the current style tables start in the global ones
    u32 fill0 = 0, fill1 = 0, line = 0;
    f32 x = 0, y = 0;
    auto global = [](u32 index, u32 base) { return index ? index + base : 0; };
    while (true) {
        if (bits.ub(1) == 0) {
            const u32 flags = bits.ub(5);
            if (flags == 0) break;  // EndShapeRecord
            if (flags & 0x01) {     // StateMoveTo
                const u32 n = bits.ub(5);
                x = f32(bits.sb(n));
                y = f32(bits.sb(n));
            }

            const u32 f0 = (flags & 0x02) ? bits.ub(fillBits) : 0;
            const u32 f1 = (flags & 0x04) ? bits.ub(fillBits) : 0;
            const u32 l = (flags & 0x08) ? bits.ub(lineBits) : 0;

            if (flags & 0x10) {  // StateNewStyles: the record's indices are into the new tables
                bits.align();
                r.seek(bits.bytePos());
                fillBase = u32(s.fills.size());
                lineBase = u32(s.lines.size());
                s.layers.push_back({fillBase, lineBase});
                readFillStyles(r, s.version, s.fills);
                readLineStyles(r, s.version, s.lines);
                bits = BitReader(payload, r.pos());
                fillBits = bits.ub(4);
                lineBits = bits.ub(4);

                // the old tables are gone: a style the record doesn't select is none
                fill0 = fill1 = line = 0;
            }

            if (flags & 0x02) fill0 = global(f0, fillBase);
            if (flags & 0x04) fill1 = global(f1, fillBase);
            if (flags & 0x08) line = global(l, lineBase);
            continue;
        }

        Edge e;
        e.x0 = x;
        e.y0 = y;
        e.fill0 = fill0;
        e.fill1 = fill1;
        e.line = line;
        if (bits.ub(1)) {  // StraightEdgeRecord
            const u32 n = bits.ub(4) + 2;
            if (bits.ub(1)) {  // general line
                x += f32(bits.sb(n));
                y += f32(bits.sb(n));
            } else if (bits.ub(1)) {  // vertical
                y += f32(bits.sb(n));
            } else {
                x += f32(bits.sb(n));
            }
        } else {  // CurvedEdgeRecord
            const u32 n = bits.ub(4) + 2;
            e.curve = true;
            e.cx = x + f32(bits.sb(n));
            e.cy = y + f32(bits.sb(n));
            x = e.cx + f32(bits.sb(n));
            y = e.cy + f32(bits.sb(n));
        }

        e.x1 = x;
        e.y1 = y;
        s.edges.push_back(e);
    }

    return s;
}

}  // namespace LyN::FIRe
