#include "Rabbids/Camera/cam_playable_actor_camera.h"

#include <cmath>

#include "Rabbids/Math/curves.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/tuning.h"

namespace rabbids {

void CAM_PlayableActorCamera::frameEnd() {
    // 0x10193660: the base's (0x10190910), then, with the game flags' bits 3, 4 and 8 clear (0x8,
    // 0x10, 0x100: the torch's own test) and the game manager's HUD gauges shown (0x10288C10), the
    // game manager's walk of the scannables (0x10289BA0)
    CAM_BaseCamera::frameEnd();
    const GameFlow* flow = GameFlow::instance();
    if (flow && (flow->flags() & (0x10u | 0x100u | 0x8u))) return;
    if (GameManager* gm = GameManager::instance(); gm && gm->hudGaugesShown()) gm->scannableMarkers();
}

CAM_PlayableActorCamera::CAM_PlayableActorCamera(const reflx::View& camera) : CAM_BaseCamera(camera) {
    // The registration 0x10195CD0's fields (the base's, m_DisplayTarget, m_Focale_Current and
    // m_cameraContext, read by CAM_BaseCamera)
    Tuning t(camera, kClassName);
    m_FirstToThirdBlendTime = t.f("m_FirstToThirdBlendTime");
    m_FirstToThirdBlendFactor = curveGet(t.key("m_FirstToThirdBlendFactor"));
    m_ThirdToFirstBlendTime = t.f("m_ThirdToFirstBlendTime");
    m_ThirdToFirstBlendFactor = curveGet(t.key("m_ThirdToFirstBlendFactor"));
    camMode_ = t.i("m_CamMode");
    m_Attached_To_Bone_Offset = t.v("m_Attached_To_Bone_Offset");
    m_Attached_To_Bone_Focale = t.f("m_Attached_To_Bone_Focale");
    m_Look_To_Aim_Offset = t.v("m_Look_To_Aim_Offset");
    m_Look_To_Aim_Focale = t.f("m_Look_To_Aim_Focale");
    m_Local_Offset = t.v("m_Local_Offset");
    localAngle_ = t.v("m_Local_Angle");
    m_Local_Offset_Focale = t.f("m_Local_Offset_Focale");
    m_Global_Offset = t.v("m_Global_Offset");
    globalAngle_ = t.v("m_Global_Angle");
    m_Global_Offset_Focale = t.f("m_Global_Offset_Focale");
    m_Attached_To_Object_Focale = t.f("m_Attached_To_Object_Focale");
    m_CustomCam_Focale = t.f("m_CustomCam_Focale");
    customObjectKey_ = t.key("m_CustomCam_Object");
    // (The constructor 0x10192890: +0x164 and +0x1A4 the identity, +0x1F8 too, +0x238 set.)
    // m_EmptyObject is null in the instance, so the view object is the camera itself (0x10195860)
}

void CAM_PlayableActorCamera::reset() {
    // 0x10192170: the base's (0x10190E80); the object's action kit (MDF 0xF, the shakes'
    // Cam_Shk.ack); +0xB8 cleared; not dead (without the death's sound)
    CAM_BaseCamera::reset();
    kit_ = g_AIFunctionTable->OBJ_MDFGet(object, 0xF, 0);
    if (dead_) dead_ = false;
}

void CAM_PlayableActorCamera::init() {
    // 0x10195860: first person; (0x10192030: the m_EmptyObject's bone link, none); the data's
    // blend times kept for the requests that don't give theirs; no request; the view limits
    // (+0x154: −1, 1, −1, 1) and the last view the identity; the custom camera's object (mode 5)
    // applied just before the camera, its action kit and skeleton; no custom action yet; the water
    // screen off (+0x300)
    mode_ = 1;
    waterScreen_ = false;
    firstToThirdTime0_ = m_FirstToThirdBlendTime;
    thirdToFirstTime0_ = m_ThirdToFirstBlendTime;
    request_ = 0;
    flag1ED_ = false;
    lag_[0] = lag_[1] = 0;
    limits_[0] = -1.0f;
    limits_[1] = 1.0f;
    limits_[2] = -1.0f;
    limits_[3] = 1.0f;
    lastView_ = core::Mat4{};
    collide_ = true;
    customKit_ = nullptr;
    customSkeleton_ = nullptr;
    customAction_ = -1;
    customTime_ = 0.0f;
    customInit();
}

void CAM_PlayableActorCamera::update(f32 dt) {
    // 0x10195AC0: the base's update (0x10190C40), then the water on the lens
    if (target_ && target_->puppet()) cameraUpdate(dt);
    waterScreenCheck();
}

void CAM_PlayableActorCamera::waterScreenCheck() {
    // 0x10195AC0's end: the target's puppet (+0x30 vt+0xC) deeper than 0 in water (+0x294; [I] the
    // test reads the depth alone, which the ray zeroes out of water) puts the view under it while
    // the camera's object is below the surface (the puppet's object's z + the depth, strictly);
    // that or the actor's water curtain (+0x310) on its change (+0x300): the actor's water screen
    // started (0x100E5130, immediate when under the water) or let fade (0x100E5270(0))
    if (!target_ || !target_->puppet() || !object) return;
    Puppet* p = target_->puppet();
    bool under = false;
    if (0.0f < p->waterDepth()) {
        const f32 surface = p->object->posGet().z + p->waterDepth();
        under = object->posGet().z < surface;
    }

    const bool on = target_->underWaterCurtain() || under;
    if (waterScreen_ == on) return;
    if (on)
        target_->waterScreenStart(under);
    else
        target_->waterScreenStop(false);
    waterScreen_ = on;
}

f32 CAM_PlayableActorCamera::shakeDuration(i32 action) const {
    // 0x10191ED0
    const auto& ai = *g_AIFunctionTable;
    return kit_ && ai.ACT_ActionExists(kit_, action) ? ai.ACT_ActionDurationGet(kit_, action, 0) : 0.0f;
}

void CAM_PlayableActorCamera::shakeAction(i32 action) {
    const auto& ai = *g_AIFunctionTable;

    // 0x100E34D0's 0x10191F30 / 0x10191DA0: only restart a different or finished action.
    if (!kit_ || (ai.ACT_CurGet(kit_) == action && !ai.ACT_CurFinished(kit_))) return;
    if (action == -1) action = 0;  // 0x10191FE0
    if (ai.ACT_ActionExists(kit_, action)) ai.ACT_CurSet(kit_, action, 0);  // 0x10191F80
}

void CAM_PlayableActorCamera::contextSet(i32 context) {
    // 0x101944A0
    CAM_BaseCamera::contextSet(context);
    if (context == 0) {
        mode_ = 1;
        prevMode_ = 1;
        return;
    }

    blend_ = 0;
    if (context == 1) {
        mode_ = 2;
        prevMode_ = 2;
    }

    flag1EC_ = true;
}

}  // namespace rabbids
