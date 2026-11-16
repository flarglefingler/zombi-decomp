#include "MotionLibrary/Shapes/Convex/convex_polytope.h"

#include <cmath>

#include "CRuntime/Libm.h"

namespace LyN::MotionLibrary {

namespace {

// A face as the builder keeps it (0x1C bytes, 0x917160): its plane, then its points in order
struct BuildFace {
    Vec3 normal;
    f32 offset = 0.0f;
    std::vector<u16> points;
};

std::vector<BuildFace> triangleFaces(const Vec3* p, const HullTriangle* triangles, u16 count) {
    // 0x917160: a face per triangle, its unit normal (b − a) × (c − a) and its offset at a
    std::vector<BuildFace> faces(count);
    for (u32 i = 0; i < count; i++) {
        const HullTriangle& t = triangles[i];
        const Vec3 a = p[t.v[0]], b = p[t.v[1]], c = p[t.v[2]];
        const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z}, e2{c.x - a.x, c.y - a.y, c.z - a.z};
        const f32 nx = e1.y * e2.z - e1.z * e2.y;
        const f32 ny = e1.z * e2.x - e1.x * e2.z;
        const f32 nz = e1.x * e2.y - e1.y * e2.x;
        const f32 inv = 1.0f / std::sqrt((ny * ny + nx * nx) + nz * nz);
        BuildFace& f = faces[i];

        f.normal = {nx * inv, ny * inv, nz * inv};
        f.offset = (a.y * f.normal.y + a.x * f.normal.x) + a.z * f.normal.z;
        f.points = {t.v[0], t.v[1], t.v[2]};
    }

