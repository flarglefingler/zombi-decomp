// rabbids::EnemyInWave's scripted spawn search (0x10172780): the wave filter 2 rebuilds its list of
// spawn point indices each time it picks a point. docs/gameplay/zombies.md 3.4.
#include <cmath>

#include "Abi/physics.h"
#include "Rabbids/Zombies/Horde/enemy_in_wave.h"
#include "Rabbids/Camera/cam_base_camera.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
constexpr u32 kPointBusy = 0x20000000;       // a spawn point's custom bit that passes it over
constexpr f32 kDegreesToRadians = 0.017453292f;  // 0x1031EE38
constexpr f32 kRayShortfall = 0.1f;          // the first ray stops this far from the point (0x1031DC50)
constexpr i32 kQueryContext = 2;             // the casts' query context

// Whether a ray's first hit (if any) is a static body
bool firstHitStatic(const physics::Result* result) {
    if (!result || result->countGet() == 0) return false;
    return result->hitGet(0)->bodyStaticGet();
}
}  // namespace

void EnemyInWave::filterRebuild() {
    // 0x10172780
    filter_.clear();
    PlayerManager* players = PlayerManager::instance();
    Player* player = players ? players->slot(0) : nullptr;  // (FUN_102DBCF0(0): its slot active)
    if (!player || !player->actor || !player->actor->object) return;  // (player 1's: the host has one player)

    // Player 0's actor's position, the distance's origin
    const core::Vec3 playerPosition = player->actor->object->posGet();
    if (playerPosition.x == 0.0f && playerPosition.y == 0.0f && playerPosition.z == 0.0f) return;

    // The camera's object (the view's, vt+0x54): the rays' origin and the cone's axis
    CAM_BaseCamera* camera = player->cameras[0];
    OBJ* viewObject = camera ? camera->viewObject() : nullptr;
    if (!viewObject) return;
    const core::Vec3 cameraPosition = viewObject->posGet();  // vt+0x18
    const core::Vec3 cameraSight = viewObject->sightGet();   // vt+0x2C

    // The opening of the view: the playable actor's m_ViewDetection_OpeningAngleDegree_Max
    const f32 opening = player->actor->viewDetectionAngleMax() * kDegreesToRadians;

    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* firstParams = phys.queryParamsNew();  // vt+0xF4
    physics::Ray* firstRay = phys.rayNew();                     // vt+0xBC
    physics::QueryParams* secondParams = phys.queryParamsNew();
    physics::Ray* secondRay = phys.rayNew();
    physics::Result* firstResult = nullptr;
    physics::Result* secondResult = nullptr;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (size_t i = 0, n = scriptedPoints_.size(); i < n; i++) {
        OBJ* point = scriptedPoints_[i] ? ai.SCR_ObjRefResolve(scriptedPoints_[i]) : nullptr;
        if (!point) continue;
        if (ai.OBJ_CustomBitsGet(point) & kPointBusy) continue;
        const core::Vec3 position = point->posGet();  // vt+0x18

        // Its squared distance from the player's actor, between the radii squared
        const f32 px = position.x - playerPosition.x;
        const f32 py = position.y - playerPosition.y;
        const f32 pz = position.z - playerPosition.z;
        const f32 distanceSquared = py * py + px * px + pz * pz;

        if (searchMax_ * searchMax_ < distanceSquared) continue;
        if (distanceSquared < searchMin_ * searchMin_) continue;

        // The way from the camera to the point, normalised
        const f32 wx = position.x - cameraPosition.x;
        const f32 wy = position.y - cameraPosition.y;
        const f32 wz = position.z - cameraPosition.z;
        const f32 inverseLength = 1.0f / std::sqrt(wy * wy + wx * wx + wz * wz);
        const f32 nx = wx * inverseLength;
        const f32 ny = wy * inverseLength;
        const f32 nz = wz * inverseLength;
        const f32 cosine = ny * cameraSight.y + nx * cameraSight.x + nz * cameraSight.z;
        const f32 angle = std::acos(cosine);
        const bool outside = cosine <= 0.0f || opening < angle;

        if (outside) {
            // Past the opening: listed (a point at 90 degrees or more inside it isn't)
            if (opening < angle) filter_.push_back(u32(i));
            continue;
        }

        // Inside the view: listed when static geometry stops the ray from the camera to the point (short
        // of it by a tenth of a metre) and the ray of the same length as the player's distance to the
        // point along the camera's sight
        const core::Vec3 toPoint{wx - nx * kRayShortfall, wy - ny * kRayShortfall, wz - nz * kRayShortfall};
        firstRay->set(&cameraPosition, &toPoint);  // ray vt+8
        const f32 distance = std::sqrt(distanceSquared);
        const core::Vec3 along{cameraSight.x * distance, cameraSight.y * distance, cameraSight.z * distance};
        physics::World* world = phys.worldGet(0);

        firstRay->commit();       // ray vt+0x10
        firstParams->commit();    // params vt+8
        if (firstResult) phys.resultRelease(firstResult);
        firstResult = phys.castRayWorld(kQueryContext, world, firstRay, 1, firstParams);
        secondRay->set(&cameraPosition, &along);
        secondRay->commit();
        secondParams->commit();
        if (secondResult) phys.resultRelease(secondResult);
        secondResult = phys.castRayWorld(kQueryContext, world, secondRay, 1, secondParams);
        phys.queriesRun(kQueryContext);  // vt+0xFC
        if (firstHitStatic(firstResult) && firstHitStatic(secondResult)) filter_.push_back(u32(i));
    }

    if (secondResult) phys.resultRelease(secondResult);
    phys.queryParamsRelease(secondParams);
    phys.rayRelease(secondRay);
    if (firstResult) phys.resultRelease(firstResult);
    phys.queryParamsRelease(firstParams);
    phys.rayRelease(firstRay);
}

}  // namespace rabbids
