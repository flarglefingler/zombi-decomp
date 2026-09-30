#include "rabbids/cam_playable_actor_camera.h"

#include <algorithm>

#include "rabbids/human_puppet_fps.h"
#include "rabbids/tuning.h"

namespace rabbids {

CAM_PlayableActorCamera::CAM_PlayableActorCamera(const reflx::View& camera) {
    Tuning t(camera, "rabbids::CAM_PlayableActorCamera");
    focaleCurrent = t.f("m_Focale_Current");
    // m_EmptyObject is null in the instance, so the view object is the camera itself (0x10195860)
}

void CAM_PlayableActorCamera::update(const HumanPuppetFPS& puppet) {
    // 0x10190C40, first person: M = the head frame (0x10074C50), no offset, orthonormalised
    const core::Mat4 m = puppet.headFrame();
    const core::Vec3 y = core::normalize({m.at(0, 1), m.at(1, 1), m.at(2, 1)});
    const core::Vec3 x = core::normalize(core::cross(y, {m.at(0, 2), m.at(1, 2), m.at(2, 2)}));
    const core::Vec3 z = core::cross(x, y);
    matrix_ = core::Mat4::identity();
    const core::Vec3 axes[3] = {x, y, z};
    for (int c = 0; c < 3; c++) {
        matrix_.at(0, c) = axes[c].x;
        matrix_.at(1, c) = axes[c].y;
        matrix_.at(2, c) = axes[c].z;
        matrix_.at(c, 3) = m.at(c, 3);
    }
}

f32 CAM_PlayableActorCamera::focal(int fovOptionDegrees) const {
    const f32 f = zoom * focaleCurrent * f32(double(fovOptionDegrees)) * 0.017453292f;
    return std::clamp(f, 0.05f, 2.8f);
}

}  // namespace rabbids
