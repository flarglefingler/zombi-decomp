// The first-person puppet's hand IK (0x10077BB0, the first step of the IK 0x10079530 runs each
// frame): the arm that holds the weapon reaches the weapon's attachment bone.

#include <cmath>

#include "Rabbids/Math/ik_arm.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

namespace {

// The chain by the weapon's attach index (0x10053460: 0 the right arm's, 1 the left's): the bone
// above the arm (the shoulder, whose owner matrix the arm's locals are taken against), the upper
// arm, the forearm, the hand and the target, the attachment bone the weapon sits on
// (SKL_OwnerGet keys, sign-extended as SKL_LocalSet's)
struct ArmBones {
    u32 shoulder, arm, foreArm, hand, target;
};

constexpr ArmBones kRightArm{0xF60647E5u, 0x6BB3F727u, 0x7257A1AAu, 0x75F94D30u, 0x63377FDDu};
constexpr ArmBones kLeftArm{0x2D4660A8u, 0xEB830ADAu, 0x89B93A80u, 0xB675F36Cu, 0x0129EEBCu};

i64 key(u32 hash) { return i64(i32(hash)); }

}  // namespace

void HumanPuppetFPS::handIk() {
    // 0x10077BB0. The actor alive (its vt+0xAC's +0x1B4 above 0) and a weapon in hand
    // (+0x27C) whose type (+0x278) is none of the throwables', the unarmed or the tools' (0x12E,
    // 0x12F, 0x53, 0x52, 0x55, 0x51, 6, 0x15, 0x16)
    PlayableActor* owner = actor();
    if (!owner || !(0.0f < owner->healthOf(false)) || !weapon()) return;
    switch (weapon()->weaponType()) {
        case 0x12E:
        case 0x12F:
        case 0x53:
        case 0x52:
        case 0x55:
        case 0x51:
        case 6:
        case 0x15:
        case 0x16:
            return;
        default:
            break;
    }

    const i32 attach = weapon()->attachIndex();  // 0x10053460
    const ArmBones* bones = attach == 0 ? &kRightArm : attach == 1 ? &kLeftArm : nullptr;
    if (!bones) return;

    // The five owner matrices (0x10273E90), the arm solved toward the target (0x10011820), then
    // the three joints' locals against the one before them (the inverse 0x1005F560, the product
    // 0x10012790); the hand takes the target's own frame
    const core::Mat4 shoulder = boneOrIdentity(bones->shoulder);
    core::Mat4 arm = boneOrIdentity(bones->arm);
    core::Mat4 foreArm = boneOrIdentity(bones->foreArm);
    core::Mat4 hand = boneOrIdentity(bones->hand);
    const core::Mat4 target = boneOrIdentity(bones->target);

    armSolve(arm, foreArm, hand, target);
    const core::Mat4 armLocal = mulRows(arm, inverseRows(shoulder));
    const core::Mat4 foreArmLocal = mulRows(foreArm, inverseRows(arm));
    const core::Mat4 handLocal = mulRows(target, inverseRows(foreArm));
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    ai.SKL_LocalSet(skeleton_, key(bones->arm), &armLocal);
    ai.SKL_LocalSet(skeleton_, key(bones->foreArm), &foreArmLocal);
    ai.SKL_LocalSet(skeleton_, key(bones->hand), &handLocal);

    // (the tools' check: the hand now sits on the target's frame)
    const core::Mat4 now = boneOrIdentity(bones->hand);
    const f32 dx = now.m[12] - target.m[12], dy = now.m[13] - target.m[13], dz = now.m[14] - target.m[14];
    handIkGap_ = std::sqrt((dx * dx + dy * dy) + dz * dz);
    handIkRuns_++;
}

}  // namespace rabbids
