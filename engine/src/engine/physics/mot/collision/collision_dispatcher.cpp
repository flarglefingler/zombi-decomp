#include "mot/collision/collision_dispatcher.h"

#include "mot/collision/collide_box_box.h"
#include "mot/collision/collide_mesh_box.h"
#include "mot/collision/collide_mesh_capsule.h"
#include "mot/collision/collide_mesh_sphere.h"
#include "mot/collision/collide_sphere_box.h"
#include "mot/shapes/shape.h"

namespace mot {

namespace {

using Routine = u32 (*)(const CollisionPair&, Contact*, u32);

struct Entry {
    Routine routine = nullptr;
    bool swapped = false;  // the routine is written for (B, A)
};

// table[A.type & 0x7FFF][B.type & 0x7FFF]
Entry lookup(u32 a, u32 b) {
    constexpr u32 sphere = Shape::Sphere & 0x7FFF, box = Shape::Box & 0x7FFF, capsule = Shape::Capsule & 0x7FFF;
    constexpr u32 mesh = Shape::TriMesh;
    if (a == mesh && b == sphere) return {collideMeshSphere, false};   // 0x91B920
    if (a == sphere && b == mesh) return {collideMeshSphere, true};    // vtable 0xCB3240 -> 0x904B00
    if (a == sphere && b == box) return {collideSphereBox, false};     // 0x926520 -> 0x9260B0
    if (a == box && b == sphere) return {collideSphereBox, true};      // vtable 0xCB3268 -> 0x904C90
    if (a == box && b == box) return {collideBoxBox, false};           // 0x92A030 -> 0x927D10
    if (a == mesh && b == box) return {collideMeshBox, false};         // 0x91D4D0
    if (a == box && b == mesh) return {collideMeshBox, true};          // vtable 0xCB327C -> 0x904650
    if (a == mesh && b == capsule) return {collideMeshCapsule, false}; // 0x91F5C0
    if (a == capsule && b == mesh) return {collideMeshCapsule, true};  // vtable 0xCB32CC -> 0x9047E0
    return {};
}

}  // namespace

u32 collideShapes(const CollisionPair& pair, Contact* out, u32 max) {
    const Entry e = lookup(pair.shapeA->type() & 0x7FFF, pair.shapeB->type() & 0x7FFF);
    if (!e.routine) return 0;
    if (!e.swapped) return e.routine(pair, out, max);
    const u32 n = e.routine(pair.swapped(), out, max);
    swapContacts(out, out + n);
    return n;
}

}  // namespace mot
