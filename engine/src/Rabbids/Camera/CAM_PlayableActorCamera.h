#pragma once

#include <vector>

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::CAM_PlayableActorCamera (CineCAM_mesh.obj's AI, registration 0x10195CD0, vtable
// 0x10335B18; base rabbids::CAM_CinematicCamera, [I] not mirrored (its m_TargetBone, the CCTV mode's
// object and offset, m_EmptyObject), and so rabbids::CAM_BaseCamera, BaseCameras.h): the
// player's camera, in its game player's camera slot 0. Its view starts from the target puppet's
// head frame (the first person's CamProp1, the third person's CamBox), in two modes: 1, the first
// person (from the start), and 2, asked for by the grab's kills, the player's death, the backpack
// (0x10193630, 0x10193610) and left at the paired actions' ends (0x101935F0), which turns the views'
// puppet into the third person's (rabbids::PlayableActor's set-up, docs/player.md The swap); for a
// third-person puppet the view is then m_CamMode's (CAM_PlayableActorCamera.cpp), its sphere
// cast keeps it out of the walls (CAM_PlayableActorCamera.cpp) and mode 5 runs the custom
// camera, GPE_Camera.obj (CAM_PlayableActorCamera.cpp). The view is set as the camera
// object's matrix; the views manager's views take it (rabbids::ViewportManager: the focal
// 0x102E0A60, the matrix at the frame's end 0x102E0C10). docs/player.md, Camera.
namespace Rabbids {

class HumanPuppet;

class CAM_PlayableActorCamera final : public CAM_BaseCamera {
public:
    static constexpr const char* kClassName = "rabbids::CAM_PlayableActorCamera";

    explicit CAM_PlayableActorCamera(const reflx::View& camera);

    // vt+0x10 (0x10192170): the base's (0x10190E80: apply and render ranks 50, no blend, no zoom,
    // the blend's start matrix the identity), the camera object's action kit, not dead.
    void reset() override;

    // vt+0x14 (0x10195860): first person, the data's blend times kept, no request.
    void init() override;

    // vt+0x1C (0x10195AC0): the base's update (0x10190C40: the target puppet's head frame, the
    // modes, the blend; the player's spawn also runs it, with no time).
    void update(f32 dt) override;

    // vt+0x50 (0x10193660): the base's; then, with the game flags' bits 3, 4 and 8 clear and the game
    // manager's HUD gauges shown (0x10288C10), the game manager's 0x10289BA0 (its +0x4EC list's
    // scanned objects, 0x101DF630: each one's marker, scanner_pickable_marker.cpp)
    void frameEnd() override;

    // vt+0x54 (0x10192140, the cinematic camera's): m_EmptyObject's copy (+0xAC) when there's one,
    // else its own object. [I] m_EmptyObject is null in CineCAM_mesh's data: its own
    OBJ* viewObject() const override { return object; }

    // vt+0x58 (0x101944A0): the base's (0x10190A00), then for context 0 mode 1 (+0x1E8, +0x1E4),
    // for 1 mode 2 with no blend and +0x1EC set, for another no blend and +0x1EC set. The camera's
    // own switches call the base's alone
    void contextSet(i32 context) override;

    // The requests, taken by the view's next update (0x10194DE0; the last one asked wins):
    // 0x101935F0: back to mode 1; `noBlend` (+0x2A8) keeps +0x1EC clear.
    void firstPersonRequest(bool noBlend);

    // 0x10193630: mode 2 with m_CamMode `camMode`.
    void thirdPersonRequest(i32 camMode);

    // 0x10193610: mode 2 with these parameters.
    void thirdPersonRequest(const CamModeParams& params);

    // 0x10194570: a world camera frame becomes the global mode's angles and,
    // when requested, its offset from the target's puppet.
    void globalFrameSet(const Gear::Mat4& frame, bool setPosition);

    // 0x10191E10: the player's death (+0xB4): when it becomes set, the death's sound and music.
    void deadSet(bool dead);
    bool dead() const { return dead_; }
    f32 shakeDuration(i32 action) const;  // 0x10191ED0
    void shakeAction(i32 action);        // 0x10191F30 / 0x10191DA0 / 0x10191F80 / 0x10191FE0

    // +0x1E8: 1 first person, 2 the other modes.
    i32 mode() const { return mode_; }

    // +0x1ED (the parameters' +0x2D)
    void flag1EDSet(bool on) { lagFollowsPad_ = on; }

    // +0x154..+0x160: the view's limits, the lag's input's scales (left, right, down, up: −1, 1,
    // −1, 1 from the init; behaviour 0x43 sets them again)
    void limitsSet(f32 left, f32 right, f32 down, f32 up) {
        limits_[0] = left;
        limits_[1] = right;
        limits_[2] = down;
        limits_[3] = up;
    }

private:
    // 0x10195AC0's end: the water on the lens started or let fade as the view goes under the
    // target's water or its actor under a water curtain, or out (docs/gameplay/water.md 4)
    void waterScreenCheck();

    // vt+0x44 (0x10194DE0): the requests, the view relative to the puppet, the modes' changes.
    void view(Gear::Mat4& viewMatrix, f32 dt) override;

    // 0x10194DE0's part for a third-person puppet (kind 2): m_CamMode's view
    // (CAM_PlayableActorCamera.cpp)
    void thirdView(Gear::Mat4& viewMatrix, HumanPuppet& puppet, const Gear::Mat4& puppetMatrix, f32 dt);

    // 0x10194DE0's lag (modes 0, 3, 4 and 5): the pad's look (the actor's +0xC24, with +0x1ED) by
    // the limits, smoothed at 3.3 / s into +0x1F0 / +0x1F4, turns the view about the world's Z
    // (0x10195BE0) and its own X (0x10024A40)
    void lagApply(Gear::Mat4& viewMatrix, HumanPuppet& puppet, f32 dt);

    // vt+0x48 (0x101945F0): for a third-person puppet with +0x238, a sphere cast from the puppet
    // toward the view brings the view in front of what it hits (CAM_PlayableActorCamera.cpp)
    void viewAfter(Gear::Mat4& view, f32 dt) override;

    // 0x101936C0: the custom camera's action whose view the puppet sees best (none to keep the
    // current one), CAM_PlayableActorCamera.cpp
    i32 customPick();

    // 0x10193060's mode-5 part: the custom camera put on the block's object and its actions
    void customSet(const CamModeParams& params);

    // 0x10195860's part: the custom camera's object (m_CustomCam_Object) applied just before the
    // camera, its action kit and skeleton
    void customInit();

    // 0x10192FE0, 0x101934B0, 0x10193060: the switches the view makes from the requests.
    void firstPersonSet(bool noBlend);
    void thirdPersonSet(i32 camMode);
    void thirdPersonSet(const CamModeParams& params);

    // The end of a switch to mode 2 (0x101934B0 / 0x10193060): the pad's rumble m_Rumble_Decorpo
    // ([I] not mirrored, 0x10194510).
    void thirdPersonEnd();

    // The data's (CineCAM_mesh.reflx)
    f32 m_FirstToThirdBlendTime = 0;                // m_FirstToThirdBlendTime (+0xBC)
    MathCurve* m_FirstToThirdBlendFactor = nullptr; // m_FirstToThirdBlendFactor (+0xC0)
    f32 m_ThirdToFirstBlendTime = 0;                // m_ThirdToFirstBlendTime (+0xC8)
    MathCurve* m_ThirdToFirstBlendFactor = nullptr; // m_ThirdToFirstBlendFactor (+0xCC)
    i32 camMode_ = 0;                               // m_CamMode (+0xD4)
    Gear::Vec3 m_Attached_To_Bone_Offset{};         // m_Attached_To_Bone_Offset (+0xD8)
    f32 m_Attached_To_Bone_Focale = 0;              // m_Attached_To_Bone_Focale (+0xE4)
    Gear::Vec3 m_Look_To_Aim_Offset{};              // m_Look_To_Aim_Offset (+0xF0)
    f32 m_Look_To_Aim_Focale = 0;                   // m_Look_To_Aim_Focale (+0xFC)
    Gear::Vec3 m_Local_Offset{}, localAngle_{};     // m_Local_Offset (+0x100), m_Local_Angle (+0x10C)
    f32 m_Local_Offset_Focale = 0;                  // m_Local_Offset_Focale (+0x118)
    Gear::Vec3 m_Global_Offset{}, globalAngle_{};   // m_Global_Offset (+0x11C), m_Global_Angle (+0x128)
    f32 m_Global_Offset_Focale = 0;                 // m_Global_Offset_Focale (+0x134)
    f32 m_Attached_To_Object_Focale = 0;            // m_Attached_To_Object_Focale (+0x140)
    f32 m_CustomCam_Focale = 0;                     // m_CustomCam_Focale (+0x150)
    u32 customObjectKey_ = 0;                       // m_CustomCam_Object (+0x144): GPE_Camera.obj

    // The state
    MDF* kit_ = nullptr;                            // +0xB0: the camera object's action kit (the shakes)
    bool dead_ = false;                             // +0xB4
    Gear::Mat4 relFirst_;                           // +0x164: the first-person view in the puppet's frame
    Gear::Mat4 relThird_;                           // +0x1A4: the other modes' (never set in first person)
    i32 prevMode_ = 0;                              // +0x1E4
    i32 mode_ = 0;                                  // +0x1E8
    // [I] wayBackBlend_ is named by use: the first person's way back is blended, and the context change waits for
    // the blend
    bool wayBackBlend_ = false;                     // +0x1EC: the way back clears +0x2C at its start
    bool lagFollowsPad_ = false;  // +0x1ED: the view's lag follows the pad's look (parameters' +0x2D)
    f32 lag_[2] = {0, 0};  // +0x1F0, +0x1F4 (the third-person view's lag)
    Gear::Mat4 lastView_;  // +0x1F8
    bool collide_ = true;  // +0x238
    bool waterScreen_ = false;  // +0x300: the water screen asked for (0x10195AC0)
    f32 savedFocal_ = 0;  // +0x23C: the focal before mode 2, for the way back
    f32 firstToThirdTime0_ = 0;  // +0x240
    f32 thirdToFirstTime0_ = 0;  // +0x244
    f32 limits_[4] = {-1, 1, -1, 1};  // +0x154
    OBJ* followed_ = nullptr;  // +0x138: mode 4's object (the block's)
    OBJ* custom_ = nullptr;  // +0x144: the custom camera's object (m_CustomCam_Object)
    MDF* customKit_ = nullptr;  // +0x258: its action kit
    MDF* customSkeleton_ = nullptr;  // +0x25C: its skeleton
    std::vector<i32> customActions_;  // +0x260 (+0x264 data, +0x268 count): the block's actions
    i32 customAction_ = -1;  // +0x270: the one playing (an index in the actions)
    f32 customTime_ = 0;  // +0x274: the time in mode 5 since the last pick
    i32 request_ = 0;  // +0x278: 1 first person, 2 / 3 the other modes
    CamModeParams request3_;  // +0x27C (its first field also request 2's m_CamMode)
    bool requestNoBlend_ = false;  // +0x2A8
};

}  // namespace Rabbids
