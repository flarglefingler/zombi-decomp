#include <cmath>

#include "Gear/Logging/Log.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// PlayableActorFlashLight (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayableActorFlashLight.cpp     (no class of its own)

namespace Rabbids {

// rabbids::PlayableActor's torch (docs/player.md, Flashlight): PC_SpotLight.obj copied at the
// init, placed at the first-person puppet's head joint and driven at the end of every object pass
// (battery, curves, the beams' lights), and switched by the Torch action.
namespace {
constexpr i64 kLightComponent = 9;  // OBJ_MDFGet's type for a light (a .lig component)
constexpr i64 kMultiplier = 1;      // a light's MDF_Getf / MDF_Setf parameter 1
constexpr i64 kEnable = 2;          // a light's MDF_Seti parameter 2 (3 disables)
constexpr i32 kTorchOn = 0x1F7, kTorchOff = 0x1F6;  // the torch's inventory types (503, 502)

// The game flags (the universe's game flow, DAT_10379E8C +0x10CC, its +0x84); 0 without a flow
u32 gameFlags() {
    const GameFlow* flow = GameFlow::instance();
    return flow ? flow->flags() : 0;
}
}  // namespace

void PlayableActor::FlashLightUser::objectPassEnd() {
    // 0x100E7C30 (this is the actor's +0x378): the torch with TIME's dt
    actor->flashLightUpdate(g_AIFunctionTable->TIME_GetDT());
}

void PlayableActor::flashLightCreate() {
    // 0x100E72C0, after the base init (0x102562C0) and a few fields: the torch, once
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (flashLight_) return;
    OBJ* model = g_ai_EngineInterface->objectGet(m_flashLightTemplate);
    if (!model) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9007,
                       "rabbids::PlayableActor: no m_flashLightTemplate ($k%08X)", m_flashLightTemplate);
        return;
    }

    flashLight_ = ai.OBJ_Duplicate(model);  // OBJ_Duplicate (0x1000B810 keeps it in +0xE68)
    if (!flashLight_) return;
    flashLightRef_ = ai.OBJ_ObjRefGet(flashLight_);
    flashLight_->controlRenderSet(false);  // vt+0x74(0): not rendered until the first update

    // Its lights by index among the object's lights, each one's base intensity (its multiplier)
    for (int k = 0; k < 3; k++) {
        highLights_[k] = ai.OBJ_MDFGet(flashLight_, kLightComponent, k);
        if (highLights_[k]) highBase_[k] = ai.MDF_Getf(highLights_[k], kMultiplier, 0);
    }

    for (int k = 0; k < 3; k++) {
        lowLights_[k] = ai.OBJ_MDFGet(flashLight_, kLightComponent, 4 + k);
        if (lowLights_[k]) {
            lowBase_[k] = ai.MDF_Getf(lowLights_[k], kMultiplier, 0);
            if (k == 0) ai.MDF_Seti(lowLights_[0], kEnable, 0, 1);  // the low spot, off in its file, on
        }
    }

    flashLightSetBeam(highBeam_);  // 0x100E2550: the other beam's lights to 0
    // (then the actor's own sound helper, +0xF10, on its object: 0x10039B30)
}

void PlayableActor::flashLightSetBeam(bool high) {
    // 0x100E2550: the flag, and the other beam's three lights to 0
    highBeam_ = high;
    MDF* const* off = high ? lowLights_ : highLights_;
    for (int k = 0; k < 3; k++)
        if (off[k]) g_AIFunctionTable->MDF_Setf(off[k], kMultiplier, 0, 0.0f);
}

void PlayableActor::flashLightLoad(bool on, f32 battery) {
    // 0x101F9610's torch: SetOn (0x100E2470) without the drain, the battery (+0xEC0)
    flashLightSetOn(on, false);
    battery_ = battery;
}

void PlayableActor::torchCountSet(i32 count) {
    // 0x100E2650: the AI manager's DRC manager's application 0xC (0x102AABF0)
    const DRCManager* drc = DRCManager::instance();
    AppInventory* inventory = drc ? drc->inventory() : nullptr;
    if (!inventory) return;
    if (inventory->slotFind(kTorchOn, true) >= 0)
        inventory->countSet(kTorchOn, count);
    else if (inventory->slotFind(kTorchOff, true) >= 0)
        inventory->countSet(kTorchOff, count);
}

