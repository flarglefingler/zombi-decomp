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

// "No vertex found yet" while the progression searches the leaf's list
constexpr u32 kNone = 0xFFFFFFFFu;

// The kinds of a position record (PerimeterRecord::kind, Field.h): within the depth of an edge, of a vertex, neither
// (the constructor's value, 0x850AA0)
constexpr u32 kRecordOnEdge = 1;
constexpr u32 kRecordOnVertex = 2;
constexpr u32 kRecordNone = 3;

// The size of the ring of position records (+0x90..+0x150, eight of 0x18 bytes; 0x851260 steps through it)
constexpr u32 kRecordRingSize = 8;

// Radians to degrees (the exe's float 180 / pi), for the angle the progression writes
constexpr f32 kRadiansToDegrees = 57.295776f;

// Half a turn back, added to the angle of a vertex's progression (0x8512A0)
constexpr f32 kHalfTurnBackDegrees = -180.0f;

// +0x10: the number of polygon vertices
u32 vertexCount(const SoundField::Bind& shape) { return u32(shape.vects.size() / 2); }

// 0x851260: the next record of the ring of eight
PerimeterRecord& nextRecord(const SoundField::Bind& shape) {
    shape.recordCursor = (shape.recordCursor + 1) % kRecordRingSize;

    return shape.records[shape.recordCursor];
}

// 0x8511E0: the record of that x and y, none when no record holds them
const PerimeterRecord* findRecord(const SoundField::Bind& shape, f32 x, f32 y) {
    for (const PerimeterRecord& record : shape.records) {
        if (record.x == x && record.y == y) return &record;
    }

    return nullptr;
}

// 0xB77200: the node's box holds the point (inclusive, as the comparisons are written)
bool boxHolds(const BindTreeNode& node, f32 x, f32 y, f32 z) {
    const bool outside = (x <= node.min.x && node.min.x != x) || (node.max.x <= x && x != node.max.x) ||
                         (y <= node.min.y && node.min.y != y) || (node.max.y <= y && y != node.max.y) ||
                         (z <= node.min.z && node.min.z != z) || (node.max.z <= z && z != node.max.z);

    return !outside;
}

// How far from an edge or a vertex the shape reaches: the larger of depths 1 and 3
f32 reach(const SoundField::Bind& shape) {
    const f32 depth1 = at(shape.depths, 1);
    const f32 depth3 = at(shape.depths, 3);

    return 0.0f <= depth1 - depth3 ? depth1 : depth3;
}

// The leaf of the tree the position falls to (0x852460's descent): the first child that exists, tested by its
// box with the box's own middle height; if the position isn't inside it, the other child, untested; nothing
// further down ends the descent.
const BindTreeNode* descend(const BindTreeNode* node, f32 x, f32 y) {
    for (;;) {
        const int first = node->child[0] ? 0 : 1;
        const BindTreeNode* child = node->child[first].get();
        if (!child) break;

        const f32 middleHeight = (child->min.z + child->max.z) * 0.5f;
        if (!boxHolds(*child, x, y, middleHeight)) {
            const BindTreeNode* other = node->child[1 - first].get();
            if (!other) break;

            node = other;
        } else {
            node = child;
        }
    }

    return node;
}

// The edge from vertex v to the next, as 0x852460 and 0x8512A0 take it: from the next vertex back to v (x and
// y), normalized, with the vector from the position to v (x and y). Their cross product's length is the
// position's distance from the edge's line and its z the side it's on.
struct EdgeView {
    V3 vertex;      // the edge's first vertex
    V3 nextVertex;  // the vertex after it
    V3 across;      // (vertex - position) × the unit edge (vertex - nextVertex)
};

