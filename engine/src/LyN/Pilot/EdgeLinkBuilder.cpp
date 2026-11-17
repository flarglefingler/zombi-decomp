#include "Pilot/EdgeLinkBuilder.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "Gear/Logging/Log.h"
#include "Pilot/Geometry.h"
#include "Pilot/NavLinks.h"
#include "Pilot/NavMeshManager.h"

// EdgeLinkBuilder (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   EdgeLinkBuilder.cpp                (no class of its own)
//   EdgeLinkGeometry.cpp               (no class of its own)

namespace LyN::Pilot {

// Pilot's segment links (docs/formats/nav.md 3.7): the sub-links a kind-1 descriptor makes.
// 0x44CA90 with its callees; the registration of the records is NavMeshManager's (NavLinks.cpp).
namespace {

constexpr f32 kEps = 9.99999997e-07f;  // 0xD25058, 0xD251B0
constexpr f32 kFltMax = 3.40282347e+38f;

f32 bits(u32 v) {
    f32 f;
    std::memcpy(&f, &v, sizeof f);
    return f;
}

// The context 0x433B90 makes for 0x44CA90 (its +8, +0xC and +0x10)
struct Context {
    f32 tolerance = bits(0x3a6bedfa);  // +8: a sub-segment must be longer than its square root, 0.03 m
    f32 maxDistance = kFltMax;         // +0xC: the ceiling of an endpoint's radius
};

// A sub-segment of a segment link's segment: the piece of it over one triangle (0x60 bytes)
struct Segment {
    u32 tri = kNoTriangle;  // +0: the triangle
    Vec4 p0, p1;            // +0x10, +0x20: the piece's ends
    Vec4 normal;            // +0x40: the triangle's normal, in the world
    f32 dist = -1.0f;       // +0x50: squared distance of the link segment's middle to the piece's line
    bool moving = false;    // +0x54: the mesh moves with an actor
};

const NavMesh* meshOfTri(const NavMeshManager& m, u32 tri) { return m.meshByIndex(u16(tri >> 16)); }

// The mesh frame's up axis: the third row of the matrix vt+0x14 returns (identity for a static mesh)
Vec4 meshUp(const NavMesh& mesh) { return mesh.isMoving() ? mesh.directionToWorld({0, 0, 1, 0}) : Vec4{0, 0, 1, 0}; }

// vt+0x7C with its flag: the triangle's three vertices, in the world
void worldVertices(const NavMesh& mesh, u16 tri, Vec4 v[3]) {
    const Triangle& t = *mesh.triangle(tri);
    for (int i = 0; i < 3; i++) v[i] = mesh.isMoving() ? mesh.toWorld(mesh.vertex(t.v[i])) : mesh.vertex(t.v[i]);
}

// vt+0x78 (0x429CE0): the triangle's normal, in the world
Vec4 worldNormal(const NavMesh& mesh, u16 tri) {
    const Vec4 n = mesh.normal(tri);
    return mesh.isMoving() ? mesh.directionToWorld(n) : n;
}

// 0x44EA20: a sub-segment kept when it's long enough and its line passes within the radius of
// the link segment's middle
void emit(const Context& ctx, Segment rec, const Vec4& e0, const Vec4& e1, f32 radiusSq, std::vector<Segment>* out) {
    const Vec4 d = rec.p0 - rec.p1;
    if (!(dot(d, d) > ctx.tolerance)) return;
    const Vec4 mid = (e1 - e0) * 0.5f + e0;
    const Vec4 dir = normalizeNewton(rec.p1 - rec.p0);
    const f32 along = dot(mid - rec.p0, dir);
    const Vec4 onLine = dir * along + rec.p0;
    const Vec4 off = onLine - mid;

    rec.dist = dot(off, off);
    if (rec.dist > radiusSq) return;
    out->push_back(rec);
}

// 0x44DB50: the pieces of the segment (e0, e1) over the hit triangles
void clipHits(const NavMeshManager& meshes, const Context& ctx, const std::vector<u32>& hits, const Vec4& e0,
              const Vec4& e1, f32 radiusSq, std::vector<Segment>* out) {
    for (const u32 hit : hits) {
        const NavMesh* mesh = meshOfTri(meshes, hit);
        if (!mesh) continue;
        const u16 tri = u16(hit);
        Segment rec;
        rec.tri = hit;
        rec.dist = -1.0f;
        rec.normal = worldNormal(*mesh, tri);
        const Vec4 up = meshUp(*mesh);
        if (nearlyEqual(up, Vec4{}, kEps)) continue;  // an up axis of nothing
        rec.moving = mesh->actorId() != -1;
        Vec4 v[3];
        worldVertices(*mesh, tri, v);

        // both ends put on the horizontal plane through the first vertex, along the mesh's up axis
        const Vec4 d0 = e0 - v[0];
        const Vec4 a = (d0 - up * dot(d0, up)) + v[0];
        const Vec4 d1 = e1 - v[0];
        const Vec4 b = (d1 - up * dot(d1, up)) + v[0];

        if (nearlyEqual(a, b, kEps)) continue;
        u8 count = 0;
        Vec4 pts[2];
        if (pointInTriangle(v[0], v[1], v[2], a, kEps)) pts[count++] = a;
        if (pointInTriangle(v[0], v[1], v[2], b, kEps)) pts[count++] = b;
        if (count != 2) {
            const Vec4 d = b - a;
            const f32 len = std::sqrt(dot(d, d));
            const Vec4 dir = d / Vec4{len, len, len, len};

            if (!clipEdges(a, b, dir, len, v, &count, pts)) {
                if (!borderEdge(*mesh, tri, v, a, b, dir, len, &pts[0], &pts[1])) continue;
            }
        }

        rec.p0 = pts[0];
        rec.p1 = pts[1];
        emit(ctx, rec, e0, e1, radiusSq, out);
    }
}

// 0x44D5A0: a sub-segment goes when a nearer one (by dist) overlaps it
void dropCovered(std::vector<Segment>* list) {
    std::vector<Segment> kept;
    for (const Segment& r : *list) {
        if (r.dist < kEps) {
            kept.push_back(r);
            continue;
        }

        f32 limit = r.dist - kEps;
        if (!(limit > 0.0f)) limit = 0.0f;
        bool covered = false;
        for (const Segment& q : *list) {
            if (!(q.dist < limit)) continue;
            const Vec4 dq = q.p0 - q.p1, dr = r.p0 - r.p1;
            const f32 lq = std::sqrt(dot(dq, dq)), lr = std::sqrt(dot(dr, dr));
            u8 count = 0;
            Vec4 last{};

            if (segmentCovers(q.p0, q.p1, r.p0, &count, &last, lq) ||
                segmentCovers(q.p0, q.p1, r.p1, &count, &last, lq) ||
                segmentCovers(r.p0, r.p1, q.p0, &count, &last, lr) ||
                segmentCovers(r.p0, r.p1, q.p1, &count, &last, lr)) {
                covered = true;
                break;
            }
        }

        if (!covered) kept.push_back(r);
    }

    if (kept.size() < list->size()) *list = std::move(kept);
}

// 0x44D2F0: the sub-segments over the triangles along the segment (e0, e1)
bool findSegments(const NavMeshManager& meshes, const Context& ctx, u8 layer, const PathEndpoint& e0,
                  const PathEndpoint& e1, std::vector<Segment>* out) {
    BoxQuery q;
    q.surface = e0.surface;
    q.layer = layer;
    q.patchType = 0xFF;
    q.areaMask = e0.areaType;
    const Vec4 delta = e1.pos - e0.pos;
    const f32 len = std::sqrt(dot(delta, delta));
    const Vec4 dir = delta / Vec4{len, len, len, len};

    segmentBox(e0.pos, dir, len, e0.radius, &q);  // 0x401B30
    std::vector<u32> hits;
    meshes.queryBox(q, &hits);  // vt+0xC4
    if (hits.empty()) return false;
    clipHits(meshes, ctx, hits, e0.pos, e1.pos, e0.radius * e0.radius, out);
    if (out->empty()) return false;
    dropCovered(out);

    return true;
}

// A record before it's a navlink: its two sides and the hash its id carries
struct Record {
    NavLink::Side side[2];
    u32 hash = 0;
};

// 0x403E10: a side made of a sub-segment (put in the mesh's frame when it moves)
NavLink::Side makeSide(const NavMeshManager& meshes, const Segment& s) {
    NavLink::Side side;
    side.tri = s.tri;
    side.p0 = s.p0;
    side.p1 = s.p1;
    const NavMesh* mesh = meshOfTri(meshes, s.tri);
    if (mesh && mesh->isMoving()) {
        side.p0 = mesh->toLocal(s.p0);
        side.p1 = mesh->toLocal(s.p1);
    }

    return side;
}

// 0x44C880: the hash of the record's navlink key
u32 recordHash(const NavMeshManager& meshes, const Record& r, const NavLinkDesc& desc) {
    NavLinkKey key;
    key.mesh[0] = meshOfTri(meshes, r.side[0].tri);
    key.mesh[1] = meshOfTri(meshes, r.side[1].tri);
    key.point[0] = r.side[0].p0;
    key.point[1] = r.side[1].p0;
    key.point[2] = r.side[0].p1;
    key.point[3] = r.side[1].p1;
    key.typeLo = desc.typeLo;
    key.typeHi = desc.typeHi;
    key.kind = desc.kind;
    key.oneWay = desc.oneWay;
    key.layer = desc.layer;

    return navLinkHash(key);
}

// 0x44DFD0 and 0x44F290: the record of a source sub-segment and a destination one, its sides
// turned so that they run opposite ways about the middles, kept unless one with its hash is held
void addPair(const NavMeshManager& meshes, const NavLinkDesc& desc, const Segment& a, const Segment& b,
             std::vector<Record>* out) {
    const f32 t = 0.5f;
    const Vec4 midA = (a.p1 - a.p0) * t + a.p0;
    const Vec4 midB = (b.p1 - b.p0) * t + b.p0;
    const Vec4 u1 = midA - b.p1, u0 = midA - b.p0;
    Record rec;

    rec.side[0] = makeSide(meshes, a);
    rec.side[1] = makeSide(meshes, b);

    // side 0 is swapped when the other middle is on the normal's side of it
    const Vec4 sa = midB - a.p0, sb = midB - a.p1;
    if (dot(cross(sa, sb), a.normal) > 0.0f) std::swap(rec.side[0].p0, rec.side[0].p1);

    // side 1 when the first middle is against its normal
    if (0.0f > dot(cross(u0, u1), b.normal)) std::swap(rec.side[1].p0, rec.side[1].p1);
    rec.hash = recordHash(meshes, rec, desc);
    for (const Record& r : *out)
        if (r.hash == rec.hash) return;
    out->push_back(rec);
}

}  // namespace

bool EdgeLinkBuilder::build(const NavLinkDesc& descIn, std::vector<std::unique_ptr<NavLink>>* out) const {
    // 0x44CA90. The descriptor's four endpoints are the source segment's two and the destination's
    NavLinkDesc desc = descIn;
    const Context ctx;

    // 0x44EB20: each endpoint's radius, at least the first mesh near the first endpoint's erosion
    // distance, at most the context's ceiling
    {
        const PathEndpoint& first = desc.ends[0];
        std::vector<const NavMesh*> near;
        meshes_.nearMeshes(first, &near);  // 0x423590 (the organizer)
        if (!near.empty()) {
            const f32 lo = near[0]->erosion();  // vt+0x60
            for (PathEndpoint& e : desc.ends) {
                f32 r = e.radius;
                if (lo > r)
                    r = lo;
                else if (ctx.maxDistance < r)
                    r = ctx.maxDistance;
                e.radius = r;
            }
        }
    }

    std::vector<Segment> source, destination;
    if (!findSegments(meshes_, ctx, desc.layer, desc.ends[0], desc.ends[1], &source)) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9002,
                       "Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) source triangles not found",
                       (unsigned long long)desc.clientId, double(desc.ends[0].pos.x), double(desc.ends[0].pos.y),
                       double(desc.ends[0].pos.z));
        return false;
    }

    if (!findSegments(meshes_, ctx, desc.layer, desc.ends[2], desc.ends[3], &destination)) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9003,
                       "Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) destination triangles not found",
                       (unsigned long long)desc.clientId, double(desc.ends[2].pos.x), double(desc.ends[2].pos.y),
                       double(desc.ends[2].pos.z));
        return false;
    }

    // 0x44CD90: by the edge mode. Mode 0 (what 0x401EE0 sets, so every link the LyN descriptors
    // make): every source sub-segment with every destination one (0x44E350)
    if (desc.edgeMode != 0)
        return false;  // modes 1 and 2 (ClosestFit / Projection) aren't transcribed (OT-0474, OT-0576)

    std::vector<Record> records;
    for (const Segment& a : source)
        for (const Segment& b : destination) addPair(meshes_, desc, a, b, &records);
    if (records.empty()) return false;
    for (const Record& r : records) {
        auto link = std::make_unique<NavLink>();
        link->side[0] = r.side[0];
        link->side[1] = r.side[1];
        link->typeLo = desc.typeLo;
        link->typeHi = desc.typeHi;
        link->clientId = desc.clientId;
        link->kind = desc.kind;
        link->state = desc.state;
        link->layer = desc.layer;
        link->flags = u8(2 | (desc.oneWay ? 1 : 0));

        // 0x40EB20: the hash over the two meshes' indices
        const u32 meshes = (u32(r.side[0].tri >> 16) << 16) | u32(r.side[1].tri >> 16);
        link->id = (u64(meshes) << 32) | r.hash;
        out->push_back(std::move(link));
    }

    return true;
}

