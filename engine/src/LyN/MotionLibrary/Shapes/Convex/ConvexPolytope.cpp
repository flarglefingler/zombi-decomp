#include "MotionLibrary/Shapes/Convex/ConvexPolytope.h"

#include <cmath>
#include <utility>

#include "CRuntime/Libm.h"

// ConvexPolytope (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   convex_polytope.cpp               (no class of its own)
//   face_planes.cpp                   (no class of its own)
//   support_map.cpp                   (no class of its own)
//   mass_properties.cpp               (no class of its own)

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

std::vector<FacePlane> distinctFacePlanes(const Vec3* p, const HullTriangle* triangles, u16 indexCount) {
    // 0x8F9300
    std::vector<FacePlane> planes;
    for (u32 i = 0; i < indexCount; i += 3) {
        const HullTriangle& t = triangles[i / 3];
        const Vec3 a = p[t.v[0]], b = p[t.v[1]], c = p[t.v[2]];
        const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z}, e2{c.x - a.x, c.y - a.y, c.z - a.z};
        const f32 nx = e1.y * e2.z - e1.z * e2.y;
        const f32 ny = e1.z * e2.x - e1.x * e2.z;
        const f32 nz = e1.x * e2.y - e1.y * e2.x;
        const f32 inv = 1.0f / std::sqrt((ny * ny + nx * nx) + nz * nz);
        const Vec3 n{nx * inv, ny * inv, nz * inv};
        bool known = false;

        for (const FacePlane& q : planes)
            if (std::fabs(q.normal.x - n.x) <= 1e-5f && std::fabs(q.normal.y - n.y) <= 1e-5f &&
                std::fabs(q.normal.z - n.z) <= 1e-5f) {
                known = true;
                break;
            }
        if (!known) planes.push_back({n, a});
    }

    return planes;
}

namespace {

// CVTTSS2SI: truncation, 0x80000000 for a NaN or out of range
i32 truncate(f32 v) { return (v >= -2147483648.0f && v < 2147483648.0f) ? i32(v) : i32(0x80000000u); }

std::vector<Vec3> outwardNormals(const Vec3* p, const HullTriangle* triangles, u32 count, Vec3 average) {
    // 0x8F8A30 (+0xFC, freed by 0x8FA480): (b − a) × (c − a), normalised unless every component
    // is within 1e−10, turned away from the vertices' average
    std::vector<Vec3> normals(count);
    for (u32 i = 0; i < count; i++) {
        const HullTriangle& t = triangles[i];
        const Vec3 a = p[t.v[0]], b = p[t.v[1]], c = p[t.v[2]];
        const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z}, e2{c.x - a.x, c.y - a.y, c.z - a.z};
        Vec3 n = LyN::MotionLibrary::cross(e1, e2);

        if (!(std::fabs(n.x) <= 1e-10f) || !(std::fabs(n.y) <= 1e-10f) || !(std::fabs(n.z) <= 1e-10f)) {
            const f32 inv = 1.0f / std::sqrt((n.y * n.y + n.x * n.x) + n.z * n.z);
            n = {n.x * inv, n.y * inv, n.z * inv};
        }

        const f32 side = ((average.y - a.y) * n.y + (average.x - a.x) * n.x) + (average.z - a.z) * n.z;
        if (side > 0.0f) n = {-n.x, -n.y, -n.z};
        normals[i] = n;
    }

    return normals;
}

// 0x8FAC00's key: the normal's angle round the fan's axis in its frame (tangent t, bitangent b),
// (atan2(b·n, t·n) + π) × 10430.219 truncated to 16 bits. The first normal's angle comes from
// __libm_sse2_atan2, the others' from the x87's FPATAN, each rounded to a float; the double atan2
// stands in for both (CRuntime/Libm.h)
u16 angleKey(Vec3 n, Vec3 t, Vec3 b) {
    const f32 y = (b.x * n.x + b.y * n.y) + b.z * n.z;
    const f32 x = (t.x * n.x + t.y * n.y) + t.z * n.z;
    const f32 angle = f32(LyN::CRuntime::libm_sse2_atan2(f64(y), f64(x)));

    return u16(truncate((angle + 3.1415927f) * 10430.219f));
}

