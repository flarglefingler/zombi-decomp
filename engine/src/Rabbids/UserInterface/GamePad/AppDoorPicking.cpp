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

// AppDoorPicking (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AppDoorPicking.cpp               (no class of its own)
//   AppDoorPicking.cpp         (no class of its own)

namespace Rabbids {

namespace {
// DAT_1035A15C: the three pins' angle ranges, also used by the PC draw.
constexpr f32 ranges[] = {0.4886921942f, 1.0471975803f, 1.5707963705f};
}  // namespace

AppDoorPicking::AppDoorPicking(const reflx::View& values) : DRCApplication(values) {
    backgroundKey_ = values.keyField("m_background").value_or(0);
    displayReticule_ = values.boolField("m_displayReticule").value_or(false);
    for (size_t t = 0; t < values.arraySize("m_templates"); ++t) {
        const reflx::View tpl = values.element("m_templates", t);
        std::vector<Sequence> sequences;
        for (size_t s = 0; s < tpl.arraySize("m_sequences"); ++s) {
            const reflx::View v = tpl.element("m_sequences", s);
            sequences.push_back(
                {v.f32Field("m_resultAmplitude").value_or(0), v.f32Field("m_resultMaximumSpeed").value_or(0),
                 v.f32Field("m_feedbackStrength").value_or(0), v.f32Field("m_fixedGoalValue").value_or(0),
                 v.i32Field("m_feedbackType").value_or(0), v.boolField("m_isFixedGoal").value_or(false)});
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
        fire->eventCall(1, "displayLockPickEvent", on ? 9 : 1, args);
    }

    if (on) {
        iconSet(1, 30);
        iconSet(3, 1);
    }

    iconsShow(on);
}

bool AppDoorPicking::ready() {
    if (!DRCApplication::ready()) return false;
    if (fieldC0_ < 0 || size_t(fieldC0_) >= templates_.size()) return false;
    const auto& sequences = templates_[size_t(fieldC0_)];

    // [I] T277: reject malformed templates rather than overrun the PC's nine-argument stack.
    if (sequences.empty() || sequences.size() > 3) return false;
    success_ = false;
    flags_ &= ~1u;
    m_status = 3;
    moving_ = false;
    goals_.clear();
    for (const Sequence& s : sequences) {
        f32 goal = s.fixedGoal;
        if (!s.fixed) {
            const f32 range = ranges[goals_.size()];
            goal = ((range - f32(goals_.size()) * 0.5f) - -range) * 7.629453e-06f * f32(g_zd_Random.step()) - range;
            for (const Goal& prior : goals_)
                if (prior.centre - 0.25f < goal) goal += 0.5f;
        }

        goals_.push_back({goal, goal - s.amplitude, goal + s.amplitude});
    }

    pin_ = 0;
    holdTime_ = 0;
    display(true);
    sounds_.init(object);
    feedbackPlaying_ = false;
    if (OBJ* background = g_ai_EngineInterface->levelObjectGet(backgroundKey_))
        g_AIFunctionTable->OBJ_SetViewportVisibility(background, 0x100010, 0x300070);
    if (auto* flow = GameFlow::instance()) {
        savedPlayers_ = flow->firePlayers();
        if (!displayReticule_) flow->firePlayersSet(0xA7);
    }

    return true;
}

void AppDoorPicking::restoreDisplay() {
    if (!displayReticule_) {
        if (auto* flow = GameFlow::instance()) flow->firePlayersSet(savedPlayers_);
    } else if (auto* hud = gameHud(); hud && hud->drcPart()) {
        hud->drcPart()->element(3)->visibleSet(true);
        hud->drcPart()->element(5)->visibleSet(false);
    }
}

void AppDoorPicking::activeSet(bool on) {
    DRCApplication::activeSet(on);
    if (manager_) {
        manager_->eventSet(on ? 0x20000 : 0x40000);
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
            hud->drcPart()->element(3)->visibleSet(false);
            hud->drcPart()->element(5)->visibleSet(true);
        }
    }

    if (!on) {
        restoreDisplay();
        display(false);
    }

    soundListStop(feedbackSound_);
    feedbackPlaying_ = false;
    flags_ &= ~2u;
    shake_ = 0;
}

void AppDoorPicking::sound(i32 item) { sounds_.playItem(item, false, object, 0, false, i64(0xFFFFFFFFu)); }

void AppDoorPicking::closingPhase(f32) {
    m_status = 2;
    if (resultPointer_) *resultPointer_ = success_;
    flags_ |= 1;
    display(false);
    soundListStop(feedbackSound_);
    feedbackPlaying_ = false;
    restoreDisplay();
    if (manager_) manager_->currentClear(17);
}

void AppDoorPicking::update(f32 dt) {
    if (!on_) {
        m_status = 0;
        return;
    }

    if (!(flags_ & 2)) {
        if (!ready()) return;
        flags_ |= 2;
    }

    displayUpdate();
    inputUpdate(dt);
    if (!done()) pinUpdate(dt);
}

namespace {
// 0x10300540 with reference (0,1,0), axis (0,0,-1).
f32 angleFrom(const Gear::Vec3& v) {
    const f32 length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const f32 a = std::acos(std::clamp(length > 0 ? v.y / length : 0.0f, -1.0f, 1.0f));
    return v.x > 0 ? -a : a;
}
}  // namespace

void AppDoorPicking::inputUpdate(f32 dt) {
    if (!player_ || !controller_) return;
    bool moving;

    // +0x33AA bit 0 is the high word of the controller's touch flags.
    if (!(controller_->touchFlags() & 0x10000)) {
        Gear::Vec3 stick{};
        if (auto* io = g_io_Interface) io->padStick(&stick, io->xboxPadIndex(), 0);
        const f32 length = std::sqrt(stick.x * stick.x + stick.y * stick.y);
        stickAngle_ = angleFrom({stick.x * length, (-stick.y - 1.0f) * length + 1.0f, 0});
        moving = length > 0.25f;
        pointerBlend_ = std::max(0.0f, pointerBlend_ - dt * 2.0f);
    } else {
        const Gear::Vec3 p = controller_->touchPosition();
        pointerAngle_ = angleFrom({p.x - 0.5f, p.y - 0.355f, p.z});
        pointerBlend_ = std::min(1.0f, pointerBlend_ + dt * 4.5f);
        moving = true;
    }

    if (moving != moving_) sound(1);
    moving_ = moving;
    angle_ = std::clamp((pointerAngle_ - stickAngle_) * pointerBlend_ * pointerBlend_ + stickAngle_, -1.5707964f,
                        1.5707964f);
    if (controller_->menuPressed(0x119) || g_AIFunctionTable->IO_KeyboardKeyJustPressed(0x1B)) closingStart(0);
}

void AppDoorPicking::feedback(f32 amount) {
    const Sequence& s = templates_[size_t(fieldC0_)][pin_];
    const f32 strength = (speed_ < s.maximumSpeed ? 1.0f : 0.0f) * amount * s.strength;
    if (s.feedback > 0) {
        if (!feedbackPlaying_) {
            sounds_.play(feedbackSound_, 3, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
            feedbackPlaying_ = true;
        }

        soundListParamSet(feedbackSound_, 0x6E, std::clamp(speed_, 0.0f, 1.0f));
        soundListParamSet(feedbackSound_, 0x6F, amount);
    }

    if (strength > 0 && (s.feedback == 0 || s.feedback == 2)) {
        if (auto* io = g_io_Interface;
            io && !(Universe::instance() && Universe::instance()->saves().optionBool("noVibration", false))) {
            i32 pad = io->drcPadIndex();
            if (pad == -1) pad = io->xboxPadIndex();
            io->padVibrate(pad, 0, std::max(0.1f, strength), 0.1f);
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
    if (holdTime_ > 1.0f) {
        holdTime_ = 0;
        sound(4);
        ++pin_;
        if (pin_ == goals_.size()) {
            sound(5);
            success_ = true;
            closingStart(0);
        }
    }
}

void AppDoorPicking::displayUpdate() {
    if (pin_ >= goals_.size()) return;
    const f32 angle = std::clamp(angle_, -ranges[pin_], ranges[pin_]);

    // All three RNG draws occur even when the shake strength is zero (0x10209350).
    const f32 x = (f32(g_zd_Random.step()) * 1.5258905e-05f - 1.0f) * 3.0f * shake_ + 430.0f;
    const f32 y = (f32(g_zd_Random.step()) * 1.5258905e-05f - 1.0f) * 3.0f * shake_ + 137.0f;
    const f32 rotation = (f32(g_zd_Random.step()) * 1.5258905e-05f - 1.0f) * 0.03141593f * shake_ + angle - 1.5707964f;
    auto* fire = g_FIRe_FIRe_Interface;

    if (!fire) return;
    const i32 element = fire->movieElementCreate(1, "dps_lockpick");
    fire->movieElementSetRotation(1, element, rotation);
    fire->movieElementSetPosXY(1, element, x, y);
    char angles[3][32]{};
    const char* args[9] = {"0", "0", "0", "0", "0", "0", "0", "0", "0"};
    for (size_t i = 0; i < goals_.size(); ++i) {
        std::snprintf(angles[i], sizeof(angles[i]), "%.2f", double(90.0f - goals_[i].centre * 180.0f * 0.31830987f));
        args[i * 3] = angles[i];
        args[i * 3 + 1] = i == pin_ ? "1" : "0";
        args[i * 3 + 2] = i < pin_ ? "1.0" : "0.0";
    }

    fire->eventCall(1, "updateLockPickEvent", 9, args);
}

}  // namespace Rabbids
