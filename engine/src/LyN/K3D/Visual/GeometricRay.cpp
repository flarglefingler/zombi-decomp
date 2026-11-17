// Built with -ffp-contract=off (CMakeLists.txt): every product and sum is rounded on its own, like the
// exe's SSE code, so a hit comes out to the last bit.
#include "K3D/Visual/GeometricRay.h"

#include <algorithm>
#include <cmath>

// The ray cast of K3D_geometric (b_RayCast, 0x512940), transcribed with the exe's operation order:
//   RayRecord::start   the record of a ray of a given length (0x63D130)
//   GeometricRay       the mesh's triangles, points, octree and bounding box, and its casts: the ray into the mesh's
//                      space, the bounding volume, the triangle the last cast hit, then the octree's walk
//                      (0x512310, leaves 0x5135F0) or every triangle, each through 0x513080 (0xB772E0)
// Was: geometric_ray.h / geometric_ray.cpp. Specified in docs/formats/physics.md (Geometry ray); checked against the
// exe's own code by tools/geo_ray_golden.py (zd_physics --geo-ray-check).

namespace LyN::K3D {

using Gear::Vec3;

namespace {

constexpr f32 kNodeQuantum = 0.003921568859368563f;       // DAT_00C6A7B0, 1/255 as the exe stores it
constexpr f32 kMinDeterminant = 1.0000000116860974e-07f;  // DAT_00D0E3D4: below it a triangle is edge-on to the ray

// The stored bounding volume's kind (GpuMesh::boundsType): its box is the centre minus and plus the half size
// (0xB70BA0), its sphere's the centre minus and plus the radius (0xB66A90)
constexpr u32 kBoundsTypeSphere = 0;
constexpr u32 kBoundsTypeBox = 1;

// An octree node's info (0x512290): the low bits say how many children it has (0 a leaf, 1, 2, 3: 2, 4, 8 of them),
// the rest is the index of the first
constexpr u32 kNodeKindMask = 3;
constexpr u32 kNodeChildShift = 2;

// The scratch bitset of the triangles a cast has tested (DAT_00D93CA0 + 0x308): bit `index` of 32-bit words
constexpr u32 kVisitedWordShift = 5;
constexpr u32 kVisitedBitMask = 31;

// 0x5120D0 and 0x493DE0: the least and the greatest of three
f32 least(f32 first, f32 second, f32 third) {
    f32 result = (second - first >= 0.0f) ? first : second;
    return (third - result < 0.0f) ? third : result;
}

f32 greatest(f32 first, f32 second, f32 third) {
    f32 result = (first - second >= 0.0f) ? first : second;
    return (result - third >= 0.0f) ? result : third;
}

// 0xB77700: the segment o + t·d, t from 0 to `length`, against the box lo..hi (inclusive). Whether the
// origin is inside it or the segment enters through a face.
bool segmentTouchesBox(Vec3 segmentOrigin, Vec3 segmentStep, Vec3 boxLow, Vec3 boxHigh, f32 length) {
    const f32 origin[3] = {segmentOrigin.x, segmentOrigin.y, segmentOrigin.z};
    const f32 step[3] = {segmentStep.x, segmentStep.y, segmentStep.z};
    const f32 low[3] = {boxLow.x, boxLow.y, boxLow.z};
    const f32 high[3] = {boxHigh.x, boxHigh.y, boxHigh.z};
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

        const f32 point = t * step[i] + origin[i];
        if (point < low[i] || high[i] < point) return false;
    }

    return true;
}

}  // namespace

RayRecord RayRecord::start(u32 flags, Vec3 vector) {
    RayRecord record;
    record.flags = flags;
    record.distance = std::sqrt(LyN::Math::lengthSq(vector));

    return record;
}

// What 0x512940 keeps on its stack and hands 0x513080 and the octree walk
struct GeometricRay::Context {
    const LyN::Math::TrMatrix* matrix = nullptr;   // +0x38
    const LyN::Math::TrMatrix* inverse = nullptr;  // +0x3C
    Vec3 origin;                                   // +0x04: the ray in the mesh's space
    Vec3 direction;                                // +0x08: the direction unit
    f32 length = 0;                                // +0x10: what is left of it
    RayRecord* ray = nullptr;                      // +0x2C
    bool hit = false;                              // +0x4C
    u32 element = 0;                               // +0x24: the triangle under test
    u32 triangle = 0;                              // +0x28
    const Vec3* v0 = nullptr;                      // +0x40, +0x44, +0x48
    const Vec3* v1 = nullptr;
    const Vec3* v2 = nullptr;
    std::vector<u32> visited;  // the scratch bitset of DAT_00D93CA0 + 0x308
};

