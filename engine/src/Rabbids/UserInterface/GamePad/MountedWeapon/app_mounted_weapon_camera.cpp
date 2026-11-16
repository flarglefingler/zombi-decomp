#include "Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon.h"

#include <algorithm>

#include "Rabbids/Camera/cam_base_camera.h"
#include "Rabbids/Gameplay/MountedWeapon/mounted_weapon.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

void AppMountedWeapon::cameraUpdate(f32 dt) {
    // 0x10209BD0. Camera bone 0x51E2BAEB, sight offset then banking offset.
    if (!weapon_ || !weapon_->skeleton_ || !object || !player_) return;
    const auto& ai = *g_AIFunctionTable;
    core::Vec3 position, sight, horizon, banking;
    ai.SKL_GlobalTranslationGet(weapon_->skeleton_, 0x51E2BAEB, &position);
    ai.SKL_GlobalSightGet(weapon_->skeleton_, 0x51E2BAEB, &sight);
    ai.SKL_GlobalHorizonGet(weapon_->skeleton_, 0x51E2BAEB, &horizon);
    ai.SKL_GlobalBankingGet(weapon_->skeleton_, 0x51E2BAEB, &banking);
    position = position + sight * weapon_->cameraHeight_ + banking * weapon_->cameraLength_;
    if (CAM_BaseCamera* camera = player_->cameras[1]) camera->zoom = weapon_->aimZoom_;

    core::Vec3 fromPosition = object->posGet();
    core::Vec3 fromSight = object->sightGet();
    reloadCamera_ = reloading_;
    if (reloading_) {
        // The DLL offsets the old position, not the target, during reload.
        sight = fromSight = {-1, 0, 0};
        fromPosition.x += 3.0f;
    }

    position = fromPosition + (position - fromPosition) * std::clamp(shakeBlend_ * dt, 0.0f, 1.0f);
    object->posSet(&position);
    sight = fromSight + (sight - fromSight) * std::clamp(dt * 15.0f, 0.0f, 1.0f);
    object->sightBankingSet(&sight, &banking);
}

}  // namespace rabbids
