#pragma once

#include "reflx/reflection.h"
#include "core/math.h"

// rabbids::CAM_PlayableActorCamera (CineCAM_mesh.obj's AI, registration 0x10195CD0), in first
// person: the view is the puppet's head frame, the CamProp1 bone, with no offset and no
// collision (0x10195AC0 -> 0x10190C40); the viewport's field of view comes from the focal
// (0x102E0A60). docs/player.md, Camera.
namespace rabbids {

class HumanPuppetFPS;

class CAM_PlayableActorCamera {
public:
    explicit CAM_PlayableActorCamera(const reflx::View& camera);

    // The camera's matrix from the puppet's head frame, orthonormalised (X right, Y the view
    // direction, Z up; translation the eye).
    void update(const HumanPuppetFPS& puppet);
    const core::Mat4& matrix() const { return matrix_; }
    core::Vec3 position() const { return {matrix_.at(0, 3), matrix_.at(1, 3), matrix_.at(2, 3)}; }
    core::Vec3 look() const { return {matrix_.at(0, 1), matrix_.at(1, 1), matrix_.at(2, 1)}; }
    core::Vec3 up() const { return {matrix_.at(0, 2), matrix_.at(1, 2), matrix_.at(2, 2)}; }

    // The vertical field of view in radians (0x102E0A60, clamped like CAM_ViewFocalSet 0x64A190):
    // zoom · m_Focale_Current · the FOV option (degrees) · π/180.
    f32 focal(int fovOptionDegrees) const;

    f32 focaleCurrent = 1;  // m_Focale_Current (+0x28)
    f32 zoom = 1;           // +0x34: 1 / the running zoom (PlayableActor::updateRunningZoom)

private:
    core::Mat4 matrix_;
};

}  // namespace rabbids
