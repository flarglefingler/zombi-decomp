// rabbids::AimingHelper's line of sight (0x102B31D0), what the manager asks of its best target and snap target.
#include <cfloat>

#include "Abi/physics.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Weapons/AimingHelp/aiming_helper.h"
#include "Rabbids/Weapons/AimingHelp/obj_owner.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

namespace {

// The ray's query mask for the bones' points (0x102B3678: +0x10 = 0x801, +0x14 = 0)
constexpr u32 kBoneRayMask = 0x801;

// How many of the two rays may be blocked for the helper to be kept (0x102B3772: below 2)
constexpr int kBlockedMax = 1;

// One ray from `from` along `delta`, the player's puppet's bodies ignored; whether what it meets first is not the
// helper's object (nor an object whose rabbids::ObjOwner names it): 0x102B3500..0x102B372A, and the aim point's
// 0x102B3786..0x102B3950 (the default query mask there). `maskSet` makes the bones' rays' mask 0x801.
bool blocked(const AimingHelper* helper, OBJ* helperObject, OBJ* ignored, const core::Vec3& from,
             const core::Vec3& delta, bool maskSet) {
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* params = physics.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = physics.rayNew();                     // vt+0xBC

    ray->set(&from, &delta);
    params->ignoreObject(ignored);  // vt+0xC on the player's puppet's object
    if (maskSet) params->queryMaskSet(kBoneRayMask, 0);
    physics::World* world = physics.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = physics.castRayWorld(0, world, ray, 1, params);  // vt+0x84: context 0, one hit
    physics.queriesRun(0);                                                         // vt+0xFC
    bool isBlocked = false;
    if (result && result->countGet() != 0) {
        OBJ* hit = result->hitGet(0)->objectGet();
        if (hit != helperObject) {
            // 0x1008EB10: the hit object's rabbids::ObjOwner, its owner against the helper's object
            const ObjOwner* owner = instanceOf<ObjOwner>(hit);
            isBlocked = !(owner && owner->owner() == helperObject);
        }
    }

    if (result) physics.resultRelease(result);  // vt+0xB8
    physics.queryParamsRelease(params);         // vt+0xF8
    physics.rayRelease(ray);                    // vt+0xC0
    (void)helper;

    return isBlocked;
}

}  // namespace

bool AimingHelper::lineOfSight(i32 viewIndex, const PlayableActor& actor) const {
    // 0x102B31D0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    core::Vec3 eye;
    ai.CAM_ViewPosGet(viewIndex, &eye);
    core::Mat4 frame;
    object->matrixGetM44(&frame);  // vt+0x3C

    // The player's puppet (vt+0x94(0)): its object is the one the rays ignore
    HumanPuppet* body = actor.puppet();
    Puppet* kind0 = body ? body->puppetOfKind(0) : nullptr;
    OBJ* ignored = kind0 ? kind0->object : nullptr;

    // The bones' lowest and highest points (by z) and their weighted sum, in the object's frame
    f32 lowZ = FLT_MAX, highZ = -FLT_MAX;
    core::Vec3 high{};
    core::Vec3 sum{};
    bool any = false;

    for (const SnapBone& bone : m_ShapeSnapBones) {
        if (bone.id == 0) continue;
        if (bone.position.z < lowZ) lowZ = bone.position.z;
        if (highZ < bone.position.z) {
            highZ = bone.position.z;
            high = bone.position;
        }

        sum = {bone.position.x * bone.factor + sum.x, bone.position.y * bone.factor + sum.y,
               bone.position.z * bone.factor + sum.z};
        any = true;
    }

    if (!any) {
        // No bone: the one ray to the aim point (the record's +0xF4) with the default query mask
        const core::Vec3 delta{aimPoint_.x - eye.x, aimPoint_.y - eye.y, aimPoint_.z - eye.z};
        return !blocked(this, object, ignored, eye, delta, false);
    }

    // The bones' rays: the weighted centre, then the highest bone raised by m_ShapeSnapBoneOffSet's second number
    // (the lowest bone's point, lowered by its first, is computed too but the loop of 2 never reaches it)
    const core::Vec3 points[2] = {sum, {high.x, high.y, m_ShapeSnapBoneOffSet[1] + highZ}};
    int blockedCount = 0;
    for (const core::Vec3& local : points) {
        const f32 x = local.x, y = local.y, z = local.z;
        const core::Vec3 world{(x * frame.m[0] + y * frame.m[4] + z * frame.m[8]) + frame.m[12],
                               (x * frame.m[1] + y * frame.m[5] + z * frame.m[9]) + frame.m[13],
                               (x * frame.m[2] + y * frame.m[6] + z * frame.m[10]) + frame.m[14]};
        const core::Vec3 delta{world.x - eye.x, world.y - eye.y, world.z - eye.z};

        if (blocked(this, object, ignored, eye, delta, true)) blockedCount++;
    }

    return blockedCount <= kBlockedMax;
}

}  // namespace rabbids
