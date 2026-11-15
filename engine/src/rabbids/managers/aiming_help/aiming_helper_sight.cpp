// rabbids::AimingHelper's line of sight (0x102B31D0), what the manager asks of its best target and snap target.
#include <cfloat>

#include "abi/physics.h"
#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/aiming_help/aiming_helper.h"
#include "rabbids/managers/aiming_help/obj_owner.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

namespace {

// The ray's query mask for the bones' points (0x102B3678: +0x10 = 0x801, +0x14 = 0)
constexpr u32 kBoneRayMask = 0x801;

// How many of the two rays may be blocked for the helper to be kept (0x102B3772: below 2)
constexpr int kBlockedMax = 1;

// One ray from `from` along `delta`, the player's puppet's bodies ignored; whether what it meets first is not the
// helper's object (nor an object whose rabbids::ObjOwner names it): 0x102B3500..0x102B372A, and the aim point's
// 0x102B3786..0x102B3950 (the default query mask there). `maskSet` makes the bones' rays' mask 0x801.
bool blocked(const AimingHelper* helper, zd_OBJ* helperObject, zd_OBJ* ignored, const core::Vec3& from,
             const core::Vec3& delta, bool maskSet) {
    physics::Interface& physics = *g_physics_Interface;
    physics::zd_QueryParams* params = physics.zd_QueryParamsNew();  // vt+0xF4
    physics::zd_Ray* ray = physics.zd_RayNew();                     // vt+0xBC

    ray->zd_Set(&from, &delta);
    params->zd_IgnoreObject(ignored);  // vt+0xC on the player's puppet's object
    if (maskSet) params->zd_QueryMaskSet(kBoneRayMask, 0);
    physics::zd_World* world = physics.zd_WorldGet(0);
    ray->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* result = physics.zd_CastRayWorld(0, world, ray, 1, params);  // vt+0x84: context 0, one hit
    physics.zd_QueriesRun(0);                                                         // vt+0xFC
    bool isBlocked = false;
    if (result && result->zd_CountGet() != 0) {
        zd_OBJ* hit = result->zd_HitGet(0)->zd_ObjectGet();
        if (hit != helperObject) {
            // 0x1008EB10: the hit object's rabbids::ObjOwner, its owner against the helper's object
            const ObjOwner* owner = instanceOf<ObjOwner>(hit);
            isBlocked = !(owner && owner->owner() == helperObject);
        }
    }

    if (result) physics.zd_ResultRelease(result);  // vt+0xB8
    physics.zd_QueryParamsRelease(params);         // vt+0xF8
    physics.zd_RayRelease(ray);                    // vt+0xC0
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
    object->zd_MatrixGetM44(&frame);  // vt+0x3C

    // The player's puppet (vt+0x94(0)): its object is the one the rays ignore
    HumanPuppet* body = actor.puppet();
    Puppet* kind0 = body ? body->puppetOfKind(0) : nullptr;
    zd_OBJ* ignored = kind0 ? kind0->object : nullptr;

    // The bones' lowest and highest points (by z) and their weighted sum, in the object's frame
    f32 lowZ = FLT_MAX, highZ = -FLT_MAX;
    core::Vec3 high{};
    core::Vec3 sum{};
    bool any = false;

    for (const SnapBone& bone : bones_) {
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
    const core::Vec3 points[2] = {sum, {high.x, high.y, boneOffset_[1] + highZ}};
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