void sortByAngle(std::vector<Vec3>& fan, Vec3 t, Vec3 b) {
    // 0x8FAC00 (through 0x8FADC0, which always picks it): a bubble sort on the keys, stopping on a
    // pass without a swap
    const u32 n = u32(fan.size());
    if (n - 1 == 0) return;
    for (u32 pass = 0;;) {
        u16 previous = angleKey(fan[0], t, b);
        if (n - pass <= 1) return;
        bool swapped = false;
        for (u32 i = 1; i < n - pass; i++) {
            const u16 key = angleKey(fan[i], t, b);
            if (key < previous) {
                std::swap(fan[i - 1], fan[i]);
                swapped = true;
            } else {
                previous = key;
            }
        }

        if (!swapped) return;
        pass++;
        if (pass >= n - 1) return;
    }
}

bool cornerVertex(std::vector<Vec3> fan) {
    // 0x8F9B20 up to the rasterisation: a vertex in at least three triangles, its normals' average
    // the fan's axis, a tangent across it (the axis × the world axis it leans on least), the fan
    // sorted round the axis and consecutive normals within 1e−6 per component merged; at least
    // three distinct normals left make it a support candidate
    const u32 n = u32(fan.size());
    if (n == 0) return false;
    f32 sx = 0.0f, sy = 0.0f, sz = 0.0f;
    for (const Vec3& v : fan) {
        sx = sx + v.x;
        sy = sy + v.y;
        sz = sz + v.z;
    }

    if (n < 3) return false;
    const f32 invCount = 1.0f / f32(f64(n));
    Vec3 a{invCount * sx, invCount * sy, invCount * sz};
    const f32 inv = 1.0f / std::sqrt((a.y * a.y + a.x * a.x) + a.z * a.z);

    a = {a.x * inv, a.y * inv, a.z * inv};
    const f32 ax = std::fabs(a.x), ay = std::fabs(a.y), az = std::fabs(a.z);
    Vec3 t;
    if (!(ax >= ay) || !(ax >= az)) {
        if (!(ay >= az) || !(ay >= ax))
            t = {a.y * 0.0f - a.z * 0.0f, a.z - a.x * 0.0f, a.x * 0.0f - a.y};  // a × X
        else
            t = {a.y - a.z * 0.0f, a.z * 0.0f - a.x, a.x * 0.0f - a.y * 0.0f};  // a × Z
    } else {
        t = {a.y * 0.0f - a.z, a.z * 0.0f - a.x * 0.0f, a.x - a.y * 0.0f};  // a × Y
    }

    const f32 it = 1.0f / std::sqrt((t.x * t.x + t.y * t.y) + t.z * t.z);
    t = {t.x * it, t.y * it, t.z * it};
    Vec3 b = LyN::MotionLibrary::cross(a, t);
    const f32 ib = 1.0f / std::sqrt((b.y * b.y + b.x * b.x) + b.z * b.z);
    b = {b.x * ib, b.y * ib, b.z * ib};
    sortByAngle(fan, t, b);
    u32 m = n;
    for (u32 i = 0; i < m - 1; i++) {
        const Vec3 p = fan[i], q = fan[i + 1];
        if (std::fabs(p.x - q.x) <= 1e-6f && std::fabs(p.y - q.y) <= 1e-6f && std::fabs(p.z - q.z) <= 1e-6f) {
            fan.erase(fan.begin() + (i + 1));
            m--;
            i--;
        }
    }

    return m >= 3;
}

}  // namespace