// (The geometry part below uses `kEps` (0xD25058, 0xD251B0) and `bits` of the anonymous namespace above: the two
// sources each had an identical copy, kept once.)

// The triangle against the box by the separating axis test (touching counts as meeting): the box's
// three axes, the triangle's normal and the nine edge cross products, in the box's frame.
// [I] 0x409690 clips the triangle against the box slab by slab; the result is the same overlap
// test, not its operation order (a triangle that only grazes the box can differ).
bool boxMeetsTriangle(const BoxQuery& q, const Vec4& v0, const Vec4& v1, const Vec4& v2) {
    const f32 h[3] = {q.half.x, q.half.y, q.half.z};
    f32 p[3][3];
    const Vec4 vs[3] = {v0, v1, v2};

    for (int k = 0; k < 3; k++) {
        const Vec4 d = vs[k] - q.centre;
        for (int a = 0; a < 3; a++) p[k][a] = dot(d, q.axis[a]);
    }

    for (int a = 0; a < 3; a++) {
        const f32 lo = std::min({p[0][a], p[1][a], p[2][a]}), hi = std::max({p[0][a], p[1][a], p[2][a]});
        if (lo > h[a] || hi < -h[a]) return false;
    }

    f32 e[3][3];
    for (int k = 0; k < 3; k++)
        for (int a = 0; a < 3; a++) e[k][a] = p[(k + 1) % 3][a] - p[k][a];
    auto separated = [&](const f32 axis[3]) {
        const f32 r = h[0] * std::fabs(axis[0]) + h[1] * std::fabs(axis[1]) + h[2] * std::fabs(axis[2]);
        f32 d[3];
        for (int k = 0; k < 3; k++) d[k] = axis[0] * p[k][0] + axis[1] * p[k][1] + axis[2] * p[k][2];
        return std::min({d[0], d[1], d[2]}) > r || std::max({d[0], d[1], d[2]}) < -r;
    };

    const f32 n[3] = {e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2],
                      e[0][0] * e[1][1] - e[0][1] * e[1][0]};
    if (separated(n)) return false;
    for (int k = 0; k < 3; k++) {
        const f32 axes[3][3] = {{0, -e[k][2], e[k][1]}, {e[k][2], 0, -e[k][0]}, {-e[k][1], e[k][0], 0}};
        for (const auto& axis : axes)
            if (separated(axis)) return false;
    }

    return true;
}

