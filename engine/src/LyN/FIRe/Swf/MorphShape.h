#pragma once

#include <span>
#include <vector>

#include "FIRe/Swf/SwfShape.h"

// Morph shapes: the DefineMorphShape tag (46), as the public SWF specification lays it out: the
// start and end bounds, the morph fill and line styles (each a start and an end value), then the
// start and the end edges, record for record. A placed morph shape draws the shape between the
// two at its PlaceObject ratio (0 the start, 65535 the end). FIRe's loader (0xAE4710) keeps the
// tag's data and its character type 7; its draw isn't traced: [I] the interpolation is the
// specification's (each coordinate, colour and matrix linear in ratio / 65535; a straight edge
// paired with a curve taken as a curve with its control point at its middle; docs/deviations.md
// T30 (13)). HUD.feu has one: the battery gauge's mask (#480, docs/formats/fire.md 7.5).
namespace LyN::FIRe {

struct MorphFillStyle {
    u8 type = FillStyle::kSolid;
    Rgba startColor, endColor;          // solid
    Matrix startMatrix, endMatrix;      // gradients and bitmaps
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