GeometricRay::GeometricRay(const GeometricMesh& mesh) {
    points_ = mesh.points;
    for (const LyN::K3D::Element& element : mesh.elements) {
        Part part;
        for (const Triangle& triangle : element.triangles) {
            part.triangles.push_back({triangle.point[0], triangle.point[1], triangle.point[2]});
        }

        part.tags = element.faceTags;
        triangleCount_ += u32(part.triangles.size());
        hasTags_ = hasTags_ || !part.tags.empty();
        elements_.push_back(std::move(part));
    }

    octree_ = mesh.octree;

    // The bounding volume's box: the stored one (vt+0x2C of the box, 0xB70BA0: centre minus and plus the
    // half size; of the sphere, 0xB66A90: minus and plus the radius). A mesh without a stored one gets its
    // points' box, which any volume around the triangles agrees with here (a ray the box refuses misses
    // every triangle).
    if (mesh.hasGpu && mesh.gpu.boundsType == kBoundsTypeBox) {
        boxMin_ = mesh.gpu.boundsCenter - mesh.gpu.boundsHalf;
        boxMax_ = mesh.gpu.boundsCenter + mesh.gpu.boundsHalf;
    } else if (mesh.hasGpu && mesh.gpu.boundsType == kBoundsTypeSphere) {
        const Vec3 radius{mesh.gpu.boundsRadius, mesh.gpu.boundsRadius, mesh.gpu.boundsRadius};
        boxMin_ = mesh.gpu.boundsCenter - radius;
        boxMax_ = mesh.gpu.boundsCenter + radius;
    } else if (!mesh.points.empty()) {
        boxMin_ = boxMax_ = mesh.points[0];
        for (const Vec3& point : mesh.points) {
            boxMin_ = {std::min(boxMin_.x, point.x), std::min(boxMin_.y, point.y), std::min(boxMin_.z, point.z)};
            boxMax_ = {std::max(boxMax_.x, point.x), std::max(boxMax_.y, point.y), std::max(boxMax_.z, point.z)};
        }
    }
}

u32 GeometricRay::triangleTag(u32 element, u32 triangle) const {
    if (!hasTags_ || element >= elements_.size()) return 0;

    const Part& part = elements_[element];
    return triangle < part.tags.size() ? part.tags[triangle] : 0;
}