    return faces;
}

i32 findReverse(const std::vector<BuildFace>& faces, u32 first, u16 from, u16 to) {
    // 0x917720: the first face from `first` with the edge to → from (its index counted from
    // `first`), or −1
    for (u32 i = first; i < faces.size(); i++) {
        const std::vector<u16>& pts = faces[i].points;
        const u32 n = u32(pts.size());
        u32 prev = n - 1;

        for (u32 j = 0; j < n; j++) {
            if (pts[prev] == to && pts[j] == from) return i32(i - first);
            prev = j;
        }
    }

    return -1;
}

std::vector<PolytopeEdge> faceEdges(const std::vector<BuildFace>& faces) {
    // 0x916FE0: each face's edges (from its last point round), those not already listed the
    // other way, with the later face across them (the face itself when none)
    std::vector<PolytopeEdge> edges;
    for (u32 f = 0; f < faces.size(); f++) {
        const std::vector<u16>& pts = faces[f].points;
        const u32 n = u32(pts.size());
        u32 prev = n - 1;

        for (u32 j = 0; j < n; j++) {
            const u16 from = pts[prev], to = pts[j];
            prev = j;
            bool listed = false;
            for (const PolytopeEdge& e : edges)
                if (e.v0 == to && e.v1 == from) {
                    listed = true;
                    break;
                }
            if (listed) continue;
            const i32 other = findReverse(faces, f + 1, from, to);
            edges.push_back({from, to, u16(f), u16(other + i32(f + 1))});
        }
    }

    return edges;
}

i32 edgeIndex(const std::vector<u16>& pts, u16 v0, u16 v1) {
    // 0x917780: i where pts[i], pts[i + 1] is the edge either way, or −1
    const u32 n = u32(pts.size());
    if (n == 0) return -1;
    u32 prev = n - 1;
    for (u32 j = 0; j < n; j++) {
        const u16 a = pts[prev], b = pts[j];
        if ((v0 == a && v1 == b) || (v1 == a && v0 == b)) return i32(prev);
        prev = j;
    }

    return -1;
}

std::vector<u16> mergedPolygon(const std::vector<u16>& a, const std::vector<u16>& b, u16 v0, u16 v1) {
    // 0x917DE0: a's points from the shared edge's far end round to before it, then b's likewise
    const i32 ia = edgeIndex(a, v0, v1), ib = edgeIndex(b, v0, v1);
    std::vector<u16> out;
    const i32 na = i32(a.size()), nb = i32(b.size());

    for (i32 k = 0; k < na - 1; k++) out.push_back(a[(k + ia + 1) % na]);
    for (i32 k = 0; k < nb - 1; k++) out.push_back(b[(k + ib + 1) % nb]);
    return out;
}

struct Plane {
    Vec3 normal;
    f32 offset = 0.0f;
};

Plane newellPlane(const std::vector<u16>& poly, const Vec3* p) {
    // 0x917F80: Newell's normal, the offset at the points' average
    f32 sx = 0, sy = 0, sz = 0, nx = 0, ny = 0, nz = 0;
    const u32 n = u32(poly.size());
    u16 prev = poly[n - 1];

    for (u32 i = 0; i < n; i++) {
        const Vec3 P = p[prev], C = p[poly[i]];
        sx = C.x + sx;
        sy = C.y + sy;
        sz = C.z + sz;
        nx = (C.z + P.z) * (P.y - C.y) + nx;
        ny = (P.z - C.z) * (C.x + P.x) + ny;
        nz = (P.x - C.x) * (C.y + P.y) + nz;
        prev = poly[i];
    }

    const f32 inv = 1.0f / std::sqrt((nx * nx + ny * ny) + nz * nz);
    const f32 invCount = 1.0f / f32(n);
    Plane r;

    r.normal = {nx * inv, inv * ny, inv * nz};
    r.offset = ((sx * invCount) * r.normal.x + (sy * invCount) * r.normal.y) + (sz * invCount) * r.normal.z;
    return r;
}

bool convexPolygon(const std::vector<u16>& poly, const Vec3* p, const Plane& plane) {
    // 0x9178B0: no point more than 5e−4 outside any edge's side plane (normal × edge, through it)
    const u32 n = u32(poly.size());
    if (n == 0) return true;
    const Vec3 nn = plane.normal;
    u16 prev = poly[n - 1];
    for (u32 i = 0; i < n; i++) {
        const u16 cur = poly[i];
        const Vec3 P = p[prev], C = p[cur];
        const Vec3 e{C.x - P.x, C.y - P.y, C.z - P.z};
        f32 mx = nn.z * e.y - nn.y * e.z;
        f32 my = nn.x * e.z - nn.z * e.x;
        f32 mz = nn.y * e.x - nn.x * e.y;
        const f32 inv = 1.0f / std::sqrt((my * my + mx * mx) + mz * mz);

        mx = mx * inv, my = my * inv, mz = mz * inv;
        const f32 d = (P.y * my + P.x * mx) + P.z * mz;
        for (u16 v : poly) {
            if (v == prev || v == cur) continue;
            const Vec3 V = p[v];
            if (((V.y * my + V.x * mx) + V.z * mz) - d > 5e-4f) return false;
        }

        prev = cur;
    }

    return true;
}

void relabel(std::vector<PolytopeEdge>& edges, u16 to, u32 from) {
    // 0x918140: an edge's first face when it is `from`, else its second
    for (PolytopeEdge& e : edges) {
        if (e.f0 == from)
            e.f0 = to;
        else if (e.f1 == from)
            e.f1 = to;
    }
}

void mergeCoplanar(std::vector<BuildFace>& faces, std::vector<PolytopeEdge>& edges, const Vec3* p) {
    // 0x917A40: from the last edge down, its two faces merged when their normals are within 0.05
    // rad (__libm_sse2_acosf), the merged polygon (0x917DE0) within 5e−4 of its Newell plane and
    // convex: the edge dropped (the last one moved into its place), the first face given the
    // polygon and the plane, the second face's place taken by the last face
    for (i32 e = i32(edges.size()) - 1; e >= 0; e--) {
        const PolytopeEdge edge = edges[e];
        const u32 f0 = edge.f0, f1 = edge.f1;
        const Vec3 n1 = faces[f1].normal, n0 = faces[f0].normal;
        const f32 dot = (n1.x * n0.x + n1.y * n0.y) + n1.z * n0.z;
        const f32 l1 = std::sqrt((n1.x * n1.x + n1.y * n1.y) + n1.z * n1.z);
        const f32 l0 = std::sqrt((n0.x * n0.x + n0.y * n0.y) + n0.z * n0.z);
        f32 c = dot / (l1 * l0);

        if (-1.0f - c >= 0.0f) c = -1.0f;
        if (!(1.0f - c >= 0.0f)) c = 1.0f;
        if (!(0.05f > LyN::CRuntime::libm_sse2_acosf(c))) continue;
        std::vector<u16> merged = mergedPolygon(faces[f0].points, faces[f1].points, edge.v0, edge.v1);
        const Plane plane = newellPlane(merged, p);
        bool flat = true;

        for (u16 i : merged) {
            const Vec3 q = p[i];
            if (std::fabs(((q.y * plane.normal.y + q.x * plane.normal.x) + q.z * plane.normal.z) - plane.offset) >
                5e-4f) {
                flat = false;
                break;
            }
        }

        if (!flat || !convexPolygon(merged, p, plane)) continue;
        edges[e] = edges.back();
        edges.pop_back();
        faces[f0].normal = plane.normal;
        faces[f0].offset = plane.offset;
        faces[f0].points = merged;
        relabel(edges, u16(f0), f1);
        const u32 last = u32(faces.size()) - 1;
        faces[f1].normal = faces[last].normal;
        faces[f1].offset = faces[last].offset;
        faces[f1].points = faces[last].points;
        faces.pop_back();
        relabel(edges, u16(f1), last);
    }
}

}  // namespace

ConvexPolytope::ConvexPolytope(const Vec3* p, u16 pointCount, const HullTriangle* triangles, u16 triangleCount) {
    // 0x917500
    std::vector<BuildFace> built = triangleFaces(p, triangles, triangleCount);
    edges = faceEdges(built);
    mergeCoplanar(built, edges, p);
    points.assign(p, p + pointCount);
    faces.resize(built.size());
    u32 first = 0;
    for (u32 i = 0; i < built.size(); i++) {
        PolytopeFace& f = faces[i];
        f.normal = built[i].normal;
        f.offset = built[i].offset;
        f.count = u16(built[i].points.size());
        f.first = u16(first);
        indices.insert(indices.end(), built[i].points.begin(), built[i].points.end());
        first += u32(built[i].points.size());
    }

    view_ = {points.data(), faces.data(),      edges.data(),     indices.data(),
             pointCount,    u16(faces.size()), u16(edges.size())};
}

}  // namespace LyN::MotionLibrary
