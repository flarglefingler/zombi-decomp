#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// The cameras of the game's views, and the parameters of the player camera's modes. Three parts:
//   CAM_BaseCamera       a camera the views manager (ViewportManager) puts in its views; the sniper application's
//                        camera is one, and the player's camera derives from it
//   CAM_CinematicCamera  a camera whose view is an object hung on a bone, which a cinematic's animation plays
//   CamModeParams        the parameters of the player camera's switch to a third-person mode (and the block
//                        camModeParamsCustom makes for the custom camera)
// Was: cam_base_camera.h, cam_cinematic_camera.h, cam_mode_params.h.
// Specified by docs/player.md, Camera; docs/gameplay/flow/scripts.md, Cinematic cameras.

namespace Rabbids {

class PlayableActor;

// rabbids::CAM_BaseCamera (hash 0x53CAB952, size 0x8C, registration 0x10190EF0, constructor
// 0x101906B0, vtable 0x10335828; base ai::Model): a camera the views manager puts in its views
// (rabbids::ViewportManager, Rabbids/Camera/ViewportManager.h) from a game player's camera slots
// (Player::cameraSet, 0x1019A7C0). Its data: m_DisplayTarget (+0x24), the screen whose views take
// it (0 the TV's view 0, 1 the GamePad's main views, 2 the GamePad's second); m_Focale_Current
// (+0x28), its focal; m_cameraContext (+0x2C), the kind of camera the views manager lays the views
// out by (1 the player's third person, 4, 5 and 6 an application's on the TV: the sniper's 6). Its
// update (0x10190C40) puts its object at its target's frame through the view's hooks and the blend
// toward it, orthonormalised. The sniper application's camera (DRC_AppSniper_Camera) is one; the
// player's (CAM_PlayableActorCamera) derives from it (through rabbids::CAM_CinematicCamera: [I] not
// mirrored, docs/deviations.md T82). docs/player.md, Camera.
class CAM_BaseCamera : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::CAM_BaseCamera";

    explicit CAM_BaseCamera(const reflx::View& camera);

    // vt+0x10 (0x10190E80): the object's apply and render ranks 50, no blend, no zoom, the blend's
    // start matrix the identity (0x10048FB0)
    void reset() override;

    // vt+0x1C (0x10190C40)
    void update(f32 dt) override { cameraUpdate(dt); }

    // 0x10190C40: M = the object's matrix (vt+0x3C), the target's frame over it when there's a
    // target (its vt+0: the playable actor's 0x10051070, its puppet's vt+0x15C, else the actor
    // object's matrix); the view (vt+0x44); the blend (0x10190AD0); vt+0x48; orthonormalised keeping
    // X (Y = Z × X, Z = X × Y, each normalised) and set on the object (vt+0x40)
    void cameraUpdate(f32 dt);

    // vt+0x50 (0x10190910): at the views' frame end (0x102E0C10), the target's vt+8 (the playable
    // actor's camera part's: nothing, 0x101FFEF0)
    virtual void frameEnd() {}

    // vt+0x54 (0x10190E60): the object the views take their view from, its own
    virtual OBJ* viewObject() const { return object; }

    // vt+0x58 (0x10190A00): m_cameraContext; a change has the views manager (when there's one) lay
    // its views out again (0x102DF440)
    virtual void contextSet(i32 context);
    i32 context() const { return m_cameraContext; }

    // +0x38: what's left of the blend (behaviour 0x43 waits for 0)
    f32 blend() const { return blend_; }

    // 0x10190970: the target the view starts from (an entity's camera part, its +0x30, which keeps
    // the cameras that follow it: [I] the playable actor's, the only one)
    void setTarget(PlayableActor* actor) { target_ = actor; }
    PlayableActor* target() const { return target_; }

    // +0x34: the focal's factor, 1 from the reset: the player's running zoom (PlayableActor::
    // updateRunningZoom), the sniper's zoom (0x101D7A80)
    f32 zoom = 1;

    // m_DisplayTarget (+0x24): the views manager forces 0 for a second camera of context 4, 5 or 6
    // (0x102DFD80)
    i32 displayTarget = 0;
    f32 focaleCurrent = 1;  // m_Focale_Current (+0x28)

    friend class ViewportManager;  // 0x102E07D0/0x102E0890 call 0x10190A30's blendStart

    // The values of m_cameraContext (the kind of camera the views manager lays the views out by,
    // ViewportManager.h), as the layout (0x102DF440), the views' kinds (0x102DF700) and the display modes
    // (0x102DFBE0) test them: 0 the first person (0x102DF700), 1 the player's third person, 2 a GamePad camera
    // (0x102DFBE0), 3 another kind the kinds' test leaves out (0x102DF700, [I] no camera of it is known),
    // 4, 5 and 6 an application's on the TV (the sniper's 6, 0x102DFD80)
    static constexpr i32 kContextFirstPerson = 0;
    static constexpr i32 kContextThirdPerson = 1;
    static constexpr i32 kContextGamePad = 2;
    static constexpr i32 kContextOther = 3;
    static constexpr i32 kContextApplication4 = 4;
    static constexpr i32 kContextApplication5 = 5;
    static constexpr i32 kContextApplicationSniper = 6;

protected:
    // vt+0x44 / vt+0x48 (0x10272340 in the base: nothing): the view's hooks, before and after the
    // blend
    virtual void view(Gear::Mat4& frame, f32 dt) {
        (void)frame;
        (void)dt;
    }