EdgeView viewEdge(const SoundField::Bind& shape, u32 vertexIndex, u32 count, f32 x, f32 y) {
    EdgeView view;
    view.vertex = v3(point(shape, vertexIndex));
    view.nextVertex = v3(point(shape, (vertexIndex + 1) % count));

    const V3 edge = normalized(V3{view.vertex.x - view.nextVertex.x, view.vertex.y - view.nextVertex.y, 0.0f});
    view.across = Bindgeo::cross(V3{view.vertex.x - x, view.vertex.y - y, 0.0f}, edge);

    return view;
}

// The foot of the transition on an edge: the point along the edge (bestAlong) and the unit normal
// to it times `reachDepth`, the progression's slot point
V3 footPoint(const V3& start, const V3& edge, f32 along, f32 reachDepth, bool plus) {
    const V3 foot = offset(start, edge, along);
    const V3 normal = normalized(upCross(edge));
    const V3 pushed{normal.x * reachDepth, normal.y * reachDepth, normal.z * reachDepth};

    return plus ? V3{foot.x + pushed.x, foot.y + pushed.y, foot.z + pushed.z}
                : V3{foot.x - pushed.x, foot.y - pushed.y, foot.z - pushed.z};
}

}  // namespace

bool perimeterInside(const SoundField::Bind& shape, Gear::Vec3 local) {
    const u32 count = vertexCount(shape);
    if (!(2 < count)) return false;

    const f32 x = local.x;
    const f32 y = local.y;

    // The record of this position, none yet (kind 3, no leaf)
    PerimeterRecord& record = nextRecord(shape);
    record.x = x;
    record.y = y;
    record.kind = kRecordNone;
    record.index = 0;
    record.node = nullptr;

    // [I] A shape without tag 1's tree: the exe reads a null root (no shipped type 4 shape lacks one)
    if (!shape.tree) return false;

    const BindTreeNode* node = descend(shape.tree.get(), x, y);
    if (node->vertices.empty()) return false;

    const V3 position{x, y, 0.0f};

    // Within the reach of an edge's line, between its ends
    const f32 radius = reach(shape);
    const f32 radiusSquared = radius * radius;
    for (u32 i = 0; i < node->vertices.size(); i++) {
        const EdgeView view = viewEdge(shape, node->vertices[i], count, x, y);
        if (lengthSq(view.across) <= radiusSquared) {
            const f32 fraction = alongFraction(position, view.vertex, view.nextVertex);
            if (0.0f <= fraction && fraction <= 1.0f) {
                record.kind = kRecordOnEdge;
                record.index = i;
                record.node = node;

                return true;
            }
        }
    }

    // Else within the reach of a vertex of the list, either end of its edge
    for (u32 i = 0; i < node->vertices.size(); i++) {
        u32 vertexIndex = node->vertices[i];
        const Gear::Vec3 first = point(shape, vertexIndex);
        if (length2D(x - first.x, y - first.y) <= radius) {
            record.kind = kRecordOnVertex;
            record.index = i;
            record.node = node;

            return true;
        }

        vertexIndex = (vertexIndex + 1) % count;
        const Gear::Vec3 second = point(shape, vertexIndex);
        if (length2D(x - second.x, y - second.y) <= radius) {
            record.kind = kRecordOnVertex;
            record.index = i;
            record.node = node;

            return true;
        }
    }

    return false;
}

