#include "FIRe/Tessellation/coverage.h"
#include "FIRe/Tessellation/Strip.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>

#include "FIRe/Tessellation/fix16.h"

namespace LyN::FIRe::Tessellation {

namespace {

struct Point {
    i32 x = 0, y = 0;
    bool operator==(const Point& o) const { return x == o.x && y == o.y; }
};

i32 mulw(i32 a, i32 b) { return i32(u32(a) * u32(b)); }

// The state of the walk down one band's two edges (the 0x60-byte object of 0xB3D420: 0xB523B0,
// 0xB53400, 0xB52FA0). A side's `pt` is where it stands, `nxt` the next point of its flattened
// curve within the band, `seg` the step to it.
struct Zipper {
    EdgeNode* edge[2] = {nullptr, nullptr};  // +0
    Point pt[2], nxt[2], seg[2];              // +8, +0x18, +0x28 (8 bytes a side)
    int s0 = 0, s1 = 1;                        // +0x48, +0x4C: the left and the right side
    i32 y0 = 0, y1 = 0;                        // +0x50, +0x54
    bool flag[2] = {false, false};             // +0x58: the side has a point to come
    i8 orient = 0;                             // +0x5A: 1 or -1
    std::vector<f32>* out = nullptr;

    // 0xB53400: the band's two edges over [y0, y1)
    bool start(EdgeNode* left, EdgeNode* right, i32 from, i32 to) {
        y1 = to;
        s1 = 1;
        y0 = from;
        s0 = 0;
        edge[0] = left;
        edge[1] = right;
        orient = 1;
        i32 frac[2] = {0, 0};
        if (!edge[s0]->rec->at(y0, y1, pt[s0].x, pt[s0].y, frac[s0])) return false;
        if (!edge[s1]->rec->at(y0, y1, pt[s1].x, pt[s1].y, frac[s1])) return false;
        flag[s0] = edge[s0]->rec->next(y1, nxt[s0].x, nxt[s0].y, seg[s0].x, seg[s0].y);
        flag[s1] = edge[s1]->rec->next(y1, nxt[s1].x, nxt[s1].y, seg[s1].x, seg[s1].y);
        pt[s0].x += frac[s0];
        pt[s0].y = y0;
        pt[s1].x += frac[s1];
        pt[s1].y = y0;
        if (pt[s0].x > pt[s1].x) {
            s0 = 1 - s0;
            s1 = 1 - s1;
        }

        return true;
    }

    // 0xB52F00: whether the side a's next step doesn't cross b's line
    bool cross(int a, int b) const {
        const i32 ox = pt[a].x, oy = pt[a].y;
        const i32 ex = nxt[b].x - ox;
        const i32 ey = (nxt[b].y - oy) >> 12;
        const i32 ex12 = ex >> 12;
        const i32 c1 = mulw((pt[b].y - oy) >> 12, ex12) - mulw((pt[b].x - ox) >> 12, ey);
        const i32 c2 = mulw(seg[a].x >> 12, ey) - mulw(seg[a].y >> 12, ex12);

        return !((c2 < 0 || c1 < 0) && (c2 > 0 || c1 > 0));
    }

    // 0xB52440: where the segments p0-n0 and p1-n1 cross, to a 1/1024 of a unit
    static bool intersect(Point p0, Point n0, Point p1, Point n1, Point& out) {
        const i32 ax = p0.x >> 6, ay = p0.y >> 6;
        const i32 dy1 = (n1.y >> 6) - (p1.y >> 6);
        const i32 dx0 = (n0.x >> 6) - ax;
        const i32 dx1 = (n1.x >> 6) - (p1.x >> 6);
        const i32 dy0 = (n0.y >> 6) - ay;
        const i32 det = fixMul(u32(dy1), u32(dx0)) - fixMul(u32(dx1), u32(dy0));

        if (det == 0) return false;
        const i32 ry = ay - (p1.y >> 6);
        const i32 rx = ax - (p1.x >> 6);
        const i32 t0 = fixMul(u32(dx1), u32(ry)) - fixMul(u32(dy1), u32(rx));
        const i32 t1 = fixMul(u32(dx0), u32(ry)) - fixMul(u32(dy0), u32(rx));
        bool hit;

        if (det < 1)
            hit = t0 < 1 && det <= t0 && t1 < 1 && det <= t1;
        else
            hit = -1 < t0 && t0 <= det && -1 < t1 && t1 <= det;
        if (!hit) return false;
        const u32 t = u32(fixDiv(t0, det));
        out.x = mulw(fixMul(u32(dx0), t) + ax, 0x40);
        out.y = mulw(fixMul(u32(dy0), t) + ay, 0x40);
        coverage().crossings++;

        return true;
    }