// 0x513080: the triangle c.v0, c.v1, c.v2 against the ray: the bounds of the segment first, then 0xB772E0's
// intersection; a hit shorter than what is left of the ray is kept
bool GeometricRay::testTriangle(Context& context) const {
    const Vec3 v0 = *context.v0;
    const Vec3 v1 = *context.v1;
    const Vec3 v2 = *context.v2;
    RayRecord& ray = *context.ray;
    const Vec3 origin = context.origin;
    const Vec3 direction = context.direction;

    // the normal (v1 - v0) x (v2 - v0), not unit
    const f32 edge1X = v1.x - v0.x;
    const f32 edge1Y = v1.y - v0.y;
    const f32 edge1Z = v1.z - v0.z;
    const f32 edge2X = v2.x - v0.x;
    const f32 edge2Y = v2.y - v0.y;
    const f32 edge2Z = v2.z - v0.z;
    Vec3 normal;

    normal.x = edge2Z * edge1Y - edge2Y * edge1Z;
    normal.y = edge2X * edge1Z - edge2Z * edge1X;
    normal.z = edge2Y * edge1X - edge2X * edge1Y;

    // back faces (the ray along the normal) are skipped unless the record's bit 1 says to hit them
    if ((ray.flags & RayRecord::kBackFacesHit) == 0) {
        const f32 along = (direction.y * normal.y + direction.x * normal.x) + direction.z * normal.z;
        if (0.0f < along) return false;
    }

    // the segment's end
    const f32 reach = context.length;
    const Vec3 end{origin.x + direction.x * reach, origin.y + direction.y * reach, origin.z + direction.z * reach};

    // the segment against the triangle's bounds, an axis at a time: the origin and the end must not both
    // lie beyond the same side
    const f32 originAxes[3] = {origin.x, origin.y, origin.z};
    const f32 endAxes[3] = {end.x, end.y, end.z};
    const f32 directionAxes[3] = {direction.x, direction.y, direction.z};
    const f32 vertex0Axes[3] = {v0.x, v0.y, v0.z};
    const f32 vertex1Axes[3] = {v1.x, v1.y, v1.z};
    const f32 vertex2Axes[3] = {v2.x, v2.y, v2.z};

    for (int i = 0; i < 3; i++) {
        const f32 low = least(vertex0Axes[i], vertex1Axes[i], vertex2Axes[i]);
        const f32 high = greatest(vertex0Axes[i], vertex1Axes[i], vertex2Axes[i]);
        if (directionAxes[i] <= 0.0f) {
            if (originAxes[i] < low) return false;
            if (high < endAxes[i]) return false;
        } else {
            if (high < originAxes[i]) return false;
            if (endAxes[i] < low) return false;
        }
    }

    // 0xB772E0, Moller and Trumbore: barycentric u and v of the hit and the distance along the ray
    const Vec3 edge1{edge1X, edge1Y, edge1Z};
    const Vec3 edge2{edge2X, edge2Y, edge2Z};
    const Vec3 directionCrossEdge2 = LyN::Math::cross(direction, edge2);
    const f32 determinant =
        (edge1.x * directionCrossEdge2.x + edge1.y * directionCrossEdge2.y) + edge1.z * directionCrossEdge2.z;

    if (!(kMinDeterminant <= determinant || determinant <= -kMinDeterminant)) return false;

    const f32 inverseDeterminant = 1.0f / determinant;
    const Vec3 toOrigin{origin.x - v0.x, origin.y - v0.y, origin.z - v0.z};
    const f32 u = ((toOrigin.x * directionCrossEdge2.x + toOrigin.y * directionCrossEdge2.y) +
                   toOrigin.z * directionCrossEdge2.z) *
                  inverseDeterminant;

    if (u < 0.0f || 1.0f < u) return false;

    const Vec3 toOriginCrossEdge1 = LyN::Math::cross(toOrigin, edge1);
    const f32 v = ((direction.x * toOriginCrossEdge1.x + direction.y * toOriginCrossEdge1.y) +
                   direction.z * toOriginCrossEdge1.z) *
                  inverseDeterminant;

    if (v < 0.0f || 1.0f < u + v) return false;

    const f32 distance =
        ((edge2.x * toOriginCrossEdge1.x + edge2.y * toOriginCrossEdge1.y) + edge2.z * toOriginCrossEdge1.z) *
        inverseDeterminant;

    if (!(0.0f <= distance)) return false;

    // the hit point in the mesh's space: v1 u + v2 v + v0 (1 - u - v)
    const f32 w = (1.0f - u) - v;
    Vec3 local{v1.x * u, v1.y * u, v1.z * u};
    local = {local.x + v2.x * v, local.y + v2.y * v, local.z + v2.z * v};
    local = {local.x + v0.x * w, local.y + v0.y * w, local.z + v0.z * w};

    if (!(distance < context.length)) return false;

    // the hit: its distance, position and normal in the world, the triangle
    ray.distance = distance;
    ray.position = LyN::Math::mulPoint(*context.matrix, local);
    ray.normal = LyN::Math::normalized(LyN::Math::mulVector(*context.matrix, normal));
    ray.element = context.element;
    ray.triangle = context.triangle;

    if (context.matrix->scaled()) {
        // a scaled transform: the distance is measured again in world units, and what is left of the
        // ray in the mesh's space follows from it
        const Vec3 along{direction.x * distance, direction.y * distance, direction.z * distance};
        const Vec3 world = LyN::Math::mulVector(*context.matrix, along);
        const f32 worldDistance = std::sqrt((world.x * world.x + world.y * world.y) + world.z * world.z);

        ray.distance = worldDistance;
        const Vec3 back = LyN::Math::mulVector(
            *context.inverse, {direction.x * worldDistance, direction.y * worldDistance, direction.z * worldDistance});
        context.length = std::sqrt((back.y * back.y + back.x * back.x) + back.z * back.z);

        return true;
    }

    context.length = ray.distance;
    return true;
}

// 0x5135F0: a leaf's triangles, each list's elements in the order the leaf has them; a triangle reached by
// several leaves is tested once (the scratch bitset). True when a hit ends the cast (the record's bit 0).
bool GeometricRay::walkLeaf(u32 node, Context& context) const {
    const Octree::Node& leaf = octree_.nodes[node];
    for (const Octree::List& list : leaf.lists) {
        if (list.element >= elements_.size()) continue;

        // the global index of the element's first triangle: the counts of those before it
        u32 first = 0;
        for (u32 earlier = 0; earlier < list.element; earlier++) first += u32(elements_[earlier].triangles.size());

        const Part& element = elements_[list.element];
        for (u16 triangle : list.triangles) {
            const u32 bit = first + triangle;
            if (context.visited[bit >> kVisitedWordShift] & (1u << (bit & kVisitedBitMask))) continue;

            context.visited[bit >> kVisitedWordShift] |= 1u << (bit & kVisitedBitMask);
            if (triangle >= element.triangles.size()) continue;

            const std::array<u16, 3>& corners = element.triangles[triangle];
            context.v0 = &points_[corners[0]];
            context.v1 = &points_[corners[1]];
            context.v2 = &points_[corners[2]];
            context.element = list.element;
            context.triangle = triangle;

            if (testTriangle(context)) {
                context.hit = true;
                if (context.ray->flags & RayRecord::kFirstHitEnds) return true;
            }
        }
    }

    return false;
}