void perimeterProgression(const SoundField::Bind& shape, Gear::Vec3 local, Gear::Vec3 forward, BindFrame& out) {
    // The record of this position, or the inside test (0x6DDF80: the box and vt+4) making one
    const PerimeterRecord* record = findRecord(shape, local.x, local.y);
    if (!record) {
        if (!bindShapeHolds(shape, local)) return;

        record = findRecord(shape, local.x, local.y);
        if (!record) return;
    }

    // [I] A record without a leaf (the constructor's, or a position the test found nothing at) isn't one the
    // exe's code can use: it reads the leaf's list through a null pointer
    if (record->kind == kRecordNone || !record->node) return;

    const BindTreeNode& node = *record->node;
    const u32 count = vertexCount(shape);
    const f32 x = local.x;
    const f32 y = local.y;
    const V3 position{x, y, 0.0f};
    const f32 radius = reach(shape);
    const bool angled = (shape.transitionFlag & 1) != 0;
    const V3 face{forward.x, forward.y, 0.0f};
    f32 progression = 0.0f;

    if (record->kind == kRecordOnEdge) {
        // The nearest of the edges from the one found on
        u32 best = kNone;
        f32 bestDistanceSquared = 0.0f;
        f32 bestAlong = 0.0f;
        f32 side = 0.0f;
        const f32 radiusSquared = radius * radius;

        for (size_t i = record->index; i < node.vertices.size(); i++) {
            const u32 vertexIndex = node.vertices[i];
            const EdgeView view = viewEdge(shape, vertexIndex, count, x, y);
            const f32 distanceSquared = lengthSq(view.across);

            if (distanceSquared <= radiusSquared) {
                const f32 fraction = alongFraction(position, view.vertex, view.nextVertex);
                if (0.0f <= fraction && fraction <= 1.0f && (best == kNone || distanceSquared < bestDistanceSquared)) {
                    best = vertexIndex;
                    bestDistanceSquared = distanceSquared;
                    side = view.across.z;
                    bestAlong = fraction;
                }
            }
        }

        if (best == kNone) return;  // [I] unreachable: the edge the record was found at qualifies again

        const u32 next = (best + 1) % count;
        const f32 distanceToEdge = std::sqrt(bestDistanceSquared);

        // The depths of the side the position is on: where the transition starts (near) and ends (far)
        f32 nearDepth;
        f32 farDepth;
        if (side <= 0.0f) {
            nearDepth = at(shape.depths, 0);
            farDepth = at(shape.depths, 1);
        } else {
            nearDepth = at(shape.depths, 2);
            farDepth = at(shape.depths, 3);
        }

        const V3 start = v3(point(shape, best));
        const V3 end = v3(point(shape, next));
        const V3 relative{position.x - start.x, position.y - start.y, position.z - start.z};
        const V3 edge{end.x - start.x, end.y - start.y, end.z - start.z};
        const bool onFirstSide = relative.x * edge.y - relative.y * edge.x <= 0.0f;

        // The progression: 0.5 within the near depth, then rising to 1 (falling to 0) at the far depth and beyond
        if (onFirstSide) {
            if (distanceToEdge <= farDepth) {
                if (nearDepth <= distanceToEdge) {
                    progression = ((farDepth + distanceToEdge) - nearDepth * 2.0f) / ((farDepth - nearDepth) * 2.0f);
                    out.points[0] = vec(footPoint(start, edge, bestAlong, nearDepth, true));
                    out.written[0] = true;
                } else {
                    progression = 0.5f;
                }
            } else {
                progression = 1.0f;
            }
        } else {
            if (distanceToEdge <= farDepth) {
                if (nearDepth <= distanceToEdge) {
                    progression = (farDepth - distanceToEdge) / ((farDepth - nearDepth) * 2.0f);
                    out.points[1] = vec(footPoint(start, edge, bestAlong, nearDepth, false));
                    out.written[1] = true;
                } else {
                    progression = 0.5f;
                }
            } else {
                progression = 0.0f;
            }
        }

        if (angled) out.angle = signedAngle(face, upCross(edge)) * kRadiansToDegrees;
    } else {
        // The nearest of the vertices from the one found on
        u32 best = kNone;
        f32 bestDistance = 0.0f;
        for (size_t i = record->index; i < node.vertices.size(); i++) {
            u32 vertexIndex = node.vertices[i];
            Gear::Vec3 vertex = point(shape, vertexIndex);
            f32 distanceToVertex = length2D(x - vertex.x, y - vertex.y);

            if (distanceToVertex <= radius && (best == kNone || distanceToVertex < bestDistance)) {
                best = vertexIndex;
                bestDistance = distanceToVertex;
            }

            vertexIndex = (vertexIndex + 1) % count;
            vertex = point(shape, vertexIndex);
            distanceToVertex = length2D(x - vertex.x, y - vertex.y);
            if (distanceToVertex <= radius && (best == kNone || distanceToVertex < bestDistance)) {
                best = vertexIndex;
                bestDistance = distanceToVertex;
            }
        }

        if (best == kNone) return;  // [I] unreachable, as above

        const u32 next = (best + 1) % count;
        const u32 previous = (best - 1 + count) % count;
        const V3 vertex = v3(point(shape, best));
        const V3 away{position.x - vertex.x, position.y - vertex.y, 0.0f};
        const V3 direction = normalized(away);

        // The polygon's direction at the vertex: from the previous vertex to the next
        const V3 nextPoint = v3(point(shape, next));
        const V3 previousPoint = v3(point(shape, previous));
        const V3 along = normalized(V3{nextPoint.x - previousPoint.x, nextPoint.y - previousPoint.y, 0.0f});
        const bool onFirstSide = direction.x * along.y - direction.y * along.x <= 0.0f;

        // The depths of the side the position is on: where the transition starts (near) and ends (far)
        f32 nearDepth;
        f32 farDepth;
        if (onFirstSide) {
            nearDepth = at(shape.depths, 0);
            farDepth = at(shape.depths, 1);
        } else {
            nearDepth = at(shape.depths, 2);
            farDepth = at(shape.depths, 3);
        }

        if (onFirstSide) {
            if (bestDistance <= farDepth) {
                if (nearDepth <= bestDistance) {
                    progression = ((farDepth + bestDistance) - nearDepth * 2.0f) / ((farDepth - nearDepth) * 2.0f);
                    out.points[0] = vec(offset(vertex, direction, nearDepth));
                    out.written[0] = true;
                } else {
                    progression = 0.5f;
                }
            } else {
                progression = 1.0f;
            }
        } else {
            if (bestDistance <= farDepth) {
                if (nearDepth <= bestDistance) {
                    progression = (farDepth - bestDistance) / ((farDepth - nearDepth) * 2.0f);
                    out.points[1] = vec(offset(vertex, direction, nearDepth));
                    out.written[1] = true;
                } else {
                    progression = 0.5f;
                }
            } else {
                progression = 0.0f;
            }
        }

        if (angled) {
            const V3 toward = onFirstSide ? V3{-away.x, -away.y, 0.0f} : V3{away.x, away.y, 0.0f};
            out.angle = signedAngle(face, toward) * kRadiansToDegrees + kHalfTurnBackDegrees;
        }
    }

    out.progression = progression;
}

