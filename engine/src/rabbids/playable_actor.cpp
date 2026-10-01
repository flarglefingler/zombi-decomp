#include "rabbids/playable_actor.h"

#include <cmath>

#include "core/log.h"
#include "rabbids/cam_playable_actor_camera.h"
#include "rabbids/curves.h"
#include "rabbids/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/player_manager.h"
#include "rabbids/tuning.h"
#include "rabbids/vector.h"

namespace rabbids {

PlayableActor::PlayableActor(const reflx::View& actor) {
    Tuning t(actor, kClassName);
    // Controller type 1 (keyboard and mouse) reads tweak index 0 (docs/player.md, Keys to stick).
    // The gamecode falls back to index 0's curves when the type's are null; with index 0 itself
    // there is nothing to fall back to.
    const reflx::View mv = actor.element("m_MoveTweaks", 0);
    if (!mv.valid()) LOG_ERROR("rabbids::PlayableActor: no m_MoveTweaks[0]");
    Tuning m(mv, "m_MoveTweaks[0]");
    tweak_.frictionCoefInAir = m.f("frictionCoef_InAir");
    tweak_.frictionCoefStoppingOnGround = m.f("frictionCoef_StoppingOnGround");
    tweak_.speedFactorInAir = m.f("speedFactor_InAir");
    tweak_.runMinPadInputToConsiderStrafing = m.f("runMinPadInputToConsiderStrafing");
    tweak_.blendOnJoyForMove = m.f("BlendOnJoyForMove");
    tweak_.runYmaxValue = m.f("runYmaxValue");
    tweak_.speedCoefFromPad = curveGet(m.key("speedCoefFromPadCurve"));
    tweak_.speedFactorFromStrafeAngle = curveGet(m.key("speedFactorFromStrafeAngle"));
    tweak_.speedCoefFromTimerSinceMoved = curveGet(m.key("speedCoefFromTimerSinceMoved"));
    tweak_.strafeAngleFromPadAngle = curveGet(m.key("strafeAngleFromPadAngle"));
    tweak_.runStrafeAngleFromPadAngle = curveGet(m.key("runStrafeAngleFromPadAngle"));
    tweak_.calibration = curveGet(m.key("CalibrationCurve"));
    tweak_.axeConvertionFromPadAngle = curveGet(m.key("AxeConvertionFromPadAngle"));
    tweak_.speedFactorInWater = curveGet(m.key("speedFactor_InWater"));
    if (tweak_.calibration) LOG_WARN("rabbids::PlayableActor: the move CalibrationCurve (FUN_100E3290) isn't implemented");

    crouchSpeedFactor_ = t.f("m_Crouch_SpeedFactor");
    firstMoveSpeed_ = t.f("m_FoleyWalkFirstMoveSpeed");
    firstMoveTime_ = t.f("m_FoleyWalkFirstMoveTime");
    const char* suffix[2] = {"", "_Easy"};
    for (int e = 0; e < 2; e++) {
        auto f = [&](const char* name) { return t.f((std::string(name) + suffix[e]).c_str()); };
        staminaLowThreshold_[e] = f("m_Stamina_LowTresholdPercentage");
        staminaNormalThreshold_[e] = f("m_Stamina_NormalTresholdPercentage");
        staminaDrainRunning_[e] = f("m_Stamina_DecreaseSpeedWhenRunning");
        staminaRefill_[e] = f("m_Stamina_IncreaseSpeedWhenIdle");
        staminaRefillLow_[e] = f("m_Stamina_IncreaseSpeedWhenIdleAndLow");
        staminaDelay_[e] = f("m_Stamina_DelayBeforeRefill");
        staminaDelayLow_[e] = f("m_Stamina_DelayBeforeRefillAndLow");
    }
    zoomIn_ = curveGet(t.key("m_ViewTweaks_RunningStartZoomCurve"));
    zoomOut_ = curveGet(t.key("m_ViewTweaks_RunningEndZoomCurve"));
    // The view tweaks (rabbids::ViewTweakData, 0x48 bytes, registration 0x100EB1E0): index 0's
    // ladder curves (the other profiles fall back to it, 0x100F4220 / 0x100F42D0)
    const reflx::View vt = actor.element("m_ViewTweaks", 0);
    if (!vt.valid()) LOG_ERROR("rabbids::PlayableActor: no m_ViewTweaks[0]");
    Tuning v(vt, "m_ViewTweaks[0]");
    ladderCurves_[0][0] = curveGet(v.key("ladder_ClimbUp_Input_Offset_Hor"));
    ladderCurves_[0][1] = curveGet(v.key("ladder_ClimbUp_Input_Offset_Ver"));
    ladderCurves_[1][0] = curveGet(v.key("ladder_ClimbDown_Input_Offset_Hor"));
    ladderCurves_[1][1] = curveGet(v.key("ladder_ClimbDown_Input_Offset_Ver"));

    // The torch
    displayFlashLight_ = t.b("m_displayFlashLight");
    flashLightTemplate_ = t.key("m_flashLightTemplate");
    offsetPos_[0] = t.v("m_flashLight_OffsetPos");
    offsetRotations_[0] = t.v("m_flashLight_OffsetRotations");
    blendCoef_[0] = t.f("m_flashLight_BlendCoef");
    offsetPos_[1] = t.v("m_flashLight_OffsetPos_Third");
    offsetRotations_[1] = t.v("m_flashLight_OffsetRotations_Third");
    blendCoef_[1] = t.f("m_flashLight_BlendCoef_Third");
    auto curves = [&](const char* name, zd_MTH_tt_Curve** out, size_t count) {
        const size_t n = actor.arraySize(name);
        if (n != count) LOG_WARN("rabbids::PlayableActor: %s has %zu curves, expected %zu", name, n, count);
        for (size_t i = 0; i < count && i < n; i++)
            if (auto key = actor.keyElement(name, i)) out[i] = curveGet(*key);
    };
    curves("m_flashLight_BlinkCurve", blinkCurves_, 10);
    curves("m_flashLight_CinematicCurve", cinematicCurves_, 10);
    curves("m_flashLight_JammerCurve", jammerCurves_, 3);
    fadeInCurve_ = curveGet(t.key("m_flashLight_FadeInCurve"));
    fadeOutCurve_ = curveGet(t.key("m_flashLight_FadeOutCurve"));
    consumeSpeed_ = t.f("m_flashLight_BatterieConsumeSpeed");
    consumeSpeedLowBeam_ = t.f("m_flashLight_BatterieConsumeSpeedLowBeam");
    highBeamToggleHoldTime_ = t.f("m_flashLight_HighBeamToggleHoldTime");
    fillinSpeed_ = t.f("m_flashLight_BatterieFillinSpeed");
    batteryTimeout_ = t.f("m_flashLight_BatterieTimeout");
    minToBlink_ = t.f("m_flashLight_BatterieMinToBlink");
    batteryBlinkCurve_ = curveGet(t.key("m_flashLight_BatterieBlink"));
    // (m_flashLight_BatterieMinToOrange has no reader in the DLL: the HUD's)
    flashLightUser_.actor = this;
}

PlayableActor::~PlayableActor() {
    // vt+0xB4 (0x100E11A0): the listener out of the user manager
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->zd_UserRemove(&flashLightUser_);
}

void PlayableActor::zd_Init() {
    // 0x100E72C0 (after the base's, 0x102562C0): the torch; its other fields (the health, the
    // actor's own sound helper) aren't mirrored. The behaviour table and the manager's channel
    // mask, 0xBF (vt+0x104 = 0x100E00A0 -> 0x1025DE10; [I] where vt+0x104 is called isn't
    // traced: here, before any behaviour starts)
    flashLightCreate();
    behaviours_.maskSet(0xBF);
}

void PlayableActor::zd_Start() {
    // The base's (rabbids::Entity 0x10256290 -> 0x1025CA20): AfterPhysics_CB on the world's event 1
    // (0x1000B220: ai::EngineInterface vt+0x4C with list 0). [I] Its placement of the puppet at the
    // actor (vt+0xB0, 0x10255A20) is the tools' spawn's (PlayerManager::spawn; docs/deviations.md
    // T10).
    g_ai_EngineInterface->zd_WorldCallbackAdd(modifier, 0, 1, &callbackAfterPhysics);
    // 0x100E7280: the +0x378 listener for the object pass's end
    if (g_LyNUserManagerInterface)
        g_LyNUserManagerInterface->zd_UserAdd(&flashLightUser_, LyNUserManagerInterface::kObjectPassEnd);
}


void PlayableActor::zd_Update(f32 dt) {
    if (!manager_ || !puppet_ || !camera_ || !manager_->spawned()) return;
    // 0x10251910: vt+0x48, vt+0x4C, vt+0x50.
    // vt+0x48 (0x100DB340): the landing (its heartbeat and sector update aren't mirrored), the
    // Entity's update (0x10253210: the move command reset, 0x1025B790 -> 0x10259F00, then the fall's
    // reference; its damage, death and reactions aren't mirrored), the breath (0x100E0D60), the
    // running zoom (vt+0x204), then the arms' behaviour
    landing(dt);
    command_.reset();
    fallReferenceUpdate();
    breathe();
    updateRunningZoom(dt);
    armsStart();
    // vt+0x4C (0x10253CB0): the controller (the input read through the PlayerManager's key
    // table), then the behaviours
    input_ = manager_->controlInput();
    easy = manager_->options.easy;
    controller_.update(dt, input_);
    behaviours_.update(dt);
    // vt+0x50 (0x100DB2E0): ... 0x102531D0 -> 0x1025B300, the command resolved into the puppet's
    // target
    commandResolve();
}

void PlayableActor::callbackAfterPhysics(ai::Model* actor) {
    // 0x1025AD50 -> 0x1025B8B0: vt+0xC0 with TIME's dt
    static_cast<PlayableActor*>(actor)->afterPhysics(g_AIFunctionTable->TIME_GetDT());
}

void PlayableActor::afterPhysics(f32 dt) {
    // 0x1025B140. Follow mode (+0x1A4) 2, on a ladder: the puppet's position (vt+0x1C) and its
    // object's sight and banking (vt+0x2C, vt+0x34), exactly.
    if (followMode_ == 2 && puppet_) {
        const core::Vec3 p = puppet_->position();
        object->zd_PosSet(&p);
        core::Mat4 m;
        puppet_->object->zd_MatrixGetM44(&m);
        const core::Vec3 sight{m.at(0, 1), m.at(1, 1), m.at(2, 1)}, banking{m.at(0, 2), m.at(1, 2), m.at(2, 2)};
        object->zd_SightBankingSet(&sight, &banking);
    }
    // Mode 0: the actor moves by what the puppet moved since the last follow, less the steering's
    // correction (+0xC0: [I] zero here, the steering's correction toward the target's error,
    // 0x1027F6C0, isn't applied), and takes the puppet's sight (vt+0xE8 -> its object's vt+0x2C)
    // and banking (vt+0xEC -> vt+0x34).
    if (followMode_ == 0 && puppet_) {
        const core::Vec3 p = puppet_->position();
        const core::Vec3 d{p.x - lastPuppetPos_.x, p.y - lastPuppetPos_.y, p.z - lastPuppetPos_.z};
        const core::Vec3 a = object->zd_PosGet();
        const core::Vec3 to{a.x + d.x, a.y + d.y, a.z + d.z};
        object->zd_PosSet(&to);  // vt+0x1C
        core::Mat4 m;
        puppet_->object->zd_MatrixGetM44(&m);
        const core::Vec3 sight{m.at(0, 1), m.at(1, 1), m.at(2, 1)}, banking{m.at(0, 2), m.at(1, 2), m.at(2, 2)};
        object->zd_SightBankingSet(&sight, &banking);  // vt+0x30
    }
    // (+0x18's check and the position kept at +0x68 with +0x64, for the AI's perception, aren't
    // mirrored)
    if (puppet_) {
        lastPuppetPos_ = puppet_->position();  // +0x188
        puppet_->afterPhysics(dt);             // vt+0x80
    }
}

void PlayableActor::placeAt(core::Vec3 position, core::Vec3 sight, core::Vec3 banking, bool full, bool still, bool look,
                            bool cut) {
    // 0x1025C8C0
    object->zd_PosSet(&position);                  // vt+0x1C
    object->zd_SightBankingSet(&sight, &banking);  // vt+0x30
    if (puppet_) {
        // vt+0xB0 (0x10255A20) -> 0x1025C910: a target block (0x100909D0) with the actor's position,
        // sight and banking (vt+0x18, +0x2C, +0x34), the look left (0, 1, 0), the speed and the
        // cruise speed the actor's vt+0x6C (0x100539F0: the puppet's vt+0xAC, +0x264) or 0 when
        // `still`, placed rather than moved with `cut` (+0x51), given to the puppet (vt+0xD8)
        SteeringTarget t;
        t.pos = object->zd_PosGet();
        t.dir = object->zd_SightGet();
        t.up = object->zd_BankingGet();
        t.speed = t.cruiseSpeed = still ? 0.0f : puppet_->animationSpeed();
        t.f51 = cut;
        puppet_->place(t);
        lastPuppetPos_ = puppet_->position();  // +0x188
        if (full) puppet_->categorySet(puppet_->categoryDefault());  // vt+0x120(vt+0x124())
        if (full) behaviours_.kill(2);                               // 0x1025DB70 on +0x320
        fallReference_ = object->zd_PosGet().z;                      // +0x304
    }
    if (look && puppet_) {
        // vt+0x60 (0x100E1670): the puppet's (vt+0x94(0): itself) look at the actor's sight
        // (OBJ_SightGet), Z up, the pitch 0 (vt+0x108)
        core::Vec3 s;
        g_AIFunctionTable->OBJ_SightGet(object, &s);
        puppet_->lookSet(s, {0.0f, 0.0f, 1.0f}, 0.0f);
    }
}

void PlayableActor::placed() {
    // 0x10255A20 after the puppet's placement (0x1025C910): the puppet's position (+0x188), and
    // the fall's reference at the actor's height (+0x304)
    if (puppet_) lastPuppetPos_ = puppet_->position();
    fallReference_ = object->zd_PosGet().z;
}


void PlayableActor::setGait(int gait) {
    HumanPuppetFPS& puppet = *puppet_;
    // 0x100E0780: the running zoom's curve follows the gait
    if (gait == 1) {
        if (puppet.gait() != 1 && zoomIn_ != zoomCurve_) {
            zoomCurve_ = zoomIn_;
            zoomT_ = 0;
            zoomRate_ = 1;
        }
    } else if (puppet.gait() == 1) {
        // The zoom out starts where the zoom in got to
        const f32 done = zoomCurve_ ? zoomT_ / g_AIFunctionTable->MTH_FloatCurveMaxXGet(zoomCurve_) : 1.0f;  // FUN_100DCDC0
        if (zoomOut_ != zoomCurve_) {
            zoomCurve_ = zoomOut_;
            zoomT_ = 0;
            zoomRate_ = 1;
        }
        if (zoomCurve_)
            zoomT_ = g_AIFunctionTable->MTH_FloatCurveMaxXGet(zoomCurve_) * std::fmin(1.0f, std::fmax(0.0f, 1.0f - done));  // FUN_100DCD30
    }
    puppet.setGait(gait);
}

void PlayableActor::updateStamina(int kind, f32 dt) {
    // 0x100E0870: 0 running, 1 hand-to-hand bash, 2 push-back, 3 refill
    const int e = easy ? 1 : 0;
    f32 delta = 0;
    if (kind == 0) {
        // (With bit 6 of the game flags' [DAT_10379E8C+0x10CC]+0x84 set, a drain is cancelled while
        // 0x102DB5C0's object has +0x4CC > 0. [I] The game flags are taken as 0, as the torch's:
        // docs/deviations.md T12.)
        delta = -(staminaDrainRunning_[e] * dt);
    } else if (kind == 3) {
        if (refillDelay_ <= 0.0f) {
            // (vt+0x12C first: 0x100DF6B0, which returns the actor and does nothing)
            delta = (staminaLow_ ? staminaRefillLow_[e] : staminaRefill_[e]) * dt;  // FUN_100E0CD0
        } else {
            // (At stamina 0, once until the actor's reset 0x100E7C70 (+0xC51): 0x100E22F0, the pad's
            // rumble m_Rumble_Stamina through the managers' +0x90 (0x102BE6B0). Not mirrored: no
            // pad.)
            refillDelay_ = refillDelay_ - dt;
        }
    }
    applyStamina(delta);
}

void PlayableActor::applyStamina(f32 delta) {
    // 0x100E09F0
    const int e = easy ? 1 : 0;
    f32 st = delta + stamina_;
    if (st < 0.0f) st = 0.0f;
    if (1.0f - st < 0.0f) st = 1.0f;
    stamina_ = st;
    // (A game flag, [DAT_10379E8C]+0x1074, keeps the stamina at 1. [I] Taken as 0, the game flags
    // not being mirrored: docs/deviations.md T18.)
    // A drain restarts the refill's delay, the low one when the stamina was already low; +0xC58
    // keeps the stamina it left (read elsewhere, not mirrored)
    if (delta < 0.0f) refillDelay_ = staminaLow_ ? staminaDelayLow_[e] : staminaDelay_[e];  // FUN_100E0C40
    if (!staminaLow_) {
        if (stamina_ <= staminaLowThreshold_[e]) staminaLow_ = true;
    } else {
        if (staminaNormalThreshold_[e] <= stamina_) staminaLow_ = false;
    }
    // The Stamina switch variable (10, global): 0 at >= 0.5, 1 at >= 0.2, 2 at >= 0.1, else 3
    // (slib::ai vt+0x4C with no owner). No sound the player plays reads it.
    constexpr i32 kStaminaSwitch = 10;
    const i32 band = 0.5f <= stamina_ ? 0 : 0.2f <= stamina_ ? 1 : stamina_ < 0.1f ? 3 : 2;
    g_slib_ai->zd_SwitchSet(nullptr, kStaminaSwitch, band);
}

void PlayableActor::updateRunningZoom(f32 dt) {
    CAM_PlayableActorCamera& camera = *camera_;
    // 0x100DCE10: the camera's zoom (cam +0x34 = 1/z) follows the curve at most π per second
    const f32 z = 1.0f / camera.zoom;
    f32 target = 1.0f;
    if (zoomCurve_) {
        const f32 maxX = g_AIFunctionTable->MTH_FloatCurveMaxXGet(zoomCurve_);
        f32 t = zoomRate_ * dt + zoomT_;
        if (maxX - t < 0.0f) t = maxX;
        zoomT_ = t;
        target = g_AIFunctionTable->MTH_FloatCurve(zoomCurve_, t);
        const f32 end = g_AIFunctionTable->MTH_FloatCurve(zoomCurve_, maxX);
        bool keep;
        if (end <= target) {
            if (target <= z) goto use;
            keep = z < end;
        } else {
            if (z <= target) goto use;
            keep = end < z;
        }
        if (!keep && end != z) target = z;
    }
use:
    camera.zoom = 1.0f / moveToward(z, target, dt * 3.1415927f);
}

}  // namespace rabbids
