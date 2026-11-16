#pragma once

#include <string>

#include "Gear/Core/Types.h"

// Counts of the tessellator's branches taken, to show which paths a run reaches (zd_fire
// --tess-coverage, --tess-check: docs/formats/fire.md 8.7). They change nothing.
namespace LyN::FIRe::Tessellation {

struct Coverage {
    // 0xADD5D0: curves cut where they turn, halved when long, dropped past the depth, their control
    // point clamped to the rows, taken as lines; edges whose ends were swapped
    u64 monotoneSplits = 0, halvings = 0, droppedDepth = 0, clampedControls = 0, flatCurves = 0, swappedEdges = 0;

    // 0xB3F210: rows flushed (and why), the winding rule's flushes, edges re-sorted, a band extending a
    // region and a new region
    u64 flushes = 0, windingFlushes = 0, endFlushes = 0, orderFlushes = 0, startFlushes = 0, resorts = 0,
        bandsExtended = 0, bandsContinued = 0, regionsNew = 0;

    // 0xB3D420, 0xB52FA0: bands cut at the rows of fills that share an edge, edges crossing each other,
    // one side stepping alone, the zipper turning round; 0xB3E2B0's fans
    u64 maskedFills = 0, maskCuts = 0, crossings = 0, singleSteps = 0, turnRounds = 0, hairlineFans = 0;

    // 0xB521E0: strokes made, curved and hinted segments, curves cut, joins and caps as arcs and as lines,
    // paths closed, dots
    u64 strokes = 0, strokeCurves = 0, strokeLines = 0, strokeHinted = 0, strokeSplits = 0, joinArcs = 0, joinLines = 0,
        capsOpen = 0, pathsClosed = 0, dots = 0;

    // fills of the style flags the exe sets
    u64 fillsSharedEdge = 0, fillsWinding = 0;

    std::string describe() const;
};

inline Coverage& coverage() {
    static Coverage c;
    return c;
}

}  // namespace LyN::FIRe::Tessellation
