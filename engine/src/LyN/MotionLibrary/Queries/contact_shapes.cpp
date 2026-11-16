#include "MotionLibrary/Queries/contact_shapes.h"

#include <bit>

#include "MotionLibrary/Collision/collide_capsule_hull.h"
#include "MotionLibrary/Collision/gjk_box_segment.h"
#include "MotionLibrary/Collision/gjk_hull.h"
#include "MotionLibrary/Collision/gjk_sides.h"
#include "MotionLibrary/Queries/contact_box.h"
#include "MotionLibrary/Queries/contact_mesh.h"
#include "MotionLibrary/Queries/contact_polytope.h"
#include "MotionLibrary/Queries/contact_round.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

namespace LyN::MotionLibrary {

namespace {

// A capsule target as the GJK's A side: its axis from (0, h, 0) to (0, −h, 0) (0x8BAED0, 0x8BAFE0)
Gjk::SegmentSide axisOf(const ShapeCapsule& c) {
    return {V4{0.0f, c.halfLength, 0.0f, 0.0f}, V4{0.0f, -c.halfLength, 0.0f, 0.0f}};
}

// 0x8CC470: the hull's face that lies nearest above the point, among those the point is above (the
// least n.p - d above 0, the first of equals; none when the point is inside the hull)
bool nearestFaceAbove(const ShapeConvex& hull, V4 p, u32& face) {
    const Polytope& poly = hull.polytope();
    f32 best = std::bit_cast<f32>(0x7F7FFFFFu);
    bool found = false;

    for (u32 i = 0; i < poly.faceCount; i++) {
        const V4 n = V4::from(poly.faces[i].normal);
        const V4 prod = n * p;
        const f32 dist = ((prod.y + prod.x) + prod.z) - poly.faces[i].offset;

        if (!(0.0f < dist)) continue;
        if (dist < best) {
            best = dist;
            face = i;
            found = true;
        }
    }

    return found;
}

// The face as the polytope routines take it: its plane and its sides' planes in the hull's own frame
struct HullFace {
    V4 plane;
    std::vector<V4> sides;
};

HullFace hullFaceOf(const ShapeConvex& hull, u32 face) {
    const PolytopeFace& pf = hull.polytope().faces[face];
    HullFace f;
    f.plane = {pf.normal.x, pf.normal.y, pf.normal.z, pf.offset};
    for (const ClipPlane& c : hullFaceSidePlanes(hull, face, Frame{})) f.sides.push_back({c.n.x, c.n.y, c.n.z, c.d});

    return f;
}

}  // namespace

void contactsSphere(const Shape& target, V4 centre, f32 radius, const CastMotion& motion, std::vector<Contact>& out) {
    (void)motion;
    const Gjk::PointSide b{centre};
    Contact c;
    switch (target.type()) {
        case Shape::kSphere: {  // 0x8C7010 -> 0x8BC7A0 (the distance 0x8A3760)
            const Gjk::PointSide a{V4{}};
            if (roundContact(Gjk::distance(a, b, 16), static_cast<const ShapeSphere&>(target).radius, radius, c))
                out.push_back(c);
            return;
        }
        case Shape::kCapsule: {  // 0x8BAED0 -> 0x8BD5D0 (0x8AF150)
            const auto& cap = static_cast<const ShapeCapsule&>(target);
            if (roundContact(Gjk::distance(axisOf(cap), b, 16), cap.radius, radius, c)) out.push_back(c);
            return;
        }
        case Shape::kBox: {  // 0x8BA990: the face of the box under the centre and the ray against it
            const Vec3 e = static_cast<const ShapeBox&>(target).halfExtents;
            const V4 he{e.x, e.y, e.z, 0.0f};
            const BoxFace face = boxFace(centre, he);

            sphereAgainstFace(motion, centre, face.sides, face.count, boxFacePlane(face.normal, he), radius, out);
            return;
        }
        case Shape::kConvex: {  // 0x8BB330: the nearest face above the centre and the ray against it
            const auto& hull = static_cast<const ShapeConvex&>(target);
            u32 face;
            if (!nearestFaceAbove(hull, centre, face)) return;
            const HullFace f = hullFaceOf(hull, face);
            sphereAgainstFace(motion, centre, f.sides.data(), u32(f.sides.size()), f.plane, radius, out);

            return;
        }
        case Shape::kTriMesh:  // 0x8C1E70
            contactsSphereMesh(static_cast<const ShapeMesh&>(target), centre, radius, motion, out);
            return;
        default:
            return;  // (a heightfield, 0x8BDC90, has no shape in the data)
    }
}

void contactsCapsule(const Shape& target, V4 p0, V4 p1, f32 radius, const CastMotion& motion,
                     std::vector<Contact>& out) {
    (void)motion;
    const Gjk::SegmentSide b{p0, p1};
    Contact c;
    switch (target.type()) {
        case Shape::kSphere: {  // 0x8C7070 -> 0x8BCD50 (0x8A81A0)
            const Gjk::PointSide a{V4{}};
            if (roundContact(Gjk::distance(a, b, 16), static_cast<const ShapeSphere&>(target).radius, radius, c))
                out.push_back(c);
            return;
        }
        case Shape::kCapsule: {  // 0x8BAFE0 -> 0x8BD040 (0x8AA580)
            const auto& cap = static_cast<const ShapeCapsule&>(target);
            if (roundContact(Gjk::distance(axisOf(cap), b, 16), cap.radius, radius, c)) out.push_back(c);
            return;
        }
        case Shape::kBox: {  // 0x8BAB70: the face under the axis' middle, the axis clipped to it; failing
                            // that the GJK distance of the box and the axis (0x8BBD50, 0x899D40)
            const Vec3 e = static_cast<const ShapeBox&>(target).halfExtents;
            const V4 he{e.x, e.y, e.z, 0.0f};
            const V4 mid = (p0 + p1) / V4::splat(2.0f);
            const BoxFace face = boxFace(mid, he);

            if (segmentAgainstFace(motion, p0, p1, face.sides, face.count, boxFacePlane(face.normal, he), radius, out))
                return;
            const V4 seg[2] = {p0, p1};
            if (roundContact(gjkBoxSegment(Frame{}, he, seg, 16), 0.0f, radius, c)) out.push_back(c);

            return;
        }
        case Shape::kConvex: {  // 0x8BB500: the nearest face above the axis' middle, the axis clipped to it;
            // failing that the GJK distance of the hull and the axis (0x8BC4D0, 0x8A1220)
            const auto& hull = static_cast<const ShapeConvex&>(target);
            const V4 mid = (p0 + p1) / V4::splat(2.0f);
            u32 face;

            if (!nearestFaceAbove(hull, mid, face)) return;
            const HullFace f = hullFaceOf(hull, face);
            if (segmentAgainstFace(motion, p0, p1, f.sides.data(), u32(f.sides.size()), f.plane, radius, out)) return;
            const V4 seg[2] = {p0, p1};
            if (roundContact(gjkHullSegment(Frame{}, hull, seg, 16), 0.0f, radius, c)) out.push_back(c);

            return;
        }
        case Shape::kTriMesh:  // 0x8C22E0
            contactsCapsuleMesh(static_cast<const ShapeMesh&>(target), p0, p1, radius, motion, out);
            return;
        default:
            return;
    }
}

void contactsBox(const Shape& target, const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out) {
    // The box is the GJK's B side: its axes as a frame at the centre, its half extents
    const Gjk::BoxSide b{Frame{box.x, box.y, box.z, box.centre}, box.halfExtents};
    Contact c;
    switch (target.type()) {
        case Shape::kSphere: {  // 0x8C6FB0 -> 0x8BCA60 (the distance 0x8A5AB0), the cast's own radius 0
            const Gjk::PointSide a{V4{}};
            if (roundContact(Gjk::distance(a, b, 16), static_cast<const ShapeSphere&>(target).radius, 0.0f, c))
                out.push_back(c);
            return;
        }
        case Shape::kCapsule: {  // 0x8BADC0 -> 0x8BD300 (0x8ACA10)
            const auto& cap = static_cast<const ShapeCapsule&>(target);
            if (roundContact(Gjk::distance(axisOf(cap), b, 16), cap.radius, 0.0f, c)) out.push_back(c);
            return;
        }
        case Shape::kBox: {  // 0x8BA730: the face of the target under the cast box's centre and the box's
            // silhouette edges against it; failing that the GJK distance of the two
            // (0x8BB890, 0x894C60)
            const Vec3 e = static_cast<const ShapeBox&>(target).halfExtents;
            const V4 he{e.x, e.y, e.z, 0.0f};
            const BoxFace face = boxFace(box.centre, he);

            if (boxAgainstFace(motion, box, face.normal, face.sides, face.count, boxFacePlane(face.normal, he), 0.0f,
                               out) != 0)
                return;
            const Gjk::BoxSide a{Frame{}, he};
            if (roundContact(Gjk::distance(a, b, 16), 0.0f, 0.0f, c)) out.push_back(c);

            return;
        }
        case Shape::kConvex: {  // 0x8BB0F0: the nearest face above the box's centre and the silhouette
            // edges against it; failing that the GJK distance (0x8BC010, 0x89C490)
            const auto& hull = static_cast<const ShapeConvex&>(target);
            u32 face;
            if (!nearestFaceAbove(hull, box.centre, face)) return;
            const HullFace f = hullFaceOf(hull, face);
            if (boxAgainstFace(motion, box, f.plane.masked(), f.sides.data(), u32(f.sides.size()), f.plane, 0.0f,
                               out) != 0)
                return;
            const Gjk::HullSide a{Frame{}, &hull};
            if (roundContact(Gjk::distance(a, b, 16), 0.0f, 0.0f, c)) out.push_back(c);

            return;
        }
        case Shape::kTriMesh:  // 0x8C1A00
            contactsBoxMesh(static_cast<const ShapeMesh&>(target), box, motion, out);
            return;
        default:
            return;  // (a heightfield, 0x8BD8D0, has no shape in the data)
    }
}

}  // namespace LyN::MotionLibrary