int perimeterSidePoints(const SoundField::Bind& shape, Gear::Vec3 (&points)[4]) {
    const V3 first = v3(point(shape, 0));
    const V3 second = v3(point(shape, 1));
    const V3 last = v3(point(shape, size_t(vertexCount(shape)) - 1));

    // The unit directions of the first vertex's two edges and their normals
    const V3 nextEdge = normalizedUnchecked(V3{second.x - first.x, second.y - first.y, second.z - first.z});
    const V3 previousEdge = normalizedUnchecked(V3{first.x - last.x, first.y - last.y, first.z - last.z});
    const V3 nextNormal = normalizedUnchecked(upCross(nextEdge));
    const V3 previousNormal = normalizedUnchecked(upCross(previousEdge));

    // The bisector of the two normals, out by depth 1 either way
    const V3 bisector = normalizedUnchecked(
        V3{nextNormal.x + previousNormal.x, nextNormal.y + previousNormal.y, nextNormal.z + previousNormal.z});
    const f32 depth = at(shape.depths, 1);
    const V3 pushed{bisector.x * depth, bisector.y * depth, bisector.z * depth};

    points[0] = {first.x - pushed.x, first.y - pushed.y, first.z - pushed.z};
    points[1] = {first.x + pushed.x, first.y + pushed.y, first.z + pushed.z};

    return 2;
}

}  // namespace LyN::Sound
