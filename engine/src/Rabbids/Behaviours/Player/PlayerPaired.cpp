#include "Rabbids/Behaviours/Player/PlayerPaired.h"

#include <cmath>

#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Steering.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Puppet/SoftCol.h"

namespace Rabbids {

namespace {

// The generic actions of the paired actions (the grabs, the bites, the throw-offs, the deaths) after which
// 0x100F9B20 lets the player go. Named from docs/gameplay/zombies.md 4.4 and docs/player.md (Camera, The modes);
// the ones those don't explain are named by their number.

// The first set: the camera goes back to its first-person mode too
constexpr i32 kPairedGeneric200003 = 0x200003;
constexpr i32 kPairedGeneric200004 = 0x200004;
constexpr i32 kPairedGeneric200008 = 0x200008;
constexpr i32 kPairedGeneric200007 = 0x200007;
constexpr i32 kPlayerBiteLethalGeneric = 0x20000C;  // the player's lethal bite
constexpr i32 kJammerBiteGeneric = 0x20001B;        // the jammer's lethal bite (her crunch)
constexpr i32 kCrawlerGeneric20000E = 0x20000E;     // a crawler's grab
constexpr i32 kCrawlerGeneric200049 = 0x200049;     // a crawler's grab
constexpr i32 kCrawlerGeneric20000D = 0x20000D;     // a crawler's grab

// The second set: the grab let go, the camera left as it is
constexpr i32 kPlayerBiteNonLethalGeneric = 0x20000B;  // the player's non-lethal bite
constexpr i32 kThrowOffGeneric200014 = 0x200014;       // thrown off
constexpr i32 kThrowOffGeneric200015 = 0x200015;       // thrown off
constexpr i32 kThrowOffGeneric200047 = 0x200047;       // thrown off
constexpr i32 kCrouchAreaGeneric200024 = 0x200024;     // thrown off, in a crouch area
constexpr i32 kPairedGeneric200029 = 0x200029;
constexpr i32 kPairedGeneric20002C = 0x20002C;
constexpr i32 kPairedGeneric20002A = 0x20002A;
constexpr i32 kPairedGeneric20002D = 0x20002D;
constexpr i32 kPairedGeneric200030 = 0x200030;
constexpr i32 kPairedGeneric200031 = 0x200031;
constexpr i32 kPairedGeneric200034 = 0x200034;
constexpr i32 kPairedGeneric200035 = 0x200035;
constexpr i32 kPairedGeneric200038 = 0x200038;
constexpr i32 kPairedGeneric200039 = 0x200039;
constexpr i32 kPairedGeneric20004C = 0x20004C;
constexpr i32 kPairedGeneric20004D = 0x20004D;
constexpr i32 kPairedGeneric200042 = 0x200042;
constexpr i32 kPairedGeneric200043 = 0x200043;

// The player's move is cut short of the level (0x101061E0): the DYN's shapes (DYN_ZDM*) cast as rays
constexpr i32 kShapeCount = 3;           // the first three of the DYN's shapes
constexpr i64 kShapeOffFlag = 2;         // DYN_ZDMFlagsGet bit 2: the shape is off
constexpr u32 kRayQueryMask = 0x1002;    // the rays' query mask (the low word; the high word is 0)
constexpr i32 kRayQueryContext = 2;      // the physics query context the rays are cast in
constexpr i32 kWorldIndex = 0;           // world 0 (the level's)
constexpr u32 kPairedSoftColBits = 6;    // the soft collision's excluded bits while paired (0x100130C0)

bool letsGoOfGrab(i32 genericAction, bool& cameraBack) {
    // 0x100F9B20's two sets: the first also puts the camera back to its mode 1 (0x101935F0(0) on
    // the actor's +0xBC4)
    switch (genericAction) {
        case kPairedGeneric200003:
        case kPairedGeneric200004:
        case kPairedGeneric200008:
        case kPairedGeneric200007:
        case kPlayerBiteLethalGeneric:
        case kJammerBiteGeneric:
        case kCrawlerGeneric20000E:
        case kCrawlerGeneric200049:
        case kCrawlerGeneric20000D:
            cameraBack = true;
            return true;
        case kPlayerBiteNonLethalGeneric:
        case kThrowOffGeneric200014:
        case kThrowOffGeneric200015:
        case kThrowOffGeneric200047:
        case kCrouchAreaGeneric200024:
        case kPairedGeneric200029:
        case kPairedGeneric20002C:
        case kPairedGeneric20002A:
        case kPairedGeneric20002D:
        case kPairedGeneric200030:
        case kPairedGeneric200031:
        case kPairedGeneric200034:
        case kPairedGeneric200035:
        case kPairedGeneric200038:
        case kPairedGeneric200039:
        case kPairedGeneric20004C:
        case kPairedGeneric20004D:
        case kPairedGeneric200042:
        case kPairedGeneric200043:
            return true;
        default:
            return false;
    }
}

}  // namespace

void BehaviourPairedPlayer::enter(bool) {
    // 0x100F7E40: the puppet (+0xBC, vt+0x94(0)), its soft collision (vt+0xE0)
    Puppet* puppet = owner_->puppet();
    sharedLib::SoftCol* softCol = puppet ? puppet->softColGet() : nullptr;
    if (softCol) softCol->excludedSet(kPairedSoftColBits, 0);
}

i32 BehaviourPairedPlayer::update(f32, bool abort) {
    // 0x10101880
    return pairedUpdate(abort, true, &placeThunk);
}

void BehaviourPairedPlayer::place() {
    // 0x101061E0
#pragma clang fp contract(off)
    Puppet* puppet = owner_->puppet();
    if (!puppet) return;

    Gear::Mat4 matrixBefore;
    const Gear::Mat4 matrixAfter = placement(matrixBefore);
    const Gear::Vec3 from{matrixBefore.m[12], matrixBefore.m[13], matrixBefore.m[14]};
    Gear::Vec3 pos{matrixAfter.m[12], matrixAfter.m[13], matrixAfter.m[14]};

    if (1e-07f < std::fabs(pos.x - from.x) || 1e-07f < std::fabs(pos.y - from.y) ||
        1e-07f < std::fabs(pos.z - from.z)) {
        physics::Interface& physics = *g_physics_Interface;
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;

        struct Cast {
            physics::Ray* ray = nullptr;
            physics::QueryParams* params = nullptr;
            physics::Result* result = nullptr;
            f32 size = -1.0f;
        } casts[kShapeCount];

        for (int i = kShapeCount - 1; i >= 0; i--) {
            casts[kShapeCount - 1 - i].params = physics.queryParamsNew();  // vt+0xF4
            casts[kShapeCount - 1 - i].ray = physics.rayNew();             // vt+0xBC
        }

        MDF* dyn = puppet->dyn();                                // +0x1F8
        const std::vector<OBJ*> ignored = puppet->unColList();  // a copy of +0x254 (0x10041F60)
        const f32* oldMat = matrixBefore.m;
        const f32* newMat = matrixAfter.m;

        for (int i = 0; i < kShapeCount; i++) {
            Cast& cast = casts[i];
            cast.size = -1.0f;

            if (ai.DYN_ZDMTypeGet(dyn, i) == -1) continue;
            if ((ai.DYN_ZDMFlagsGet(dyn, i) & kShapeOffFlag) != 0) continue;

            Gear::Vec3 localPos;
            ai.DYN_ZDMLocalPosGet(dyn, i, &localPos);

            // The shape's centre before (the old matrix) and after (the new one)
            const Gear::Vec3 offsetBefore{(oldMat[4] * localPos.y + oldMat[0] * localPos.x) + oldMat[8] * localPos.z,
                                          (oldMat[5] * localPos.y + oldMat[1] * localPos.x) + oldMat[9] * localPos.z,
                                          (oldMat[6] * localPos.y + oldMat[2] * localPos.x) + oldMat[10] * localPos.z};
            const Gear::Vec3 centreBefore{oldMat[12] + offsetBefore.x, oldMat[13] + offsetBefore.y,
                                          oldMat[14] + offsetBefore.z};
            const Gear::Vec3 offsetAfter{(newMat[4] * localPos.y + newMat[0] * localPos.x) + newMat[8] * localPos.z,
                                         (newMat[5] * localPos.y + newMat[1] * localPos.x) + newMat[9] * localPos.z,
                                         (newMat[6] * localPos.y + newMat[2] * localPos.x) + newMat[10] * localPos.z};
            Gear::Vec3 rayDir{(pos.x + offsetAfter.x) - centreBefore.x, (pos.y + offsetAfter.y) - centreBefore.y,
                              (pos.z + offsetAfter.z) - centreBefore.z};

            if (!(1e-07f < std::fabs(rayDir.x)) && !(1e-07f < std::fabs(rayDir.y)) && !(1e-07f < std::fabs(rayDir.z))) {
                continue;
            }

            // 0x10011710: normalised in place, its length returned
            const f32 length = std::sqrt((rayDir.x * rayDir.x + rayDir.y * rayDir.y) + rayDir.z * rayDir.z);
            if (0.0f < length) {
                const f32 inverseLength = 1.0f / length;
                rayDir = {inverseLength * rayDir.x, inverseLength * rayDir.y, inverseLength * rayDir.z};
            }

            const f32 size = ai.DYN_ZDMSizeGet(dyn, i);
            cast.size = size;
            const f32 rayLength = size + length;
            rayDir = {rayDir.x * rayLength, rayDir.y * rayLength, rayDir.z * rayLength};

            cast.ray->set(&centreBefore, &rayDir);        // vt+8
            cast.params->queryMaskSet(kRayQueryMask, 0);  // +0x10, +0x14
            for (OBJ* ignoredObject : ignored) cast.params->ignoreObject(ignoredObject);  // vt+0xC
            physics::World* world = physics.worldGet(kWorldIndex);  // vt+0x1C
            cast.ray->commit();                                     // vt+0x10
            cast.params->commit();                                  // vt+8
            if (cast.result) physics.resultRelease(cast.result);
            cast.result = physics.castRayWorld(kRayQueryContext, world, cast.ray, 1, cast.params);  // vt+0x84
        }

        physics.queriesRun(kRayQueryContext);  // vt+0xFC

        f32 share = 1.0f;
        for (int i = 0; i < kShapeCount; i++) {
            const Cast& cast = casts[i];
            if (!(cast.size > 0.0f) || !cast.result || cast.result->countGet() == 0) continue;

            f32 hitShare = 0.0f;
            const physics::CastHit* hit = cast.result->hitGet(0);
            if (hit && hit->distance > cast.size) {
                hitShare = hit->distance / cast.ray->lengthGet();  // the ray's +0x1C
            }

            if (share > hitShare) share = hitShare;
        }

        f32 moveShare = 0.0f <= share ? share : 0.0f;
        if (1.0f - share < 0.0f) moveShare = 1.0f;
        pos = {(pos.x - from.x) * moveShare + from.x, (pos.y - from.y) * moveShare + from.y,
               (pos.z - from.z) * moveShare + from.z};

        for (int i = kShapeCount - 1; i >= 0; i--) {
            Cast& cast = casts[i];
            if (cast.result) physics.resultRelease(cast.result);        // vt+0xB8
            if (cast.params) physics.queryParamsRelease(cast.params);  // vt+0xF8
            if (cast.ray) physics.rayRelease(cast.ray);                // vt+0xC0
        }
    }

    SteeringTarget target;  // (0x100909D0's defaults)
    target.pos = pos;
    target.dir = {matrixAfter.m[4], matrixAfter.m[5], matrixAfter.m[6]};
    target.up = {matrixAfter.m[8], matrixAfter.m[9], matrixAfter.m[10]};
    target.look = target.dir;
    puppet->place(target);  // vt+0xD8
}

void BehaviourPairedPlayer::exit(bool) {
    // 0x100F9B20 (the puppet's object matrix it reads first goes unused)
    owner_->followModeSet(0);  // +0x1A4
    Puppet* delegatePuppet = owner_->puppet();
    if (delegatePuppet) delegatePuppet->updateDelegateSet(nullptr, nullptr);  // +0x220, +0x228

    bool cameraBack = false;
    const bool release = letsGoOfGrab(generic_, cameraBack);
    auto* playable = dynamic_cast<PlayableActor*>(owner_);  // vt+0x12C
    Puppet* puppet = owner_->puppet();
    const bool raise =
        0.0f < owner_->health() && !(playable && playable->inCrouchArea()) && !(puppet && puppet->inDeepWater());
    auto* partner = dynamic_cast<Actor*>(entityOfRef(partner_));  // 0x10090330

    // (the puppet's update delegates cleared above) The first set: the camera back to the first
    // person (vt+0x12C -> +0xBC4, 0x101935F0(0))
    if (cameraBack && playable && playable->camera()) playable->camera()->firstPersonRequest(false);

    sharedLib::SoftCol* softCol = puppet ? puppet->softColGet() : nullptr;
    if (release || !partner || partner->health() <= 0.0f) {
        if (softCol) softCol->excludedSet(0, kPairedSoftColBits);
        if (playable && raise) playable->raiseWeapon(true);  // 0x100E5870(1)
        if (playable) playable->grabLetGo();
    }

    if (softCol) softCol->excludedSet(0, kPairedSoftColBits);
}

}  // namespace Rabbids
