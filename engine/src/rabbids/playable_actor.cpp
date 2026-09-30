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

namespace {
constexpr core::Vec3 kY{0, 1, 0}, kZ{0, 0, 1};  // DAT_1035C0DC / C0E8
}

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
    // actor's own sound helper) aren't mirrored
    flashLightCreate();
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
    // vt+0x48 (0x100DB340): the landing, then the base's update (0x10253210) with the fall's
    // reference height, then the breath (0x100E0D60). (Its heartbeat and fall damage, which need
    // the health, its sectors and the rest aren't mirrored yet.)
    landing(dt);
    fallReferenceUpdate();
    breathe();
    const ControlInput in = manager_->controlInput();
    easy = manager_->options.easy;
    update(dt, in, *puppet_, *camera_);
}

void PlayableActor::callbackAfterPhysics(ai::Model* actor) {
    // 0x1025AD50 -> 0x1025B8B0: vt+0xC0 with TIME's dt
    static_cast<PlayableActor*>(actor)->afterPhysics(g_AIFunctionTable->TIME_GetDT());
}

void PlayableActor::afterPhysics(f32 dt) {
    // 0x1025B140, the follow mode (+0x1A4) 0. The actor moves by what the puppet moved since the
    // last follow, less the steering's correction (+0xC0: [I] zero here, the steering's
    // correction toward the target's error, 0x1027F6C0, isn't applied), and takes the puppet's
    // sight (vt+0xE8 -> its object's vt+0x2C) and banking (vt+0xEC -> vt+0x34).
    if (puppet_) {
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

void PlayableActor::placed() {
    // 0x10255A20 after the puppet's placement (0x1025C910): the puppet's position (+0x188), and
    // the fall's reference at the actor's height (+0x304)
    if (puppet_) lastPuppetPos_ = puppet_->position();
    fallReference_ = object->zd_PosGet().z;
}

void PlayableActor::update(f32 dt, const ControlInput& in, HumanPuppetFPS& puppet, CAM_PlayableActorCamera& camera) {
    // The explore state (0x100ED280)
    moveInput(dt, in, true, puppet);
    // (a U-turn request starts behaviour 0x2F: not implemented)
    lookInput(in);
    // Running needs stamina and CanDo(0x2D) (always, outside scripted restrictions)
    const bool running = !staminaLow_ && run_;
    const bool crouched = puppet.crouched();
    // (+0xC90 set while crouched in a crouch area picks the interaction behaviour, 9)
    const bool moving = std::fabs(moveVelocity_.x) > 1e-7f || std::fabs(moveVelocity_.y) > 1e-7f ||
                        std::fabs(moveVelocity_.z) > 1e-7f || std::fabs(yaw_) > 1e-7f || std::fabs(pitch_) > 1e-7f;
    const int next = moving ? (running && !crouched ? Run : Walk) : Idle;
    if (next != behaviour_) {
        // The old behaviour stops and the new one starts. The run behaviour sets the running gait
        // on entry, the others the walking one
        if (behaviour_ == Walk) walkStop();
        setGait(next == Run ? 1 : 0, puppet);
        behaviour_ = next;
        if (next == Run) rushActionPlay(puppet);
        if (next == Walk) walkStart();
    }
    locomotionActionStandIn(puppet);
    speedModifiers_.clear();  // (the explore state clears the per-frame lists, ctrl +0x7C / +0x6C)

    // The behaviour's update
    switch (behaviour_) {
        case Run:  // FUN_101027A0
            if (puppet.gait() == 1 && !staminaLow_) {
                // FUN_100F6020: the move and the turn
                if (moveVelocity_.x == 0 && moveVelocity_.y == 0 && moveVelocity_.z == 0)
                    puppet.commandStop();
                else
                    puppet.commandMove(moveVelocity_);
                puppet.commandTurn(yaw_, pitch_);
                updateStamina(0, dt);
            }
            break;
        case Walk: {  // FUN_10100CC0 -> FUN_100F5A50 (no stamina)
            core::Vec3 v = moveVelocity_;
            if (crouched) v = v * crouchSpeedFactor_;
            if (v.x == 0 && v.y == 0 && v.z == 0)
                puppet.commandStop();
            else
                puppet.commandMove(v);
            puppet.commandTurn(yaw_, pitch_);
            walkFirstMove(dt, puppet);
            break;
        }
        default:  // Idle: no move command
            puppet.commandStop();
            break;
    }
    // Behaviour 0x3C, the stamina refill (vtable 0x1031ACEC, update 0x101040D0: updateStamina(3)),
    // runs alongside whichever behaviour above whenever CanDo(0x3C) (0x100ED53F..0x100ED5A8), so
    // stamina refills while walking and idle alike, once the delay a running frame resets has
    // passed. CanDo is always true outside scripted restrictions.
    updateStamina(3, dt);
    updateRunningZoom(dt, camera);
}

void PlayableActor::rushActionPlay(HumanPuppetFPS& puppet) {
    // The run behaviour's start (0x100F7FD0) asks the puppet for generic action 0x2002E through the
    // actor (0x1025BF90 -> puppet vt+0x140), which its map turns into 44 Weapon_Rush_Begin
    // (0x10074D10), with an end callback (0x1025BC10) that asks for 0x2002F, 53 Weapon_Rush_Cycle,
    // when 44 finishes (0x100FA880, reason 0). [I] The kit actions are asked for directly (the
    // generic map, 0x100D14C0, isn't mirrored); the arguments of the first request aren't traced.
    puppet.playAction(44, false, false, 0);
    puppet.actions().endCallbackSet(&puppet, [](void* context, i32, i32 reason) {
        if (reason == 0) static_cast<HumanPuppetFPS*>(context)->playAction(53, true, false, 0);
    });
}

void PlayableActor::locomotionActionStandIn(HumanPuppetFPS& puppet) {
    // [I] Stand-in (docs/deviations.md T15): what asks for 38 Weapon_Move while walking and 39
    // Weapon_Wait_WithBreathless while standing isn't traced (docs/formats/animation.md 5.4). Here
    // 38 while the walk behaviour commands a move (a move input, +0x864), 39 otherwise (standing,
    // or only turning or looking, which the explore state also gives the walk behaviour), when it
    // isn't the puppet's action already (a PlayAction of the playing action would set it again,
    // 0x10273880). Running plays the run behaviour's (above).
    if (behaviour_ == Run) return;
    const bool moving = moveVelocity_.x != 0 || moveVelocity_.y != 0 || moveVelocity_.z != 0;
    const i32 want = behaviour_ == Walk && moving ? 38 : 39;
    if (puppet.actions().action() != want) puppet.playAction(want, false, false, 0);
}

void PlayableActor::moveInput(f32 dt, const ControlInput& in, bool canRun, HumanPuppetFPS& puppet) {
    // 0x100EEBC0. The stick is in the body's frame: x right, y forward.
    const MoveTweakData& tw = tweak_;
    const bool canMove = true;   // FUN_100F38C0
    const bool blocked = false;  // FUN_100EC380: no running (and no U-turn) while set
    const bool runAllowed = canRun && !blocked;
    rawStick_ = {};
    core::Vec3 v = in.stick;  // (the calibration curve's factor, FUN_100E3290: 1 without one)
    if (!canMove) {
        v = {};
    } else {
        rawStick_ = v;
        if (std::fabs(v.x) < 0.2f) v.x = 0;
        if (std::fabs(v.y) < 0.2f) v.y = 0;
    }
    // The stick's angle from the X axis, folded into 0..90°, through the axis conversion curve
    // (it pulls the stick toward the nearest axis), unfolded
    const f32 len0 = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const core::Vec3 ref{len0, 0, 0};
    const f32 angle = vecAngle(ref, v, kZ) * 57.295776f;
    const f32 absAngle = std::fabs(angle);
    f32 a = absAngle;
    if (90.0f < absAngle) a = 180.0f - absAngle;
    a = evalCurve(tw.axeConvertionFromPadAngle, a, 0.0f);
    if (90.0f < absAngle) a = 180.0f - a;
    v = rotateCW(ref, (0.0f <= angle ? 1.0f : -1.0f) * a * -0.017453292f, kZ);
    // Each axis blends toward the input at BlendOnJoyForMove per second (a zero blend snaps)
    const f32 blend = std::fmin(1.0f, tw.blendOnJoyForMove * dt);
    blendX_ = blendX_ == 0.0f ? v.x : (v.x - blendX_) * blend + blendX_;
    blendY_ = blendY_ == 0.0f ? v.y : (v.y - blendY_) * blend + blendY_;
    v.x = blendX_;
    v.y = blendY_;
    f32 mag = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const f32 maxSpeed = puppet.maxSpeed();
    uturn_ = false;
    const f32 fromForward = vecAngle(v, kY, kZ);  // positive when the stick is right of forward
    // Running: a full stick, pushed forward, with the run action held
    run_ = false;
    if (0.8f <= mag && tw.runYmaxValue < blendY_) run_ = in.run;
    // (U-turn: FUN_10273F60 and the U-turn action, unless blocked; not implemented)
    f32 strafe = 0;
    if (!runAllowed || !run_) {
        run_ = false;
        strafe = evalCurve(tw.strafeAngleFromPadAngle, std::fabs(fromForward), 0.0f);
    } else {
        f32 minPad = tw.runMinPadInputToConsiderStrafing;
        if (minPad == 0.0f) minPad = 0.1f;
        if (minPad < mag) {
            strafe = evalCurve(tw.runStrafeAngleFromPadAngle, std::fabs(fromForward), 0.0f);
            if (strafe < -0.3f) {
                strafe = 0;
                uturn_ = true;
            }
        }
        mag = 1.0f;
    }
    f32 k = evalCurve(tw.speedCoefFromPad, mag, mag) * maxSpeed;
    const core::Vec3 local = rotateCW(kY, (fromForward < 0.0f ? -1.0f : 1.0f) * strafe, kZ) * mag;
    f32 mods = 1.0f;
    for (f32 m : speedModifiers_) mods *= m;
    mods *= k;
    // The body's velocity (vt+0x70) and whether it's on the ground (vt+0xCC)
    core::Vec3 vel = puppet.velocity();
    vel.z = 0;
    const f32 hSpeed = std::sqrt(vel.x * vel.x + vel.y * vel.y);
    const bool inAir = !puppet.onGround();
    core::Vec3 dir;
    if (1e-7f < std::fabs(local.x) || 1e-7f < std::fabs(local.y) || 1e-7f < std::fabs(local.z)) {
        const core::Vec3 x = puppet.right(), y = puppet.sight();
        const core::Vec3 w = x * local.x + y * local.y;
        dir = w * (1.0f / std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z));
    }
    // The time since the body started moving this way, up to 1 s
    if (inAir || std::fabs(hSpeed) <= 1e-7f || core::dot(vel, dir) < 0.0f) {
        timerSinceMoved_ = 0;
    } else {
        timerSinceMoved_ += dt;
        if (1.0f - timerSinceMoved_ < 0.0f) timerSinceMoved_ = 1.0f;
    }
    // The angle between the sight (horizontal) and the direction
    core::Vec3 sight = puppet.sight();
    sight.z = 0;
    if (std::fabs(sight.x) <= 1e-7f && std::fabs(sight.y) <= 1e-7f) sight = dir;
    const f32 lengths = core::dot(sight, sight) * core::dot(dir, dir);
    f32 strafeAngle;
    if (-lengths < 0.0f) {
        const f32 c = core::dot(sight, dir) / std::sqrt(lengths);
        strafeAngle = c < 1.0f ? (-1.0f < c ? std::acos(c) : 3.1415927f) : 0.0f;
    } else {
        strafeAngle = std::acos(0.0f);
    }
    f32 f = evalCurve(tw.speedFactorFromStrafeAngle, strafeAngle, 1.0f) * mods;
    const f32 depth = puppet.waterDepth();
    if (depth <= 0.0f) {
        if (inAir)
            f *= tw.speedFactorInAir != 0.0f ? tw.speedFactorInAir : 1.0f;
        else
            f *= evalCurve(tw.speedCoefFromTimerSinceMoved, timerSinceMoved_, 1.0f);
    } else {
        f *= evalCurve(tw.speedFactorInWater, depth, 1.0f);
    }
    // The steering's acceleration scale slews at 4/s toward 0.3 in the air
    f32 target = 1.0f;
    if (inAir) {
        target = tw.frictionCoefInAir != 0.0f ? tw.frictionCoefInAir : 1.0f;
    } else if (f < 0.01f) {
        target = tw.frictionCoefStoppingOnGround != 0.0f ? tw.frictionCoefStoppingOnGround : 1.0f;
    }
    const f32 current = puppet.accelScale();
    const f32 diff = target - current;
    if (1e-7f < std::fabs(diff)) {
        f32 step = std::fabs(diff);
        if (dt * 4.0f - step < 0.0f) step = dt * 4.0f;
        puppet.setAccelScale(step * (diff < 0.0f ? -1.0f : 1.0f) + current);
    }
    moveVelocity_ = dir * f;
}

void PlayableActor::lookInput(const ControlInput& in) {
    // 0x100EFA70, the mouse part (the pad's part, with its tweak curves, blends and
    // rotationRunningCoef, isn't implemented: no pad). Radians per frame, no smoothing, no dt.
    const f32 padS = in.padSensitivity;
    yaw_ = (in.padLook.x - in.mouse.x * 3.3333334e-05f) * padS;
    pitch_ = (in.mouse.y * 3.3333334e-05f + in.padLook.y) * padS;
}

void PlayableActor::setGait(int gait, HumanPuppetFPS& puppet) {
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

void PlayableActor::updateRunningZoom(f32 dt, CAM_PlayableActorCamera& camera) {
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
