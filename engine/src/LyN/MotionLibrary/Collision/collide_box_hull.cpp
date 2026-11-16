#include "MotionLibrary/Collision/collide_box_hull.h"

#include "MotionLibrary/Collision/box_polytope.h"
#include "MotionLibrary/Collision/polytope_contacts.h"
#include "MotionLibrary/Collision/polytope_sat.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"

namespace LyN::MotionLibrary {

u32 collideBoxHull(const CollisionPair& pair, Contact* out, u32 max) {
    // 0x92CD00
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);
    const BoxPolytope boxPoly(box.halfExtents);
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);
    const SatResult axis = querySat(fa, boxPoly.polytope, fb, hull.polytope(), pair.edgeAxes);

    return polytopeContacts(out, max, fa, boxPoly.polytope, fb, hull.polytope(), axis, pair.patchFilter);
}

}  // namespace LyN::MotionLibrary