    virtual void viewAfter(Gear::Mat4& frame, f32 dt) {
        (void)frame;
        (void)dt;
    }

    // 0x10190AD0: the blend from +0x40 to the view, and the focal
    void blendStep(Gear::Mat4& frame, f32 dt);

    // 0x10190A30
    void blendStart(const Gear::Mat4& from, f32 time, f32 focalTo, MathCurve* curve);

    PlayableActor* target_ = nullptr;        // +0x30
    i32 m_cameraContext = 0;                        // +0x2C m_cameraContext
    f32 blend_ = 0;                          // +0x38: what's left of the blend, 1 -> 0
    f32 blendTime_ = 0;                      // +0x3C
    Gear::Mat4 blendFrom_;                   // +0x40
    f32 focalFrom_ = 0, focalTo_ = -1;       // +0x80, +0x84 (−1 from the constructor)
    MathCurve* blendCurve_ = nullptr;  // +0x88
};

// rabbids::CAM_CinematicCamera (hash 0x86410790, size 0xBC, registration 0x10192210, constructor
// 0x10191C00, vtable 0x10335A10; base rabbids::CAM_BaseCamera): a camera whose view is an object
// hung on a bone of its own skeleton, which a cinematic's animation track plays. Its data:
// m_TargetBone (+0x8C), the bone; m_EmptyObject (+0xA4), the object copied onto it;
// m_CCTVMode_Object (+0x90) and m_CCTVMode_ObjectOffset (+0x98), which nothing of this class
// reads. Four level cameras are of this class: the Circus button's
// (CineCam_CBrkLnChurch_PrezButton), the bunker's injection, the Ravens' flat's fall and the
// ending's (CineCam_CThaToCI_TOWER_EvacFINAL). The player's camera derives from it in the DLL
// with no m_EmptyObject (cam_playable_actor_camera.h). docs/gameplay/flow/scripts.md, Cinematic
// cameras.
class CAM_CinematicCamera final : public CAM_BaseCamera {
public:
    static constexpr const char* kClassName = "rabbids::CAM_CinematicCamera";

    explicit CAM_CinematicCamera(const reflx::View& camera);

    // vt+0x10 (0x10192170): the bone's object forgotten (+0xAC), the base's reset, the object's
    // action kit (MDF 0xF, +0xB0), +0xB8 and +0xB4 cleared
    void reset() override;

    // vt+0x14 (0x10192030): the bone's object made and linked
    void init() override;

    // vt+0x54 (0x10192140): the bone's object when there's one, else its own
    OBJ* viewObject() const override { return boneObject_ ? boneObject_ : object; }

private:
    i32 m_TargetBone = -1;           // +0x8C m_TargetBone
    u32 emptyObjectKey_ = 0;        // +0xA4 m_EmptyObject
    OBJ* boneObject_ = nullptr;  // +0xAC: m_EmptyObject's copy
    MDF* kit_ = nullptr;         // +0xB0
};

// The parameters of the player camera's switch to a third-person mode by request 3 (0x10193610;
// rabbids::CAM_PlayableActorCamera, cam_playable_actor_camera.h): the block 0x100F46A0 makes (these
// defaults; 0x100F4F50 lets its object reference go) and 0x10192EA0 copies into the camera's
// +0x27C. Negative times and focal take the camera's own. docs/player.md, Camera, The modes.
struct CamModeParams {
    i32 camMode = 1;               // +0: m_CamMode's values (0 attached to the bone .. 5 custom)
    f32 firstToThirdTime = 0;      // +4
    f32 thirdToFirstTime = 0;      // +8
    f32 focal = -1;                // +0xC
    Gear::Vec3 offset{};           // +0x10: the mode's offset (modes 0 to 3)
    Gear::Vec3 angle{};            // +0x1C: the mode's angle (modes 2 and 3)
    OBJ* object = nullptr;      // +0x28: the object of modes 4 (followed) and 5 (the custom camera's)
    bool flag2C = true;            // +0x2C: the camera's +0x1EC is its negation
    bool flag2D = false;           // +0x2D: the camera's +0x1ED (the view's lag follows the pad)
    std::vector<i32> actions;      // +0x30 (+0x34 its data, +0x38 its count): the custom camera's
    Gear::Mat4 matrix;             // +0x40: the custom camera's frame in the object's
    bool collide = true;           // +0x80: the camera's +0x238
};

// 0x100F5290: a block for the custom camera (mode 5) on `object`, its frame `matrix` there, its
// times, focal and flags, and its actions by `actionSet`: a hundred g (0 to 10) with 0 gives the
// four actions 20 g + 1 to 20 g + 4, with 1 to 4 that one of them (behaviour 0x43's 0: 1 to 4);
// any other none
CamModeParams camModeParamsCustom(OBJ* object, i32 actionSet, const Gear::Mat4& matrix, f32 firstToThird,
                                  f32 thirdToFirst, f32 focal, bool flag2C, bool flag2D, bool collide);

}  // namespace Rabbids
