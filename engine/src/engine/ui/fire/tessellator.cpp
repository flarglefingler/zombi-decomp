#include "fire/tessellator.h"

#include <algorithm>
#include <cmath>

#include "fire/swf/shape.h"

namespace fire {

namespace {

struct Point {
    f64 x, y;
};

// A quadratic curve as 2^k line segments (0xB3FDF0): k the least with 4^k >= max |P0 - 2C + P2|
// x 0x5A83 / 65536 in quarter pixels at the mesh's scale (the tolerance one quarter pixel), at
// most 14
void flatten(const Edge& e, f64 qpxPerTwip, std::vector<Point>& out) {
    out.push_back({e.x0, e.y0});
    if (e.curve) {
        const f64 dx = std::fabs(f64(e.x0) - 2.0 * e.cx + e.x1), dy = std::fabs(f64(e.y0) - 2.0 * e.cy + e.y1);
        const f64 d = std::max(dx, dy) * qpxPerTwip * (0x5A83 / 65536.0);
        int k = 0;
        while (k < 14 && f64(1 << (2 * k)) < d) k++;
        const int n = 1 << k;
        for (int i = 1; i < n; i++) {
            const f64 t = f64(i) / n, u = 1.0 - t;
            out.push_back({u * u * e.x0 + 2 * u * t * e.cx + t * t * e.x1, u * u * e.y0 + 2 * u * t * e.cy + t * t * e.y1});
        }
    }
    out.push_back({e.x1, e.y1});
}

struct Segment {
    f64 x0, y0, x1, y1;  // y0 < y1
    int winding;         // +1 or -1
    f64 xAt(f64 y) const { return y1 == y0 ? x0 : x0 + (x1 - x0) * (y - y0) / (y1 - y0); }
};

void addSegment(std::vector<Segment>& segs, Point a, Point b, int winding) {
    if (a.y == b.y) return;  // a horizontal edge crosses no scanline
    if (a.y > b.y) {
        std::swap(a, b);
        winding = -winding;
    }
    segs.push_back({a.x, a.y, b.x, b.y, winding});
}

void emitTriangle(std::vector<f32>& xy, Point a, Point b, Point c) {
    const f64 area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    if (std::fabs(area) < 1e-9) return;
    for (const Point& p : {a, b, c}) {
        xy.push_back(f32(p.x));
        xy.push_back(f32(p.y));
    }
}

// The region the segments enclose, as trapezoids between consecutive edges in each slab between
// two of the y's where something starts, ends or crosses
void fillRegion(const std::vector<Segment>& segs, bool nonZero, std::vector<f32>& xy) {
    std::vector<f64> ys;
    for (const Segment& s : segs) {
        ys.push_back(s.y0);
        ys.push_back(s.y1);
    }
    for (size_t i = 0; i < segs.size(); i++) {
        for (size_t j = i + 1; j < segs.size(); j++) {
            const Segment &a = segs[i], &b = segs[j];
            const f64 lo = std::max(a.y0, b.y0), hi = std::min(a.y1, b.y1);
            if (hi <= lo) continue;
            const f64 d0 = a.xAt(lo) - b.xAt(lo), d1 = a.xAt(hi) - b.xAt(hi);
            if ((d0 < 0 && d1 > 0) || (d0 > 0 && d1 < 0)) ys.push_back(lo + (hi - lo) * d0 / (d0 - d1));
        }
    }
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    struct Active {
        f64 xa, xb, mid;
        int winding;
    };
    std::vector<Active> active;
    for (size_t k = 0; k + 1 < ys.size(); k++) {
        const f64 ya = ys[k], yb = ys[k + 1];
        if (yb - ya < 1e-9) continue;
        active.clear();
        for (const Segment& s : segs) {
            if (s.y0 <= ya && s.y1 >= yb) {
                const f64 xa = s.xAt(ya), xb = s.xAt(yb);
                active.push_back({xa, xb, (xa + xb) * 0.5, s.winding});
            }
        }
        std::sort(active.begin(), active.end(), [](const Active& a, const Active& b) { return a.mid < b.mid; });
        int w = 0;
        for (size_t i = 0; i + 1 < active.size(); i++) {
            w += active[i].winding;
            const bool inside = nonZero ? w != 0 : (w & 1) != 0;
            if (!inside) continue;
            const Active &l = active[i], &r = active[i + 1];
            const Point a{l.xa, ya}, b{r.xa, ya}, c{r.xb, yb}, d{l.xb, yb};
            emitTriangle(xy, a, b, c);
            emitTriangle(xy, a, c, d);
        }
    }
}

void strokeSegments(const std::vector<Point>& pts, f64 width, std::vector<f32>& xy) {
    // [I] Flash draws a stroke under a pixel wide one pixel wide; joins and caps aren't drawn
    const f64 h = std::max(width, 20.0) * 0.5;
    for (size_t i = 0; i + 1 < pts.size(); i++) {
        const Point a = pts[i], b = pts[i + 1];
        const f64 dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
        if (len == 0) continue;
        const f64 nx = -dy / len * h, ny = dx / len * h;
        const Point p0{a.x + nx, a.y + ny}, p1{b.x + nx, b.y + ny}, p2{b.x - nx, b.y - ny}, p3{a.x - nx, a.y - ny};
        emitTriangle(xy, p0, p1, p2);
        emitTriangle(xy, p0, p2, p3);
    }
}

}  // namespace

ShapeMesh tessellate(const Shape& shape, f32 quarterPixelsPerTwip) {
    ShapeMesh mesh;
    std::vector<Point> pts;
    const bool nonZero = shape.nonZeroWinding();
    for (size_t layer = 0; layer < shape.layers.size(); layer++) {
        const u32 fillEnd = layer + 1 < shape.layers.size() ? shape.layers[layer + 1].first : u32(shape.fills.size());
        const u32 lineEnd = layer + 1 < shape.layers.size() ? shape.layers[layer + 1].second : u32(shape.lines.size());
        for (u32 f = shape.layers[layer].first; f < fillEnd; f++) {
            // the fill's boundary: the edges with it on one side only, forward with it as fill
            // style 1, backward as fill style 0
            std::vector<Segment> segs;
            for (const Edge& e : shape.edges) {
                const int w = (e.fill1 == f + 1 ? 1 : 0) - (e.fill0 == f + 1 ? 1 : 0);
                if (!w) continue;
                pts.clear();
                flatten(e, quarterPixelsPerTwip, pts);
                for (size_t i = 0; i + 1 < pts.size(); i++) addSegment(segs, pts[i], pts[i + 1], w);
            }
            ShapeMesh::Batch b;
            b.style = f;
            fillRegion(segs, nonZero, b.xy);
            if (!b.xy.empty()) mesh.batches.push_back(std::move(b));
        }
        for (u32 l = shape.layers[layer].second; l < lineEnd; l++) {
            ShapeMesh::Batch b;
            b.line = true;
            b.style = l;
            for (const Edge& e : shape.edges) {
                if (e.line != l + 1) continue;
                pts.clear();
                flatten(e, quarterPixelsPerTwip, pts);
                strokeSegments(pts, shape.lines[l].width, b.xy);
            }
            if (!b.xy.empty()) mesh.batches.push_back(std::move(b));
        }
    }
    return mesh;
}

}  // namespace fire