// 0x44D8E0: whether point c, seen from the segment (a, b), adds to the overlap the caller is
// counting: the points the segment's ends or c's projection make are kept in `last`, up to two.
// `l` is the length the segment's inner part is weighed by. Returns the caller's final test (two
// points counted), and for a point projecting well inside the segment, true at once.
bool segmentCovers(const Vec4& a, const Vec4& b, const Vec4& c, u8* count, Vec4* last, f32 l) {
    const Vec4 ab = b - a;
    const f32 d = dot(c - a, ab);
    if (!(0.0001f < std::fabs(d - 0.0f))) {  // c projects on a
        if (nearlyEqual(*last, a, kEps)) return *count == 2;
        ++*count;
        *last = a;
        return *count == 2;
    }

    if (0.0f > d) return false;  // behind a
    const f32 dd = dot(ab, ab);
    if (!(0.0001f < std::fabs(d - dd))) {  // c projects on b
        if (nearlyEqual(*last, b, kEps)) return *count == 2;
        ++*count;
        *last = b;
        return *count == 2;
    }

    if (d > dd) return false;  // beyond b
    const f32 t = d / dd;
    f32 nearEnd = t;
    if (t > 0.5f) nearEnd = 1.0f - t;
    if (nearEnd * l > 0.02f) return true;  // well inside
    const Vec4& end = t > 0.5f ? b : a;
    if (nearlyEqual(*last, end, kEps)) return *count == 2;
    ++*count;
    *last = end;

    return *count == 2;
}

