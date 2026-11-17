#include "FIRe/Tessellation/Mesh.h"

#include "FIRe/Tessellation/Fix16Math.h"
#include "FIRe/Tessellation/Strip.h"
#include "FIRe/Tessellation/Sweep.h"
#include "Gear/Types.h"

// The tessellator's top level (docs/formats/fire.md 8.7): tessellateFills builds every fill's edges,
// sweeps them into regions and triangulates them (0xB3CDB0); SegmentSink::add cuts a curve into the
// y-monotone, short, flat-enough edges the sweep takes (0xADD5D0) and buildEdges feeds it a fill's
// paths at the mesh's scale (0xB51F00); Coverage::describe prints the branch counters.
// Was: mesh.cpp, coverage.cpp, Segments.cpp.

namespace LyN::FIRe::Tessellation {

std::vector<std::vector<f32>> tessellateFills(const std::vector<FillPaths>& records, u32 scale) {
    const size_t count = records.size();
    std::vector<std::vector<f32>> out(count);
    std::vector<Arena> arenas(count);
    std::vector<RegionList> lists(count);
    std::vector<bool> swept(count, false);

    for (size_t i = 0; i < count; i++) {
        const FillPaths& record = records[i];
        if (record.paths.empty()) continue;
        if (record.flags & FillPaths::kFlagStroke) continue;  // a stroke: its mesh is the stroker's
        EdgeNode* edges = buildEdges(arenas[i], scale, record);
        if (!edges) continue;
        swept[i] = sweep(arenas[i], edges, kTolerance, lists[i]);
    }

    // the fills that share an edge with another are cut at the rows where the regions of them all
    // begin or end (0xB3D920)
    std::vector<const RegionList*> shared;
    for (size_t i = 0; i < count; i++)
        if (swept[i] && (records[i].flags & FillPaths::kFlagSharedEdge)) shared.push_back(&lists[i]);
    RowMask mask;
    const bool haveMask = !shared.empty() && buildRowMask(shared, mask);

    for (size_t i = 0; i < count; i++) {
        if (!swept[i]) continue;
        const bool cut = (records[i].flags & FillPaths::kFlagSharedEdge) && haveMask;
        if (cut) coverage().maskedFills++;
        if (records[i].flags & FillPaths::kFlagSharedEdge) coverage().fillsSharedEdge++;
        if (records[i].flags & FillPaths::kFlagWinding) coverage().fillsWinding++;
        hairlines(lists[i], out[i]);
        triangulate(lists[i], cut ? &mask : nullptr, out[i]);
    }

    return out;
}

std::string Coverage::describe() const {
    std::string text;
    auto line = [&](const char* name, u64 value) {
        text += Gear::format("  %-18s %llu\n", name, (unsigned long long)value);
    };

    text += "segments (0xADD5D0)\n";
    line("monotoneSplits", monotoneSplits);
    line("halvings", halvings);
    line("droppedDepth", droppedDepth);
    line("clampedControls", clampedControls);
    line("flatCurves", flatCurves);
    line("swappedEdges", swappedEdges);
    text += "sweep (0xB3F210)\n";
    line("flushes", flushes);
    line("windingFlushes", windingFlushes);
    line("startFlushes", startFlushes);
    line("endFlushes", endFlushes);
    line("orderFlushes", orderFlushes);
    line("resorts", resorts);
    line("bandsExtended", bandsExtended);
    line("bandsContinued", bandsContinued);
    line("regionsNew", regionsNew);

    text += "triangles (0xB3D420, 0xB52FA0, 0xB3E2B0)\n";
    line("fillsSharedEdge", fillsSharedEdge);
    line("fillsWinding", fillsWinding);
    line("maskedFills", maskedFills);
    line("maskCuts", maskCuts);
    line("crossings", crossings);
    line("singleSteps", singleSteps);
    line("turnRounds", turnRounds);
    line("hairlineFans", hairlineFans);
    text += "strokes (0xB521E0)\n";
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

    return text;
}

namespace {

// SegmentSink::add (0xADD5D0): a split curve is added again as its two halves, at most this deep
constexpr int kMaxSplitDepth = 0x10;

// a curve taller than this many rows is halved (a halving of the control polygon, 0xB40670)
constexpr i32 kMaxCurveRows = 0x100;

// a control point this near (in rows, less than) outside the edge's rows is clamped to them, a farther
// one makes the curve be cut where it turns
constexpr i32 kControlClampRows = 3;

// 0xB407A0: a curve whose control point is nearer than this to its chord's middle is a line
constexpr i32 kFlatCurveLimit = 2;

// 0xB40670: the curve cut in two at its middle, a halving of the control polygon (>> 1)
void halve(const Segment& segment, Segment& first, Segment& second) {
    const i32 startMidX = (segment.x0 + segment.cx) >> 1;
    const i32 endMidX = (segment.x1 + segment.cx) >> 1;
    const i32 endMidY = (segment.y1 + segment.cy) >> 1;
    const i32 startMidY = (segment.y0 + segment.cy) >> 1;
    const i32 curveMidX = (endMidX + startMidX) >> 1;
    const i32 curveMidY = (endMidY + startMidY) >> 1;

    first = {segment.x0, segment.y0, startMidX, startMidY, curveMidX, curveMidY, segment.straight};
    second = {curveMidX, curveMidY, endMidX, endMidY, segment.x1, segment.y1, segment.straight};
}

// 0xB40700: the curve cut in two at t (16.16) by de Casteljau
void splitAt(const Segment& segment, u32 t, Segment& first, Segment& second) {
    const i32 start[2] = {segment.x0, segment.y0};
    const i32 control[2] = {segment.cx, segment.cy};
    const i32 end[2] = {segment.x1, segment.y1};
    i32 startToControl[2], controlToEnd[2], middle[2];

    fixLerp(control, start, t, startToControl);
    fixLerp(end, control, t, controlToEnd);
    fixLerp(controlToEnd, startToControl, t, middle);
    first = {segment.x0, segment.y0, startToControl[0], startToControl[1], middle[0], middle[1], segment.straight};
    second = {middle[0], middle[1], controlToEnd[0], controlToEnd[1], segment.x1, segment.y1, segment.straight};
}

// 0xB407A0: how far the curve's control point is from its chord's middle (|dx| + |dy| less half
// the smaller); a curve under 2 is taken as a line
bool flatEnough(const Segment& segment) {
    if (segment.straight) return true;
    i32 dx = ((segment.x1 + segment.x0) >> 1) - segment.cx;
    i32 dy = ((segment.y1 + segment.y0) >> 1) - segment.cy;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    const i32 least = dy <= dx ? dy : dx;

    return (dy - (least >> 1)) + dx < kFlatCurveLimit;
}

}  // namespace

// 0xADD5D0 (the clip-to-the-stage branch, taken when the accumulator's byte +0x18 is set, isn't:
// 0xB51F00 clears it)
void SegmentSink::add(const Segment& segment) {
    Segment edge = segment;
    i32 direction = 1;
    if (edge.y0 > edge.y1) {
        std::swap(edge.x0, edge.x1);
        std::swap(edge.y0, edge.y1);
        direction = -1;
        coverage().swappedEdges++;
    }

    if (!edge.straight) {
        // the control point kept within the edge's rows, or the curve cut where it turns
        bool split = false;
        if (edge.cy < edge.y0) {
            if (edge.y0 - edge.cy < kControlClampRows) {
                edge.cy = edge.y0;
                coverage().clampedControls++;
            } else
                split = true;
        } else if (edge.cy > edge.y1) {
            if (edge.cy - edge.y1 < kControlClampRows) {
                edge.cy = edge.y1;
                coverage().clampedControls++;
            } else
                split = true;
        }

        if (split) {
            const u32 t = u32(fixDiv(segment.y0 - segment.cy, segment.y1 - 2 * segment.cy + segment.y0));
            Segment firstHalf, secondHalf;
            splitAt(segment, t, firstHalf, secondHalf);
            coverage().monotoneSplits++;
            depth_++;
            if (depth_ > kMaxSplitDepth) {
                coverage().droppedDepth++;
                return;
            }

            add(firstHalf);
            add(secondHalf);
            depth_--;
            return;
        }

        if (edge.y1 - edge.y0 > kMaxCurveRows) {
            Segment firstHalf, secondHalf;
            halve(segment, firstHalf, secondHalf);
            coverage().halvings++;
            depth_++;
            if (depth_ > kMaxSplitDepth) {
                coverage().droppedDepth++;
                return;
            }

            add(firstHalf);
            add(secondHalf);
            depth_--;
            return;
        }
    }

    if (edge.y0 == edge.y1) return;

    arena_.nodes.emplace_back();
    EdgeNode& node = arena_.nodes.back();
    node.x0 = edge.x0;
    node.y0 = edge.y0;
    node.cx = edge.cx;
    node.cy = edge.cy;
    node.x1 = edge.x1;
    node.y1 = edge.y1;
    node.straight = flatEnough(edge);
    if (node.straight && !edge.straight) coverage().flatCurves++;
    node.level = level_;
    node.direction = i8(direction);
    node.next = head_;
    head_ = &node;
}

// 0xB51E90: the sweep takes the edges oldest first
EdgeNode* SegmentSink::finish() {
    EdgeNode* previous = nullptr;
    for (EdgeNode* node = head_; node; node = node->next) {
        node->order = previous;
        node->rec = nullptr;
        previous = node;
    }

    return previous;
}

namespace {

// a word of the path (a coordinate in twips as a plain integer) at the scale, in 16.16 (0xB51F00)
i32 scaled(i32 word, u32 scale) { return fixMul(u32(word), scale); }

}  // namespace

// 0xB51F00
EdgeNode* buildEdges(Arena& arena, u32 scale, const FillPaths& fill) {
    if (fill.paths.empty()) return nullptr;
    SegmentSink sink(arena, (fill.flags & FillPaths::kFlagWinding) ? EdgeNode::kLevelWinding : EdgeNode::kLevelEvenOdd);
    for (const Path& path : fill.paths) {
        i32 currentX = scaled(path.x0, scale);
        i32 currentY = scaled(path.y0, scale);
        for (const PathNode& pathNode : path.nodes) {
            Segment segment;
            segment.x0 = currentX;
            segment.y0 = currentY;
            segment.cx = scaled(pathNode.cx, scale);
            segment.cy = scaled(pathNode.cy, scale);
            segment.x1 = scaled(pathNode.ex, scale);
            segment.y1 = scaled(pathNode.ey, scale);
            segment.straight = pathNode.cx == pathNode.ex && pathNode.cy == pathNode.ey;
            sink.add(segment);
            currentX = segment.x1;
            currentY = segment.y1;
        }
    }

    return sink.finish();
}

}  // namespace LyN::FIRe::Tessellation
