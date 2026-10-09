#pragma once

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::CAM_PlayableActorCamera (CineCAM_mesh.obj's AI, registration 0x10195CD0, vtable
// 0x10335B18): the player's camera. Its view is the target puppet's head frame (the CamProp1
// bone), in two modes: 1, the first person (from the start), and 2, asked for by the grab's kills
// and the player's death (0x10193630) and left at the paired actions' ends (0x101935F0), which in
// the third person would move the view by m_CamMode and blend the focal toward the mode's. For
// the first-person puppet the switches only blend, and with CineCAM_mesh's data (times 0, factor
// curves falling to 0) the view and the focal stay as they are. The view is set as the camera
// object's matrix; the viewport takes the object's matrix and the field of view from the focal
// (0x102E0A60, 0x102E0C10). docs/player.md, Camera.
namespace rabbids {

class PlayableActor;

// The parameters of a mode-2 switch by request 3 (0x10193060), the struct 0x100F46A0 makes (these
// defaults) and 0x10192EA0 copies into the camera's +0x27C. Negative times and focal take the
// camera's own. [I] Its object (+0x28), actions (+0x30) and matrix (+0x40), for the modes 4 and 5
// (attached to an object, the custom camera), aren't mirrored.
struct zd_CamModeParams {
    i32 camMode = 1;            // +0: m_CamMode's values (0 attached to the bone .. 5 custom)
    f32 firstToThirdTime = 0;   // +4
    f32 thirdToFirstTime = 0;   // +8
    f32 focal = -1;             // +0xC
    core::Vec3 offset{};        // +0x10: the mode's offset (modes 0 to 3)
    core::Vec3 angle{};         // +0x1C: the mode's angle (modes 2 and 3)
    bool flag2C = true;         // +0x2C: the camera's +0x1EC is its negation
    bool flag2D = false;        // +0x2D: the camera's +0x1ED
    bool collide = true;        // +0x80: the camera's +0x238
};

class CAM_PlayableActorCamera final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::CAM_PlayableActorCamera";

    explicit CAM_PlayableActorCamera(const reflx::View& camera);

    // vt+0x10 (0x10192170): 0x10190E80 (apply rank 50, no blend, no zoom, the blend's start
    // matrix the identity), the camera object's action kit, not dead.
    void zd_Reset() override;
    // vt+0x14 (0x10195860): first person, the data's blend times kept, no request.
    void zd_Init() override;
    // vt+0x1C (0x10195AC0): the view (0x10190C40), then the viewport.
    void zd_Update(f32 dt) override;

    // 0x10190970: the actor the camera follows (whose puppet gives the head frame).
    void setTarget(PlayableActor* actor) { target_ = actor; }
    // 0x10190C40: the view from the target's puppet (its head frame, the modes, the blend),
    // orthonormalised and set on the camera object; then the viewport. (The player's spawn also
    // runs it, with no time.)
    void update(f32 dt);

    // The requests, taken by the view's next update (0x10194DE0; the last one asked wins):
    // 0x101935F0: back to mode 1; `noBlend` (+0x2A8) keeps +0x1EC clear.
    void firstPersonRequest(bool noBlend);
    // 0x10193630: mode 2 with m_CamMode `camMode`.
    void thirdPersonRequest(i32 camMode);
    // 0x10193610: mode 2 with these parameters.
    void thirdPersonRequest(const zd_CamModeParams& params);

    // 0x10191E10: the player's death (+0xB4): when it becomes set, the death's sound and music.
    void deadSet(bool dead);
    bool dead() const { return dead_; }
    // +0x1E8: 1 first person, 2 the other modes.
    i32 mode() const { return mode_; }
    // +0x38: what's left of the blend (behaviour 0x43 waits for 0)
    f32 blend() const { return blend_; }
    // +0x1ED (the parameters' +0x2D)
    void zd_Flag1EDSet(bool on) { flag1ED_ = on; }
    // +0x154..+0x160: the view's limits (−1, 1, −1, 1 from the init; behaviour 0x43 sets them
    // again). [I] What reads them (the custom camera's) isn't mirrored
    void zd_LimitsSet(f32 a, f32 b, f32 c, f32 d) {
        limits_[0] = a;
        limits_[1] = b;
        limits_[2] = c;
        limits_[3] = d;
    }

    // The vertical field of view in radians before CAM_ViewFocalSet clamps it (0x102E0A60):
    // zoom · m_Focale_Current · the FOV option (degrees) · π/180.
    f32 focal(int fovOptionDegrees) const;

    f32 focaleCurrent = 1;  // m_Focale_Current (+0x28)
    f32 zoom = 1;           // +0x34: 1 / the running zoom (PlayableActor::updateRunningZoom)

private:
    // vt+0x44 (0x10194DE0): the requests, the view relative to the puppet, the modes' changes.
    void view(core::Mat4& m, f32 dt);
    // 0x10190AD0: the blend from +0x40 to the view, and the focal.
    void blend(core::Mat4& m, f32 dt);
    // 0x10190A30
    void blendStart(const core::Mat4& from, f32 time, f32 focalTo, zd_MTH_tt_Curve* curve);
    // 0x10190A00 (vt+0x58 of the base)
    void thirdFlagSet(i32 on);
    // 0x10192FE0, 0x101934B0, 0x10193060: the switches the view makes from the requests.
    void firstPersonSet(bool noBlend);
    void thirdPersonSet(i32 camMode);
    void thirdPersonSet(const zd_CamModeParams& p);
    // The end of a switch to mode 2 (0x101934B0 / 0x10193060): the pad's rumble m_Rumble_Decorpo
    // ([I] not mirrored, 0x10194510).
    void thirdPersonEnd();

    PlayableActor* target_ = nullptr;  // +0x30

    // The data's (CineCAM_mesh.reflx)
    f32 firstToThirdTime_ = 0;                     // m_FirstToThirdBlendTime (+0xBC)
    zd_MTH_tt_Curve* firstToThirdCurve_ = nullptr;  // m_FirstToThirdBlendFactor (+0xC0)
    f32 thirdToFirstTime_ = 0;                     // m_ThirdToFirstBlendTime (+0xC8)
    zd_MTH_tt_Curve* thirdToFirstCurve_ = nullptr;  // m_ThirdToFirstBlendFactor (+0xCC)
    i32 camMode_ = 0;                              // m_CamMode (+0xD4)
    core::Vec3 boneOffset_{};                      // m_Attached_To_Bone_Offset (+0xD8)
    f32 boneFocal_ = 0;                            // m_Attached_To_Bone_Focale (+0xE4)
    core::Vec3 lookToAimOffset_{};                 // m_Look_To_Aim_Offset (+0xF0)
    f32 lookToAimFocal_ = 0;                       // m_Look_To_Aim_Focale (+0xFC)
    core::Vec3 localOffset_{}, localAngle_{};      // m_Local_Offset (+0x100), m_Local_Angle (+0x10C)
    f32 localFocal_ = 0;                           // m_Local_Offset_Focale (+0x118)
    core::Vec3 globalOffset_{}, globalAngle_{};    // m_Global_Offset (+0x11C), m_Global_Angle (+0x128)
    f32 globalFocal_ = 0;                          // m_Global_Offset_Focale (+0x134)
    f32 objectFocal_ = 0;                          // m_Attached_To_Object_Focale (+0x140)
    f32 customFocal_ = 0;                          // m_CustomCam_Focale (+0x150)

    // The state
    zd_MDF* kit_ = nullptr;          // +0xB0: the camera object's action kit (the shakes)
    bool dead_ = false;              // +0xB4
    i32 third_ = 0;                  // +0x2C (0x10190A00)
    f32 blend_ = 0;                  // +0x38: what's left of the blend, 1 -> 0
    f32 blendTime_ = 0;              // +0x3C
    core::Mat4 blendFrom_;           // +0x40
    f32 focalFrom_ = 0, focalTo_ = 0;  // +0x80, +0x84
    zd_MTH_tt_Curve* blendCurve_ = nullptr;  // +0x88
    core::Mat4 relFirst_;            // +0x164: the first-person view in the puppet's frame
    core::Mat4 relThird_;            // +0x1A4: the other modes' (never set in first person)
    i32 prevMode_ = 0;               // +0x1E4
    i32 mode_ = 0;                   // +0x1E8
    bool flag1EC_ = false;           // +0x1EC: the way back clears +0x2C at its start
    bool flag1ED_ = false;           // +0x1ED
    f32 lag_[2] = {0, 0};            // +0x1F0, +0x1F4 (the third-person view's lag)
    core::Mat4 lastView_;            // +0x1F8
    bool collide_ = true;            // +0x238
    f32 savedFocal_ = 0;             // +0x23C: the focal before mode 2, for the way back
    f32 firstToThirdTime0_ = 0;      // +0x240
    f32 thirdToFirstTime0_ = 0;      // +0x244
    f32 limits_[4] = {-1, 1, -1, 1};  // +0x154
    i32 request_ = 0;                // +0x278: 1 first person, 2 / 3 the other modes
    zd_CamModeParams request3_;      // +0x27C (its first field also request 2's m_CamMode)
    bool requestNoBlend_ = false;    // +0x2A8
};

}  // namespace rabbids
