#include "Sound/Snf/BindPerimeter.h"

#include <cmath>

#include "Sound/Snf/BindGeometry.h"

// The type 4 shape's inside test, progression and side points, transcribed from the exe (0x852460,
// 0x8512A0, 0x850BF0) in its single-precision operation order (CMakeLists.txt, no fused multiply-adds). The
// polygon is the first `count` of the shape's points (+0x10 the count, +0x14 the points); its depths are
// d0 / d1 (the side the cross product of the edge and the position's offset is not positive on) and d2 / d3
// (the other side).
namespace LyN::Sound {

namespace {

using namespace Bindgeo;

constexpr u32 kNone = 0xFFFFFFFFu;

// +0x10: the number of polygon vertices
u32 vertexCount(const SoundField::Bind& s) { return u32(s.vects.size() / 2); }

// 0x851260: the next record of the ring of eight
PerimeterRecord& nextRecord(const SoundField::Bind& s) {
    s.recordCursor = (s.recordCursor + 1) % 8;
    return s.records[s.recordCursor];
}

// 0x8511E0: the record of that x and y, none when no record holds them
const PerimeterRecord* findRecord(const SoundField::Bind& s, f32 x, f32 y) {
    for (const PerimeterRecord& r : s.records) {
        if (r.x == x && r.y == y) return &r;
    }

    return nullptr;
}

// 0xB77200: the node's box holds the point (inclusive, as the comparisons are written)
bool boxHolds(const BindTreeNode& n, f32 x, f32 y, f32 z) {
    const bool outside = (x <= n.min.x && n.min.x != x) || (n.max.x <= x && x != n.max.x) ||
                         (y <= n.min.y && n.min.y != y) || (n.max.y <= y && y != n.max.y) ||
                         (z <= n.min.z && n.min.z != z) || (n.max.z <= z && z != n.max.z);

    return !outside;
}

// How far from an edge or a vertex the shape reaches: the larger of depths 1 and 3
f32 reach(const SoundField::Bind& s) {
    const f32 d1 = at(s.depths, 1), d3 = at(s.depths, 3);
    return 0.0f <= d1 - d3 ? d1 : d3;
}

// The leaf of the tree the position falls to (0x852460's descent): the first child that exists, tested by its
// box with the box's own middle height; if the position isn't inside it, the other child, untested; nothing
// further down ends the descent.
const BindTreeNode* descend(const BindTreeNode* node, f32 x, f32 y) {
    for (;;) {
        const int first = node->child[0] ? 0 : 1;
        const BindTreeNode* c = node->child[first].get();
        if (!c) break;
        const f32 z = (c->min.z + c->max.z) * 0.5f;
        if (!boxHolds(*c, x, y, z)) {
            const BindTreeNode* other = node->child[1 - first].get();
            if (!other) break;
            node = other;
        } else {
            node = c;
        }
    }

    return node;
}

// The edge from vertex v to the next, as 0x852460 and 0x8512A0 take it: from the next vertex back to v (x and
// y), normalized, with the vector from the position to v (x and y). Their cross product's length is the
// position's distance from the edge's line and its z the side it's on.
struct EdgeView {
    V3 a, b;      // the vertex and the next one
    V3 across;    // (a - position) × the unit edge (a - b)
};

EdgeView viewEdge(const SoundField::Bind& s, u32 v, u32 count, f32 x, f32 y) {
    EdgeView e;
    e.a = v3(point(s, v));
    e.b = v3(point(s, (v + 1) % count));
    const V3 edge = normalized(V3{e.a.x - e.b.x, e.a.y - e.b.y, 0.0f});
    e.across = Bindgeo::cross(V3{e.a.x - x, e.a.y - y, 0.0f}, edge);

    return e;
}

// The foot of the transition on an edge: the point along the edge (bestT) and the unit normal
// to it times `reach`, the progression's slot point
V3 footPoint(const V3& a, const V3& e, f32 along, f32 reachDepth, bool plus) {
    const V3 foot = offset(a, e, along);
    const V3 n = normalized(upCross(e));
    const V3 d{n.x * reachDepth, n.y * reachDepth, n.z * reachDepth};

    return plus ? V3{foot.x + d.x, foot.y + d.y, foot.z + d.z} : V3{foot.x - d.x, foot.y - d.y, foot.z - d.z};
}

}  // namespace

bool perimeterInside(const SoundField::Bind& s, Gear::Vec3 local) {
    const u32 count = vertexCount(s);
    if (!(2 < count)) return false;
    const f32 x = local.x, y = local.y;

    // The record of this position, none yet (kind 3, no leaf)
    PerimeterRecord& rec = nextRecord(s);
    rec.x = x;
    rec.y = y;
    rec.kind = 3;
    rec.index = 0;
    rec.node = nullptr;

    // [I] A shape without tag 1's tree: the exe reads a null root (no shipped type 4 shape lacks one)
    if (!s.tree) return false;
    const BindTreeNode* node = descend(s.tree.get(), x, y);
    if (node->vertices.empty()) return false;
    const V3 p{x, y, 0.0f};

    // Within the reach of an edge's line, between its ends
    const f32 r = reach(s);
    const f32 r2 = r * r;
    for (u32 i = 0; i < node->vertices.size(); i++) {
        const EdgeView e = viewEdge(s, node->vertices[i], count, x, y);
        if (lengthSq(e.across) <= r2) {
            const f32 t = alongFraction(p, e.a, e.b);
            if (0.0f <= t && t <= 1.0f) {
                rec.kind = 1;
                rec.index = i;
                rec.node = node;
                return true;
            }
        }
    }

    // Else within the reach of a vertex of the list, either end of its edge
    for (u32 i = 0; i < node->vertices.size(); i++) {
        u32 v = node->vertices[i];
        const Gear::Vec3 a = point(s, v);
        if (length2D(x - a.x, y - a.y) <= r) {
            rec.kind = 2;
            rec.index = i;
            rec.node = node;
            return true;
        }

        v = (v + 1) % count;
        const Gear::Vec3 b = point(s, v);
        if (length2D(x - b.x, y - b.y) <= r) {
            rec.kind = 2;
            rec.index = i;
            rec.node = node;
            return true;
        }
    }

    return false;
}

void perimeterProgression(const SoundField::Bind& s, Gear::Vec3 local, Gear::Vec3 forward, BindFrame& out) {
    // The record of this position, or the inside test (0x6DDF80: the box and vt+4) making one
    const PerimeterRecord* rec = findRecord(s, local.x, local.y);
    if (!rec) {
        if (!bindShapeHolds(s, local)) return;
        rec = findRecord(s, local.x, local.y);
        if (!rec) return;
    }

    // [I] A record without a leaf (the constructor's, or a position the test found nothing at) isn't one the
    // exe's code can use: it reads the leaf's list through a null pointer
    if (rec->kind == 3 || !rec->node) return;
    const BindTreeNode& node = *rec->node;
    const u32 count = vertexCount(s);
    const f32 x = local.x, y = local.y;
    const V3 p{x, y, 0.0f};
    const f32 r = reach(s);
    const bool angled = (s.transitionFlag & 1) != 0;
    const V3 face{forward.x, forward.y, 0.0f};
    f32 t = 0.0f;

    if (rec->kind == 1) {
        // The nearest of the edges from the one found on
        u32 best = kNone;
        f32 bestD2 = 0.0f, bestT = 0.0f, side = 0.0f;
        const f32 r2 = r * r;

        for (size_t i = rec->index; i < node.vertices.size(); i++) {
            const u32 v = node.vertices[i];
            const EdgeView e = viewEdge(s, v, count, x, y);
            const f32 d2 = lengthSq(e.across);

            if (d2 <= r2) {
                const f32 f = alongFraction(p, e.a, e.b);
                if (0.0f <= f && f <= 1.0f && (best == kNone || d2 < bestD2)) {
                    best = v;
                    bestD2 = d2;
                    side = e.across.z;
                    bestT = f;
                }
            }
        }

        if (best == kNone) return;  // [I] unreachable: the edge the record was found at qualifies again
        const u32 next = (best + 1) % count;
        const f32 dist = std::sqrt(bestD2);
        f32 c, far;

        if (side <= 0.0f) {
            c = at(s.depths, 0);
            far = at(s.depths, 1);
        } else {
            c = at(s.depths, 2);
            far = at(s.depths, 3);
        }

        const V3 a = v3(point(s, best)), b = v3(point(s, next));
        const V3 rel{p.x - a.x, p.y - a.y, p.z - a.z};
        const V3 e{b.x - a.x, b.y - a.y, b.z - a.z};
        const bool first = rel.x * e.y - rel.y * e.x <= 0.0f;

        if (first) {
            if (dist <= far) {
                if (c <= dist) {
                    t = ((far + dist) - c * 2.0f) / ((far - c) * 2.0f);
                    out.points[0] = vec(footPoint(a, e, bestT, c, true));
                    out.written[0] = true;
                } else {
                    t = 0.5f;
                }
            } else {
                t = 1.0f;
            }
        } else {
            if (dist <= far) {
                if (c <= dist) {
                    t = (far - dist) / ((far - c) * 2.0f);
                    out.points[1] = vec(footPoint(a, e, bestT, c, false));
                    out.written[1] = true;
                } else {
                    t = 0.5f;
                }
            } else {
                t = 0.0f;
            }
        }

        if (angled) out.angle = signedAngle(face, upCross(e)) * 57.295776f;
    } else {
        // The nearest of the vertices from the one found on
        u32 best = kNone;
        f32 bestD = 0.0f;
        for (size_t i = rec->index; i < node.vertices.size(); i++) {
            u32 v = node.vertices[i];
            Gear::Vec3 a = point(s, v);
            f32 d = length2D(x - a.x, y - a.y);

            if (d <= r && (best == kNone || d < bestD)) {
                best = v;
                bestD = d;
            }

            v = (v + 1) % count;
            a = point(s, v);
            d = length2D(x - a.x, y - a.y);
            if (d <= r && (best == kNone || d < bestD)) {
                best = v;
                bestD = d;
            }
        }

        if (best == kNone) return;  // [I] unreachable, as above
        const u32 next = (best + 1) % count;
        const u32 prev = (best - 1 + count) % count;
        const V3 a = v3(point(s, best));
        const V3 away{p.x - a.x, p.y - a.y, 0.0f};
        const V3 dir = normalized(away);
        const V3 pn = v3(point(s, next)), pp = v3(point(s, prev));
        const V3 along = normalized(V3{pn.x - pp.x, pn.y - pp.y, 0.0f});
        const bool first = dir.x * along.y - dir.y * along.x <= 0.0f;
        f32 c, far;

        if (first) {
            c = at(s.depths, 0);
            far = at(s.depths, 1);
        } else {
            c = at(s.depths, 2);
            far = at(s.depths, 3);
        }

        if (first) {
            if (bestD <= far) {
                if (c <= bestD) {
                    t = ((far + bestD) - c * 2.0f) / ((far - c) * 2.0f);
                    out.points[0] = vec(offset(a, dir, c));
                    out.written[0] = true;
                } else {
                    t = 0.5f;
                }
            } else {
                t = 1.0f;
            }
        } else {
            if (bestD <= far) {
                if (c <= bestD) {
                    t = (far - bestD) / ((far - c) * 2.0f);
                    out.points[1] = vec(offset(a, dir, c));
                    out.written[1] = true;
                } else {
                    t = 0.5f;
                }
            } else {
                t = 0.0f;
            }
        }

        if (angled) {
            const V3 toward = first ? V3{-away.x, -away.y, 0.0f} : V3{away.x, away.y, 0.0f};
            out.angle = signedAngle(face, toward) * 57.295776f + -180.0f;
        }
    }

    out.progression = t;
}

int perimeterSidePoints(const SoundField::Bind& s, Gear::Vec3 (&points)[4]) {
    const V3 v0 = v3(point(s, 0)), v1 = v3(point(s, 1)), last = v3(point(s, size_t(vertexCount(s)) - 1));
    const V3 e0 = normalizedUnchecked(V3{v1.x - v0.x, v1.y - v0.y, v1.z - v0.z});
    const V3 e1 = normalizedUnchecked(V3{v0.x - last.x, v0.y - last.y, v0.z - last.z});
    const V3 n0 = normalizedUnchecked(upCross(e0)), n1 = normalizedUnchecked(upCross(e1));
    const V3 bisector = normalizedUnchecked(V3{n0.x + n1.x, n0.y + n1.y, n0.z + n1.z});
    const f32 k = at(s.depths, 1);
    const V3 d{bisector.x * k, bisector.y * k, bisector.z * k};

    points[0] = {v0.x - d.x, v0.y - d.y, v0.z - d.z};
    points[1] = {v0.x + d.x, v0.y + d.y, v0.z + d.z};
    return 2;
}

}  // namespace LyN::Sound
