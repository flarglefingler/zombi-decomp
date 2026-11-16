#include "mot/collision/collide_box_hull.h"

#include "mot/collision/box_polytope.h"
#include "mot/collision/polytope_contacts.h"
#include "mot/collision/polytope_sat.h"
#include "mot/shapes/shape_box.h"
#include "mot/shapes/shape_convex.h"

namespace mot {

u32 collideBoxHull(const CollisionPair& pair, Contact* out, u32 max) {
    // 0x92CD00
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);
    const BoxPolytope boxPoly(box.halfExtents);
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);
    const SatResult axis = querySat(fa, boxPoly.polytope, fb, hull.polytope(), pair.edgeAxes);

    return polytopeContacts(out, max, fa, boxPoly.polytope, fb, hull.polytope(), axis, pair.patchFilter);
}

}  // namespace mot
