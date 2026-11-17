#pragma once

#include <string>
#include <vector>

#include "FIRe/Tessellation/Edge.h"
#include "Gear/Types.h"

// The tessellator's entry point and the data around it (docs/formats/fire.md 8.7): tessellateFills
// turns a shape's fill paths into triangles at a scale (0xB3CDB0); FillPaths, Path and PathNode are
// the paths as the exe lays them out (0xB4E410); buildEdges and SegmentSink cut a fill's curves into
// the y-monotone edges the sweep takes (0xB51F00, 0xADD5D0); Coverage counts which branches of the
// tessellator a run reaches (a debugging aid that changes nothing).
// Was: mesh.h, coverage.h, Segments.h.
namespace LyN::FIRe::Tessellation {

// Counts of the tessellator's branches taken, to show which paths a run reaches (zd_fire
// --tess-coverage, --tess-check: docs/formats/fire.md 8.7). They change nothing.
struct Coverage {
    // 0xADD5D0: curves cut where they turn, halved when long, dropped past the depth, their control
    // point clamped to the rows, taken as lines; edges whose ends were swapped
    u64 monotoneSplits = 0;
    u64 halvings = 0;
    u64 droppedDepth = 0;
    u64 clampedControls = 0;
    u64 flatCurves = 0;
    u64 swappedEdges = 0;

    // 0xB3F210: rows flushed (and why), the winding rule's flushes, edges re-sorted, a band extending a
    // region and a new region
    u64 flushes = 0;
    u64 windingFlushes = 0;
    u64 endFlushes = 0;
    u64 orderFlushes = 0;
    u64 startFlushes = 0;
    u64 resorts = 0;
    u64 bandsExtended = 0;
    u64 bandsContinued = 0;
    u64 regionsNew = 0;

    // 0xB3D420, 0xB52FA0: bands cut at the rows of fills that share an edge, edges crossing each other,
    // one side stepping alone, the zipper turning round; 0xB3E2B0's fans
    u64 maskedFills = 0;
    u64 maskCuts = 0;
    u64 crossings = 0;
    u64 singleSteps = 0;
    u64 turnRounds = 0;
    u64 hairlineFans = 0;

    // 0xB521E0: strokes made, curved and hinted segments, curves cut, joins and caps as arcs and as lines,
    // paths closed, dots
    u64 strokes = 0;
    u64 strokeCurves = 0;
    u64 strokeLines = 0;
    u64 strokeHinted = 0;
    u64 strokeSplits = 0;
    u64 joinArcs = 0;
    u64 joinLines = 0;
    u64 capsOpen = 0;
    u64 pathsClosed = 0;
    u64 dots = 0;

    // fills of the style flags the exe sets
    u64 fillsSharedEdge = 0;
    u64 fillsWinding = 0;

    std::string describe() const;
};

inline Coverage& coverage() {
    static Coverage counters;
    return counters;
}

// What 0xB4E410 lays a fill's paths out as: per path the start point, then per node the control
// point and the end point (the control point equal to the end for a straight edge), in the
// shape's units (twips)
struct PathNode {
    i32 cx = 0;
    i32 cy = 0;
    i32 ex = 0;
    i32 ey = 0;
};

struct Path {
    i32 x0 = 0;
    i32 y0 = 0;
    std::vector<PathNode> nodes;
};

// One style's record in the exe's fill array (0xC bytes): its paths and its flag byte
struct FillPaths {
    // The bits of `flags` (+10)
    static constexpr u8 kFlagStroke = 0x01;      // a stroke: the stroker meshes it, the fill sweep skips it
    static constexpr u8 kFlagHasTexture = 0x02;  // has a texture
    static constexpr u8 kFlagCurves = 0x04;      // has curves
    static constexpr u8 kFlagLines = 0x08;       // has lines
    static constexpr u8 kFlagSharedEdge = 0x20;  // shares an edge with another fill
    static constexpr u8 kFlagWinding = 0x80;     // the winding rule

    std::vector<Path> paths;
    u8 flags = 0;  // +10: bit 0 a stroke, 2 has a texture, 4 curves, 8 lines, 0x20 shares an edge, 0x80 winding
};

// The device byte +0x12E (4: the glyph place's subpixels, docs/formats/fire.md 4.1) shifted left
// 14 is the curves' tolerance (0xB3F210)
constexpr i32 kMeshDeviceSubpixels = 4;
constexpr int kMeshToleranceShift = 14;
constexpr i32 kTolerance = kMeshDeviceSubpixels << kMeshToleranceShift;

// 0xB3CDB0: the meshes of a shape's styles at a scale (16.16): per style record in order, the
// triangles of a fill, two floats a vertex in integer units of the scale; a style without paths
// and a stroke (flag bit 0, meshed by the stroker) have none. A fill's triangles begin with the
// ones of no area that 0xB3E2B0 makes (Strip.h).
std::vector<std::vector<f32>> tessellateFills(const std::vector<FillPaths>& records, u32 scale);

// 0xB51F00: a fill's paths at the mesh's scale (a 16.16 factor), cut into the y-monotone curves
// the sweep takes; the list is returned oldest first (0xB51E90). `level` 2 is the exe's winding rule.
EdgeNode* buildEdges(Arena& arena, u32 scale, const FillPaths& fill);

// 0xB51F00 for a path already scaled and in segments, as the stroker feeds the same routine
class SegmentSink {
public:
    SegmentSink(Arena& arena, u8 level) : arena_(arena), level_(level) {}

    // 0xADD5D0
    void add(const Segment& segment);

    // the list the segments made, oldest first (0xB51E90)
    EdgeNode* finish();

private:
    Arena& arena_;
    u8 level_;
    int depth_ = 0;
    EdgeNode* head_ = nullptr;
};

}  // namespace LyN::FIRe::Tessellation