// 0x512310: a node whose box the ray touches: a leaf's triangles, or its 2, 4 or 8 children in order
void GeometricRay::walkNode(u32 index, Context& context) const {
    if (index >= octree_.nodes.size()) return;

    const Octree::Node& node = octree_.nodes[index];

    // the node's box: the octree's, by the quantised bytes
    const Vec3 treeMin = octree_.min;
    const Vec3 treeMax = octree_.max;
    const Vec3 boxMin{(treeMax.x - treeMin.x) * f32(node.qmin[0]) * kNodeQuantum + treeMin.x,
                      (treeMax.y - treeMin.y) * f32(node.qmin[1]) * kNodeQuantum + treeMin.y,
                      (treeMax.z - treeMin.z) * f32(node.qmin[2]) * kNodeQuantum + treeMin.z};
    const Vec3 boxMax{(treeMax.x - treeMin.x) * f32(node.qmax[0]) * kNodeQuantum + treeMin.x,
                      (treeMax.y - treeMin.y) * f32(node.qmax[1]) * kNodeQuantum + treeMin.y,
                      (treeMax.z - treeMin.z) * f32(node.qmax[2]) * kNodeQuantum + treeMin.z};

    if (!segmentTouchesBox(context.origin, context.direction, boxMin, boxMax, context.length)) return;

    if (walkLeaf(index, context)) return;

    // 0x512290: the children of a node whose low info bits are 1, 2 or 3 (2, 4, 8 of them from info >> 2)
    const u32 kind = node.info & kNodeKindMask;
    if (kind == 0) return;

    const u32 count = 1u << kind;
    const u32 first = node.info >> kNodeChildShift;
    for (u32 i = 0; i < count; i++) walkNode(first + i, context);
}

bool GeometricRay::cast(const LyN::Math::TrMatrix& matrix, Vec3 origin, Vec3 direction, RayRecord& ray) const {
    const LyN::Math::TrMatrix inverse = LyN::Math::invert(matrix);  // 0x48F550 copies the matrix, 0x4E3CC0 inverts it

    Context context;
    context.matrix = &matrix;
    context.inverse = &inverse;
    context.ray = &ray;

    // the ray into the mesh's space: the origin as a point, the direction made unit
    context.origin = LyN::Math::mulPoint(inverse, origin);
    const Vec3 turned = LyN::Math::mulVector(inverse, direction);
    context.direction = LyN::Math::normalized(turned);

    // the length: the record's, in the mesh's space too when the transform scales
    context.length = ray.distance;
    if (matrix.scaled()) {
        const Vec3 span{direction.x * ray.distance, direction.y * ray.distance, direction.z * ray.distance};
        const Vec3 local = LyN::Math::mulVector(inverse, span);
        context.length = std::sqrt((local.y * local.y + local.x * local.x) + local.z * local.z);
    }

    // the bounding volume first
    if (!segmentTouchesBox(context.origin, context.direction, boxMin_, boxMax_, context.length)) return false;

    // then the triangle the last cast hit
    bool hit = false;
    if (ray.cachedElement != RayRecord::kNone && ray.cachedElement < elements_.size() &&
        ray.cachedTriangle < elements_[ray.cachedElement].triangles.size()) {
        const std::array<u16, 3>& corners = elements_[ray.cachedElement].triangles[ray.cachedTriangle];
        context.v0 = &points_[corners[0]];
        context.v1 = &points_[corners[1]];
        context.v2 = &points_[corners[2]];
        context.element = ray.cachedElement;
        context.triangle = ray.cachedTriangle;

        if (testTriangle(context)) {
            hit = true;
            if (ray.flags & RayRecord::kFirstHitEnds) return true;
        }
    }

    ray.cachedElement = RayRecord::kNone;
    ray.cachedTriangle = RayRecord::kNone;

    // the octree when the mesh has one (every triangle once, by its leaves' order), else every triangle
    if (!octree_.nodes.empty()) {
        context.visited.assign(size_t(triangleCount_ >> kVisitedWordShift) + 1, 0u);
        walkNode(0, context);
        return hit || context.hit;
    }

    for (u32 elementIndex = 0; elementIndex < elements_.size(); elementIndex++) {
        const Part& element = elements_[elementIndex];
        for (u32 i = 0; i < element.triangles.size(); i++) {
            const std::array<u16, 3>& corners = element.triangles[i];
            context.v0 = &points_[corners[0]];
            context.v1 = &points_[corners[1]];
            context.v2 = &points_[corners[2]];
            context.element = elementIndex;
            context.triangle = i;

            if (testTriangle(context)) {
                hit = true;
                if (ray.flags & RayRecord::kFirstHitEnds) return true;
            }
        }
    }

    return hit;
}

}  // namespace LyN::K3D
