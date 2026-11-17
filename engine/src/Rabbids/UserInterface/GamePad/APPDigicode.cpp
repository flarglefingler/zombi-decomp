#include "Rabbids/UserInterface/GamePad/APPDigicode.h"

#include <cmath>

#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"

// APPDigicode (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   APPDigicode.cpp                   (no class of its own)
//   APPDigicode.cpp             (no class of its own)

namespace Rabbids {

APPDigicode::APPDigicode(const reflx::View& values) : DRCApplication(values) {
    valid_.element = std::make_unique<HudElement>("dps_digicode_valid", 1);
    cancel_.element = std::make_unique<HudElement>("dps_digicode_cancel", 1);
    green_ = std::make_unique<HudElement>("dps_digicode_greenLED", 1);
    red_ = std::make_unique<HudElement>("dps_digicode_redLED", 1);
    for (size_t i = 0; i < digits_.size(); ++i)
        digits_[i].element = std::make_unique<HudElement>("dps_digicode_touch_" + std::to_string(i), 1);
    for (size_t i = 0; i < numbers_.size(); ++i)
        numbers_[i] = std::make_unique<HudElement>("dps_digicode_number_" + std::to_string(i), 1);
}

APPDigicode::~APPDigicode() = default;

void APPDigicode::reset() {
    DRCApplication::reset();
    notice_ = false;
    valid_.zone = cancel_.zone = 0x80;
    for (Button& b : digits_) b.zone = 0x80;
    selection_ = 0;
    repeat_ = 0;
}

bool APPDigicode::ready() {
    if (!DRCApplication::ready() || !player_->actor || !player_->actor->inventory()) return false;
    auto* hud = gameHud();
    hudDrc_ = hud ? hud->drcPart() : nullptr;
    if (!hudDrc_) return false;
    sounds_.init(object);
    valid_.element->elementCreate();
    cancel_.element->elementCreate();
    for (Button& b : digits_) b.element->elementCreate();
    for (auto& e : numbers_) e->elementCreate();
    green_->elementCreate();
    red_->elementCreate();
    entered_ = selection_ = 0;
    repeat_ = 0;

    return true;
}

void APPDigicode::zonesRemove() {
    auto remove = [&](Button& b) {
        if (b.zone != 0x80 && controller_) controller_->zoneRemove(b.zone);
        b.zone = 0x80;
    };

    remove(valid_);
    remove(cancel_);
    for (Button& b : digits_) remove(b);
}

void APPDigicode::activeSet(bool on) {
    DRCApplication::activeSet(on);
    if (!on) {
        if (hudDrc_) hudDrc_->element(3)->visibleSet(true);
        if (manager_) manager_->callElementsShow(true, false);
        zonesRemove();
        return;
    }

    if (manager_) {
        manager_->elementsShow(this);
        manager_->callElementsShow(false, false);
    }

    if (hudDrc_) hudDrc_->element(3)->visibleSet(false);
    entered_ = 0;
    acceptedTime_ = 0;
    accepted_ = false;
    auto place = [&](Button& b) {
        auto& e = *b.element;
        e.placeRead();
        e.visibleSet(true);
        if (!controller_) return;
        if (b.zone != 0x80) controller_->zoneRemove(b.zone);

        // 0x1022D860: the keypad clip's (213,120) offset; layout 2, 1280x720.
        b.zone = controller_->zoneAdd((e.x() + 213) / 1280, (e.y() + 120) / 720, (e.x() + e.width() + 213) / 1280,
                                      (e.y() + e.height() + 120) / 720);
    };

    place(valid_);
    place(cancel_);
    for (Button& b : digits_) place(b);
    numbersClear();
    green_->framePlaySet(1, false);
    red_->framePlaySet(2, false);
    green_->visibleSet(true);
    red_->visibleSet(true);
    buttonsReset();
}

void APPDigicode::iconsUpdate() {
    if (!on_) return;
    iconsShow(false);
    const PlayerManager* pm = PlayerManager::instance();
    auto label = [&](i32 rank) {
        StringStruct s;
        s.owner = pm ? pm->localizationMenuBank() : 0;
        s.txtRank = 5;
        s.txdRank = rank;
        s.subRank = 0;

        return s.text();
    };

    const std::string a = label(0xEA), b = label(0xE9), c = label(0xDF);
    const char* args[] = {"1", "5", a.c_str(), "1", b.c_str(), "4", c.c_str(), "30"};
    if (auto* fire = g_FIRe_FIRe_Interface) fire->eventCall(1, "displayDigicodeEvent", 8, args);
}

void APPDigicode::sound(i32 item) {
    const CAM_BaseCamera* camera = player_ && player_->actor ? player_->actor->gamePlayerCamera(4) : nullptr;
    sounds_.playItem(item, false, camera ? camera->object : nullptr, 0, false, i64(0xFFFFFFFFu));
}

void APPDigicode::buttonsReset() {
    valid_.element->framePlaySet(1, false);
    cancel_.element->framePlaySet(1, false);
    for (Button& b : digits_) b.element->framePlaySet(1, false);
}

void APPDigicode::numbersClear() {
    values_.fill(0);
    entered_ = 0;
    for (auto& e : numbers_) {
        e->framePlaySet(1, false);
        e->visibleSet(true);
    }
}

void APPDigicode::digit(i32 value) {
    digits_[size_t(value)].element->framePlaySet(2, true);
    sound(0);
    if (entered_ < 4) {
        values_[size_t(entered_)] = value;
        numbers_[size_t(entered_)]->framePlaySet(value + 2, false);
        ++entered_;
    }
}

void APPDigicode::erase() {
    cancel_.element->framePlaySet(2, true);
    sound(0);
    sound(1);
    if (entered_)
        numbersClear();
    else
        flags_ |= 1;
}

void APPDigicode::validate() {
    valid_.element->framePlaySet(2, true);
    sound(0);
    const i32 entered = ((values_[0] * 10 + values_[1]) * 10 + values_[2]) * 10 + values_[3];
    if (code_ == entered) {
        sound(2);
        if (resultPointer_) *resultPointer_ = true;
        flags_ |= 1;
        green_->framePlaySet(2, false);
        red_->framePlaySet(1, false);
        accepted_ = true;
    } else {
        sound(1);
        numbersClear();
        notice_ = true;
    }
}

void APPDigicode::elementsUpdate(f32 dt) {
    valid_.element->update(dt);
    cancel_.element->update(dt);
    for (Button& b : digits_) b.element->update(dt);
    for (auto& e : numbers_) e->update(dt);
    green_->update(dt);
    red_->update(dt);
}

void APPDigicode::selectionUpdate(f32 dt) {
    // 0x1022E2D0: the same exponential repeat clock as the backpack, toward 50 at 3/s.
    repeat_ += (50.0f - repeat_) * dt * 3.0f;
    Gear::Vec3 stick{};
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

}  // namespace Rabbids
