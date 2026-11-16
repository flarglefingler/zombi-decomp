#include "FIRe/Tessellation/coverage.h"

#include "Gear/Core/Types.h"

namespace LyN::FIRe::Tessellation {

std::string Coverage::describe() const {
    std::string s;
    auto line = [&](const char* name, u64 v) { s += Gear::format("  %-18s %llu\n", name, (unsigned long long)v); };
    s += "segments (0xADD5D0)\n";
    line("monotoneSplits", monotoneSplits);
    line("halvings", halvings);
    line("droppedDepth", droppedDepth);
    line("clampedControls", clampedControls);
    line("flatCurves", flatCurves);
    line("swappedEdges", swappedEdges);
    s += "sweep (0xB3F210)\n";
    line("flushes", flushes);
    line("windingFlushes", windingFlushes);
    line("startFlushes", startFlushes);
    line("endFlushes", endFlushes);
    line("orderFlushes", orderFlushes);
    line("resorts", resorts);
    line("bandsExtended", bandsExtended);
    line("bandsContinued", bandsContinued);
    line("regionsNew", regionsNew);

    s += "triangles (0xB3D420, 0xB52FA0, 0xB3E2B0)\n";
    line("fillsSharedEdge", fillsSharedEdge);
    line("fillsWinding", fillsWinding);
    line("maskedFills", maskedFills);
    line("maskCuts", maskCuts);
    line("crossings", crossings);
    line("singleSteps", singleSteps);
    line("turnRounds", turnRounds);
    line("hairlineFans", hairlineFans);
    s += "strokes (0xB521E0)\n";
    line("strokes", strokes);
    line("strokeCurves", strokeCurves);
    line("strokeLines", strokeLines);
    line("strokeHinted", strokeHinted);
    line("strokeSplits", strokeSplits);
    line("joinArcs", joinArcs);
    line("joinLines", joinLines);
    line("capsOpen", capsOpen);
    line("pathsClosed", pathsClosed);
    line("dots", dots);

    return s;
}

}  // namespace LyN::FIRe::Tessellation
