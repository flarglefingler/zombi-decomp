#pragma once

#include "abi/ai_model.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::CAM_PlayableActorCamera (CineCAM_mesh.obj's AI, registration 0x10195CD0), in first
// person: the view is the puppet's head frame, the CamProp1 bone, with no offset and no
// collision (0x10195AC0 -> 0x10190C40), set as the camera object's matrix; the viewport takes
// the object's matrix and the field of view from the focal (0x102E0A60, 0x102E0C10).
// docs/player.md, Camera.
namespace rabbids {

class PlayableActor;

class CAM_PlayableActorCamera final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::CAM_PlayableActorCamera";

    explicit CAM_PlayableActorCamera(const reflx::View& camera);

    // 0x10190E80: apply rank 50, after the actor and its puppet; no zoom.
    void zd_Init() override;
    // 0x10195AC0: the view from the target's puppet, then the viewport.
    void zd_Update(f32 dt) override;

    // 0x10190970: the actor the camera follows (whose puppet gives the head frame).
    void setTarget(PlayableActor* actor) { target_ = actor; }
    // The camera's matrix from the puppet's head frame, orthonormalised (X right, Y the view
    // direction, Z up; translation the eye), set on the camera object; then the viewport.
    void update();

    // The vertical field of view in radians before CAM_ViewFocalSet clamps it (0x102E0A60):
    // zoom · m_Focale_Current · the FOV option (degrees) · π/180.
    f32 focal(int fovOptionDegrees) const;

    f32 focaleCurrent = 1;  // m_Focale_Current (+0x28)
    f32 zoom = 1;           // +0x34: 1 / the running zoom (PlayableActor::updateRunningZoom)

private:
    PlayableActor* target_ = nullptr;
};

}  // namespace rabbids