void PlayableActor::flashLightSetOn(bool on, bool drain) {
    // 0x100E2470. Unless game flag bit 6 is set ((DAT_10379E8C +0x10CC)->+0x84, the versus modes'),
    // with a puppet: switching off plays item 41 (Gpe_Flashlight_Off), on item
    // 40 (Gpe_Flashlight_On), of the effects kit, through a list of its own (0x1000EEA0: one slot,
    // 0), which goes when it returns: the sound plays on, nothing keeps it
    constexpr i32 kOn = 0x28, kOff = 0x29;
    SoundInstanceList list{{0}, 0};
    if (!(gameFlags() & GameFlow::kFlagMultiplayer) && puppet_) {
        if (m_displayFlashLight && !on) playSound(kOff, list, -1, -1, 0);
        if (!m_displayFlashLight && on) playSound(kOn, list, -1, -1, 0);
    }

    drainWhileOff_ = drain;  // +0xECD
    m_displayFlashLight = on;
    batteryDisplay();  // 0x100E2AB0: displayBatteryEvent, the gauge up for 8 s
}

bool PlayableActor::thirdPerson() const {
    // 0x100E0700: the actor's puppet answers for kind 2 (vt+0x94(2), 0x10072400): it's the
    // third-person one (the swap made it the actor's: the backpack's kneel, a loot, the attached
    // camera's deaths and grabs), or its other is
    return puppet_ && puppet()->puppetOfKind(2) != nullptr;
}

Gear::Mat4 PlayableActor::flashLightFrame() const {
    // The frame the torch follows: the actor's puppet's (vt+0x94(0): the puppet itself) head as
    // its frame cached it (vt+0xF4): the first person's CamProp1 (+0x6D8, after-apply), the third
    // person's Head (+0x668, 0x1007EEA0, the object pass's end); without a puppet the camera
    // object's matrix (FUN_100DF330(4) -> vt+0x54 -> vt+0x3C) [I: taken as the actor's camera],
    // else the actor's.
    Gear::Mat4 m;
    if (puppet_)
        if (const auto* p = dynamic_cast<const HumanPuppet*>(puppet()->puppetOfKind(0))) return p->headFrameCached();
    if (camera_ && camera_->object)
        camera_->object->matrixGetM44(&m);
    else
        object->matrixGetM44(&m);

    return m;
}

