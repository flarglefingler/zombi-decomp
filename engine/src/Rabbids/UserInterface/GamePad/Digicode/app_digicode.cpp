#include "Rabbids/UserInterface/GamePad/Digicode/app_digicode.h"

#include "Rabbids/Camera/cam_base_camera.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/string_struct.h"

namespace rabbids {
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
}  // namespace rabbids
