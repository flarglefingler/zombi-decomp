#pragma once

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::CAM_BaseCamera (hash 0x53CAB952, size 0x8C, registration 0x10190EF0, constructor
// 0x101906B0, vtable 0x10335828; base ai::Model): a camera the views manager puts in its views
// (rabbids::ViewportManager, Rabbids/Managers/ViewportManager.h) from a game player's camera slots
// (Player::cameraSet, 0x1019A7C0). Its data: m_DisplayTarget (+0x24), the screen whose views take
// it (0 the TV's view 0, 1 the GamePad's main views, 2 the GamePad's second); m_Focale_Current
// (+0x28), its focal; m_cameraContext (+0x2C), the kind of camera the views manager lays the views
// out by (1 the player's third person, 4, 5 and 6 an application's on the TV: the sniper's 6). Its
// update (0x10190C40) puts its object at its target's frame through the view's hooks and the blend
// toward it, orthonormalised. The sniper application's camera (DRC_AppSniper_Camera) is one; the
// player's (CAM_PlayableActorCamera) derives from it (through rabbids::CAM_CinematicCamera: [I] not
// mirrored, docs/deviations.md T82). docs/player.md, Camera.
namespace rabbids {

class PlayableActor;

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

protected:
    // vt+0x44 / vt+0x48 (0x10272340 in the base: nothing): the view's hooks, before and after the
    // blend
    virtual void view(core::Mat4& m, f32 dt) {
        (void)m;
        (void)dt;
    }

    virtual void viewAfter(core::Mat4& m, f32 dt) {
        (void)m;
        (void)dt;
    }

    // 0x10190AD0: the blend from +0x40 to the view, and the focal
    void blendStep(core::Mat4& m, f32 dt);

    // 0x10190A30
    void blendStart(const core::Mat4& from, f32 time, f32 focalTo, MathCurve* curve);

    PlayableActor* target_ = nullptr;        // +0x30
    i32 m_cameraContext = 0;                        // +0x2C m_cameraContext
    f32 blend_ = 0;                          // +0x38: what's left of the blend, 1 -> 0
    f32 blendTime_ = 0;                      // +0x3C
    core::Mat4 blendFrom_;                   // +0x40
    f32 focalFrom_ = 0, focalTo_ = -1;       // +0x80, +0x84 (−1 from the constructor)
    MathCurve* blendCurve_ = nullptr;  // +0x88
};

}  // namespace rabbids