void PlayableActor::flashLightUpdate(f32 dt) {
    // 0x100E36F0. The game flags' bit 4 (0x10, the pause menu), 8 (0x100, a load) or 3 (0x8) end it
    // at once: the torch keeps its place and lights, the battery stands, the Torch action waits
    if (gameFlags() & (0x10u | 0x100u | 0x8u)) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (flashLight_) {
        flashLight_->controlRenderSet(true);  // vt+0x74(1), every frame
        Gear::Mat4 m;                           // (0x1000C8C0: the identity)
        if (!overrideMatrix_) {
            const int view = thirdPerson() ? 1 : 0;
            const Gear::Vec3 off = offsetPos_[view], rot = offsetRotations_[view];
            const f32 blend = blendCoef_[view];
            Gear::Mat4 current;

            flashLight_->matrixGetM44(&current);  // vt+0x3C
            Gear::Mat4 r = flashLightFrame();

            // The offset along the frame's axes, added to its position
            const f32 wx = r.m[4] * off.y + r.m[0] * off.x + r.m[8] * off.z;
            const f32 wy = r.m[5] * off.y + r.m[1] * off.x + r.m[9] * off.z;
            const f32 wz = r.m[6] * off.y + r.m[2] * off.x + r.m[10] * off.z;

            r.m[12] = r.m[12] + wx;
            r.m[13] = r.m[13] + wy;
            r.m[14] = r.m[14] + wz;
            rotateLocalZ(r, rot.z);
            rotateLocalX(r, rot.x);
            rotateLocalY(r, rot.y);

            // The rotation goes from the torch's toward the frame's by blend x dt, at most all the
            // way (at 60 fps: all of it); the position is the frame's at once
            const f32 t0 = blend * dt;
            f32 t = t0 >= 0.0f ? t0 : 0.0f;
            if (1.0f - t0 < 0.0f) t = 1.0f;
            m = matrixSlerp(current, r, t);
            m.m[12] = r.m[12];
            m.m[13] = r.m[13];
            m.m[14] = r.m[14];
        } else {
            overrideMatrix_ = false;
            m = savedMatrix_;  // 0x10044650
        }

        flashLight_->matrixSetM44(&m);  // vt+0x40: its lights follow before the frame renders

        if (!highLights_[0]) {
            flashLight_->controlRenderSet(m_displayFlashLight);
        } else {
            // The intensity factor f of the active beam
            const f32 sinceOff = timeSinceOff_;
            f32 f = 0.0f;
            timeSinceOff_ = sinceOff + dt;
            auto curveAt = [&](MathCurve* c, f32 x) { return ai.MTH_FloatCurve(c, x); };  // FUN_10011490
            if (!m_displayFlashLight) {
                if (fadeIn_ && fadeInCurve_) {
                    // A scripted fade-in lights it while it's "off"
                    const f32 t = curveTime_;
                    if (ai.MTH_FloatCurveMaxXGet(fadeInCurve_) <= t) {
                        f = 1.0f;
                    } else {
                        curveTime_ = t + dt;
                        f = curveAt(fadeInCurve_, curveTime_);
                    }
                } else if (cinematicMode_ >= 0 && m_flashLight_CinematicCurve[cinematicMode_]) {
                    curveTime_ = curveTime_ + dt;
                    f = curveAt(m_flashLight_CinematicCurve[cinematicMode_], curveTime_);
                } else {
                    // Off: the battery refills once it has been off for the timeout (or drains, when
                    // SetOn was told to, which no caller does)
                    if (!drainWhileOff_) {
                        if (m_flashLight_BatterieTimeout <= sinceOff + dt) {
                            f32 b = m_flashLight_BatterieFillinSpeed * dt + battery_;
                            if (99.0f - b < 0.0f) b = 99.0f;
                            battery_ = b;
                        }
                    } else {
                        f32 b = battery_ - m_flashLight_BatterieConsumeSpeed * dt;
                        if (b < 0.0f) b = 0.0f;
                        battery_ = b;
                    }

                    blinkTime_ = 0;
                    curveTime_ = 0;
                    f = 0.0f;
                }
            } else {
                MathCurve* curve = nullptr;  // a curve mode's curve, evaluated at curveTime_ + dt
                bool ended = false;                // a jammer or fade-out curve past its end: dark
                bool battery = false;              // the battery's own case

                if (jammerMode_ >= 0 && m_flashLight_JammerCurve[jammerMode_]) {
                    if (curveTime_ < ai.MTH_FloatCurveMaxXGet(m_flashLight_JammerCurve[jammerMode_]))
                        curve = m_flashLight_JammerCurve[jammerMode_];
                    else
                        ended = true;
                } else if (fadeOut_ && fadeOutCurve_) {
                    if (curveTime_ < ai.MTH_FloatCurveMaxXGet(fadeOutCurve_))
                        curve = fadeOutCurve_;
                    else
                        ended = true;
                } else if (blinkMode_ >= 0 && m_flashLight_BlinkCurve[blinkMode_]) {
                    curve = m_flashLight_BlinkCurve[blinkMode_];
                } else if (cinematicMode_ >= 0 && m_flashLight_CinematicCurve[cinematicMode_]) {
                    curve = m_flashLight_CinematicCurve[cinematicMode_];
                } else {
                    battery = true;
                }

                if (curve) {
                    curveTime_ = curveTime_ + dt;
                    f = curveAt(curve, curveTime_);
                } else if (ended) {
                    f = 0.0f;
                } else if (battery) {
                    // The battery drains by the beam's speed; above MinToBlink the light is full,
                    // at or below it it follows the flicker curve (wrapping), and when it's empty
                    // the torch switches itself off
                    f32 b = battery_ - (highBeam_ ? m_flashLight_BatterieConsumeSpeed : consumeSpeedLowBeam_) * dt;
                    if (b < 0.0f) b = 0.0f;
                    battery_ = b;
                    if (0.0f < b) {
                        if (m_flashLight_BatterieMinToBlink < b || !m_flashLight_BatterieBlink) {
                            f = 1.0f;
                            blinkTime_ = 0;
                        } else {
                            const f32 t = blinkTime_;
                            blinkTime_ = dt + t;
                            f = curveAt(m_flashLight_BatterieBlink, dt + t);
                        }

                        timeSinceOff_ = 0;
                        curveTime_ = 0;
                    } else {
                        flashLightSetOn(false, false);
                    }
                }

                // The Glitch sound (item 43, Gpe_Flashlight_Glitch) when f crosses 0.01, gated by
                // +0xECC, which is only ever written 0: never
                if (glitchSound_ && ((std::fabs(glitchLast_) <= 0.01f && glitchLast_ != f) ||
                                     (std::fabs(f) <= 0.01f && glitchLast_ != f))) {
                    glitchLast_ = f;
                    SoundInstanceList list{{0}, 0};  // (FUN_1000D3F0's; [I] as SetOn's)
                    playSound(0x2B, list, -1, -1, 0);
                }
            }

            flashLightFactor_ = f;

            // The active beam's lights: the spot, and the fill of the view (third person: the
            // third-person fill, else the first-person one), each its base x f, the other fill 0.
            // The high beam's first-person fill takes the third-person fill's base (+0xE74 for
            // +0xE78; known-bugs.md #21, both 0.42).
            const bool third = thirdPerson();
            if (!highBeam_) {
                if (lowLights_[0]) ai.MDF_Setf(lowLights_[0], kMultiplier, 0, lowBase_[0] * f);
                if (lowLights_[1]) ai.MDF_Setf(lowLights_[1], kMultiplier, 0, third ? lowBase_[1] * f : 0.0f);
                if (lowLights_[2]) ai.MDF_Setf(lowLights_[2], kMultiplier, 0, third ? 0.0f : lowBase_[2] * f);
            } else {
                if (highLights_[0]) ai.MDF_Setf(highLights_[0], kMultiplier, 0, highBase_[0] * f);
                if (highLights_[1]) ai.MDF_Setf(highLights_[1], kMultiplier, 0, third ? highBase_[1] * f : 0.0f);
                if (highLights_[2]) ai.MDF_Setf(highLights_[2], kMultiplier, 0, third ? 0.0f : highBase_[1] * f);
            }
        }

        // The battery, rounded half away from 0 (0x10024CB0, 0x10302270), as the count of the
        // torch's slots in the GamePad's inventory (0x100E2650: application 0xC, 0x102AABF0; its
        // type on, 0x1F7, when a slot holds it, else off, 0x1F6, 0x101F6B20 forward; every slot of
        // the type, 0x101FA410), which a save keeps and a load gives back (0x101F9610). The TV's
        // gauge is the HUD update's (PlayableActorHud.cpp)
        torchCountSet(i32(battery_ > 0.0f ? battery_ + 0.5f : battery_ - 0.5f));
    }

    // The Torch action (PA+0x328 -> +0x34): on at the press; while on, a press waits: released
    // within HighBeamToggleHoldTime it switches the torch off, held longer it switches the beam
    // and the torch stays on. The held test is the action's condition's vt+0x1C and the changed
    // one its vt+0x20, called here directly (the end of 0x100E36F0), not through the action read
    // 0x10006980, so neither the controller's set check (0x1000A7B0) nor the game's sequence check
    // (0x10288D60: the current cinematic's or a listed one's LockInputs) applies: the Torch key
    // works through the cutscenes that lock the inputs, third person or not (a user's retail
    // observation, 2026-11-14: the Nursery's fall, the Nightmare's shaft, the wake-up). The
    // just-pressed test asks the set itself: the controller's +0x250 is 0 and bit 31 of that set's
    // low mask word (+0x8 + 8 × set) is set (0x101997A0: every bit of set 0).
    if (!manager_) return;

    if (!manager_->bindingHeldGameplay(action::Torch)) {
        if (togglePending_) {
            flashLightSetOn(false, false);
            togglePending_ = false;
        }
    } else if (manager_->torchPressAllowed() && manager_->bindingChangedGameplay(action::Torch)) {
        if (m_displayFlashLight) {
            togglePending_ = true;
            pressTime_ = ai.TIME_Get();
        } else {
            flashLightSetOn(true, false);
        }
    } else if (togglePending_ && pressTime_ + highBeamToggleHoldTime_ < ai.TIME_Get()) {
        flashLightSetBeam(!highBeam_);
        batteryDisplay();  // 0x100E2AB0
        togglePending_ = false;
    }
}

