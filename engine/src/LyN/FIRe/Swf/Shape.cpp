#include "FIRe/Swf/Shape.h"

#include <cmath>

// The shape tag parsers (source): DefineShape, DefineShape2, DefineShape3 and DefineShape4 (tags 2, 22, 32, 83) into a
// Shape (fill and line style tables, then the SHAPE records as edges with the styles on their two sides), and
// DefineMorphShape (46) into a MorphShape, with the shape it makes at a ratio.
// Was: Shape.cpp, MorphShape.cpp (each part keeps its own comments, addresses and markers).
// Specified by docs/formats/fire.md 2.1 (and 7.5 for the one morph shape); docs/deviations.md T30 (13).

namespace LyN::FIRe {

namespace {

// The shape tag codes (the specification's) and the DefineShape version each one is
constexpr u16 kDefineShapeTagCode = 2;
constexpr u16 kDefineShape2TagCode = 22;
constexpr u16 kDefineShape3TagCode = 32;
constexpr u16 kDefineShape4TagCode = 83;
constexpr u16 kDefineMorphShapeTagCode = 46;

constexpr u8 kDefineShapeVersion = 1;
constexpr u8 kDefineShape2Version = 2;
constexpr u8 kDefineShape3Version = 3;  // from here on the colours are RGBA
constexpr u8 kDefineShape4Version = 4;  // LINESTYLE2, edge bounds and the shape flags

// A style array's count byte that says "the count is the next u16" (FILLSTYLEARRAY from DefineShape2 on, always for
// LINESTYLEARRAY and the morph arrays)
constexpr u32 kExtendedStyleCount = 0xFF;

// The GRADIENT's flag byte: spread mode (2 bits), interpolation mode (2 bits), then the number of records (4 bits)
constexpr u32 kGradientSpreadShift = 6;
constexpr u32 kGradientInterpolationShift = 4;
constexpr u32 kGradientInterpolationMask = 3;
constexpr u32 kGradientRecordCountMask = 0x0F;

// The focal point of a focal radial gradient is an 8.8 fixed point number
constexpr f32 kFocalPointFixedPointScale = 256.0f;

// SHAPE record fields: the bit counts of the fill and line style indices (4 bits each, in the SHAPE header and after a
// StateNewStyles) and of a StateMoveTo's move (5 bits), the flag bits of a style change record, and the edge records'
// bit count (4 bits, +2)
constexpr u32 kStyleIndexBitCountBits = 4;
constexpr u32 kStateFlagsBits = 5;
constexpr u32 kMoveBitCountBits = 5;
constexpr u32 kEdgeBitCountBits = 4;
constexpr u32 kEdgeBitCountBias = 2;

// STYLECHANGERECORD's flags (the specification's names)
constexpr u32 kStateMoveTo = 0x01;
constexpr u32 kStateFillStyle0 = 0x02;
constexpr u32 kStateFillStyle1 = 0x04;
constexpr u32 kStateLineStyle = 0x08;
constexpr u32 kStateNewStyles = 0x10;

// A morph shape's ratio runs from 0 (the start) to 65535 (the end)
constexpr f32 kMorphRatioMax = 65535.0f;

// FILLSTYLEARRAY / FILLSTYLE (the SWF specification; the colours are RGBA from DefineShape3 on)
FillStyle readFillStyle(TagReader& reader, u8 version) {
    FillStyle fill;
    fill.type = reader.u8_();
    if (fill.type == FillStyle::kSolid) {
        fill.color = version >= kDefineShape3Version ? reader.rgba() : reader.rgb();
    } else if (fill.isGradient()) {
        BitReader bits(reader.data(), reader.pos());
        fill.matrix = readMatrix(bits);
        reader.seek(bits.bytePos());

        const u8 gradientFlags = reader.u8_();
        fill.gradient.spreadMode = gradientFlags >> kGradientSpreadShift;
        fill.gradient.interpolationMode = (gradientFlags >> kGradientInterpolationShift) & kGradientInterpolationMask;
        const u32 recordCount = gradientFlags & kGradientRecordCountMask;
        for (u32 i = 0; i < recordCount; i++) {
            GradientRecord record;
            record.ratio = reader.u8_();
            record.color = version >= kDefineShape3Version ? reader.rgba() : reader.rgb();
            fill.gradient.records.push_back(record);
        }

        if (fill.type == FillStyle::kFocalGradient)
            fill.gradient.focalPoint = f32(i16(reader.u16_())) / kFocalPointFixedPointScale;
    } else if (fill.isBitmap()) {
        fill.bitmapId = reader.u16_();
        BitReader bits(reader.data(), reader.pos());
        fill.matrix = readMatrix(bits);
        reader.seek(bits.bytePos());
    } else {
        throw Gear::LoadError(Gear::format("fire: fill style type %#x", fill.type));
    }

    return fill;
}

void readFillStyles(TagReader& reader, u8 version, std::vector<FillStyle>& out) {
    u32 count = reader.u8_();
    if (count == kExtendedStyleCount && version >= kDefineShape2Version) count = reader.u16_();
    for (u32 i = 0; i < count; i++) out.push_back(readFillStyle(reader, version));
}

void readLineStyles(TagReader& reader, u8 version, std::vector<LineStyle>& out) {
    u32 count = reader.u8_();
    if (count == kExtendedStyleCount) count = reader.u16_();
    for (u32 i = 0; i < count; i++) {
        LineStyle line;
        line.width = reader.u16_();
        if (version == kDefineShape4Version) {
            line.flags = reader.u16_();

            // the first byte: start cap (2 bits), join (2), has fill, no h scale, no v scale,
            // pixel hinting; the second: 5 reserved bits, no close, end cap (2)
            const u32 join = (line.flags >> LineStyle::kJoinShift) & LineStyle::kJoinValueMask;
            if (join == LineStyle::kMiterJoin) line.miterLimit = reader.u16_();
            line.hasFill = (line.flags & LineStyle::kHasFill) != 0;
            if (line.hasFill)
                line.fill = readFillStyle(reader, version);
            else
                line.color = reader.rgba();
        } else {
            line.color = version >= kDefineShape3Version ? reader.rgba() : reader.rgb();
        }

        out.push_back(line);
    }
}

}  // namespace

Shape parseShape(u16 tagCode, std::span<const u8> payload) {
    Shape shape;
    switch (tagCode) {
        case kDefineShapeTagCode:
            shape.version = kDefineShapeVersion;
            break;
        case kDefineShape2TagCode:
            shape.version = kDefineShape2Version;
            break;
        case kDefineShape3TagCode:
            shape.version = kDefineShape3Version;
            break;
        case kDefineShape4TagCode:
            shape.version = kDefineShape4Version;
            break;
        default:
            throw Gear::LoadError(Gear::format("fire: tag %u isn't a shape", tagCode));
    }

    TagReader reader(payload);
    shape.id = reader.u16_();
    {
        BitReader bits(payload, reader.pos());
        shape.bounds = readRect(bits);
        if (shape.version == kDefineShape4Version) shape.edgeBounds = readRect(bits);
        reader.seek(bits.bytePos());
    }

    if (shape.version == kDefineShape4Version) shape.flags = reader.u8_();
    readFillStyles(reader, shape.version, shape.fills);
    readLineStyles(reader, shape.version, shape.lines);
    shape.layers.push_back({0, 0});

    // SHAPE records: style changes (with moves and new styles) and edges
    BitReader bits(payload, reader.pos());
    u32 fillBits = bits.ub(kStyleIndexBitCountBits), lineBits = bits.ub(kStyleIndexBitCountBits);
    u32 fillBase = 0, lineBase = 0;  // where the current style tables start in the global ones
    u32 fill0 = 0, fill1 = 0, line = 0;
    f32 x = 0, y = 0;
    auto toGlobalIndex = [](u32 index, u32 base) { return index ? index + base : 0; };
    while (true) {
        if (bits.ub(1) == 0) {  // a style change record (the type bit says edge or not)
            const u32 stateFlags = bits.ub(kStateFlagsBits);
            if (stateFlags == 0) break;  // EndShapeRecord
            if (stateFlags & kStateMoveTo) {
                const u32 moveBitCount = bits.ub(kMoveBitCountBits);
                x = f32(bits.sb(moveBitCount));
                y = f32(bits.sb(moveBitCount));
            }

            const u32 localFill0 = (stateFlags & kStateFillStyle0) ? bits.ub(fillBits) : 0;
            const u32 localFill1 = (stateFlags & kStateFillStyle1) ? bits.ub(fillBits) : 0;
            const u32 localLine = (stateFlags & kStateLineStyle) ? bits.ub(lineBits) : 0;

            if (stateFlags & kStateNewStyles) {  // the record's indices are into the new tables
                bits.align();
                reader.seek(bits.bytePos());
                fillBase = u32(shape.fills.size());
                lineBase = u32(shape.lines.size());
                shape.layers.push_back({fillBase, lineBase});
                readFillStyles(reader, shape.version, shape.fills);
                readLineStyles(reader, shape.version, shape.lines);
                bits = BitReader(payload, reader.pos());
                fillBits = bits.ub(kStyleIndexBitCountBits);
                lineBits = bits.ub(kStyleIndexBitCountBits);

                // the old tables are gone: a style the record doesn't select is none
                fill0 = fill1 = line = 0;
            }

            if (stateFlags & kStateFillStyle0) fill0 = toGlobalIndex(localFill0, fillBase);
            if (stateFlags & kStateFillStyle1) fill1 = toGlobalIndex(localFill1, fillBase);
            if (stateFlags & kStateLineStyle) line = toGlobalIndex(localLine, lineBase);
            continue;
        }

        Edge edge;
        edge.x0 = x;
        edge.y0 = y;
        edge.fill0 = fill0;
        edge.fill1 = fill1;
        edge.line = line;
        if (bits.ub(1)) {  // StraightEdgeRecord
            const u32 edgeBitCount = bits.ub(kEdgeBitCountBits) + kEdgeBitCountBias;
            if (bits.ub(1)) {  // general line
                x += f32(bits.sb(edgeBitCount));
                y += f32(bits.sb(edgeBitCount));
            } else if (bits.ub(1)) {  // vertical
                y += f32(bits.sb(edgeBitCount));
            } else {
                x += f32(bits.sb(edgeBitCount));
            }
        } else {  // CurvedEdgeRecord
            const u32 edgeBitCount = bits.ub(kEdgeBitCountBits) + kEdgeBitCountBias;
            edge.curve = true;
            edge.cx = x + f32(bits.sb(edgeBitCount));
            edge.cy = y + f32(bits.sb(edgeBitCount));
            x = edge.cx + f32(bits.sb(edgeBitCount));
            y = edge.cy + f32(bits.sb(edgeBitCount));
        }

        edge.x1 = x;
        edge.y1 = y;
        shape.edges.push_back(edge);
    }

    return shape;
}

namespace {

// MORPHFILLSTYLE (the colours RGBA)
MorphFillStyle readMorphFill(TagReader& reader) {
    MorphFillStyle fill;
    fill.type = reader.u8_();

    if (fill.type == FillStyle::kSolid) {
        fill.startColor = reader.rgba();
        fill.endColor = reader.rgba();
    } else if (fill.type == FillStyle::kLinearGradient || fill.type == FillStyle::kRadialGradient) {
        BitReader bits(reader.data(), reader.pos());
        fill.startMatrix = readMatrix(bits);
        bits.align();
        fill.endMatrix = readMatrix(bits);
        reader.seek(bits.bytePos());
        const u32 recordCount = reader.u8_();  // MORPHGRADIENT
        for (u32 i = 0; i < recordCount; i++) {
            GradientRecord startRecord, endRecord;
            startRecord.ratio = reader.u8_();
            startRecord.color = reader.rgba();
            endRecord.ratio = reader.u8_();
            endRecord.color = reader.rgba();
            fill.startGradient.records.push_back(startRecord);
            fill.endGradient.records.push_back(endRecord);
        }
    } else if (fill.type >= FillStyle::kRepeatingBitmap && fill.type <= FillStyle::kNonSmoothedClippedBitmap) {
        fill.bitmapId = reader.u16_();
        BitReader bits(reader.data(), reader.pos());
        fill.startMatrix = readMatrix(bits);
        bits.align();
        fill.endMatrix = readMatrix(bits);
        reader.seek(bits.bytePos());
    } else {
        throw Gear::LoadError(Gear::format("fire: morph fill style type %#x", fill.type));
    }

    return fill;
}

// SHAPE: the records as edges (the style indices kept when `styles`); a morph shape's records
// bring no new styles
void readEdges(std::span<const u8> payload, size_t pos, std::vector<Edge>& out, bool styles) {
    BitReader bits(payload, pos);
    const u32 fillBits = bits.ub(kStyleIndexBitCountBits), lineBits = bits.ub(kStyleIndexBitCountBits);
    u32 fill0 = 0, fill1 = 0, line = 0;
    f32 x = 0, y = 0;
    while (true) {
        if (bits.ub(1) == 0) {  // a style change record (the type bit says edge or not)
            const u32 stateFlags = bits.ub(kStateFlagsBits);
            if (stateFlags == 0) break;  // EndShapeRecord
            if (stateFlags & kStateMoveTo) {
                const u32 moveBitCount = bits.ub(kMoveBitCountBits);
                x = f32(bits.sb(moveBitCount));
                y = f32(bits.sb(moveBitCount));
            }

            if (stateFlags & kStateFillStyle0) fill0 = bits.ub(fillBits);
            if (stateFlags & kStateFillStyle1) fill1 = bits.ub(fillBits);
            if (stateFlags & kStateLineStyle) line = bits.ub(lineBits);
            if (stateFlags & kStateNewStyles) throw Gear::LoadError("fire: a morph shape's records bring new styles");

            continue;
        }

        Edge edge;
        edge.x0 = x;
        edge.y0 = y;
        if (styles) {
            edge.fill0 = fill0;
            edge.fill1 = fill1;
            edge.line = line;
        }

        if (bits.ub(1)) {  // StraightEdgeRecord
            const u32 edgeBitCount = bits.ub(kEdgeBitCountBits) + kEdgeBitCountBias;
            if (bits.ub(1)) {  // general line
                x += f32(bits.sb(edgeBitCount));
                y += f32(bits.sb(edgeBitCount));
            } else if (bits.ub(1)) {  // vertical
                y += f32(bits.sb(edgeBitCount));
            } else {
                x += f32(bits.sb(edgeBitCount));
            }
        } else {  // CurvedEdgeRecord
            const u32 edgeBitCount = bits.ub(kEdgeBitCountBits) + kEdgeBitCountBias;
            edge.curve = true;
            edge.cx = x + f32(bits.sb(edgeBitCount));
            edge.cy = y + f32(bits.sb(edgeBitCount));
            x = edge.cx + f32(bits.sb(edgeBitCount));
            y = edge.cy + f32(bits.sb(edgeBitCount));
        }

        edge.x1 = x;
        edge.y1 = y;
        out.push_back(edge);
    }
}

f32 lerp(f32 start, f32 end, f32 t) { return start + (end - start) * t; }

u8 lerp8(u8 start, u8 end, f32 t) { return u8(f32(start) + (f32(end) - f32(start)) * t + 0.5f); }

Rgba lerp(const Rgba& start, const Rgba& end, f32 t) {
    return {lerp8(start.r, end.r, t), lerp8(start.g, end.g, t), lerp8(start.b, end.b, t), lerp8(start.a, end.a, t)};
}

Matrix lerp(const Matrix& start, const Matrix& end, f32 t) {
    Matrix matrix;
    matrix.a = i32(std::lround(lerp(f32(start.a), f32(end.a), t)));
    matrix.b = i32(std::lround(lerp(f32(start.b), f32(end.b), t)));
    matrix.c = i32(std::lround(lerp(f32(start.c), f32(end.c), t)));
    matrix.d = i32(std::lround(lerp(f32(start.d), f32(end.d), t)));
    matrix.tx = i32(std::lround(lerp(f32(start.tx), f32(end.tx), t)));
    matrix.ty = i32(std::lround(lerp(f32(start.ty), f32(end.ty), t)));

    return matrix;
}

// A straight edge as a curve: its control point at its middle
void asCurve(Edge& edge) {
    if (edge.curve) return;
    edge.curve = true;
    edge.cx = (edge.x0 + edge.x1) * 0.5f;
    edge.cy = (edge.y0 + edge.y1) * 0.5f;
}

}  // namespace

MorphShape parseMorphShape(u16 tagCode, std::span<const u8> payload) {
    if (tagCode != kDefineMorphShapeTagCode)
        throw Gear::LoadError(Gear::format("fire: morph shape tag %u isn't read", tagCode));
    MorphShape morph;
    TagReader reader(payload);
    morph.id = reader.u16_();
    {
        BitReader bits(payload, reader.pos());
        morph.startBounds = readRect(bits);
        bits.align();
        morph.endBounds = readRect(bits);
        reader.seek(bits.bytePos());
    }

    const u32 offset = reader.u32_();  // to the end edges, from after this field
    const size_t endEdges = reader.pos() + offset;
    u32 count = reader.u8_();

    if (count == kExtendedStyleCount) count = reader.u16_();
    for (u32 i = 0; i < count; i++) morph.fills.push_back(readMorphFill(reader));
    count = reader.u8_();
    if (count == kExtendedStyleCount) count = reader.u16_();
    for (u32 i = 0; i < count; i++) {
        MorphLineStyle line;
        line.startWidth = reader.u16_();
        line.endWidth = reader.u16_();
        line.startColor = reader.rgba();
        line.endColor = reader.rgba();
        morph.lines.push_back(line);
    }

    readEdges(payload, reader.pos(), morph.startEdges, true);
    if (endEdges < payload.size()) readEdges(payload, endEdges, morph.endEdges, false);
    if (morph.endEdges.size() != morph.startEdges.size())
        throw Gear::LoadError(Gear::format("fire: morph shape %u has %zu start edges and %zu end edges", morph.id,
                                           morph.startEdges.size(), morph.endEdges.size()));

    return morph;
}

Shape MorphShape::at(u16 ratio) const {
    const f32 t = f32(ratio) / kMorphRatioMax;
    Shape shape;
    shape.id = id;
    shape.version = kDefineShape3Version;
    shape.bounds = {i32(lerp(f32(startBounds.xMin), f32(endBounds.xMin), t)),
                    i32(lerp(f32(startBounds.xMax), f32(endBounds.xMax), t)),
                    i32(lerp(f32(startBounds.yMin), f32(endBounds.yMin), t)),
                    i32(lerp(f32(startBounds.yMax), f32(endBounds.yMax), t))};
    for (const MorphFillStyle& morphFill : fills) {
        FillStyle fill;
        fill.type = morphFill.type;
        fill.color = lerp(morphFill.startColor, morphFill.endColor, t);
        fill.matrix = lerp(morphFill.startMatrix, morphFill.endMatrix, t);
        fill.bitmapId = morphFill.bitmapId;
        for (size_t i = 0; i < morphFill.startGradient.records.size(); i++) {
            const GradientRecord& startRecord = morphFill.startGradient.records[i];
            const GradientRecord& endRecord = morphFill.endGradient.records[i];
            fill.gradient.records.push_back(
                {lerp8(startRecord.ratio, endRecord.ratio, t), lerp(startRecord.color, endRecord.color, t)});
        }

        shape.fills.push_back(fill);
    }

    for (const MorphLineStyle& morphLine : lines) {
        LineStyle line;
        line.width = u16(lerp(f32(morphLine.startWidth), f32(morphLine.endWidth), t) + 0.5f);
        line.color = lerp(morphLine.startColor, morphLine.endColor, t);
        shape.lines.push_back(line);
    }

    shape.layers.push_back({0, 0});
    for (size_t i = 0; i < startEdges.size(); i++) {
        Edge startEdge = startEdges[i], endEdge = endEdges[i];
        if (startEdge.curve != endEdge.curve) {
            asCurve(startEdge);
            asCurve(endEdge);
        }

        Edge edge = startEdge;
        edge.x0 = lerp(startEdge.x0, endEdge.x0, t);
        edge.y0 = lerp(startEdge.y0, endEdge.y0, t);
        edge.x1 = lerp(startEdge.x1, endEdge.x1, t);
        edge.y1 = lerp(startEdge.y1, endEdge.y1, t);
        if (edge.curve) {
            edge.cx = lerp(startEdge.cx, endEdge.cx, t);
            edge.cy = lerp(startEdge.cy, endEdge.cy, t);
        }

        shape.edges.push_back(edge);
    }

    return shape;
}

}  // namespace LyN::FIRe
