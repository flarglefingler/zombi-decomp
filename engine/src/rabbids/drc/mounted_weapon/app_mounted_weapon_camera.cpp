#include "rabbids/drc/mounted_weapon/app_mounted_weapon.h"

#include <algorithm>

#include "rabbids/camera/cam_base_camera.h"
#include "rabbids/gpe/mounted_weapon/mounted_weapon.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"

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

    core::Vec3 fromPosition = object->zd_PosGet();
    core::Vec3 fromSight = object->zd_SightGet();
    reloadCamera_ = reloading_;
    if (reloading_) {
        // The DLL offsets the old position, not the target, during reload.
        sight = fromSight = {-1, 0, 0};
        fromPosition.x += 3.0f;
    }

    position = fromPosition + (position - fromPosition) * std::clamp(shakeBlend_ * dt, 0.0f, 1.0f);
    object->zd_PosSet(&position);
    sight = fromSight + (sight - fromSight) * std::clamp(dt * 15.0f, 0.0f, 1.0f);
    object->zd_SightBankingSet(&sight, &banking);
}

}  // namespace rabbids
