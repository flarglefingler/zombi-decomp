#include "MotionLibrary/Collision/collide_hull_hull.h"

#include "MotionLibrary/Collision/polytope_contacts.h"
#include "MotionLibrary/Collision/polytope_sat.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"

namespace LyN::MotionLibrary {

u32 collideHullHull(const CollisionPair& pair, Contact* out, u32 max) {
    // 0x92F250
    const Polytope& a = static_cast<const ShapeConvex&>(*pair.shapeA).polytope();
    const Polytope& b = static_cast<const ShapeConvex&>(*pair.shapeB).polytope();
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);
    const SatResult axis = querySat(fa, a, fb, b, pair.edgeAxes);

    return polytopeContacts(out, max, fa, a, fb, b, axis, pair.patchFilter);
}

}  // namespace LyN::MotionLibrary
