#include "MotionLibrary/Shapes/Convex/Quickhull.h"

#include <cmath>
#include <utility>

#include "MotionLibrary/Shapes/Convex/ConvexPolytope.h"

namespace LyN::MotionLibrary {

namespace {

constexpr u16 kNone = 0xFFFF;

// A face (0x28 bytes): +0 its vertices, +6 its neighbours (n[k] across the edge v[k] → v[k+1]),
// +0xC its flags (1: seen from the point being added), +0xE its outside set (the points above
// it), +0x10 the farthest of them and +0x14 its distance, +0x18 its plane (unit normal, offset)
struct Face {
    u16 v[3] = {0, 0, 0};
    u16 n[3] = {kNone, kNone, kNone};
    u16 flags = 0;

    // The state's pool of 4-byte nodes (+0x4C, free list +0x58) holds these lists as linked lists;
    // nothing reads their order, only who is in them
    std::vector<u16> outside;
    u16 far = kNone;
    f32 farDistance = 0.0f;
    Vec3 normal;
    f32 offset = 0.0f;
};

// The u16 at `index` of a face's run {v0, v1, v2, n0, n1, n2, flags}
template <typename F>
auto& faceSlot(F& f, u32 index) {
    switch (index) {
        case 0:
            return f.v[0];
        case 1:
            return f.v[1];
        case 2:
            return f.v[2];
        case 3:
            return f.n[0];
        case 4:
            return f.n[1];
        case 5:
            return f.n[2];
        default:
            return f.flags;
    }
}

// The edge of `f` that starts at vertex u, as 0x8F4B00, 0x8F5C70 and 0x8F5890 compute it:
// (no vertex is u ? −1 : 0) | (v2 is u ? 2 : 0) | (v1 is u ? 1 : 0). Its neighbour is the slot 3
// further (faceSlot): n[k]; with no vertex u the u32 wraps round to v2, with two to the flags
// (neither happens on a closed hull)
u32 edgeFrom(const Face& f, u16 u) {
    const u32 e0 = f.v[0] == u ? 0xFFFFFFFFu : 0u, e1 = f.v[1] == u ? 0xFFFFFFFFu : 0u,
              e2 = f.v[2] == u ? 0xFFFFFFFFu : 0u;
    return (~e2 & ~e1 & ~e0) | (e2 & 2u) | (e1 & 1u);
}

template <typename F>
auto& neighbourSlot(F& f, u32 edge) {
    return faceSlot(f, edge + 3u);
}

// The quickhull state (0x60 bytes, 0x8F3E40; freed by 0x8F3F00)
class QuickHull {
public:
    explicit QuickHull(f32 tolerance) : tolerance_(tolerance) {}
    i32 run(const Vec3* points, u32 count, std::vector<Vec3>& vertices, std::vector<HullTriangle>& triangles);

private:
    void normalise(const Vec3* points, u32 count, Vec3 offset, Vec3 scale);
    i32 simplex(i32& a, i32& b, i32& c, i32& d) const;
    u16 addFace(u16 a, u16 b, u16 c, u16 n0, u16 n1, u16 n2);
    void assign(u32 face, u16 point);
    void initialFaces(u16 a, u16 b, u16 c, u16 d);
    u16 farthest() const;
    void markVisible(Vec3 p, u16 flag);
    void extendVisible(Vec3 p, u16 flag);
    void removeFlagged(u16 flag);
    void removeFace(u32 index);
    void unlink(Face& f, u32 k);
    void addHorizonFaces(u16 eye);
    void walk(u32 face, u32& g, u32& k) const;
    void output(std::vector<Vec3>& vertices, std::vector<HullTriangle>& triangles) const;

