#include "Rabbids/UserInterface/GamePad/AppDoorPicking.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"

// rabbids::AppDoorPicking, the GamePad's lockpick (DRC manager application 17): the player turns the pick with the
// stick or the touch/mouse pointer, and holds it inside the arc of each pin in turn (up to three, read from the
// reflected m_templates) for a second; the last pin opens the lock. The PC draws it through FIRe's lockpick movie
// (displayLockPickEvent, updateLockPickEvent), the pick being the movie element of the lockpick clip.
// Was: app_door_picking.cpp (the class, its display and its pin update), app_door_picking_input.cpp (the pick's
// angle from the stick or the pointer); the header was app_door_picking.h.
// Specified in docs/gpe/doors.md; the lock side of its result is the lock's own.

namespace Rabbids {

namespace {

// The DRC manager's application type of the lockpick (currentClear)
constexpr i32 kDoorPickingApplication = 17;

// The pins: at most three, each with three arguments (its angle, whether it is the current pin, how far it is
// done) in the lockpick movie's events (the update event has nine arguments)
constexpr size_t kMaximumPins = 3;
constexpr size_t kPinEventArgs = 3;
constexpr int kLockPickEventArgs = 9;

// The size of one pin's angle text ("%.2f")
constexpr size_t kAngleTextSize = 32;

// DAT_1035A15C: the three pins' angle ranges, also used by the PC draw.
constexpr f32 kPinRanges[] = {0.4886921942f, 1.0471975803f, 1.5707963705f};

// The goals' random draw (0x10207870): the next goal is drawn in its pin's range (less half a radian per pin
// already placed), and a goal that lies above an earlier goal's centre less kGoalSeparation moves up half a radian
constexpr f32 kGoalRandomScale = 7.629453e-06f;
constexpr f32 kGoalSeparation = 0.25f;

// The shake of the pick's picture (0x10209350): each of the three draws of the generator is mapped from
// 0..65535 to -1..1 (kShakeRandomScale, minus 1) and scaled
constexpr f32 kShakeRandomScale = 1.5258905e-05f;
constexpr f32 kShakePosition = 3.0f;           // pixels
constexpr f32 kShakeRotation = 0.03141593f;    // radians (a hundredth of a half turn)
constexpr f32 kPickPositionX = 430.0f;         // where the pick's clip sits, in pixels
constexpr f32 kPickPositionY = 137.0f;
constexpr f32 kQuarterTurn = 1.5707964f;       // the pick turns this far each way from the vertical
constexpr f32 kInversePi = 0.31830987f;        // 1 / pi: the pins' angles in degrees for the movie

// The input (0x10207F80): the stick counts as moving past kStickMovingLength; the pointer is read from the touch
// position, centred on (kPointerCentreX, kPointerCentreY) of the screen, and its blend toward the pointer's angle
// rises at kPointerBlendRise and falls at kPointerBlendFall a second
constexpr f32 kStickMovingLength = 0.25f;
constexpr f32 kPointerCentreX = 0.5f;
constexpr f32 kPointerCentreY = 0.355f;
constexpr f32 kPointerBlendRise = 4.5f;
constexpr f32 kPointerBlendFall = 2.0f;

// The seconds the pick must be held in a pin's arc (the PC branch uses a literal, not m_resultValidationDuration)
constexpr f32 kHoldTime = 1.0f;

// The lockpick's sounds (SoundKitPlayer items) [I]: named by where they play
constexpr i32 kSoundMovingChanged = 1;  // the pick starts or stops moving
constexpr i32 kSoundPinSet = 4;         // a pin held for its second
constexpr i32 kSoundUnlocked = 5;       // the last pin
constexpr i32 kSoundFeedbackLoop = 3;   // the feedback's looping item (played through the sound list)

// The feedback sound list's parameters (soundListParamSet ids) [I]
constexpr u32 kFeedbackParamSpeed = 0x6E;
constexpr u32 kFeedbackParamAmount = 0x6F;

// m_feedbackType of a sequence [I]: from the use at 0x10207B00, a type above 0 plays the looping sound and the
// types 0 and 2 also vibrate the pad
constexpr i32 kFeedbackVibration = 0;
constexpr i32 kFeedbackBoth = 2;

// The pad's vibration: at least this strong, for this long (padVibrate force and duration)
constexpr f32 kMinimumVibration = 0.1f;
constexpr f32 kVibrationDuration = 0.1f;

// The viewport bits the background object gets when the lockpick opens (OBJ_SetViewportVisibility: the bits
// set, then the mask they apply under)
constexpr i64 kBackgroundViewportSet = 0x100010;
constexpr i64 kBackgroundViewportMask = 0x300070;

// FIRe's players left on while the lockpick is up when it does not display the reticule (bits of the players
// 0, 1, 2, 5 and 7) [I]
constexpr u32 kFirePlayersDuringPicking = 0xA7;

// HudDrc::element indexes: the health bar (3) is swapped for the reticule element (5) [I] when the lock
// displays the reticule
constexpr size_t kHudDrcHealthBar = 3;
constexpr size_t kHudDrcReticule = 5;

// The icons of the key guide while the lockpick is up: slot 1 holds the action 30 [I]
constexpr i32 kIconActionLockPick = 30;

// The DRC manager's events of the lockpick turning on (0x20000) and off (0x40000): DRCManager::kDoorPickingEntering
// and kDoorPickingExiting
constexpr u32 kEventEntering = DRCManager::kDoorPickingEntering;
constexpr u32 kEventExiting = DRCManager::kDoorPickingExiting;

// The menus' action id of Q (menuPressed) and the Escape key's virtual-key code: they close the lockpick
constexpr u32 kMenuActionCancel = 0x119;
constexpr i64 kKeyEscape = 0x1B;

// The touch flag of a touching pointer (PlayerManager::touchFlags; +0x33AA bit 0 is its high word)
constexpr u32 kTouchTouching = 0x10000;

// 0x10300540 with reference (0,1,0), axis (0,0,-1).
f32 angleFrom(const Gear::Vec3& direction) {
    const f32 length = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    const f32 angle = std::acos(std::clamp(length > 0 ? direction.y / length : 0.0f, -1.0f, 1.0f));

    return direction.x > 0 ? -angle : angle;
}

}  // namespace

AppDoorPicking::AppDoorPicking(const reflx::View& values) : DRCApplication(values) {
    backgroundKey_ = values.keyField("m_background").value_or(0);
    displayReticule_ = values.boolField("m_displayReticule").value_or(false);

    for (size_t templateIndex = 0; templateIndex < values.arraySize("m_templates"); ++templateIndex) {
        const reflx::View templateValues = values.element("m_templates", templateIndex);
        std::vector<Sequence> sequences;

        for (size_t sequenceIndex = 0; sequenceIndex < templateValues.arraySize("m_sequences"); ++sequenceIndex) {
            const reflx::View sequenceValues = templateValues.element("m_sequences", sequenceIndex);
            sequences.push_back({sequenceValues.f32Field("m_resultAmplitude").value_or(0),
                                 sequenceValues.f32Field("m_resultMaximumSpeed").value_or(0),
                                 sequenceValues.f32Field("m_feedbackStrength").value_or(0),
                                 sequenceValues.f32Field("m_fixedGoalValue").value_or(0),
                                 sequenceValues.i32Field("m_feedbackType").value_or(0),
                                 sequenceValues.boolField("m_isFixedGoal").value_or(false)});
        }

        templates_.push_back(std::move(sequences));
    }
}

void AppDoorPicking::reset() {
    DRCApplication::reset();
    display(false);
    angle_ = 0;
    unlockLevel_ = -1;  // 0x10208730: +0x234
}

void AppDoorPicking::display(bool on) {
    if (auto* fire = g_FIRe_FIRe_Interface) {
        const char* args[] = {on ? "1" : "0", "10", "", "10", "", "10", "", "10", ""};
        fire->eventCall(1, "displayLockPickEvent", on ? kLockPickEventArgs : 1, args);
    }

    if (on) {
        iconSet(1, kIconActionLockPick);
        iconSet(3, kKeyGuideActionClose);
    }

    iconsShow(on);
}

bool AppDoorPicking::ready() {
    if (!DRCApplication::ready()) return false;

    if (fieldC0_ < 0 || size_t(fieldC0_) >= templates_.size()) return false;

    const auto& sequences = templates_[size_t(fieldC0_)];

    // [I] T277: reject malformed templates rather than overrun the PC's nine-argument stack.
    if (sequences.empty() || sequences.size() > kMaximumPins) return false;

    success_ = false;
    flags_ &= ~kScreenDone;
    m_status = kStatusOpening;
    moving_ = false;
    goals_.clear();

    for (const Sequence& sequence : sequences) {
        f32 goal = sequence.fixedGoal;

        if (!sequence.fixed) {
            const f32 range = kPinRanges[goals_.size()];
            goal = ((range - f32(goals_.size()) * 0.5f) - -range) * kGoalRandomScale * f32(g_zd_Random.step()) - range;

            for (const Goal& prior : goals_)
                if (prior.centre - kGoalSeparation < goal) goal += 0.5f;
        }

        goals_.push_back({goal, goal - sequence.amplitude, goal + sequence.amplitude});
    }

    pin_ = 0;
    holdTime_ = 0;
    display(true);
    sounds_.init(object);
    feedbackPlaying_ = false;

    if (OBJ* background = g_ai_EngineInterface->levelObjectGet(backgroundKey_))
        g_AIFunctionTable->OBJ_SetViewportVisibility(background, kBackgroundViewportSet, kBackgroundViewportMask);

    if (auto* flow = GameFlow::instance()) {
        savedPlayers_ = flow->firePlayers();

        if (!displayReticule_) flow->firePlayersSet(kFirePlayersDuringPicking);
    }

    return true;
}

void AppDoorPicking::restoreDisplay() {
    if (!displayReticule_) {
        if (auto* flow = GameFlow::instance()) flow->firePlayersSet(savedPlayers_);
    } else if (auto* hud = gameHud(); hud && hud->drcPart()) {
        hud->drcPart()->element(kHudDrcHealthBar)->visibleSet(true);
        hud->drcPart()->element(kHudDrcReticule)->visibleSet(false);
    }
}

void AppDoorPicking::activeSet(bool on) {
    DRCApplication::activeSet(on);

    if (manager_) {
        manager_->eventSet(on ? kEventEntering : kEventExiting);

        if (on) {
            manager_->elementsShow(this);
            manager_->applicationInputClear();
        } else {
            manager_->callElementsShow(true, true);
        }
    }

    if (OBJ* background = g_ai_EngineInterface->levelObjectGet(backgroundKey_))
        g_AIFunctionTable->OBJ_ControlRenderSet(background, !on);

    if (on && displayReticule_) {
        if (auto* hud = gameHud(); hud && hud->drcPart()) {
            hud->drcPart()->element(kHudDrcHealthBar)->visibleSet(false);
            hud->drcPart()->element(kHudDrcReticule)->visibleSet(true);
        }
    }

    if (!on) {
        restoreDisplay();
        display(false);
    }

    soundListStop(feedbackSound_);
    feedbackPlaying_ = false;
    flags_ &= ~kScreenReady;
    shake_ = 0;
}

void AppDoorPicking::sound(i32 item) { sounds_.playItem(item, false, object, 0, false, i64(0xFFFFFFFFu)); }

void AppDoorPicking::closingPhase(f32) {
    m_status = kStatusClosing;

    if (resultPointer_) *resultPointer_ = success_;

    flags_ |= kScreenDone;
    display(false);
    soundListStop(feedbackSound_);
    feedbackPlaying_ = false;
    restoreDisplay();

    if (manager_) manager_->currentClear(kDoorPickingApplication);
}

void AppDoorPicking::update(f32 dt) {
    if (!on_) {
        m_status = kStatusOff;

        return;
    }

    if (!(flags_ & kScreenReady)) {
        if (!ready()) return;

        flags_ |= kScreenReady;
    }

    displayUpdate();
    inputUpdate(dt);

    if (!done()) pinUpdate(dt);
}

void AppDoorPicking::inputUpdate(f32 dt) {
    if (!player_ || !controller_) return;

    bool moving;

    // +0x33AA bit 0 is the high word of the controller's touch flags.
    if (!(controller_->touchFlags() & kTouchTouching)) {
        Gear::Vec3 stick{};

        if (auto* io = g_io_Interface) io->padStick(&stick, io->xboxPadIndex(), 0);

        const f32 length = std::sqrt(stick.x * stick.x + stick.y * stick.y);
        stickAngle_ = angleFrom({stick.x * length, (-stick.y - 1.0f) * length + 1.0f, 0});
        moving = length > kStickMovingLength;
        pointerBlend_ = std::max(0.0f, pointerBlend_ - dt * kPointerBlendFall);
    } else {
        const Gear::Vec3 touch = controller_->touchPosition();
        pointerAngle_ = angleFrom({touch.x - kPointerCentreX, touch.y - kPointerCentreY, touch.z});
        pointerBlend_ = std::min(1.0f, pointerBlend_ + dt * kPointerBlendRise);
        moving = true;
    }

    if (moving != moving_) sound(kSoundMovingChanged);

    moving_ = moving;
    angle_ = std::clamp((pointerAngle_ - stickAngle_) * pointerBlend_ * pointerBlend_ + stickAngle_, -kQuarterTurn,
                        kQuarterTurn);

    if (controller_->menuPressed(kMenuActionCancel) || g_AIFunctionTable->IO_KeyboardKeyJustPressed(kKeyEscape))
        closingStart(0);
}

void AppDoorPicking::feedback(f32 amount) {
    const Sequence& sequence = templates_[size_t(fieldC0_)][pin_];
    const f32 strength = (speed_ < sequence.maximumSpeed ? 1.0f : 0.0f) * amount * sequence.strength;

    if (sequence.feedback > 0) {
        if (!feedbackPlaying_) {
            sounds_.play(feedbackSound_, kSoundFeedbackLoop, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
            feedbackPlaying_ = true;
        }

        soundListParamSet(feedbackSound_, kFeedbackParamSpeed, std::clamp(speed_, 0.0f, 1.0f));
        soundListParamSet(feedbackSound_, kFeedbackParamAmount, amount);
    }

    if (strength > 0 && (sequence.feedback == kFeedbackVibration || sequence.feedback == kFeedbackBoth)) {
        if (auto* io = g_io_Interface;
            io && !(Universe::instance() && Universe::instance()->saves().optionBool("noVibration", false))) {
            i32 pad = io->drcPadIndex();

            if (pad == -1) pad = io->xboxPadIndex();

            io->padVibrate(pad, 0, std::max(kMinimumVibration, strength), kVibrationDuration);
        }
    }
}

void AppDoorPicking::pinUpdate(f32 dt) {
    if (pin_ >= goals_.size()) return;

    const Goal& goal = goals_[pin_];

    if (!moving_ || angle_ <= goal.low || angle_ >= goal.high) {
        holdTime_ = std::max(0.0f, holdTime_ - dt);
        shake_ = 0;
        feedback(0);

        return;
    }

    holdTime_ += dt;
    feedback(1);
    shake_ = 1;

    // The PC branch uses a literal second, not m_resultValidationDuration.
    if (holdTime_ > kHoldTime) {
        holdTime_ = 0;
        sound(kSoundPinSet);
        ++pin_;

        if (pin_ == goals_.size()) {
            sound(kSoundUnlocked);
            success_ = true;
            closingStart(0);
        }
    }
}

void AppDoorPicking::displayUpdate() {
    if (pin_ >= goals_.size()) return;

    const f32 angle = std::clamp(angle_, -kPinRanges[pin_], kPinRanges[pin_]);

    // All three RNG draws occur even when the shake strength is zero (0x10209350).
    const f32 x = (f32(g_zd_Random.step()) * kShakeRandomScale - 1.0f) * kShakePosition * shake_ + kPickPositionX;
    const f32 y = (f32(g_zd_Random.step()) * kShakeRandomScale - 1.0f) * kShakePosition * shake_ + kPickPositionY;
    const f32 rotation =
        (f32(g_zd_Random.step()) * kShakeRandomScale - 1.0f) * kShakeRotation * shake_ + angle - kQuarterTurn;
    auto* fire = g_FIRe_FIRe_Interface;

    if (!fire) return;

    const i32 element = fire->movieElementCreate(1, "dps_lockpick");
    fire->movieElementSetRotation(1, element, rotation);
    fire->movieElementSetPosXY(1, element, x, y);

    char angles[kMaximumPins][kAngleTextSize]{};
    const char* args[kLockPickEventArgs] = {"0", "0", "0", "0", "0", "0", "0", "0", "0"};

    for (size_t i = 0; i < goals_.size(); ++i) {
        std::snprintf(angles[i], sizeof(angles[i]), "%.2f", double(90.0f - goals_[i].centre * 180.0f * kInversePi));
        args[i * kPinEventArgs] = angles[i];
        args[i * kPinEventArgs + 1] = i == pin_ ? "1" : "0";
        args[i * kPinEventArgs + 2] = i < pin_ ? "1.0" : "0.0";
    }

    fire->eventCall(1, "updateLockPickEvent", kLockPickEventArgs, args);
}

}  // namespace Rabbids
