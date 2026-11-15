// The game player's camera slots and GamePad screen flag, which the views manager lays its views
// out from (rabbids/managers/viewport_manager.h; docs/player.md, Camera, The views).
#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/managers/viewport_manager.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

void zd_Player::cameraSet(u32 slot, CAM_BaseCamera* camera) {
    // 0x1019A7C0
    if (slot >= cameras.size()) return;
    if (CAM_BaseCamera* old = cameras[slot]) {
        old->object->zd_ControlApplySet(false);   // vt+0x6C
        old->object->zd_ControlRenderSet(false);  // vt+0x74
    }

    cameras[slot] = camera;
    if (camera) {
        camera->object->zd_ControlApplySet(true);
        camera->object->zd_ControlRenderSet(true);
    }

    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

CAM_PlayableActorCamera* zd_Player::camera() const { return dynamic_cast<CAM_PlayableActorCamera*>(cameras[0]); }

void zd_Player::minimapShownSet(bool on) {
    // 0x1019A900
    if (on == minimapShown) return;
    minimapShown = on;
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

void zd_Player::drcDisplaySet(bool on) {
    // 0x1019A8E0
    if (on == drcDisplay) return;
    drcDisplay = on;
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

}  // namespace rabbids