// 0x44DA90: the segment (a, b) of length len and the edge (v0, v1) of length elen overlap along
// their length: each one's ends against the other
bool segmentsOverlap(const Vec4& a, const Vec4& b, const Vec4& v0, const Vec4& v1, f32 len, f32 elen) {
    u8 count = 0;
    Vec4 last{};
    if (segmentCovers(a, b, v0, &count, &last, len)) return true;
    if (segmentCovers(a, b, v1, &count, &last, len)) return true;
    if (segmentCovers(v0, v1, a, &count, &last, elen)) return true;

    return segmentCovers(v0, v1, b, &count, &last, elen);
}

// 0x44ECE0: where the segment (a, b) leaves the triangle: its crossings with the edges, or the
// edge it runs along, into pts[*count..1]. True once two points are held.
bool clipEdges(const Vec4& a, const Vec4& b, const Vec4& dir, f32 len, const Vec4 v[3], u8* count, Vec4 pts[2]) {
    for (int e = 0; e < 3; e++) {
        const Vec4 v0 = v[e], v1 = v[(e + 1) % 3];
        const Vec4 ed = v1 - v0;
        const f32 elen = std::sqrt(dot(ed, ed));
        const Vec4 edir = ed / Vec4{elen, elen, elen, elen};
        const f32 along = std::fabs(dot(dir, edir));

        if (!(along > bits(0x3f7fd814))) {  // not along the edge: where they cross
            Vec4 hit;
            if (segmentIntersectXY(a, b, v0, v1, &hit)) {
                if (*count != 0 && nearlyEqual(hit, pts[0], kEps)) {
                    if (*count == 2) return true;
                    continue;
                }

                pts[*count] = hit;
                ++*count;
            }
        } else {
            const Vec4 unit = normalizeNewton(ed);
            const f32 t = dot(a - v0, unit);
            const Vec4 onEdge = unit * t + v0;
            const Vec4 off = onEdge - a;

            if (dot(off, off) <= 2.5e-5f) {  // a within 5 mm of the edge's line
                if (*count == 1) {
                    if (nearlyEqual(v0, pts[0], kEps)) {
                        if (segmentsOverlap(a, b, v0, v1, len, elen)) {
                            pts[*count] = v1;
                            ++*count;
                        }
                    } else if (nearlyEqual(v1, pts[0], kEps)) {
                        if (segmentsOverlap(a, b, v0, v1, len, elen)) {
                            pts[*count] = v0;
                            ++*count;
                        }
                    } else {
                        // the segment's end that isn't the held point, put on the edge
                        const Vec4& q = nearlyEqual(a, pts[0], kEps) ? b : a;
                        Vec4 c;
                        f32 s = 0;

                        closestOnSegment(q, v0, v1, &c, &s);
                        if (!nearlyEqual(c, q, kEps)) {
                            pts[*count] = c;
                            ++*count;
                        }
                    }
                } else {
                    f32 s = 0;
                    closestOnSegment(a, v0, v1, &pts[0], &s);
                    closestOnSegment(b, v0, v1, &pts[1], &s);
                    *count = 2;
                }
            }
        }

        if (*count == 2) return true;
    }

    return false;
}

