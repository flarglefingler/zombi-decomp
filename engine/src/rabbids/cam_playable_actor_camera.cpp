#include "rabbids/cam_playable_actor_camera.h"

#include "rabbids/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/playable_actor.h"
#include "rabbids/player_manager.h"
#include "rabbids/tuning.h"

namespace rabbids {

CAM_PlayableActorCamera::CAM_PlayableActorCamera(const reflx::View& camera) {
    Tuning t(camera, kClassName);
    focaleCurrent = t.f("m_Focale_Current");
    // m_EmptyObject is null in the instance, so the view object is the camera itself (0x10195860)
}

void CAM_PlayableActorCamera::zd_Init() {
    // 0x10190E80 (the render rank, also 50, isn't mirrored)
    g_AIFunctionTable->OBJ_ApplyRankSet(object, 50);
    zoom = 1;
}

void CAM_PlayableActorCamera::zd_Update(f32) {
    if (target_ && target_->puppet()) update();
}

void CAM_PlayableActorCamera::update() {
    // 0x10190C40, first person: M = the head frame (0x10074C50), no offset, orthonormalised,
    // then set on the object (vt+0x40)
    const core::Mat4 m = target_->puppet()->headFrame();
    const core::Vec3 y = core::normalize({m.at(0, 1), m.at(1, 1), m.at(2, 1)});
    const core::Vec3 x = core::normalize(core::cross(y, {m.at(0, 2), m.at(1, 2), m.at(2, 2)}));
    const core::Vec3 z = core::cross(x, y);
    core::Mat4 matrix = core::Mat4::identity();
    const core::Vec3 axes[3] = {x, y, z};
    for (int c = 0; c < 3; c++) {
        matrix.at(0, c) = axes[c].x;
        matrix.at(1, c) = axes[c].y;
        matrix.at(2, c) = axes[c].z;
        matrix.at(c, 3) = m.at(c, 3);
    }
    object->zd_MatrixSetM44(&matrix);
    // The viewport (0x102E0A60, 0x102E0C10): the field of view from the focal, the view from the
    // camera object. [I] Which manager runs it, and when in the frame, isn't traced; nothing moves
    // the camera after its update.
    const int fov = PlayerManager::instance() ? PlayerManager::instance()->options.fov : 60;
    g_AIFunctionTable->CAM_ViewFocalSet(0, focal(fov));
    g_AIFunctionTable->CAM_ViewMatrixSet(0, object);
}

f32 CAM_PlayableActorCamera::focal(int fovOptionDegrees) const {
    return zoom * focaleCurrent * f32(double(fovOptionDegrees)) * 0.017453292f;
}

}  // namespace rabbids
