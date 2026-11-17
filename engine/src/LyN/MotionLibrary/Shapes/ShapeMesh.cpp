#include "MotionLibrary/Shapes/ShapeMesh.h"

#include <cmath>
#include <algorithm>

// ShapeMesh (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   shape_mesh.cpp                    (no class of its own)
//   mesh_data.cpp                     (no class of its own)

namespace LyN::MotionLibrary {

Aabb ShapeMesh::aabb(const Transform& w) const {
    // 0x8F38B0: the mesh's box (its minimum and size, scaled) turned into the world: half extents
    // (scale·size)·0.5, its centre min·scale + half through the transform, the extents
    // (|X_i|·hx + |Y_i|·hy) + |Z_i|·hz
    const Vec3 size = data->boundsSize(), lo = data->boundsMin();
    const Vec3 h{(scale.x * size.x) * 0.5f, (scale.y * size.y) * 0.5f, (scale.z * size.z) * 0.5f};
    const Vec3 c{lo.x * scale.x + h.x, lo.y * scale.y + h.y, lo.z * scale.z + h.z};
    const Vec3 e{(std::fabs(w.x.x) * h.x + std::fabs(w.y.x) * h.y) + std::fabs(w.z.x) * h.z,
                 (std::fabs(w.x.y) * h.x + std::fabs(w.y.y) * h.y) + std::fabs(w.z.y) * h.z,
                 (std::fabs(w.x.z) * h.x + std::fabs(w.y.z) * h.y) + std::fabs(w.z.z) * h.z};
    const Vec3 cw = w.apply(c);

    return {cw - e, cw + e};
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
    Vec3 lo = points_[0], hi = points_[0];
    for (const Vec3& p : points_) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }

    min_ = lo;
    size_ = hi - lo;
}

