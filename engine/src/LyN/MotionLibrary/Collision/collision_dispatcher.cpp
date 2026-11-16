#include "MotionLibrary/Collision/collision_dispatcher.h"

#include "MotionLibrary/Collision/collide_box_box.h"
#include "MotionLibrary/Collision/collide_box_capsule.h"
#include "MotionLibrary/Collision/collide_box_hull.h"
#include "MotionLibrary/Collision/collide_capsule_capsule.h"
#include "MotionLibrary/Collision/collide_capsule_hull.h"
#include "MotionLibrary/Collision/collide_hull_hull.h"
#include "MotionLibrary/Collision/collide_mesh_box.h"
#include "MotionLibrary/Collision/collide_mesh_capsule.h"
#include "MotionLibrary/Collision/collide_mesh_hull.h"
#include "MotionLibrary/Collision/collide_mesh_sphere.h"
#include "MotionLibrary/Collision/collide_sphere_box.h"
#include "MotionLibrary/Collision/collide_sphere_capsule.h"
#include "MotionLibrary/Collision/collide_sphere_sphere.h"
#include "MotionLibrary/Collision/collide_sphere_hull.h"
#include "MotionLibrary/Shapes/ShapesShape.h"

namespace LyN::MotionLibrary {

namespace {

using Routine = u32 (*)(const CollisionPair&, Contact*, u32);

struct Entry {
    Routine routine = nullptr;
    bool swapped = false;  // the routine is written for (B, A)
};

// table[A.type & 0x7FFF][B.type & 0x7FFF]
Entry lookup(u32 a, u32 b) {
    constexpr u32 sphere = Shape::kSphere & 0x7FFF, box = Shape::kBox & 0x7FFF, capsule = Shape::kCapsule & 0x7FFF;
    constexpr u32 hull = Shape::kConvex & 0x7FFF, mesh = Shape::kTriMesh;
    if (a == mesh && b == sphere) return {collideMeshSphere, false};   // 0x91B920
    if (a == sphere && b == mesh) return {collideMeshSphere, true};    // vtable 0xCB3240 -> 0x904B00

    // vtable 0xCB3128 vt+0xC 0x925E20 -> 0x925C90
    if (a == sphere && b == sphere) return {collideSphereSphere, false};

    // vtable 0xCB31B8 vt+0xC 0x92E3A0 -> 0x92D100
    if (a == capsule && b == capsule) return {collideCapsuleCapsule, false};

    // vtable 0xCB3150 vt+0xC 0x926A40 -> 0x926680
    if (a == sphere && b == capsule) return {collideSphereCapsule, false};
    if (a == capsule && b == sphere) return {collideSphereCapsule, true};  // vtable 0xCB32A4 -> 0x904E20
    if (a == sphere && b == box) return {collideSphereBox, false};     // 0x926520 -> 0x9260B0
    if (a == box && b == sphere) return {collideSphereBox, true};      // vtable 0xCB3268 -> 0x904C90
    if (a == box && b == box) return {collideBoxBox, false};           // 0x92A030 -> 0x927D10
    if (a == mesh && b == box) return {collideMeshBox, false};         // 0x91D4D0
    if (a == box && b == mesh) return {collideMeshBox, true};          // vtable 0xCB327C -> 0x904650
    if (a == box && b == hull) return {collideBoxHull, false};         // 0x92D0E0 -> 0x92CD00
    if (a == hull && b == box) return {collideBoxHull, true};          // vtable 0xCB3308 -> 0x903CF0
    if (a == hull && b == hull) return {collideHullHull, false};       // 0x92F340 -> 0x92F250
    if (a == mesh && b == hull) return {collideMeshHull, false};       // 0x923B10
    if (a == hull && b == mesh) return {collideMeshHull, true};        // vtable 0xCB3330 -> 0x904970
    if (a == mesh && b == capsule) return {collideMeshCapsule, false}; // 0x91F5C0
    if (a == capsule && b == mesh) return {collideMeshCapsule, true};  // vtable 0xCB32CC -> 0x9047E0
    if (a == box && b == capsule) return {collideBoxCapsule, false};   // vtable 0xCB318C -> 0x92CC50 -> 0x92A530
    if (a == capsule && b == box) return {collideBoxCapsule, true};    // vtable 0xCB32B8 -> 0x903B60
    if (a == sphere && b == hull) return {collideSphereHull, false};   // vtable 0xCB3164 -> 0x926F30 -> 0x926BC0
    if (a == hull && b == sphere) return {collideSphereHull, true};    // vtable 0xCB32F4 -> 0x904FB0
    if (a == capsule && b == hull) return {collideCapsuleHull, false}; // vtable 0xCB31C8 -> 0x92F1A0 -> 0x92E840
    if (a == hull && b == capsule) return {collideCapsuleHull, true};  // vtable 0xCB331C -> 0x903E80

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

}  // namespace LyN::MotionLibrary
