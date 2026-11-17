#pragma once

#include <span>
#include <vector>

#include "FIRe/Swf/Records.h"

// The vector shapes of FIRe's movies (header): what the DefineShape tags (2, 22, 32, 83) and the DefineMorphShape
// tag (46) parse into.
//   GradientRecord, Gradient    one colour stop of a gradient, and a gradient (its stops, spread and interpolation)
//   FillStyle, LineStyle        a solid, gradient or bitmap fill, and a line's width, colour and DefineShape4 flags
//   Edge                        one straight or curved edge of a shape, with the styles on its two sides
//   Shape                       a shape: bounds, fill and line style tables, edges and the layers of its records
//   MorphFillStyle, MorphLineStyle, MorphShape
//                               a morph shape (a start and an end value of everything), and the shape at a ratio
// Was: SwfShape.h, MorphShape.h (each part keeps its own comments, addresses and markers).
// Specified by docs/formats/fire.md 2.1 (and 7.5 for the one morph shape); docs/deviations.md T30 (13).

namespace LyN::FIRe {

// Shapes: the DefineShape, DefineShape2, DefineShape3 and DefineShape4 tags (2, 22, 32, 83), as
// the public SWF specification lays them out: the fill and line styles, then the shape records,
// kept here as edges with the styles on their two sides (docs/formats/fire.md 2.1).
struct GradientRecord {
    u8 ratio = 0;
    Rgba color;
};

struct Gradient {
    u8 spreadMode = 0;         // 0 pad, 1 reflect, 2 repeat
    u8 interpolationMode = 0;  // 0 normal RGB, 1 linear RGB
    std::vector<GradientRecord> records;
    f32 focalPoint = 0;  // focal radial gradients (0x13) only
};

struct FillStyle {
    // FILLSTYLE's type byte (the specification's names)
    enum Type : u8 {
        kSolid = 0x00,
        kLinearGradient = 0x10,
        kRadialGradient = 0x12,
        kFocalGradient = 0x13,
        kRepeatingBitmap = 0x40,
        kClippedBitmap = 0x41,
        kNonSmoothedRepeatingBitmap = 0x42,
        kNonSmoothedClippedBitmap = 0x43,
    };

    u8 type = kSolid;
    Rgba color;     // solid
    Matrix matrix;  // gradients: the gradient square's; bitmaps: the bitmap's pixels to the shape
    Gradient gradient;
    u16 bitmapId = 0;

    bool isBitmap() const { return type >= kRepeatingBitmap && type <= kNonSmoothedClippedBitmap; }
    bool isGradient() const { return type == kLinearGradient || type == kRadialGradient || type == kFocalGradient; }
};

struct LineStyle {
    // DefineShape4's LINESTYLE2 flag word, read as a little-endian u16 (the first byte is the low one): the first
    // byte holds the start cap (2 bits, 7-6), the join (2 bits, 5-4), HasFill (bit 3), NoHScale, NoVScale and
    // PixelHinting; the second 5 reserved bits, NoClose (bit 10) and the end cap (2 bits, 9-8)
    enum Flag : u16 {
        kPixelHinting = 0x0001,
        kNoVerticalScale = 0x0002,
        kNoHorizontalScale = 0x0004,
        kHasFill = 0x0008,
        kNoClose = 0x0400,
    };

    // The join style, 2 bits at bit 4 (the specification's JoinStyle values)
    static constexpr u32 kJoinShift = 4;
    static constexpr u32 kJoinValueMask = 3;
    enum JoinStyle : u32 { kRoundJoin = 0, kBevelJoin = 1, kMiterJoin = 2 };

    u16 width = 0;  // twips
    Rgba color;

    // DefineShape4's LINESTYLE2
    u16 flags = 0;  // caps, joins, scaling, pixel hinting, close
    u16 miterLimit = 0;
    bool hasFill = false;
    FillStyle fill;
};

// One edge of the shape's records, in twips. A straight edge has no control point. fill0 and
// fill1 are 1-based indices into Shape::fills (0: nothing on that side), line into Shape::lines;
// styles a StateNewStyles record brings are appended to the tables, so the indices are global.
struct Edge {
    f32 x0 = 0, y0 = 0;
    f32 cx = 0, cy = 0;  // the quadratic curve's control point (curve only)
    f32 x1 = 0, y1 = 0;
    bool curve = false;
    u32 fill0 = 0, fill1 = 0, line = 0;
};

struct Shape {
    // DefineShape4's shape flags (the specification's names)
    enum Flag : u8 {
        kUsesScalingStrokes = 0x01,
        kUsesNonScalingStrokes = 0x02,
        kUsesFillWindingRule = 0x04,
    };

    u16 id = 0;
    u8 version = 1;  // DefineShape N
    Rect bounds;
    Rect edgeBounds;  // DefineShape4
    u8 flags = 0;     // DefineShape4: bit 0 uses scaling strokes, 1 non-scaling, 2 fill winding rule (non-zero)
    std::vector<FillStyle> fills;
    std::vector<LineStyle> lines;
    std::vector<Edge> edges;

    // Each StateNewStyles starts a layer, drawn after the ones before: the first fill and line
    // style index (0-based) of each layer, the first layer's {0, 0}
    std::vector<std::pair<u32, u32>> layers;

    bool nonZeroWinding() const { return version == 4 && (flags & kUsesFillWindingRule); }
};

// Throws core::LoadError. tagCode is 2, 22, 32 or 83.
Shape parseShape(u16 tagCode, std::span<const u8> payload);

// Morph shapes: the DefineMorphShape tag (46), as the public SWF specification lays it out: the
// start and end bounds, the morph fill and line styles (each a start and an end value), then the
// start and the end edges, record for record. A placed morph shape draws the shape between the
// two at its PlaceObject ratio (0 the start, 65535 the end). FIRe's loader (0xAE4710) keeps the
// tag's data and its character type 7; its draw isn't traced: [I] the interpolation is the
// specification's (each coordinate, colour and matrix linear in ratio / 65535; a straight edge
// paired with a curve taken as a curve with its control point at its middle; docs/deviations.md
// T30 (13)). HUD.feu has one: the battery gauge's mask (#480, docs/formats/fire.md 7.5).
struct MorphFillStyle {
    u8 type = FillStyle::kSolid;
    Rgba startColor, endColor;            // solid
    Matrix startMatrix, endMatrix;        // gradients and bitmaps
    Gradient startGradient, endGradient;  // the records' ratios and colours at each end
    u16 bitmapId = 0;
};

struct MorphLineStyle {
    u16 startWidth = 0, endWidth = 0;
    Rgba startColor, endColor;
};

struct MorphShape {
    u16 id = 0;
    Rect startBounds, endBounds;
    std::vector<MorphFillStyle> fills;
    std::vector<MorphLineStyle> lines;
    std::vector<Edge> startEdges;  // with the fill and line indices
    std::vector<Edge> endEdges;    // their positions at the end, edge for edge

    // The shape at a ratio (0..65535): DefineShape3's layout with one layer
    Shape at(u16 ratio) const;
};

// Throws core::LoadError. DefineMorphShape2 (84), which no movie has, isn't read.
MorphShape parseMorphShape(u16 tagCode, std::span<const u8> payload);

}  // namespace LyN::FIRe
