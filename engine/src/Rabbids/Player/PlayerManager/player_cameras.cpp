// The game player's camera slots and GamePad screen flag, which the views manager lays its views
// out from (Rabbids/Managers/viewport_manager.h; docs/player.md, Camera, The views).
#include "Rabbids/Camera/cam_playable_actor_camera.h"
#include "Rabbids/Managers/viewport_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

void Player::cameraSet(u32 slot, CAM_BaseCamera* camera) {
    // 0x1019A7C0
    if (slot >= cameras.size()) return;
    if (CAM_BaseCamera* old = cameras[slot]) {
        old->object->controlApplySet(false);   // vt+0x6C
        old->object->controlRenderSet(false);  // vt+0x74
    }

    cameras[slot] = camera;
    if (camera) {
        camera->object->controlApplySet(true);
        camera->object->controlRenderSet(true);
    }

    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

CAM_PlayableActorCamera* Player::camera() const { return dynamic_cast<CAM_PlayableActorCamera*>(cameras[0]); }

void Player::minimapShownSet(bool on) {
    // 0x1019A900
    if (on == minimapShown) return;
    minimapShown = on;
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

void Player::drcDisplaySet(bool on) {
    // 0x1019A8E0
    if (on == drcDisplay) return;
    drcDisplay = on;
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

}  // namespace rabbids