    // 0xB52B80: the triangle (a, b, c), unless two of them are the same point
    int tri(Point a, Point b, Point c) {
        if (a == b) return 0;
        if (b == c) return 0;
        if (c == a) return 0;
        const f32 k = 1.0f / 65536.0f;
        for (const Point& p : {a, b, c}) {
            out->push_back(f32(p.x) * k);
            out->push_back(f32(p.y) * k);
        }

        return 3;
    }

    // a side moves to its next point (0xB3FF70)
    void advance(int i) {
        if (!flag[i]) return;
        pt[i] = nxt[i];
        flag[i] = edge[i]->rec->next(y1, nxt[i].x, nxt[i].y, seg[i].x, seg[i].y);
    }

    // 0xB52FA0: the band's triangles, until both sides are out of points
    int run() {
        if (!flag[s0] && !flag[s1]) return 0;
        int n = 0;

        do {
            bool both = true;  // then both sides step (0xB532E2)
            const int a = s0, b = s1;
            if (orient == 1) {
                if (cross(b, a)) {
                    n += tri(nxt[a], pt[a], pt[b]);
                    n += tri(pt[b], nxt[b], nxt[a]);
                } else if (cross(a, b)) {
                    n += tri(pt[b], nxt[b], pt[a]);
                    n += tri(nxt[a], pt[a], nxt[b]);
                    orient = -1;
                    coverage().turnRounds++;
                } else {
                    both = crossed(a, b, n);
                }
            } else {
                if (cross(a, b)) {
                    n += tri(pt[b], nxt[b], pt[a]);
                    n += tri(nxt[a], pt[a], nxt[b]);
                } else if (cross(b, a)) {
                    n += tri(nxt[a], pt[a], pt[b]);
                    n += tri(pt[b], nxt[b], nxt[a]);
                    orient = 1;
                    coverage().turnRounds++;
                } else {
                    both = crossed(a, b, n);
                }
            }

            if (both) {
                if (!flag[s0] && !flag[s1]) return n;
                advance(s0);
                advance(s1);
            }
        } while (true);
    }