void SupportMap::build(const Vec3* p, u16 count, const HullTriangle* triangles, u32 triangleCount, Vec3 average) {
    // 0x8FA840(1): the grid (+0xC0 ...), the outward normals (0x8F8A30), each vertex's triangles
    // (0x8F9FD0: a list per vertex, the latest triangle first), then each vertex's fan rasterised
    // into the cells (0x8F88E0 -> 0x8F9B20 -> 0x8F95B0) and the cells' lists compacted
    // (0x8FA0A0). With one cell every index clamps to it, so a candidate vertex (cornerVertex)
    // joins that cell's list (at its head, 0x8F7E10 / 0x8F7E60), whatever its normals; finer
    // grids, which nothing builds, aren't transcribed.
    resolution = 1;
    last = resolution - 1;
    half = f32(f64(resolution)) * 0.5f;
    const std::vector<Vec3> normals = outwardNormals(p, triangles, triangleCount, average);
    std::vector<std::vector<u32>> around(count);
    for (u32 i = 0; i < triangleCount; i++)
        for (u32 k = 0; k < 3; k++) around[triangles[i].v[k]].push_back(i);
    std::vector<u32> cell;  // newest first
    for (u32 v = 0; v < count; v++) {
        std::vector<Vec3> fan;
        for (auto it = around[v].rbegin(); it != around[v].rend(); ++it) fan.push_back(normals[*it]);
        if (cornerVertex(std::move(fan))) cell.insert(cell.begin(), v);
    }

    // 0x8FA0A0: a list of one is stored in the cell itself, longer ones in `lists`
    cells.assign(1, 0);
    lists.clear();
    if (cell.size() == 1) {
        cells[0] = cell[0] * 2;
    } else if (cell.size() > 1) {
        cells[0] = 1;
        for (u32 i = 0; i < cell.size(); i++) lists.push_back(cell[i] * 2 | (i + 1 == cell.size() ? 1u : 0u));
    }
}

u32 SupportMap::support(const Vec3* p, u32 count, Vec3 d) const {
    // 0x8F6720
    if (cells.empty()) {
        f32 best = -3.4028235e38f;
        u32 index = 0;
        for (u32 i = 0; i < count; i++) {
            const f32 s = (p[i].y * d.y + p[i].x * d.x) + p[i].z * d.z;
            if (s > best) {
                best = s;
                index = i;
            }
        }

        return index;
    }

    const f32 k = (1.0f / std::sqrt((d.x * d.x + d.y * d.y) + d.z * d.z)) * half;
    auto clampIndex = [this](f32 v) {
        i32 i = truncate(v);
        if (!(i > 0)) i = 0;
        return i < last ? i : last;
    };

    const i32 ix = clampIndex(half + d.x * k), iy = clampIndex(half + d.y * k), iz = clampIndex(half + d.z * k);
    const u32 cell = cells[u32((iz * resolution + iy) * resolution + ix)];
    if (!(cell & 1)) return cell >> 1;
    const u32* e = &lists[cell >> 1];
    u32 index = *e >> 1;
    f32 best = (p[index].y * d.y + p[index].x * d.x) + p[index].z * d.z;
    while (!(*e & 1)) {
        e++;
        const u32 v = *e >> 1;
        const f32 s = (p[v].y * d.y + d.x * p[v].x) + p[v].z * d.z;
        if (s > best) {
            best = s;
            index = v;
        }
    }

    return index;
}

Vec3 vertexAverage(const Vec3* p, u16 count) {
    // 0x8F87B0 (the sum four points a turn, in order all the same)
    f32 sx = 0.0f, sy = 0.0f, sz = 0.0f;
    for (u32 i = 0; i < count; i++) {
        sx = p[i].x + sx;
        sy = p[i].y + sy;
        sz = p[i].z + sz;
    }

    const f32 inv = 1.0f / f32(count);
    return {inv * sx, sy * inv, sz * inv};
}

f32 vertexDiameter(const Vec3* p, u16 count) {
    // 0x8F8970: over each pair once
    f32 best = 0.0f;
    for (u32 i = 0; i < count; i++)
        for (u32 j = i + 1; j < count; j++) {
            const f32 dx = p[i].x - p[j].x, dy = p[i].y - p[j].y, dz = p[i].z - p[j].z;
            const f32 d2 = (dx * dx + dy * dy) + dz * dz;
            if (d2 > best) best = d2;
        }

    return std::sqrt(best);
}

