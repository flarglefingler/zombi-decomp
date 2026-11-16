#include "Rabbids/UserInterface/GamePad/Digicode/app_digicode.h"

#include <cmath>

#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {
void APPDigicode::selectionUpdate(f32 dt) {
    // 0x1022E2D0: the same exponential repeat clock as the backpack, toward 50 at 3/s.
    repeat_ += (50.0f - repeat_) * dt * 3.0f;
    core::Vec3 stick{};
    controller_->menuStick(&stick);
    if (std::sqrt(stick.x * stick.x + stick.y * stick.y + stick.z * stick.z) > 0.8f && repeat_ > 20) {
        i32 next = selection_;

        // The DLL first handles diagonals, then applies its cardinal branch too.
        if (stick.x > 0.7f && stick.y > 0.7f && selection_ % 3 != 2)
            next -= 2;
        else if (stick.x < -0.7f && stick.y > 0.7f && selection_ % 3 != 0)
            next -= 4;
        else if (stick.x > 0.7f && stick.y < -0.7f && selection_ % 3 != 2)
            next += 4;
        else if (stick.x < -0.7f && stick.y < -0.7f && selection_ % 3 != 0)
            next += 2;
        if (stick.x > 0.7f && selection_ % 3 != 2)
            ++next;
        else if (stick.x < -0.7f && selection_ % 3 != 0)
            --next;
        else if (stick.y > 0.7f)
            next -= 3;
        else if (stick.y < -0.7f)
            next += 3;
        if (next > 11) next -= 3;
        if (next < 0) next += 3;
        buttonsReset();
        if (next != selection_) {
            selection_ = next;
            notice(8);
        }

        repeat_ = 0;
    }

    HudElement* selected = selection_ < 9     ? digits_[size_t(selection_ + 1)].element.get()
                           : selection_ == 10 ? digits_[0].element.get()
                           : selection_ == 11 ? valid_.element.get()
                                              : cancel_.element.get();

    selected->framePlaySet(2, false);
    if (!controller_->menuPressed(0x103)) return;
    if (selection_ < 9)
        digit(selection_ + 1);
    else if (selection_ == 10)
        digit(0);
    else if (selection_ == 11)
        validate();
    else
        erase();
}

void APPDigicode::update(f32 dt) {
    DRCApplication::update(dt);
    iconsUpdate();
    if (!on_ || !isReady()) return;
    const bool cancel =
        controller_ && (controller_->menuPressed(0x119) || g_AIFunctionTable->IO_KeyboardKeyJustPressed(0x1B));
    if (cancel || (manager_ && manager_->buttonReleased(0, 1))) {
        if (manager_) manager_->currentClear(29);
        flags_ |= 1;
        notice_ = true;
        return;
    }

    if (controller_ && controller_->menuPressed(0x101)) validate();
    if (!manager_ || !manager_->askedIs(type_)) {
        if (!accepted_ && controller_) {
            if (controller_->touchFlags() & 8) {
                buttonsReset();
                if (valid_.zone < 0x80 && controller_->zonePressed(valid_.zone)) validate();
                if (cancel_.zone < 0x80 && controller_->zonePressed(cancel_.zone)) erase();
                for (size_t i = 0; i < digits_.size(); ++i)
                    if (digits_[i].zone < 0x80 && controller_->zonePressed(digits_[i].zone)) {
                        digit(i32(i));
                        break;
                    }
            }

            selectionUpdate(dt);
        } else if (accepted_) {
            acceptedTime_ += dt;
            if (acceptedTime_ > 2) {
                if (manager_) manager_->currentClear(29);
                sound(5);
            }
        }
    }

    elementsUpdate(dt);
}
}  // namespace rabbids
