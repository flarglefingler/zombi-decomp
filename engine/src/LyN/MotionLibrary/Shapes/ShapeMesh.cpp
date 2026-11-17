#include "MotionLibrary/Shapes/ShapeMesh.h"

#include <cmath>
#include <algorithm>

// ShapeMesh (source): the triangle mesh shape and the mesh data it shares.
//   ShapeMesh::aabb   the mesh's box in the world (0x8F38B0)
//   MeshData          built from a .geo's points and triangles: drops the degenerate triangles (0x887C50), finds each
//                     triangle's coplanar patch (0x88A070, 0x889A10), builds the quantised AABB tree (0x889880) and
//                     answers the tree's box query (0x886F40)
// Was: shape_mesh.cpp, mesh_data.cpp.
// Specified in docs/formats/motion_library.md 8.1.

namespace LyN::MotionLibrary {

namespace {

// The squared length (or squared sine times squared lengths) at or under which a triangle is degenerate, 1e-8
// (0x887C50)
constexpr f32 kDegenerateThreshold = 9.999999e-09f;

// The triple product's absolute value at or under which the four points of two neighbouring triangles are coplanar,
// 1e-6 (0x889A10)
constexpr f32 kCoplanarTolerance = 1e-06f;

// A triangle that is in no patch yet (the patches' fill value, 0x889A10); the patch ids start at 2
constexpr u16 kNoPatch = 0xFFFF;

}  // namespace

Aabb ShapeMesh::aabb(const Transform& world) const {
    // 0x8F38B0: the mesh's box (its minimum and size, scaled) turned into the world: half extents
    // (scale·size)·0.5, its centre min·scale + half through the transform, the extents
    // (|X_i|·hx + |Y_i|·hy) + |Z_i|·hz
    const Vec3 size = data->boundsSize();
    const Vec3 minimum = data->boundsMin();
    const Vec3 half{(scale.x * size.x) * 0.5f, (scale.y * size.y) * 0.5f, (scale.z * size.z) * 0.5f};
    const Vec3 centre{minimum.x * scale.x + half.x, minimum.y * scale.y + half.y, minimum.z * scale.z + half.z};
    const Vec3 extents{(std::fabs(world.x.x) * half.x + std::fabs(world.y.x) * half.y) + std::fabs(world.z.x) * half.z,
                       (std::fabs(world.x.y) * half.x + std::fabs(world.y.y) * half.y) + std::fabs(world.z.y) * half.z,
                       (std::fabs(world.x.z) * half.x + std::fabs(world.y.z) * half.y) + std::fabs(world.z.z) * half.z};
    const Vec3 worldCentre = world.apply(centre);

    return {worldCentre - extents, worldCentre + extents};
}

MeshData::MeshData(std::vector<Vec3> points, const std::vector<u16>& indices) : points_(std::move(points)) {
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
        triangles_.push_back({indices[i], indices[i + 1], indices[i + 2]});
    dropDegenerates();
    buildPatches();

    // 0x889880: the tree (its bounds are the data's +0x44 size and +0x50 minimum, which the mesh shape's
    // box 0x8F38B0 reads)
    if (triangles_.size() >= 2) {
        tree_.emplace(points_, triangles_);
        min_ = tree_->origin();
        size_ = tree_->size();
        return;
    }

    // [I] Fewer than two triangles: the exe's build reads past its arrays, so no shipped mesh has so
    // few; the points' box stands in for the tree's bounds
    if (points_.empty()) return;
    Vec3 lowest = points_[0];
    Vec3 highest = points_[0];
    for (const Vec3& point : points_) {
        lowest = {std::min(lowest.x, point.x), std::min(lowest.y, point.y), std::min(lowest.z, point.z)};
        highest = {std::max(highest.x, point.x), std::max(highest.y, point.y), std::max(highest.z, point.z)};
    }

    min_ = lowest;
    size_ = highest - lowest;
}

void MeshData::dropDegenerates() {
    // 0x887C50: a triangle goes when an edge's squared length is at most 1e−8, or when the squared
    // sine of one of its angles is (|e × e'|² ≤ |e|²·1e−8·|e'|²); the kept ones keep their order and
    // their original index
    // (legend: eAB the edge from corner A to corner B; lengthSquaredAB its squared length; crossN the
    // cross product of the two edges that meet at corner N)
    std::vector<std::array<u16, 3>> kept;
    std::vector<u16> original;
    bool dropped = false;

    for (size_t i = 0; i < triangles_.size(); i++) {
        const Vec3 corner0 = points_[triangles_[i][0]];
        const Vec3 corner1 = points_[triangles_[i][1]];
        const Vec3 corner2 = points_[triangles_[i][2]];
        const f32 e01x = corner1.x - corner0.x;
        const f32 e01y = corner1.y - corner0.y;
        const f32 e01z = corner1.z - corner0.z;
        const f32 e02x = corner2.x - corner0.x;
        const f32 e02y = corner2.y - corner0.y;
        const f32 e02z = corner2.z - corner0.z;
        const f32 e12x = corner2.x - corner1.x;
        const f32 e12y = corner2.y - corner1.y;
        const f32 e12z = corner2.z - corner1.z;
        const f32 lengthSquared01 = (e01y * e01y + e01x * e01x) + e01z * e01z;
        const f32 lengthSquared02 = (e02y * e02y + e02x * e02x) + e02z * e02z;
        const f32 lengthSquared12 = (e12y * e12y + e12x * e12x) + e12z * e12z;
        const f32 cross0x = e02z * e01y - e02y * e01z;
        const f32 cross0y = e02x * e01z - e02z * e01x;
        const f32 cross0z = e02y * e01x - e02x * e01y;
        const f32 cross2x = e12z * e02y - e12y * e02z;
        const f32 cross2y = e12x * e02z - e12z * e02x;
        const f32 cross2z = e12y * e02x - e12x * e02y;
        const f32 cross1x = e12y * e01z - e12z * e01y;
        const f32 cross1y = e12z * e01x - e12x * e01z;
        const f32 cross1z = e12x * e01y - e12y * e01x;
        const bool thin = (cross0y * cross0y + cross0x * cross0x) + cross0z * cross0z <=
                              (lengthSquared01 * kDegenerateThreshold) * lengthSquared02 ||
                          (cross2y * cross2y + cross2x * cross2x) + cross2z * cross2z <=
                              (lengthSquared02 * kDegenerateThreshold) * lengthSquared12 ||
                          (cross1y * cross1y + cross1x * cross1x) + cross1z * cross1z <=
                              (lengthSquared12 * kDegenerateThreshold) * lengthSquared01;
        const bool shortEdge = lengthSquared01 <= kDegenerateThreshold || lengthSquared02 <= kDegenerateThreshold ||
                               lengthSquared12 <= kDegenerateThreshold;

        if (thin || shortEdge) {
            dropped = true;
            continue;
        }

        original.push_back(u16(i));
        kept.push_back(triangles_[i]);
    }

    if (!dropped) return;
    triangles_ = std::move(kept);
    original_ = std::move(original);
}

void MeshData::buildPatches() {
    // 0x88A070: each half-edge's twin. Half-edge e of triangle e/3 runs from the point before it to
    // its own point; each one looks for a twin among the half-edges already filed under its start
    // point (the latest first) whose third point differs, else files itself under its own point
    const u32 halfEdgeCount = u32(triangles_.size()) * 3;
    auto pointIndex = [&](u32 edge) { return triangles_[edge / 3][edge % 3]; };
    auto nextEdge = [](u32 edge) { return edge % 3 == 2 ? edge - 2 : edge + 1; };
    auto previousEdge = [](u32 edge) { return edge % 3 == 0 ? edge + 2 : edge - 1; };
    std::vector<i32> twin(halfEdgeCount, -1);

    struct Filed {
        u32 edge;
        u16 from;
        i32 nextFiled;
    };

    std::vector<Filed> filed;
    std::vector<i32> head(points_.size(), -1);
    for (u32 edge = 0; edge < halfEdgeCount; edge++) {
        const u16 from = pointIndex(previousEdge(edge));
        const u16 to = pointIndex(edge);
        bool matched = false;

        for (i32 filedIndex = head[from]; filedIndex != -1; filedIndex = filed[size_t(filedIndex)].nextFiled) {
            if (filed[size_t(filedIndex)].from != to) continue;
            const u32 otherEdge = filed[size_t(filedIndex)].edge;
            if (pointIndex(nextEdge(edge)) != pointIndex(nextEdge(otherEdge))) {
                twin[edge] = i32(otherEdge);
                twin[otherEdge] = i32(edge);
                matched = true;
                break;
            }
        }

        if (matched) continue;
        filed.push_back({edge, from, head[to]});
        head[to] = i32(filed.size() - 1);
    }

    // 0x889A10: a flood over the twins from each triangle not yet in a patch, in order (ids from
    // 2); a neighbour joins when the four points are coplanar (|triple product| ≤ 1e−6) and is then
    // queued. When the seed is the last triangle, the loop ends before its queue is worked through
    // (no effect: its neighbours, all before it, are already in patches)
    patches_.assign(triangles_.size(), u16(kNoPatch));
    std::vector<u32> queue(triangles_.size());
    u16 id = 1;
    u32 queueEnd = 0;
    u32 queuePosition = 0;
    u32 seed = 0;
    auto pointOfEdge = [&](u32 edge) { return points_[pointIndex(edge)]; };

    // Works through the three edges of the triangle whose first half-edge is `current`
    auto visit = [&](u32 current) {
        for (u32 k = 0; k < 3; k++) {
            const i32 neighbourEdge = twin[current + k];
            if (neighbourEdge == -1) continue;
            const u32 neighbourBase = (u32(neighbourEdge) / 3) * 3;
            const Vec3 pointA = pointOfEdge(current + k);
            const Vec3 pointB = pointOfEdge(current + (k + 1) % 3);
            const Vec3 pointC = pointOfEdge(current + (k + 2) % 3);
            const Vec3 opposite = pointOfEdge((u32(neighbourEdge) + 1) % 3 + neighbourBase);
            const f32 ex = pointB.x - pointA.x;
            const f32 ey = pointB.y - pointA.y;
            const f32 ez = pointB.z - pointA.z;
            const f32 fx = opposite.x + -pointA.x;
            const f32 fy = opposite.y + -pointA.y;
            const f32 fz = opposite.z + -pointA.z;
            const f32 tripleProduct =
                ((pointC.y - pointA.y) * (fx * ez - fz * ex) + (pointC.x - pointA.x) * (fz * ey - fy * ez)) +
                (pointC.z - pointA.z) * (fy * ex - fx * ey);
            const bool coplanar = std::fabs(tripleProduct) <= kCoplanarTolerance;
            const bool unassigned = patches_[neighbourBase / 3] == kNoPatch;

            if (coplanar) {
                if (patches_[neighbourBase / 3] == kNoPatch)
                    patches_[neighbourBase / 3] = id;
                else if (patches_[current / 3] == kNoPatch)
                    patches_[current / 3] = id;
            }

            if (coplanar && unassigned) queue[queueEnd++] = neighbourBase;
        }
    };

    if (halfEdgeCount == 0) return;
    do {
        if (queuePosition < queueEnd) {
            const u32 current = queue[queuePosition++];
            visit(current);
            continue;
        }

        queuePosition = queueEnd = 0;
        if (patches_[seed / 3] == kNoPatch) {
            patches_[seed / 3] = ++id;
            const u32 current = seed;
            seed += 3;
            visit(current);

            continue;
        }

        seed += 3;
    } while (seed < halfEdgeCount);
}

void MeshData::query(const Aabb& box, std::vector<u16>& out) const {
    out.clear();
    if (tree_) {
        out.resize(triangles_.size());
        out.resize(tree_->query(box, u32(triangles_.size()), out.data()));
        return;
    }

    for (size_t i = 0; i < triangles_.size(); i++) {
        const Vec3 corner0 = points_[triangles_[i][0]];
        const Vec3 corner1 = points_[triangles_[i][1]];
        const Vec3 corner2 = points_[triangles_[i][2]];
        const Vec3 lowest{std::min({corner0.x, corner1.x, corner2.x}), std::min({corner0.y, corner1.y, corner2.y}),
                          std::min({corner0.z, corner1.z, corner2.z})};
        const Vec3 highest{std::max({corner0.x, corner1.x, corner2.x}), std::max({corner0.y, corner1.y, corner2.y}),
                           std::max({corner0.z, corner1.z, corner2.z})};

        if (lowest.x <= box.max.x && box.min.x <= highest.x && lowest.y <= box.max.y && box.min.y <= highest.y &&
            lowest.z <= box.max.z && box.min.z <= highest.z)
            out.push_back(u16(i));
    }
}

}  // namespace LyN::MotionLibrary
