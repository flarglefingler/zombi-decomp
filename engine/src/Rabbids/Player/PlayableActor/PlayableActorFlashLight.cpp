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

// PlayableActorFlashLight (source): the player's torch, the part of rabbids::PlayableActor that owns it
// (docs/player.md, Flashlight). flashLightCreate copies PC_SpotLight.obj at the init (0x100E72C0);
// flashLightUpdate (0x100E36F0, at the end of every object pass through FlashLightUser) places it at the
// first-person puppet's head, drives the battery, the intensity curves and the beams' lights, and reads the
// Torch action; flashLightSetOn, flashLightSetBeam and torchCountSet switch it, change the beam and keep the
// GamePad inventory's battery count. The radar jammer's curves (jammerCurveStart / Clear / Running) and
// Exec_SwitchPlayerFlashLightMode (switchFlashLightMode) are the scripts' way to drive the intensity.
//
// Was: playable_actor_flash_light.cpp
//
// Built with -ffp-contract=off (engine/CMakeLists.txt): the torch's placement follows the DLL's SSE arithmetic
// (Rabbids/Math/Matrix.h), no fused multiply-adds.

namespace Rabbids {

// rabbids::PlayableActor's torch (docs/player.md, Flashlight): PC_SpotLight.obj copied at the
// init, placed at the first-person puppet's head joint and driven at the end of every object pass
// (battery, curves, the beams' lights), and switched by the Torch action.
namespace {
constexpr i64 kLightComponent = 9;  // OBJ_MDFGet's type for a light (a .lig component)
constexpr i64 kMultiplier = 1;      // a light's MDF_Getf / MDF_Setf parameter 1
constexpr i64 kEnable = 2;          // a light's MDF_Seti parameter 2 (3 disables)

// The torch's inventory types (503, 502)
constexpr i32 kTorchOn = 0x1F7;
constexpr i32 kTorchOff = 0x1F6;

// The torch object's lights, by index among the object's lights: three of the high beam from 0, three of the low
// beam from 4 (the spot, the third-person fill, the first-person fill)
constexpr int kLightsPerBeam = 3;
constexpr int kLowBeamFirstLight = 4;

// The effects kit's torch sounds (the items 40, 41 and 43)
constexpr i32 kFlashlightOnSound = 0x28;      // Gpe_Flashlight_On
constexpr i32 kFlashlightOffSound = 0x29;     // Gpe_Flashlight_Off
constexpr i32 kFlashlightGlitchSound = 0x2B;  // Gpe_Flashlight_Glitch

// The game flags (GF+0x84) that end the torch's update at once (0x100E36F0): the pause menu (bit 4), a load (bit 8)
// and bit 3 (0x8, not traced)
constexpr u32 kGameFlagBit3 = 0x8;
constexpr u32 kGameFlagsHoldingTorch = GameFlow::kFlagPaused | GameFlow::kFlagLoading | kGameFlagBit3;

constexpr f32 kGlitchThreshold = 0.01f;  // the Glitch sound plays when the factor crosses this
constexpr i32 kLastJammerCurve = 2;      // the jammer curves are m_flashLight_JammerCurve[0..2]

// Exec_SwitchPlayerFlashLightMode's modes (0x10022F90)
constexpr int kModeClear = 0;
constexpr int kModeFadeIn = 1;
constexpr int kModeFadeOut = 2;
constexpr int kModeBlinkFirst = 3;  // 3..12: blink curve 0..9
constexpr int kModeBlinkLast = 12;
constexpr int kModeCinematicFirst = 13;  // 13..22: cinematic curve 0..9
constexpr int kModeCinematicLast = 22;
constexpr int kModeSwitchOff = 23;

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
    for (int k = 0; k < kLightsPerBeam; k++) {
        highLights_[k] = ai.OBJ_MDFGet(flashLight_, kLightComponent, k);
        if (highLights_[k]) highBase_[k] = ai.MDF_Getf(highLights_[k], kMultiplier, 0);
    }