namespace {

// One axis' terms of a triangle with corners a, b, c along it: their sum s, the quadratic
// q = (a² + ab + b²) + (a + b + c)·c, the cubic (a²·a + (a² + ab + b²)·b) + q·c, and each corner
// v's weight (s + v)·v + q for the product with the next axis
struct AxisTerms {
    f32 s, q, cubic, wa, wb, wc;
};

AxisTerms axisTerms(f32 a, f32 b, f32 c) {
    AxisTerms t;
    const f32 ab = a + b;
    t.s = ab + c;
    const f32 t1 = ab * b + a * a;
    t.q = t.s * c + t1;
    t.cubic = ((a * a) * a + t1 * b) + t.q * c;
    t.wa = (t.s + a) * a + t.q;
    t.wb = (t.s + b) * b + t.q;
    t.wc = (t.s + c) * c + t.q;

    return t;
}

}  // namespace

HullMass hullMass(const Vec3* p, const HullTriangle* triangles, u32 count, Vec3 average) {
    // 0x8F8C30: each triangle's normal (b − a) × (c − a), unnormalised, turned away from the
    // vertices' average; the sums of the volume's and the first and second moments' integrands;
    // then the volume (×1/6), the centre (×1/24, over the volume) and the inertia about it (the
    // squares ×1/60, the products ×1/120, moved to the centre)
    f32 v = 0, cx = 0, cy = 0, cz = 0, xx = 0, yy = 0, zz = 0, xy = 0, yz = 0, zx = 0;
    for (u32 i = 0; i < count; i++) {
        const HullTriangle& t = triangles[i];
        const Vec3 a = p[t.v[0]], b = p[t.v[1]], c = p[t.v[2]];
        const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z}, e2{c.x - a.x, c.y - a.y, c.z - a.z};
        Vec3 n = LyN::MotionLibrary::cross(e1, e2);
        const f32 side = ((a.y - average.y) * n.y + (a.x - average.x) * n.x) + (a.z - average.z) * n.z;

        if (0.0f > side) n = {-n.x, -n.y, -n.z};
        const AxisTerms X = axisTerms(a.x, b.x, c.x), Y = axisTerms(a.y, b.y, c.y), Z = axisTerms(a.z, b.z, c.z);
        v = n.x * X.s + v;
        cx = n.x * X.q + cx;
        cy = n.y * Y.q + cy;
        cz = n.z * Z.q + cz;
        xx = X.cubic * n.x + xx;
        yy = Y.cubic * n.y + yy;
        zz = Z.cubic * n.z + zz;
        xy = ((X.wa * a.y + X.wb * b.y) + X.wc * c.y) * n.x + xy;
        yz = ((Y.wa * a.z + Y.wb * b.z) + Y.wc * c.z) * n.y + yz;
        zx = ((Z.wa * a.x + Z.wb * b.x) + Z.wc * c.x) * n.z + zx;
    }

    HullMass m;
    const f32 volume = v * 0.16666667f;
    const f32 mx = cx * 0.041666668f, my = cy * 0.041666668f, mz = cz * 0.041666668f;
    const f32 sxx = xx * 0.016666668f, syy = yy * 0.016666668f, szz = zz * 0.016666668f;
    const f32 pxy = xy * 0.008333334f, pyz = yz * 0.008333334f, pzx = zx * 0.008333334f;
    const f32 inv = 1.0f / volume;
    const Vec3 g{inv * mx, my * inv, mz * inv};

    m.volume = volume;
    m.centre = g;
    const f32 i01 = -(pxy - (g.x * volume) * g.y);
    const f32 i12 = -(pyz - (g.y * volume) * g.z);
    const f32 i20 = -(pzx - (g.z * volume) * g.x);

    m.inertia.row[0] = {(szz + syy) - (g.z * g.z + g.y * g.y) * volume, i01, i20};
    m.inertia.row[1] = {i01, (szz + sxx) - (g.x * g.x + g.z * g.z) * volume, i12};
    m.inertia.row[2] = {i20, i12, (syy + sxx) - (g.y * g.y + g.x * g.x) * volume};
    return m;
}

}  // namespace LyN::MotionLibrary