    // the two next steps cross each other (the sides swap), or one side steps
    bool crossed(int a, int b, int& n) {
        Point x;
        if (intersect(pt[a], nxt[a], pt[b], nxt[b], x)) {
            n += tri(pt[a], pt[b], x);
            n += tri(nxt[a], nxt[b], x);
            s0 = 1 - s0;
            s1 = 1 - s1;

            return true;
        }

        coverage().singleSteps++;
        if (pt[a].y >= nxt[b].y) {
            n += tri(pt[b], nxt[b], pt[a]);
            advance(b);
        } else {
            n += tri(nxt[a], pt[a], pt[b]);
            advance(a);
        }

        return false;
    }
};

}  // namespace

bool RowMask::has(i32 row) const {
    const i32 index = row - firstRow;
    if (index < 0 || size_t(index >> 5) >= bits.size()) return false;
    return (bits[size_t(index >> 5)] >> (index & 31)) & 1;
}

bool buildRowMask(const std::vector<const RegionList*>& shared, RowMask& mask) {
    i32 lo = 0x7FFFFFFF;
    i32 hi = i32(0x80000000);
    for (const RegionList* list : shared) {
        for (const Region* r = list->head; r; r = r->next) {
            hi = std::max(hi, r->yStart);
            lo = std::min(lo, r->yStart);
            for (const Band* b = r->bands; b; b = b->next) {
                hi = std::max(hi, b->yEnd);
                lo = std::min(lo, b->yEnd);
            }
        }
    }

    if (lo > hi) return false;
    mask.firstRow = lo >> 16;
    const i32 span = ((hi >> 16) - mask.firstRow) + 0x1F;
    mask.bits.assign(size_t(((span + (span >> 31 & 0x1F)) >> 5) + 1), 0);
    auto set = [&](i32 y) {
        const i32 index = i32(i16(u32(y) >> 16)) - mask.firstRow;
        mask.bits[size_t(index >> 5)] |= 1u << (index & 31);
    };

    for (const RegionList* list : shared) {
        for (const Region* r = list->head; r; r = r->next) {
            set(r->yStart);
            for (const Band* b = r->bands; b; b = b->next) set(b->yEnd);
        }
    }

    return true;
}

namespace {

// The corners of a fill's regions: per row (16.16) the sorted x's (0xB535A0, 0xB53660)
using Corners = std::map<i32, std::set<i32>>;

// The x of an edge at the start of a band, as the exe reads it (0xB40120 with its fraction)
i32 xAtStart(EdgeNode* edge, i32 y0, i32 y1) {
    i32 x = 0, y = 0, frac = 0;
    edge->rec->at(y0, y1, x, y, frac);
    return x + frac;
}

// ... and at the band's end: the walker taken on to it (0xB3FF70 until it has no more)
i32 xAtEnd(EdgeNode* edge, i32 y0, i32 y1) {
    i32 x = 0, y = 0, frac = 0;
    edge->rec->at(y0, y1, x, y, frac);
    i32 sx = 0, sy = 0;
    while (edge->rec->next(y1, x, y, sx, sy)) {}

    return x;
}

void fan(const Corners& corners, i32 y, i32 lo, i32 hi, std::vector<f32>& out) {
    const auto row = corners.find(y);
    if (row == corners.end()) return;
    const f32 k = 1.0f / 65536.0f;

    // the first corner at or after lo is lo itself; the one after it starts the fan if it's inside
    auto it = row->second.lower_bound(lo);
    if (it == row->second.end()) return;
    ++it;
    if (it == row->second.end() || *it >= hi) return;
    i32 previous = *it;
    if (std::next(it) != row->second.end() && *std::next(it) <= hi) coverage().hairlineFans++;
    for (++it; it != row->second.end() && *it <= hi; ++it) {
        out.push_back(f32(lo) * k);
        out.push_back(f32(y) * k);
        out.push_back(f32(previous) * k);
        out.push_back(f32(y) * k);
        out.push_back(f32(*it) * k);
        out.push_back(f32(y) * k);
        previous = *it;
    }
}

}  // namespace

void hairlines(const RegionList& regions, std::vector<f32>& out) {
    Corners corners;
    for (Region* r = regions.head; r; r = r->next) {
        const Band* first = r->bands;
        if (!first) continue;
        corners[r->yStart].insert(xAtStart(first->left, r->yStart, first->yEnd));
        corners[r->yStart].insert(xAtStart(first->right, r->yStart, first->yEnd));
        const Band* last = first;
        i32 start = r->yStart;
        while (last->next) {
            start = last->yEnd;
            last = last->next;
        }

        corners[last->yEnd].insert(xAtEnd(last->left, start, last->yEnd));
        corners[last->yEnd].insert(xAtEnd(last->right, start, last->yEnd));
    }

    for (Region* r = regions.head; r; r = r->next) {
        const Band* first = r->bands;
        if (!first) continue;
        i32 lo = xAtStart(first->left, r->yStart, first->yEnd);
        i32 hi = xAtStart(first->right, r->yStart, first->yEnd);
        if (lo > hi) std::swap(lo, hi);
        fan(corners, r->yStart, lo, hi, out);

        const Band* last = first;
        i32 start = r->yStart;
        while (last->next) {
            start = last->yEnd;
            last = last->next;
        }

        lo = xAtEnd(last->left, start, last->yEnd);
        hi = xAtEnd(last->right, start, last->yEnd);
        if (lo > hi) std::swap(lo, hi);
        fan(corners, last->yEnd, lo, hi, out);
    }
}

void triangulate(const RegionList& regions, const RowMask* mask, std::vector<f32>& out) {
    Zipper zip;
    zip.out = &out;
    constexpr i32 kRow = 0x10000;
    for (const Region* r = regions.head; r; r = r->next) {
        i32 y = r->yStart;
        for (const Band* band = r->bands; band; band = band->next) {
            const i32 bandEnd = band->yEnd;
            i32 pieceStart = y;
            i32 rowEnd = y + kRow;

            do {
                y = rowEnd;
                i32 end = bandEnd;
                if (mask) {
                    // to the next row the mask marks, or the band's end
                    for (;;) {
                        end = y;
                        if (!(y < bandEnd && !mask->has(y >> 16))) break;
                        y += kRow;
                    }
                }

                y = end;
                if (mask && y < bandEnd) coverage().maskCuts++;
                zip.start(band->left, band->right, pieceStart, y);
                zip.run();
                pieceStart = y;
                rowEnd = y + kRow;
            } while (y + kRow <= bandEnd);
        }
    }
}

}  // namespace LyN::FIRe::Tessellation