    const Vec3* original_ = nullptr;  // +0: the points as given
    std::vector<Vec3> points_;        // +4: in their unit box
    std::vector<u16> visible_;        // +0x10: the faces seen from the point being added
    std::vector<u16> pending_;        // +0x1C: the points still above some face
    std::vector<u16> outsideCount_;   // +0x28: per point, the outside sets it is in
    std::vector<u16> faceRefs_;       // +0x34: per point, the faces using it
    std::vector<Face> faces_;         // +0x40
    f32 tolerance_;                   // +0x5C
};

i32 QuickHull::run(const Vec3* points, u32 count, std::vector<Vec3>& vertices, std::vector<HullTriangle>& triangles) {
    // 0x8F41B0
    if (count < 4) return -0x5B;

    // 0x8F42F0: the points' box; a side no longer than 1e−4 fails
    Vec3 min, max;
    pointBox(points, count, min, max);
    const Vec3 size{max.x - min.x, max.y - min.y, max.z - min.z};
    if (1e-4f >= size.x || 1e-4f >= size.y || 1e-4f >= size.z) return -0x5D;
    normalise(points, count, {-min.x, -min.y, -min.z}, {1.0f / size.x, 1.0f / size.y, 1.0f / size.z});
    i32 a = 0, b = 0, c = 0, d = 0;
    if (const i32 r = simplex(a, b, c, d)) return r;
    initialFaces(u16(a), u16(b), u16(c), u16(d));

    // While a face has a point farther than the tolerance above it: the faces that point sees, the
    // nearly coplanar ones next to them, their removal and the cone from the point to the horizon
    for (;;) {
        const u16 eye = farthest();
        if (eye == kNone) break;
        const Vec3 p = points_[eye];
        markVisible(p, 1);
        extendVisible(p, 1);
        removeFlagged(1);
        addHorizonFaces(eye);
    }

    output(vertices, triangles);
    return 0;
}

void QuickHull::normalise(const Vec3* points, u32 count, Vec3 offset, Vec3 scale) {
    // 0x8F5950: (p − min) / size, the counts cleared
    original_ = points;
    points_.resize(count);
    for (u32 i = 0; i < count; i++)
        points_[i] = {(points[i].x + offset.x) * scale.x, (points[i].y + offset.y) * scale.y,
                      (points[i].z + offset.z) * scale.z};
    faceRefs_.assign(count, 0);
    outsideCount_.assign(count, 0);
    faces_.clear();
    pending_.clear();
}

i32 QuickHull::simplex(i32& a, i32& b, i32& c, i32& d) const {
    // 0x8F5410: the lowest x (the first of equals), the point farthest from it, the one farthest
    // from their line, the one farthest from their plane (signed, by magnitude)
    const Vec3* p = points_.data();
    const i32 n = i32(points_.size());
    a = 0;
    f32 lowest = p[0].x;
    for (i32 i = 1; i < n; i++)
        if (lowest > p[i].x) {
            lowest = p[i].x;
            a = i;
        }
    b = -1;
    f32 best = -1.0f;
    for (i32 i = 0; i < n; i++) {
        if (i == a) continue;
        const Vec3 e{p[a].x - p[i].x, p[a].y - p[i].y, p[a].z - p[i].z};
        const f32 d2 = (e.x * e.x + e.y * e.y) + e.z * e.z;
        if (d2 > best) {
            best = d2;
            b = i;
        }
    }

    const f32 inv = 1.0f / std::sqrt(best);
    const Vec3 pa = p[a];
    const Vec3 dir{(p[b].x - pa.x) * inv, (p[b].y - pa.y) * inv, (p[b].z - pa.z) * inv};

    c = -1;
    f32 farthest = -1.0f;
    for (i32 i = 0; i < n; i++) {
        if (i == a || i == b) continue;
        const Vec3 q = p[i];
        const f32 t = ((q.x - pa.x) * dir.x + (q.y - pa.y) * dir.y) + (q.z - pa.z) * dir.z;
        const Vec3 r{q.x - (dir.x * t + pa.x), q.y - (dir.y * t + pa.y), q.z - (dir.z * t + pa.z)};
        const f32 d2 = (r.y * r.y + r.x * r.x) + r.z * r.z;

        if (d2 > farthest) {
            farthest = d2;
            c = i;
        }
    }

    if (1e-4f >= std::fabs(std::sqrt(farthest))) return -0x5E;
    const Vec3 e1{p[b].x - pa.x, p[b].y - pa.y, p[b].z - pa.z};
    const Vec3 e2{p[c].x - pa.x, p[c].y - pa.y, p[c].z - pa.z};
    const Vec3 nrm{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
    const f32 d0 = (nrm.y * pa.y + nrm.x * pa.x) + nrm.z * pa.z;

    d = -1;
    f32 height = 0.0f;
    for (i32 i = 0; i < n; i++) {
        if (i == a || i == b || i == c) continue;
        const f32 s = ((p[i].y * nrm.y + p[i].x * nrm.x) + p[i].z * nrm.z) - d0;
        if (std::fabs(s) > std::fabs(height)) {
            height = s;
            d = i;
        }
    }

    if (d < 0 || 1e-4f >= std::fabs(height)) return -0x5D;

    // The fourth point below the first three's plane, as the faces' winding wants
    if (height > 0.0f) std::swap(a, b);
    return 0;
}

u16 QuickHull::addFace(u16 a, u16 b, u16 c, u16 n0, u16 n1, u16 n2) {
    // 0x8F45E0: its plane through its centroid, its vertices' face counts up
    const u32 index = u32(faces_.size());
    Face f;
    f.v[0] = a, f.v[1] = b, f.v[2] = c;
    f.n[0] = n0, f.n[1] = n1, f.n[2] = n2;
    const Vec3 pa = points_[a], pb = points_[b], pc = points_[c];
    const Vec3 e1{pb.x - pa.x, pb.y - pa.y, pb.z - pa.z};
    const Vec3 e2{pc.x - pa.x, pc.y - pa.y, pc.z - pa.z};
    const f32 nx = e1.y * e2.z - e1.z * e2.y;
    const f32 ny = e1.z * e2.x - e2.z * e1.x;
    const f32 nz = e1.x * e2.y - e1.y * e2.x;
    const f32 inv = 1.0f / std::sqrt((ny * ny + nx * nx) + nz * nz);

    f.normal = {nx * inv, ny * inv, nz * inv};
    const f32 third = 0.33333334f;
    const Vec3 centre{((pa.x + pb.x) + pc.x) * third, ((pa.y + pb.y) + pc.y) * third, ((pa.z + pb.z) + pc.z) * third};
    f.offset = (f.normal.y * centre.y + f.normal.x * centre.x) + f.normal.z * centre.z;
    faces_.push_back(std::move(f));
    faceRefs_[a]++;
    faceRefs_[b]++;
    faceRefs_[c]++;

    return u16(index);
}

void QuickHull::assign(u32 face, u16 point) {
    // 0x8F40D0: into the face's outside set when above its plane (a NaN distance counts as
    // above), its farthest kept
    Face& f = faces_[face];
    const Vec3 q = points_[point];
    const f32 d = ((q.y * f.normal.y + q.x * f.normal.x) + q.z * f.normal.z) - f.offset;

    if (d <= 0.0f) return;
    f.outside.push_back(point);
    if (d > f.farDistance) {
        f.far = point;
        f.farDistance = d;
    }

    outsideCount_[point]++;
}

void QuickHull::initialFaces(u16 a, u16 b, u16 c, u16 d) {
    // 0x8F4830: the tetrahedron, then every other point into the outside sets it is above, and
    // into the pending list when it is above any
    addFace(a, b, c, 1, 2, 3);
    addFace(a, d, b, 3, 2, 0);
    addFace(b, d, c, 1, 3, 0);
    addFace(c, d, a, 2, 1, 0);
    const u32 count = u32(points_.size());
    const u32 faces = u32(faces_.size());
    for (u32 i = 0; i < count; i++) {
        const u16 p = u16(i);
        if (p == a || p == b || p == c || p == d) continue;
        for (u32 f = 0; f < faces; f++) assign(f, p);
        if (outsideCount_[p] != 0) pending_.push_back(p);
    }
}

u16 QuickHull::farthest() const {
    // 0x8F53A0: the farthest point above any face beyond the tolerance (the first face's of equals)
    f32 best = tolerance_;
    u16 eye = kNone;
    for (const Face& f : faces_)
        if (f.far != kNone && best < f.farDistance) {
            best = f.farDistance;
            eye = f.far;
        }

    return eye;
}

void QuickHull::markVisible(Vec3 p, u16 flag) {
    // 0x8F5B20: the faces the point is strictly above (a NaN distance isn't)
    for (u32 i = 0; i < faces_.size(); i++) {
        Face& f = faces_[i];
        const f32 d = ((p.y * f.normal.y + p.x * f.normal.x) + p.z * f.normal.z) - f.offset;
        if (d > 0.0f) {
            f.flags |= flag;
            visible_.push_back(u16(i));
        }
    }
}

void QuickHull::extendVisible(Vec3 p, u16 flag) {
    // 0x8F4DF0: a neighbour of a seen face is seen too when it is nearly coplanar with it (normals'
    // dot above 0.5) or degenerate from the point (a corner within √1e−7 of it, or two corners'
    // directions parallel within 1e−7), and the point is on its side of their shared edge; the
    // list grows as it is walked
    for (u32 i = 0; i < visible_.size(); i++) {
        const u16 fi = visible_[i];
        for (u32 k = 0; k < 3; k++) {
            const Face& f = faces_[fi];
            const u16 ni = f.n[k];
            Face& nb = faces_[ni];
            const Vec3 A = points_[nb.v[0]] - p, B = points_[nb.v[1]] - p, C = points_[nb.v[2]] - p;
            bool degenerate = true;
            const f32 la = (A.y * A.y + A.x * A.x) + A.z * A.z;

            if (!(1e-7f > la)) {
                const f32 lb = (B.y * B.y + B.x * B.x) + B.z * B.z;
                if (!(1e-7f > lb)) {
                    const f32 lc = (C.y * C.y + C.x * C.x) + C.z * C.z;
                    if (!(1e-7f > lc)) {
                        const f32 ia = 1.0f / std::sqrt(la), ib = 1.0f / std::sqrt(lb), ic = 1.0f / std::sqrt(lc);
                        const Vec3 a{A.x * ia, A.y * ia, A.z * ia}, b{B.x * ib, B.y * ib, B.z * ib},
                            c{C.x * ic, C.y * ic, C.z * ic};

                        auto parallel = [](Vec3 v) {
                            return std::fabs(v.x) <= 1e-7f && std::fabs(v.y) <= 1e-7f && std::fabs(v.z) <= 1e-7f;
                        };

                        degenerate = parallel(LyN::MotionLibrary::cross(a, b)) ||
                                     parallel(LyN::MotionLibrary::cross(b, c)) ||
                                     parallel(LyN::MotionLibrary::cross(c, a));
                    }
                }
            }

            if (nb.flags & flag) continue;
            const f32 dot = (f.normal.y * nb.normal.y + nb.normal.x * f.normal.x) + f.normal.z * nb.normal.z;
            if (!(dot > 0.5f) && !degenerate) continue;
            const Vec3 U = points_[f.v[k]] - p, W = points_[f.v[(k + 1) % 3]] - p;
            const Vec3 uw = LyN::MotionLibrary::cross(U, W);
            const f32 side = (nb.normal.x * uw.x + nb.normal.y * uw.y) + nb.normal.z * uw.z;

            if (side <= 0.0f) {
                nb.flags |= flag;
                visible_.push_back(ni);
            }
        }
    }
}

void QuickHull::removeFlagged(u16 flag) {
    // 0x8F4D80: each flagged face removed (the last one moved into its place and looked at again)
    for (u32 i = 0; i < faces_.size();) {
        if (faces_[i].flags & flag)
            removeFace(i);
        else
            i++;
    }

    visible_.clear();
}

void QuickHull::removeFace(u32 index) {
    // 0x8F4B00: its outside set released, its neighbours' links to it cleared, its vertices'
    // counts down, the last face moved into its place (its neighbours' links to it renumbered)
    const u32 last = u32(faces_.size()) - 1;
    Face& f = faces_[index];
    for (u16 p : f.outside) outsideCount_[p]--;
    unlink(f, 0);
    unlink(f, 1);
    unlink(f, 2);
    faceRefs_[f.v[0]]--;
    faceRefs_[f.v[1]]--;
    faceRefs_[f.v[2]]--;
    if (index != last) {
        f = std::move(faces_[last]);
        for (u32 k = 0; k < 3; k++)
            if (f.n[k] != kNone) {
                Face& nb = faces_[f.n[k]];
                neighbourSlot(nb, edgeFrom(nb, f.v[(k + 1) % 3])) = u16(index);
            }
    }

    faces_.pop_back();
}

void QuickHull::unlink(Face& f, u32 k) {
    // 0x8F5C70
    if (f.n[k] == kNone) return;
    Face& nb = faces_[f.n[k]];
    neighbourSlot(nb, edgeFrom(nb, f.v[(k + 1) % 3])) = kNone;
    f.n[k] = kNone;
}

void QuickHull::addHorizonFaces(u16 eye) {
    // 0x8F4430: a face from the point to each open edge of the faces left, the pending points
    // into the new faces' outside sets (those in none dropped), then the new faces linked to each
    // other round the point
    const u32 old = u32(faces_.size());
    for (u32 i = 0; i < old; i++)
        for (u32 k = 0; k < 3; k++)
            if (faces_[i].n[k] == kNone) {
                const u16 nf = addFace(eye, faces_[i].v[(k + 1) % 3], faces_[i].v[k], kNone, kNone, kNone);
                faces_[nf].n[1] = u16(i);
                faces_[i].n[k] = nf;
            }

    const u32 now = u32(faces_.size());
    u32 n = u32(pending_.size());
    for (u32 i = 0; i < n;) {
        const u16 p = pending_[i];
        if (p != eye && old < now)
            for (u32 f = old; f < now; f++) assign(f, p);
        if (outsideCount_[p] == 0) {
            pending_[i] = pending_[n - 1];
            pending_.pop_back();
            n--;
        } else {
            i++;
        }
    }

    for (u32 f = old; f < now; f++) {
        u32 g = 0, k = 0;
        walk(f, g, k);
        faces_[f].n[0] = u16(g);
        neighbourSlot(faces_[g], k) = u16(f);
    }
}

void QuickHull::walk(u32 face, u32& g, u32& k) const {
    // 0x8F5890 (from edge 0): round the face's second vertex across the linked edges to the one
    // left open
    g = face;
    k = 1;
    const u16 s = faces_[g].v[k];
    u16 next = faces_[g].n[k];
    while (next != kNone) {
        g = next;
        k = edgeFrom(faces_[g], s);
        next = neighbourSlot(faces_[g], k);
    }
}

void QuickHull::output(std::vector<Vec3>& vertices, std::vector<HullTriangle>& triangles) const {
    // 0x8F4940: the points still used by a face, in their order (the given ones), and the faces'
    // triangles in their order, renumbered
    const u32 count = u32(points_.size());
    std::vector<u16> map(count, kNone);
    vertices.clear();
    triangles.clear();
    for (u32 i = 0; i < count; i++)
        if (faceRefs_[i] != 0) {
            map[i] = u16(vertices.size());
            vertices.push_back(original_[i]);
        }
    for (const Face& f : faces_) triangles.push_back({{map[f.v[0]], map[f.v[1]], map[f.v[2]]}});
}

}  // namespace

i32 quickHull(const Vec3* points, u32 count, f32 tolerance, std::vector<Vec3>& vertices,
              std::vector<HullTriangle>& triangles) {
    // 0x8F5BC0
    QuickHull state(tolerance);
    return state.run(points, count, vertices, triangles);
}

}  // namespace LyN::MotionLibrary
