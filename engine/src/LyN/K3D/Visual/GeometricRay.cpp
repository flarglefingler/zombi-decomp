// Built with -ffp-contract=off (CMakeLists.txt): every product and sum is rounded on its own, like the
// exe's SSE code, so a hit comes out to the last bit.
#include "K3D/Visual/GeometricRay.h"

#include <algorithm>
#include <cmath>

namespace LyN::K3D {

using Gear::Vec3;

namespace {

constexpr f32 kNodeQuantum = 0.003921568859368563f;       // DAT_00C6A7B0, 1/255 as the exe stores it
constexpr f32 kMinDeterminant = 1.0000000116860974e-07f;  // DAT_00D0E3D4: below it a triangle is edge-on to the ray
constexpr u32 kNone = 0xFFFFFFFF;

// 0x5120D0 and 0x493DE0: the least and the greatest of three
f32 least(f32 a, f32 b, f32 c) {
    f32 m = (b - a >= 0.0f) ? a : b;
    return (c - m < 0.0f) ? c : m;
}

f32 greatest(f32 a, f32 b, f32 c) {
    f32 m = (a - b >= 0.0f) ? a : b;
    return (m - c >= 0.0f) ? m : c;
}

// 0xB77700: the segment o + t·d, t from 0 to `length`, against the box lo..hi (inclusive). Whether the
// origin is inside it or the segment enters through a face.
bool segmentTouchesBox(Vec3 o, Vec3 d, Vec3 lo, Vec3 hi, f32 length) {
    const f32 origin[3] = {o.x, o.y, o.z};
    const f32 step[3] = {d.x, d.y, d.z};
    const f32 low[3] = {lo.x, lo.y, lo.z};
    const f32 high[3] = {hi.x, hi.y, hi.z};
    f32 plane[3] = {0, 0, 0};
    int side[3];  // 2 within the slab, 1 below it, 0 above it
    bool inside = true;

    for (int i = 0; i < 3; i++) {
        if (low[i] <= origin[i]) {
            if (origin[i] <= high[i]) {
                side[i] = 2;
            } else {
                side[i] = 0;
                plane[i] = high[i];
                inside = false;
            }
        } else {
            side[i] = 1;
            plane[i] = low[i];
            inside = false;
        }
    }

    if (inside) return true;

    // the face the ray enters through: the farthest of the slab entries
    int axis = 0;
    f32 t = (side[0] == 2 || step[0] == 0.0f) ? -1.0f : (plane[0] - origin[0]) / step[0];
    for (int i = 1; i < 3; i++) {
        if (side[i] == 2 || step[i] == 0.0f) continue;
        const f32 entry = (plane[i] - origin[i]) / step[i];
        if (t < entry) {
            axis = i;
            t = entry;
        }
    }

    if (t < 0.0f || length < t) return false;

    // and the point on it must lie within the box
    for (int i = 0; i < 3; i++) {
        if (axis == i) continue;
        const f32 p = t * step[i] + origin[i];
        if (p < low[i] || high[i] < p) return false;
    }

    return true;
}

}  // namespace

RayRecord RayRecord::start(u32 flags, Vec3 vector) {
    RayRecord r;
    r.flags = flags;
    r.distance = std::sqrt(LyN::Math::lengthSq(vector));
    return r;
}

// What 0x512940 keeps on its stack and hands 0x513080 and the octree walk
struct GeometricRay::Context {
    const LyN::Math::TrMatrix* matrix = nullptr;   // +0x38
    const LyN::Math::TrMatrix* inverse = nullptr;  // +0x3C
    Vec3 origin, direction;                  // +0x04, +0x08: the ray in the mesh's space, the direction unit
    f32 length = 0;                          // +0x10: what is left of it
    RayRecord* ray = nullptr;                // +0x2C
    bool hit = false;                        // +0x4C
    u32 element = 0, triangle = 0;           // +0x24, +0x28: the triangle under test
    const Vec3* v0 = nullptr;                // +0x40, +0x44, +0x48
    const Vec3* v1 = nullptr;
    const Vec3* v2 = nullptr;
    std::vector<u32> visited;                // the scratch bitset of DAT_00D93CA0 + 0x308
};

GeometricRay::GeometricRay(const GeometricMesh& mesh) {
    points_ = mesh.points;
    for (const LyN::K3D::Element& e : mesh.elements) {
        Part out;
        for (const Triangle& t : e.triangles) out.triangles.push_back({t.point[0], t.point[1], t.point[2]});
        out.tags = e.faceTags;
        triangleCount_ += u32(out.triangles.size());
        hasTags_ = hasTags_ || !out.tags.empty();
        elements_.push_back(std::move(out));
    }

    octree_ = mesh.octree;

    // The bounding volume's box: the stored one (vt+0x2C of the box, 0xB70BA0: centre minus and plus the
    // half size; of the sphere, 0xB66A90: minus and plus the radius). A mesh without a stored one gets its
    // points' box, which any volume around the triangles agrees with here (a ray the box refuses misses
    // every triangle).
    if (mesh.hasGpu && mesh.gpu.boundsType == 1) {
        boxMin_ = mesh.gpu.boundsCenter - mesh.gpu.boundsHalf;
        boxMax_ = mesh.gpu.boundsCenter + mesh.gpu.boundsHalf;
    } else if (mesh.hasGpu && mesh.gpu.boundsType == 0) {
        const Vec3 r{mesh.gpu.boundsRadius, mesh.gpu.boundsRadius, mesh.gpu.boundsRadius};
        boxMin_ = mesh.gpu.boundsCenter - r;
        boxMax_ = mesh.gpu.boundsCenter + r;
    } else if (!mesh.points.empty()) {
        boxMin_ = boxMax_ = mesh.points[0];
        for (const Vec3& p : mesh.points) {
            boxMin_ = {std::min(boxMin_.x, p.x), std::min(boxMin_.y, p.y), std::min(boxMin_.z, p.z)};
            boxMax_ = {std::max(boxMax_.x, p.x), std::max(boxMax_.y, p.y), std::max(boxMax_.z, p.z)};
        }
    }
}

u32 GeometricRay::triangleTag(u32 element, u32 triangle) const {
    if (!hasTags_ || element >= elements_.size()) return 0;
    const Part& e = elements_[element];
    return triangle < e.tags.size() ? e.tags[triangle] : 0;
}

// 0x513080: the triangle c.v0, c.v1, c.v2 against the ray: the bounds of the segment first, then 0xB772E0's
// intersection; a hit shorter than what is left of the ray is kept
bool GeometricRay::testTriangle(Context& c) const {
    const Vec3 v0 = *c.v0, v1 = *c.v1, v2 = *c.v2;
    RayRecord& ray = *c.ray;
    const Vec3 o = c.origin;
    const Vec3 d = c.direction;

    // the normal (v1 - v0) x (v2 - v0), not unit
    const f32 e1x = v1.x - v0.x, e1y = v1.y - v0.y, e1z = v1.z - v0.z;
    const f32 e2x = v2.x - v0.x, e2y = v2.y - v0.y, e2z = v2.z - v0.z;
    Vec3 n;

    n.x = e2z * e1y - e2y * e1z;
    n.y = e2x * e1z - e2z * e1x;
    n.z = e2y * e1x - e2x * e1y;

    // back faces (the ray along the normal) are skipped unless the record's bit 1 says to hit them
    if ((ray.flags & 2) == 0) {
        const f32 along = (d.y * n.y + d.x * n.x) + d.z * n.z;
        if (0.0f < along) return false;
    }

    // the segment's end
    const f32 reach = c.length;
    const Vec3 end{o.x + d.x * reach, o.y + d.y * reach, o.z + d.z * reach};

    // the segment against the triangle's bounds, an axis at a time: the origin and the end must not both
    // lie beyond the same side
    const f32 oa[3] = {o.x, o.y, o.z};
    const f32 ea[3] = {end.x, end.y, end.z};
    const f32 da[3] = {d.x, d.y, d.z};
    const f32 a[3] = {v0.x, v0.y, v0.z};
    const f32 b[3] = {v1.x, v1.y, v1.z};
    const f32 cc[3] = {v2.x, v2.y, v2.z};

    for (int i = 0; i < 3; i++) {
        const f32 lo = least(a[i], b[i], cc[i]);
        const f32 hi = greatest(a[i], b[i], cc[i]);
        if (da[i] <= 0.0f) {
            if (oa[i] < lo) return false;
            if (hi < ea[i]) return false;
        } else {
            if (hi < oa[i]) return false;
            if (ea[i] < lo) return false;
        }
    }

    // 0xB772E0, Moller and Trumbore: barycentric u and v of the hit and the distance along the ray
    const Vec3 e1{e1x, e1y, e1z};
    const Vec3 e2{e2x, e2y, e2z};
    const Vec3 p = LyN::Math::cross(d, e2);
    const f32 determinant = (e1.x * p.x + e1.y * p.y) + e1.z * p.z;

    if (!(kMinDeterminant <= determinant || determinant <= -kMinDeterminant)) return false;
    const f32 inverseDeterminant = 1.0f / determinant;
    const Vec3 toOrigin{o.x - v0.x, o.y - v0.y, o.z - v0.z};
    const f32 u = ((toOrigin.x * p.x + toOrigin.y * p.y) + toOrigin.z * p.z) * inverseDeterminant;

    if (u < 0.0f || 1.0f < u) return false;
    const Vec3 q = LyN::Math::cross(toOrigin, e1);
    const f32 v = ((d.x * q.x + d.y * q.y) + d.z * q.z) * inverseDeterminant;
    if (v < 0.0f || 1.0f < u + v) return false;
    const f32 distance = ((e2.x * q.x + e2.y * q.y) + e2.z * q.z) * inverseDeterminant;
    if (!(0.0f <= distance)) return false;

    // the hit point in the mesh's space: v1 u + v2 v + v0 (1 - u - v)
    const f32 w = (1.0f - u) - v;
    Vec3 local{v1.x * u, v1.y * u, v1.z * u};
    local = {local.x + v2.x * v, local.y + v2.y * v, local.z + v2.z * v};
    local = {local.x + v0.x * w, local.y + v0.y * w, local.z + v0.z * w};

    if (!(distance < c.length)) return false;

    // the hit: its distance, position and normal in the world, the triangle
    ray.distance = distance;
    ray.position = LyN::Math::mulPoint(*c.matrix, local);
    ray.normal = LyN::Math::normalized(LyN::Math::mulVector(*c.matrix, n));
    ray.element = c.element;
    ray.triangle = c.triangle;
    if (c.matrix->scaled()) {
        // a scaled transform: the distance is measured again in world units, and what is left of the
        // ray in the mesh's space follows from it
        const Vec3 along{d.x * distance, d.y * distance, d.z * distance};
        const Vec3 world = LyN::Math::mulVector(*c.matrix, along);
        const f32 worldDistance = std::sqrt((world.x * world.x + world.y * world.y) + world.z * world.z);

        ray.distance = worldDistance;
        const Vec3 back =
            LyN::Math::mulVector(*c.inverse, {d.x * worldDistance, d.y * worldDistance, d.z * worldDistance});
        c.length = std::sqrt((back.y * back.y + back.x * back.x) + back.z * back.z);
        return true;
    }

    c.length = ray.distance;
    return true;
}

// 0x5135F0: a leaf's triangles, each list's elements in the order the leaf has them; a triangle reached by
// several leaves is tested once (the scratch bitset). True when a hit ends the cast (the record's bit 0).
bool GeometricRay::walkLeaf(u32 node, Context& c) const {
    const Octree::Node& n = octree_.nodes[node];
    for (const Octree::List& list : n.lists) {
        if (list.element >= elements_.size()) continue;

        // the global index of the element's first triangle: the counts of those before it
        u32 first = 0;
        for (u32 e = 0; e < list.element; e++) first += u32(elements_[e].triangles.size());
        const Part& element = elements_[list.element];
        for (u16 triangle : list.triangles) {
            const u32 bit = first + triangle;
            if (c.visited[bit >> 5] & (1u << (bit & 31))) continue;
            c.visited[bit >> 5] |= 1u << (bit & 31);
            if (triangle >= element.triangles.size()) continue;
            const std::array<u16, 3>& t = element.triangles[triangle];
            c.v0 = &points_[t[0]];
            c.v1 = &points_[t[1]];
            c.v2 = &points_[t[2]];
            c.element = list.element;
            c.triangle = triangle;
            if (testTriangle(c)) {
                c.hit = true;
                if (c.ray->flags & 1) return true;
            }
        }
    }

    return false;
}

// 0x512310: a node whose box the ray touches: a leaf's triangles, or its 2, 4 or 8 children in order
void GeometricRay::walkNode(u32 index, Context& c) const {
    if (index >= octree_.nodes.size()) return;
    const Octree::Node& n = octree_.nodes[index];

    // the node's box: the octree's, by the quantised bytes
    const Vec3 lo = octree_.min, hi = octree_.max;
    const Vec3 box0{(hi.x - lo.x) * f32(n.qmin[0]) * kNodeQuantum + lo.x,
                    (hi.y - lo.y) * f32(n.qmin[1]) * kNodeQuantum + lo.y,
                    (hi.z - lo.z) * f32(n.qmin[2]) * kNodeQuantum + lo.z};
    const Vec3 box1{(hi.x - lo.x) * f32(n.qmax[0]) * kNodeQuantum + lo.x,
                    (hi.y - lo.y) * f32(n.qmax[1]) * kNodeQuantum + lo.y,
                    (hi.z - lo.z) * f32(n.qmax[2]) * kNodeQuantum + lo.z};

    if (!segmentTouchesBox(c.origin, c.direction, box0, box1, c.length)) return;

    if (walkLeaf(index, c)) return;

    // 0x512290: the children of a node whose low info bits are 1, 2 or 3 (2, 4, 8 of them from info >> 2)
    const u32 kind = n.info & 3;
    if (kind == 0) return;
    const u32 count = 1u << kind;
    const u32 first = n.info >> 2;
    for (u32 i = 0; i < count; i++) walkNode(first + i, c);
}

bool GeometricRay::cast(const LyN::Math::TrMatrix& matrix, Vec3 origin, Vec3 direction, RayRecord& ray) const {
    const LyN::Math::TrMatrix inverse = LyN::Math::invert(matrix);  // 0x48F550 copies the matrix, 0x4E3CC0 inverts it

    Context c;
    c.matrix = &matrix;
    c.inverse = &inverse;
    c.ray = &ray;

    // the ray into the mesh's space: the origin as a point, the direction made unit
    c.origin = LyN::Math::mulPoint(inverse, origin);
    const Vec3 turned = LyN::Math::mulVector(inverse, direction);
    c.direction = LyN::Math::normalized(turned);

    // the length: the record's, in the mesh's space too when the transform scales
    c.length = ray.distance;
    if (matrix.scaled()) {
        const Vec3 span{direction.x * ray.distance, direction.y * ray.distance, direction.z * ray.distance};
        const Vec3 local = LyN::Math::mulVector(inverse, span);
        c.length = std::sqrt((local.y * local.y + local.x * local.x) + local.z * local.z);
    }

    // the bounding volume first
    if (!segmentTouchesBox(c.origin, c.direction, boxMin_, boxMax_, c.length)) return false;

    // then the triangle the last cast hit
    bool hit = false;
    if (ray.cachedElement != kNone && ray.cachedElement < elements_.size() &&
        ray.cachedTriangle < elements_[ray.cachedElement].triangles.size()) {
        const std::array<u16, 3>& t = elements_[ray.cachedElement].triangles[ray.cachedTriangle];
        c.v0 = &points_[t[0]];
        c.v1 = &points_[t[1]];
        c.v2 = &points_[t[2]];
        c.element = ray.cachedElement;
        c.triangle = ray.cachedTriangle;
        if (testTriangle(c)) {
            hit = true;
            if (ray.flags & 1) return true;
        }
    }

    ray.cachedElement = kNone;
    ray.cachedTriangle = kNone;

    // the octree when the mesh has one (every triangle once, by its leaves' order), else every triangle
    if (!octree_.nodes.empty()) {
        c.visited.assign(size_t(triangleCount_ >> 5) + 1, 0u);
        walkNode(0, c);
        return hit || c.hit;
    }

    for (u32 e = 0; e < elements_.size(); e++) {
        const Part& element = elements_[e];
        for (u32 i = 0; i < element.triangles.size(); i++) {
            const std::array<u16, 3>& t = element.triangles[i];
            c.v0 = &points_[t[0]];
            c.v1 = &points_[t[1]];
            c.v2 = &points_[t[2]];
            c.element = e;
            c.triangle = i;
            if (testTriangle(c)) {
                hit = true;
                if (ray.flags & 1) return true;
            }
        }
    }

    return hit;
}

}  // namespace LyN::K3D