void MeshData::dropDegenerates() {
    // 0x887C50: a triangle goes when an edge's squared length is at most 1e−8, or when the squared
    // sine of one of its angles is (|e × e'|² ≤ |e|²·1e−8·|e'|²); the kept ones keep their order and
    // their original index
    constexpr f32 eps = 9.999999e-09f;
    std::vector<std::array<u16, 3>> kept;
    std::vector<u16> original;
    bool dropped = false;

    for (size_t i = 0; i < triangles_.size(); i++) {
        const Vec3 p0 = points_[triangles_[i][0]], p1 = points_[triangles_[i][1]], p2 = points_[triangles_[i][2]];
        const f32 e01x = p1.x - p0.x, e01y = p1.y - p0.y, e01z = p1.z - p0.z;
        const f32 e02x = p2.x - p0.x, e02y = p2.y - p0.y, e02z = p2.z - p0.z;
        const f32 e12x = p2.x - p1.x, e12y = p2.y - p1.y, e12z = p2.z - p1.z;
        const f32 l01 = (e01y * e01y + e01x * e01x) + e01z * e01z;
        const f32 l02 = (e02y * e02y + e02x * e02x) + e02z * e02z;
        const f32 l12 = (e12y * e12y + e12x * e12x) + e12z * e12z;
        const f32 ax = e02z * e01y - e02y * e01z, ay = e02x * e01z - e02z * e01x, az = e02y * e01x - e02x * e01y;
        const f32 bx = e12z * e02y - e12y * e02z, by = e12x * e02z - e12z * e02x, bz = e12y * e02x - e12x * e02y;
        const f32 cx = e12y * e01z - e12z * e01y, cy = e12z * e01x - e12x * e01z, cz = e12x * e01y - e12y * e01x;
        const bool thin = (ay * ay + ax * ax) + az * az <= (l01 * eps) * l02 ||
                          (by * by + bx * bx) + bz * bz <= (l02 * eps) * l12 ||
                          (cy * cy + cx * cx) + cz * cz <= (l12 * eps) * l01;
        const bool shortEdge = l01 <= eps || l02 <= eps || l12 <= eps;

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
    const u32 n3 = u32(triangles_.size()) * 3;
    auto index = [&](u32 e) { return triangles_[e / 3][e % 3]; };
    auto next = [](u32 e) { return e % 3 == 2 ? e - 2 : e + 1; };
    auto prev = [](u32 e) { return e % 3 == 0 ? e + 2 : e - 1; };
    std::vector<i32> twin(n3, -1);

    struct Filed {
        u32 edge;
        u16 from;
        i32 nextFiled;
    };

    std::vector<Filed> filed;
    std::vector<i32> head(points_.size(), -1);
    for (u32 e = 0; e < n3; e++) {
        const u16 from = index(prev(e)), to = index(e);
        bool matched = false;
        for (i32 f = head[from]; f != -1; f = filed[size_t(f)].nextFiled) {
            if (filed[size_t(f)].from != to) continue;
            const u32 j = filed[size_t(f)].edge;
            if (index(next(e)) != index(next(j))) {
                twin[e] = i32(j);
                twin[j] = i32(e);
                matched = true;
                break;
            }
        }

        if (matched) continue;
        filed.push_back({e, from, head[to]});
        head[to] = i32(filed.size() - 1);
    }

    // 0x889A10: a flood over the twins from each triangle not yet in a patch, in order (ids from
    // 2); a neighbour joins when the four points are coplanar (|triple product| ≤ 1e−6) and is then
    // queued. When the seed is the last triangle, the loop ends before its queue is worked through
    // (no effect: its neighbours, all before it, are already in patches)
    patches_.assign(triangles_.size(), 0xFFFF);
    std::vector<u32> queue(triangles_.size());
    u16 id = 1;
    u32 qEnd = 0, qPos = 0, seed = 0;
    auto at = [&](u32 e) { return points_[index(e)]; };

    auto visit = [&](u32 cur) {
        for (u32 k = 0; k < 3; k++) {
            const i32 nb = twin[cur + k];
            if (nb == -1) continue;
            const u32 nbBase = (u32(nb) / 3) * 3;
            const Vec3 a = at(cur + k), b = at(cur + (k + 1) % 3), c = at(cur + (k + 2) % 3);
            const Vec3 o = at((u32(nb) + 1) % 3 + nbBase);
            const f32 ex = b.x - a.x, ey = b.y - a.y, ez = b.z - a.z;
            const f32 fx = o.x + -a.x, fy = o.y + -a.y, fz = o.z + -a.z;
            const f32 v = ((c.y - a.y) * (fx * ez - fz * ex) + (c.x - a.x) * (fz * ey - fy * ez)) +
                          (c.z - a.z) * (fy * ex - fx * ey);
            const bool coplanar = std::fabs(v) <= 1e-06f;
            const bool unassigned = patches_[nbBase / 3] == 0xFFFF;

            if (coplanar) {
                if (patches_[nbBase / 3] == 0xFFFF)
                    patches_[nbBase / 3] = id;
                else if (patches_[cur / 3] == 0xFFFF)
                    patches_[cur / 3] = id;
            }

            if (coplanar && unassigned) queue[qEnd++] = nbBase;
        }
    };

    if (n3 == 0) return;
    do {
        if (qPos < qEnd) {
            const u32 cur = queue[qPos++];
            visit(cur);
            continue;
        }

        qPos = qEnd = 0;
        if (patches_[seed / 3] == 0xFFFF) {
            patches_[seed / 3] = ++id;
            const u32 cur = seed;
            seed += 3;
            visit(cur);

            continue;
        }

        seed += 3;
    } while (seed < n3);
}

void MeshData::query(const Aabb& box, std::vector<u16>& out) const {
    out.clear();
    if (tree_) {
        out.resize(triangles_.size());
        out.resize(tree_->query(box, u32(triangles_.size()), out.data()));
        return;
    }

    for (size_t i = 0; i < triangles_.size(); i++) {
        const Vec3 a = points_[triangles_[i][0]], b = points_[triangles_[i][1]], c = points_[triangles_[i][2]];
        const Vec3 lo{std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::min({a.z, b.z, c.z})};
        const Vec3 hi{std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y}), std::max({a.z, b.z, c.z})};

        if (lo.x <= box.max.x && box.min.x <= hi.x && lo.y <= box.max.y && box.min.y <= hi.y && lo.z <= box.max.z &&
            box.min.z <= hi.z)
            out.push_back(u16(i));
    }
}

}  // namespace LyN::MotionLibrary
