#include "FIRe/Tessellation/Mesh.h"

#include "FIRe/Tessellation/Strip.h"
#include "FIRe/Tessellation/Sweep.h"
#include "Gear/Types.h"
#include "FIRe/Tessellation/Fix16Math.h"

// Mesh (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   mesh.cpp                           (no class of its own)
//   coverage.cpp                       (no class of its own)
//   Segments.cpp                       (no class of its own)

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
        if (record.flags & 1) continue;  // a stroke: its mesh is the stroker's
        EdgeNode* edges = buildEdges(arenas[i], scale, record);
        if (!edges) continue;
        swept[i] = sweep(arenas[i], edges, kTolerance, lists[i]);
    }

    // the fills that share an edge with another are cut at the rows where the regions of them all
    // begin or end (0xB3D920)
    std::vector<const RegionList*> shared;
    for (size_t i = 0; i < count; i++)
        if (swept[i] && (records[i].flags & 0x20)) shared.push_back(&lists[i]);
    RowMask mask;
    const bool haveMask = !shared.empty() && buildRowMask(shared, mask);

    for (size_t i = 0; i < count; i++) {
        if (!swept[i]) continue;
        const bool cut = (records[i].flags & 0x20) && haveMask;
        if (cut) coverage().maskedFills++;
        if (records[i].flags & 0x20) coverage().fillsSharedEdge++;
        if (records[i].flags & 0x80) coverage().fillsWinding++;
        hairlines(lists[i], out[i]);
        triangulate(lists[i], cut ? &mask : nullptr, out[i]);
    }

    return out;
}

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

namespace {

constexpr int kMaxDepth = 0x10;
constexpr i32 kLongestSegment = 0x100;

// 0xB40670: the curve cut in two at its middle, a halving of the control polygon (>> 1)
void halve(const Segment& s, Segment& first, Segment& second) {
    const i32 ax = (s.x0 + s.cx) >> 1;
    const i32 bx = (s.x1 + s.cx) >> 1;
    const i32 by = (s.y1 + s.cy) >> 1;
    const i32 ay = (s.y0 + s.cy) >> 1;
    const i32 mx = (bx + ax) >> 1;
    const i32 my = (by + ay) >> 1;

    first = {s.x0, s.y0, ax, ay, mx, my, s.straight};
    second = {mx, my, bx, by, s.x1, s.y1, s.straight};
}

// 0xB40700: the curve cut in two at t (16.16) by de Casteljau
void splitAt(const Segment& s, u32 t, Segment& first, Segment& second) {
    const i32 p0[2] = {s.x0, s.y0};
    const i32 c[2] = {s.cx, s.cy};
    const i32 p1[2] = {s.x1, s.y1};
    i32 m01[2], m12[2], m[2];

    fixLerp(c, p0, t, m01);
    fixLerp(p1, c, t, m12);
    fixLerp(m12, m01, t, m);
    first = {s.x0, s.y0, m01[0], m01[1], m[0], m[1], s.straight};
    second = {m[0], m[1], m12[0], m12[1], s.x1, s.y1, s.straight};
}

// 0xB407A0: how far the curve's control point is from its chord's middle (|dx| + |dy| less half
// the smaller); a curve under 2 is taken as a line
bool flatEnough(const Segment& s) {
    if (s.straight) return true;
    i32 dx = ((s.x1 + s.x0) >> 1) - s.cx;
    i32 dy = ((s.y1 + s.y0) >> 1) - s.cy;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    const i32 least = dy <= dx ? dy : dx;

    return (dy - (least >> 1)) + dx < 2;
}

}  // namespace

// 0xADD5D0 (the clip-to-the-stage branch, taken when the accumulator's byte +0x18 is set, isn't:
// 0xB51F00 clears it)
void SegmentSink::add(const Segment& in) {
    Segment s = in;
    i32 direction = 1;
    if (s.y0 > s.y1) {
        std::swap(s.x0, s.x1);
        std::swap(s.y0, s.y1);
        direction = -1;
        coverage().swappedEdges++;
    }

    if (!s.straight) {
        // the control point kept within the edge's rows, or the curve cut where it turns
        bool split = false;
        if (s.cy < s.y0) {
            if (s.y0 - s.cy < 3) {
                s.cy = s.y0;
                coverage().clampedControls++;
            } else
                split = true;
        } else if (s.cy > s.y1) {
            if (s.cy - s.y1 < 3) {
                s.cy = s.y1;
                coverage().clampedControls++;
            } else
                split = true;
        }

        if (split) {
            const u32 t = u32(fixDiv(in.y0 - in.cy, in.y1 - 2 * in.cy + in.y0));
            Segment a, b;
            splitAt(in, t, a, b);
            coverage().monotoneSplits++;
            depth_++;
            if (depth_ > kMaxDepth) {
                coverage().droppedDepth++;
                return;
            }

            add(a);
            add(b);
            depth_--;
            return;
        }

        if (s.y1 - s.y0 > kLongestSegment) {
            Segment a, b;
            halve(in, a, b);
            coverage().halvings++;
            depth_++;
            if (depth_ > kMaxDepth) {
                coverage().droppedDepth++;
                return;
            }

            add(a);
            add(b);
            depth_--;
            return;
        }
    }

    if (s.y0 == s.y1) return;

    arena_.nodes.emplace_back();
    EdgeNode& node = arena_.nodes.back();
    node.x0 = s.x0;
    node.y0 = s.y0;
    node.cx = s.cx;
    node.cy = s.cy;
    node.x1 = s.x1;
    node.y1 = s.y1;
    node.straight = flatEnough(s);
    if (node.straight && !s.straight) coverage().flatCurves++;
    node.level = level_;
    node.direction = i8(direction);
    node.next = head_;
    head_ = &node;
}

// 0xB51E90: the sweep takes the edges oldest first
EdgeNode* SegmentSink::finish() {
    EdgeNode* previous = nullptr;
    for (EdgeNode* n = head_; n; n = n->next) {
        n->order = previous;
        n->rec = nullptr;
        previous = n;
    }

    return previous;
}

namespace {

// a word of the path (a coordinate in twips as a plain integer) at the scale, in 16.16 (0xB51F00)
i32 scaled(i32 word, u32 scale) { return fixMul(u32(word), scale); }

}  // namespace

EdgeNode* buildEdges(Arena& arena, u32 scale, const FillPaths& fill) {
    if (fill.paths.empty()) return nullptr;
    SegmentSink sink(arena, (fill.flags & 0x80) ? 2 : 1);
    for (const Path& path : fill.paths) {
        i32 px = scaled(path.x0, scale);
        i32 py = scaled(path.y0, scale);
        for (const PathNode& n : path.nodes) {
            Segment s;
            s.x0 = px;
            s.y0 = py;
            s.cx = scaled(n.cx, scale);
            s.cy = scaled(n.cy, scale);
            s.x1 = scaled(n.ex, scale);
            s.y1 = scaled(n.ey, scale);
            s.straight = n.cx == n.ex && n.cy == n.ey;
            sink.add(s);
            px = s.x1;
            py = s.y1;
        }
    }

    return sink.finish();
}

}  // namespace LyN::FIRe::Tessellation