void PlayableActor::jammerCurveStart(i32 i) {
    // 0x100962C0
    fadeIn_ = false;
    fadeOut_ = false;  // (+0xEAD as a word)
    blinkMode_ = -1;
    cinematicMode_ = -1;
    jammerMode_ = i;
    curveTime_ = 0;
}

void PlayableActor::jammerCurveClear() {
    // 0x10096300
    const i32 was = jammerMode_;
    jammerMode_ = -1;
    if (-1 < was) curveTime_ = 0;
}

bool PlayableActor::jammerCurveRunning() const {
    // 0x10097A20
    if (jammerMode_ < 0 || jammerMode_ > 2 || !m_flashLight_JammerCurve[jammerMode_]) return false;
    const f32 maxX = g_AIFunctionTable->MTH_FloatCurveMaxXGet(m_flashLight_JammerCurve[jammerMode_]);
    return curveTime_ <= maxX && maxX != curveTime_;
}

void PlayableActor::switchFlashLightMode(int mode) {
    // Exec_SwitchPlayerFlashLightMode (0x10022F90) and the mode setters (0x10024190 clear,
    // 0x10024110 fade in, 0x10024150 fade out, 0x10024090 blink, 0x100240D0 cinematic): each
    // resets the curve's clock
    auto set = [&](bool in, bool out, i32 blink, i32 cinematic) {
        fadeIn_ = in;
        fadeOut_ = out;
        blinkMode_ = blink;
        cinematicMode_ = cinematic;
        jammerMode_ = -1;
        curveTime_ = 0;
    };

    if (mode == 0)
        set(false, false, -1, -1);
    else if (mode == 1)
        set(true, false, -1, -1);
    else if (mode == 2)
        set(false, true, -1, -1);
    else if (mode >= 3 && mode <= 12)
        set(false, false, mode - 3, -1);
    else if (mode >= 13 && mode <= 22)
        set(false, false, -1, mode - 13);
    else if (mode == 23)
        flashLightSetOn(false, false);
}

}  // namespace Rabbids