    for (int k = 0; k < kLightsPerBeam; k++) {
        lowLights_[k] = ai.OBJ_MDFGet(flashLight_, kLightComponent, kLowBeamFirstLight + k);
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
    MDF* const* otherBeamLights = high ? lowLights_ : highLights_;
    for (int k = 0; k < kLightsPerBeam; k++) {
        if (otherBeamLights[k]) g_AIFunctionTable->MDF_Setf(otherBeamLights[k], kMultiplier, 0, 0.0f);
    }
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

    if (inventory->slotFind(kTorchOn, true) >= 0) {
        inventory->countSet(kTorchOn, count);
    } else if (inventory->slotFind(kTorchOff, true) >= 0) {
        inventory->countSet(kTorchOff, count);
    }
}

void PlayableActor::flashLightSetOn(bool on, bool drain) {
    // 0x100E2470. Unless game flag bit 6 is set ((DAT_10379E8C +0x10CC)->+0x84, the versus modes'),
    // with a puppet: switching off plays item 41 (Gpe_Flashlight_Off), on item
    // 40 (Gpe_Flashlight_On), of the effects kit, through a list of its own (0x1000EEA0: one slot,
    // 0), which goes when it returns: the sound plays on, nothing keeps it
    SoundInstanceList list{{0}, 0};
    if (!(gameFlags() & GameFlow::kFlagMultiplayer) && puppet_) {
        if (m_displayFlashLight && !on) playSound(kFlashlightOffSound, list, -1, -1, 0);
        if (!m_displayFlashLight && on) playSound(kFlashlightOnSound, list, -1, -1, 0);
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
    Gear::Mat4 frame;
    if (puppet_) {
        if (const auto* firstPerson = dynamic_cast<const HumanPuppet*>(puppet()->puppetOfKind(0))) {
            return firstPerson->headFrameCached();
        }
    }

    if (camera_ && camera_->object) {
        camera_->object->matrixGetM44(&frame);
    } else {
        object->matrixGetM44(&frame);
    }

    return frame;
}

// Left whole on purpose (about 200 lines): cutting it at its seams (the placement, the intensity factor, the beams'
// lights) was tried and the compiler then calls the matrix helpers instead of inlining them (the placement step) or
// turns a branch into a float select (the beams' lights), so the code changes in this -ffp-contract=off unit; the
// intensity factor's steps are bound to the actor's private state. It stays one piece, in paragraphs.
void PlayableActor::flashLightUpdate(f32 dt) {
    // 0x100E36F0. The game flags' bit 4 (0x10, the pause menu), 8 (0x100, a load) or 3 (0x8) end it
    // at once: the torch keeps its place and lights, the battery stands, the Torch action waits
    if (gameFlags() & kGameFlagsHoldingTorch) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (flashLight_) {
        flashLight_->controlRenderSet(true);  // vt+0x74(1), every frame

        Gear::Mat4 torchMatrix;  // (0x1000C8C0: the identity)
        if (!overrideMatrix_) {
            const int view = thirdPerson() ? 1 : 0;
            const Gear::Vec3 offset = offsetPos_[view];
            const Gear::Vec3 rotation = offsetRotations_[view];
            const f32 blend = blendCoef_[view];
            Gear::Mat4 current;

            flashLight_->matrixGetM44(&current);  // vt+0x3C
            Gear::Mat4 frame = flashLightFrame();

            // The offset along the frame's axes, added to its position
            const f32 worldOffsetX = frame.m[4] * offset.y + frame.m[0] * offset.x + frame.m[8] * offset.z;
            const f32 worldOffsetY = frame.m[5] * offset.y + frame.m[1] * offset.x + frame.m[9] * offset.z;
            const f32 worldOffsetZ = frame.m[6] * offset.y + frame.m[2] * offset.x + frame.m[10] * offset.z;

            frame.m[12] = frame.m[12] + worldOffsetX;
            frame.m[13] = frame.m[13] + worldOffsetY;
            frame.m[14] = frame.m[14] + worldOffsetZ;
            rotateLocalZ(frame, rotation.z);
            rotateLocalX(frame, rotation.x);
            rotateLocalY(frame, rotation.y);

            // The rotation goes from the torch's toward the frame's by blend x dt, at most all the
            // way (at 60 fps: all of it); the position is the frame's at once
            const f32 blendStep = blend * dt;
            f32 t = blendStep >= 0.0f ? blendStep : 0.0f;
            if (1.0f - blendStep < 0.0f) t = 1.0f;

            torchMatrix = matrixSlerp(current, frame, t);
            torchMatrix.m[12] = frame.m[12];
            torchMatrix.m[13] = frame.m[13];
            torchMatrix.m[14] = frame.m[14];
        } else {
            overrideMatrix_ = false;
            torchMatrix = savedMatrix_;  // 0x10044650
        }

        flashLight_->matrixSetM44(&torchMatrix);  // vt+0x40: its lights follow before the frame renders

        if (!highLights_[0]) {
            flashLight_->controlRenderSet(m_displayFlashLight);
        } else {
            // The intensity factor of the active beam
            const f32 sinceOff = timeSinceOff_;
            f32 factor = 0.0f;
            timeSinceOff_ = sinceOff + dt;
            auto curveAt = [&](MathCurve* curve, f32 x) { return ai.MTH_FloatCurve(curve, x); };  // FUN_10011490

            if (!m_displayFlashLight) {
                if (fadeIn_ && fadeInCurve_) {
                    // A scripted fade-in lights it while it's "off"
                    const f32 time = curveTime_;
                    if (ai.MTH_FloatCurveMaxXGet(fadeInCurve_) <= time) {
                        factor = 1.0f;
                    } else {
                        curveTime_ = time + dt;
                        factor = curveAt(fadeInCurve_, curveTime_);
                    }
                } else if (cinematicMode_ >= 0 && m_flashLight_CinematicCurve[cinematicMode_]) {
                    curveTime_ = curveTime_ + dt;
                    factor = curveAt(m_flashLight_CinematicCurve[cinematicMode_], curveTime_);
                } else {
                    // Off: the battery refills once it has been off for the timeout (or drains, when
                    // SetOn was told to, which no caller does)
                    if (!drainWhileOff_) {
                        if (m_flashLight_BatterieTimeout <= sinceOff + dt) {
                            f32 refilled = m_flashLight_BatterieFillinSpeed * dt + battery_;

                            // (kBatteryFull, 99: the gauge's top)
                            if (kBatteryFull - refilled < 0.0f) refilled = kBatteryFull;
                            battery_ = refilled;
                        }
                    } else {
                        f32 drained = battery_ - m_flashLight_BatterieConsumeSpeed * dt;
                        if (drained < 0.0f) drained = 0.0f;
                        battery_ = drained;
                    }

                    blinkTime_ = 0;
                    curveTime_ = 0;
                    factor = 0.0f;
                }
            } else {
                MathCurve* curve = nullptr;  // a curve mode's curve, evaluated at curveTime_ + dt
                bool curveEnded = false;     // a jammer or fade-out curve past its end: dark
                bool onBattery = false;      // the battery's own case

                if (jammerMode_ >= 0 && m_flashLight_JammerCurve[jammerMode_]) {
                    if (curveTime_ < ai.MTH_FloatCurveMaxXGet(m_flashLight_JammerCurve[jammerMode_])) {
                        curve = m_flashLight_JammerCurve[jammerMode_];
                    } else {
                        curveEnded = true;
                    }
                } else if (fadeOut_ && fadeOutCurve_) {
                    if (curveTime_ < ai.MTH_FloatCurveMaxXGet(fadeOutCurve_)) {
                        curve = fadeOutCurve_;
                    } else {
                        curveEnded = true;
                    }
                } else if (blinkMode_ >= 0 && m_flashLight_BlinkCurve[blinkMode_]) {
                    curve = m_flashLight_BlinkCurve[blinkMode_];
                } else if (cinematicMode_ >= 0 && m_flashLight_CinematicCurve[cinematicMode_]) {
                    curve = m_flashLight_CinematicCurve[cinematicMode_];
                } else {
                    onBattery = true;
                }

                if (curve) {
                    curveTime_ = curveTime_ + dt;
                    factor = curveAt(curve, curveTime_);
                } else if (curveEnded) {
                    factor = 0.0f;
                } else if (onBattery) {
                    // The battery drains by the beam's speed; above MinToBlink the light is full,
                    // at or below it it follows the flicker curve (wrapping), and when it's empty
                    // the torch switches itself off
                    f32 drained =
                        battery_ - (highBeam_ ? m_flashLight_BatterieConsumeSpeed : consumeSpeedLowBeam_) * dt;
                    if (drained < 0.0f) drained = 0.0f;
                    battery_ = drained;

                    if (0.0f < drained) {
                        if (m_flashLight_BatterieMinToBlink < drained || !m_flashLight_BatterieBlink) {
                            factor = 1.0f;
                            blinkTime_ = 0;
                        } else {
                            const f32 previousBlinkTime = blinkTime_;
                            blinkTime_ = dt + previousBlinkTime;
                            factor = curveAt(m_flashLight_BatterieBlink, dt + previousBlinkTime);
                        }

                        timeSinceOff_ = 0;
                        curveTime_ = 0;
                    } else {
                        flashLightSetOn(false, false);
                    }
                }

                // The Glitch sound (item 43, Gpe_Flashlight_Glitch) when f crosses 0.01, gated by
                // +0xECC, which is only ever written 0: never
                if (glitchSound_ && ((std::fabs(glitchLast_) <= kGlitchThreshold && glitchLast_ != factor) ||
                                     (std::fabs(factor) <= kGlitchThreshold && glitchLast_ != factor))) {
                    glitchLast_ = factor;
                    SoundInstanceList list{{0}, 0};  // (FUN_1000D3F0's; [I] as SetOn's)
                    playSound(kFlashlightGlitchSound, list, -1, -1, 0);
                }
            }

            flashLightFactor_ = factor;

            // The active beam's lights: the spot, and the fill of the view (third person: the
            // third-person fill, else the first-person one), each its base x f, the other fill 0.
            // The high beam's first-person fill takes the third-person fill's base (+0xE74 for
            // +0xE78; known-bugs.md #21, both 0.42).
            const bool third = thirdPerson();
            if (!highBeam_) {
                if (lowLights_[0]) ai.MDF_Setf(lowLights_[0], kMultiplier, 0, lowBase_[0] * factor);
                if (lowLights_[1]) ai.MDF_Setf(lowLights_[1], kMultiplier, 0, third ? lowBase_[1] * factor : 0.0f);
                if (lowLights_[2]) ai.MDF_Setf(lowLights_[2], kMultiplier, 0, third ? 0.0f : lowBase_[2] * factor);
            } else {
                if (highLights_[0]) ai.MDF_Setf(highLights_[0], kMultiplier, 0, highBase_[0] * factor);
                if (highLights_[1]) ai.MDF_Setf(highLights_[1], kMultiplier, 0, third ? highBase_[1] * factor : 0.0f);
                if (highLights_[2]) ai.MDF_Setf(highLights_[2], kMultiplier, 0, third ? 0.0f : highBase_[1] * factor);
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

void PlayableActor::jammerCurveStart(i32 curveIndex) {
    // 0x100962C0
    fadeIn_ = false;
    fadeOut_ = false;  // (+0xEAD as a word)
    blinkMode_ = -1;
    cinematicMode_ = -1;
    jammerMode_ = curveIndex;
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
    if (jammerMode_ < 0 || jammerMode_ > kLastJammerCurve || !m_flashLight_JammerCurve[jammerMode_]) return false;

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

    if (mode == kModeClear) {
        set(false, false, -1, -1);
    } else if (mode == kModeFadeIn) {
        set(true, false, -1, -1);
    } else if (mode == kModeFadeOut) {
        set(false, true, -1, -1);
    } else if (mode >= kModeBlinkFirst && mode <= kModeBlinkLast) {
        set(false, false, mode - kModeBlinkFirst, -1);
    } else if (mode >= kModeCinematicFirst && mode <= kModeCinematicLast) {
        set(false, false, -1, mode - kModeCinematicFirst);
    } else if (mode == kModeSwitchOff) {
        flashLightSetOn(false, false);
    }
}

}  // namespace Rabbids