// 0x44F100: failing that, a border edge (no neighbour) within 30° of the segment that it
// overlaps is the sub-segment
bool borderEdge(const NavMesh& mesh, u16 tri, const Vec4 v[3], const Vec4& a, const Vec4& b, const Vec4& dir, f32 len,
                Vec4* p0, Vec4* p1) {
    for (int e = 0; e < 3; e++) {
        u16 neighbourMesh = 0xFFFF, neighbourTri = 0xFFFF;
        mesh.neighbour(tri, u32(e), &neighbourMesh, &neighbourTri);  // vt+0x70
        if (neighbourTri != 0xFFFF) continue;
        const Vec4 v0 = v[e], v1 = v[(e + 1) % 3];
        const Vec4 ed = v1 - v0;
        const f32 elen = std::sqrt(dot(ed, ed));
        const Vec4 edir = ed / Vec4{elen, elen, elen, elen};

        if (bits(0x3f5db3d7) > std::fabs(dot(dir, edir))) continue;
        if (segmentsOverlap(a, b, v0, v1, len, elen)) {
            *p0 = v0;
            *p1 = v1;
            return true;
        }
    }

    return false;
}

// 0x402ED0 + 0x402CC0: the box's axes, the rows of a matrix whose second row is the direction and
// whose third starts as the up axis (or, along it, a diagonal), made orthonormal
void boxAxes(const Vec4& dir, Vec4 axis[3]) {
    Vec4 up{0, 0, 1, 0};
    if (!(0.0001f < std::fabs(std::fabs(dir.z) - std::fabs(up.z)))) {
        const f32 m = 0.0f > dir.z ? bits(0x3f3504f3) : bits(0xbf3504f3);
        up = {0, m, bits(0x3f3504f3), 0};
    }

    const Vec4 y = normalizeNewton(dir);
    const Vec4 x = normalizeNewton(cross(y, up));
    const Vec4 z = normalizeNewton(cross(x, y));

    axis[0] = x;
    axis[1] = y;
    axis[2] = z;
}

void segmentBox(const Vec4& start, const Vec4& dir, f32 len, f32 radius, BoxQuery* q) {
    const f32 least = bits(0x3d4ccccc);  // 0xD25088, 0.05 rounded down
    const f32 length = len > least ? len : least;
    const f32 width = radius > least ? radius : least;
    const f32 half = length * 0.5f;

    q->centre = dir * half + start;
    q->half = {width, half, width, 0};
    boxAxes(dir, q->axis);
    for (int i = 0; i < 3; i++) q->axis[i] = normalizeNewton(q->axis[i]);  // 0x405500
}

}  // namespace LyN::Pilot
