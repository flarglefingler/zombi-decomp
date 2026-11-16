#include "Rabbids/UserInterface/GamePad/DoorPicking/app_door_picking.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/random.h"

namespace rabbids {
namespace {
constexpr f32 ranges[] = {0.4886921942f, 1.0471975803f, 1.5707963705f};

// 0x10300540 with reference (0,1,0), axis (0,0,-1).
f32 angleFrom(const core::Vec3& v) {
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
        core::Vec3 stick{};
        if (auto* io = g_io_Interface) io->padStick(&stick, io->xboxPadIndex(), 0);
        const f32 length = std::sqrt(stick.x * stick.x + stick.y * stick.y);
        stickAngle_ = angleFrom({stick.x * length, (-stick.y - 1.0f) * length + 1.0f, 0});
        moving = length > 0.25f;
        pointerBlend_ = std::max(0.0f, pointerBlend_ - dt * 2.0f);
    } else {
        const core::Vec3 p = controller_->touchPosition();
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

}  // namespace rabbids
