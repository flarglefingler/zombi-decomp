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

// rabbids::APPDigicode, the GamePad's keypad for a code lock (DRC manager application 29): ten digit keys, a
// validate and a cancel key, four number slots and a green and a red lamp, all FIRe elements of the HUD_DRC_SP
// movie. A key, the stick or a touch fills the four slots; the right code lights the green lamp and gives the
// lock its result, a wrong one clears the slots.
// Was: app_digicode.cpp (the class, its drawing and its update), app_digicode_input.cpp (the stick selection);
// the header was app_digicode.h.
// Specified in docs/gpe/doors.md.

namespace Rabbids {

namespace {

// The touch zones: 0x80 is "no zone" (PlayerManager::kZones)
constexpr u32 kNoZone = 0x80;

// The DRC manager's application type of the keypad (currentClear)
constexpr i32 kDigicodeApplication = 29;

// The keypad clip's offset in the DRC layout and the layout's size (0x1022D860: layout 2, 1280x720)
constexpr f32 kKeypadOffsetX = 213;
constexpr f32 kKeypadOffsetY = 120;
constexpr f32 kLayoutWidth = 1280;
constexpr f32 kLayoutHeight = 720;

// HudDrc::element index of the health bar, hidden while the keypad is up
constexpr size_t kHudDrcHealthBar = 3;

// The frames of the keypad's clips: at rest, or pressed (a lamp: the other one lit). A number slot shows the
// frame (digit + 2): frame 1 is the empty slot.
constexpr i32 kFrameRest = 1;
constexpr i32 kFramePressed = 2;
constexpr i32 kNumberFrameOfZero = 2;

// The keypad's sounds (SoundKitPlayer items) [I]: named by where they play
constexpr i32 kSoundPress = 0;     // every key
constexpr i32 kSoundRefused = 1;   // a wrong code, an erase
constexpr i32 kSoundAccepted = 2;  // the right code
constexpr i32 kSoundClosing = 5;   // the wait after the right code is over

// The notice item (DRCApplication::notice) that a move of the selection plays [I]
constexpr i32 kNoticeSelectionMoved = 8;

// The code's length
constexpr i32 kCodeLength = 4;

// The selection: 3 columns, the keys 1..9 in rows, then the cancel, the 0 and the validate key
constexpr i32 kKeypadColumns = 3;
constexpr i32 kSelectionCancel = 9;
constexpr i32 kSelectionZero = 10;
constexpr i32 kSelectionValid = 11;

// The stick's repeat clock (0x1022E2D0): it climbs toward kRepeatTarget at kRepeatRate a second and a move
// needs it past kRepeatReady
constexpr f32 kRepeatTarget = 50.0f;
constexpr f32 kRepeatRate = 3.0f;
constexpr f32 kRepeatReady = 20;

// The stick's length that counts as a move, and the axis value that counts as a direction
constexpr f32 kStickMoveLength = 0.8f;
constexpr f32 kStickDirection = 0.7f;

// The seconds the green lamp stays before the application closes
constexpr f32 kAcceptedWait = 2;

// The menus' action ids of the controller (menuPressed) and the Escape key's virtual-key code
constexpr u32 kMenuActionValidate = 0x101;  // R
constexpr u32 kMenuActionPress = 0x103;     // E
constexpr u32 kMenuActionCancel = 0x119;    // Q
constexpr i64 kKeyEscape = 0x1B;

// The touch flag of a press (PlayerManager::touchFlags)
constexpr u32 kTouchPressed = 8;

// The DRC manager's close button of the applications (buttonReleased group, which)
constexpr i32 kCloseButtonGroup = 0;
constexpr i32 kCloseButtonWhich = 1;

// The text ranks of the help icons' labels, in file 5 of the menu bank (displayDigicodeEvent) [I]
constexpr i32 kHelpTextFile = 5;
constexpr i32 kHelpTextFirst = 0xEA;
constexpr i32 kHelpTextSecond = 0xE9;
constexpr i32 kHelpTextThird = 0xDF;

}  // namespace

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
    valid_.zone = cancel_.zone = kNoZone;

    for (Button& button : digits_) button.zone = kNoZone;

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

    for (Button& button : digits_) button.element->elementCreate();

    for (auto& number : numbers_) number->elementCreate();

    green_->elementCreate();
    red_->elementCreate();
    entered_ = selection_ = 0;
    repeat_ = 0;

    return true;
}

void APPDigicode::zonesRemove() {
    auto removeZone = [&](Button& button) {
        if (button.zone != kNoZone && controller_) controller_->zoneRemove(button.zone);

        button.zone = kNoZone;
    };

    removeZone(valid_);
    removeZone(cancel_);

    for (Button& button : digits_) removeZone(button);
}

void APPDigicode::activeSet(bool on) {
    DRCApplication::activeSet(on);

    if (!on) {
        if (hudDrc_) hudDrc_->element(kHudDrcHealthBar)->visibleSet(true);

        if (manager_) manager_->callElementsShow(true, false);

        zonesRemove();

        return;
    }

    if (manager_) {
        manager_->elementsShow(this);
        manager_->callElementsShow(false, false);
    }

    if (hudDrc_) hudDrc_->element(kHudDrcHealthBar)->visibleSet(false);

    entered_ = 0;
    acceptedTime_ = 0;
    accepted_ = false;

    auto placeButton = [&](Button& button) {
        auto& element = *button.element;
        element.placeRead();
        element.visibleSet(true);

        if (!controller_) return;

        if (button.zone != kNoZone) controller_->zoneRemove(button.zone);

        // 0x1022D860: the keypad clip's (213,120) offset; layout 2, 1280x720.
        button.zone = controller_->zoneAdd((element.x() + kKeypadOffsetX) / kLayoutWidth,
                                           (element.y() + kKeypadOffsetY) / kLayoutHeight,
                                           (element.x() + element.width() + kKeypadOffsetX) / kLayoutWidth,
                                           (element.y() + element.height() + kKeypadOffsetY) / kLayoutHeight);
    };

    placeButton(valid_);
    placeButton(cancel_);

    for (Button& button : digits_) placeButton(button);

    numbersClear();
    green_->framePlaySet(kFrameRest, false);
    red_->framePlaySet(kFramePressed, false);
    green_->visibleSet(true);
    red_->visibleSet(true);
    buttonsReset();
}

void APPDigicode::iconsUpdate() {
    if (!on_) return;

    iconsShow(false);

    const PlayerManager* playerManager = PlayerManager::instance();
    auto label = [&](i32 rank) {
        StringStruct text;
        text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
        text.txtRank = kHelpTextFile;
        text.txdRank = rank;
        text.subRank = 0;

        return text.text();
    };

    const std::string first = label(kHelpTextFirst);
    const std::string second = label(kHelpTextSecond);
    const std::string third = label(kHelpTextThird);
    const char* args[] = {"1", "5", first.c_str(), "1", second.c_str(), "4", third.c_str(), "30"};

    if (auto* fire = g_FIRe_FIRe_Interface) fire->eventCall(1, "displayDigicodeEvent", 8, args);
}

void APPDigicode::sound(i32 item) {
    const CAM_BaseCamera* camera = player_ && player_->actor ? player_->actor->gamePlayerCamera(4) : nullptr;
    sounds_.playItem(item, false, camera ? camera->object : nullptr, 0, false, i64(0xFFFFFFFFu));
}

void APPDigicode::buttonsReset() {
    valid_.element->framePlaySet(kFrameRest, false);
    cancel_.element->framePlaySet(kFrameRest, false);

    for (Button& button : digits_) button.element->framePlaySet(kFrameRest, false);
}

void APPDigicode::numbersClear() {
    values_.fill(0);
    entered_ = 0;

    for (auto& number : numbers_) {
        number->framePlaySet(kFrameRest, false);
        number->visibleSet(true);
    }
}

void APPDigicode::digit(i32 value) {
    digits_[size_t(value)].element->framePlaySet(kFramePressed, true);
    sound(kSoundPress);

    if (entered_ < kCodeLength) {
        values_[size_t(entered_)] = value;
        numbers_[size_t(entered_)]->framePlaySet(value + kNumberFrameOfZero, false);
        ++entered_;
    }
}

void APPDigicode::erase() {
    cancel_.element->framePlaySet(kFramePressed, true);
    sound(kSoundPress);
    sound(kSoundRefused);

    if (entered_)
        numbersClear();
    else
        flags_ |= kScreenDone;
}

void APPDigicode::validate() {
    valid_.element->framePlaySet(kFramePressed, true);
    sound(kSoundPress);

    const i32 entered = ((values_[0] * 10 + values_[1]) * 10 + values_[2]) * 10 + values_[3];

    if (code_ == entered) {
        sound(kSoundAccepted);

        if (resultPointer_) *resultPointer_ = true;

        flags_ |= kScreenDone;
        green_->framePlaySet(kFramePressed, false);
        red_->framePlaySet(kFrameRest, false);
        accepted_ = true;
    } else {
        sound(kSoundRefused);
        numbersClear();
        notice_ = true;
    }
}

void APPDigicode::elementsUpdate(f32 dt) {
    valid_.element->update(dt);
    cancel_.element->update(dt);

    for (Button& button : digits_) button.element->update(dt);

    for (auto& number : numbers_) number->update(dt);

    green_->update(dt);
    red_->update(dt);
}

void APPDigicode::selectionUpdate(f32 dt) {
    // 0x1022E2D0: the same exponential repeat clock as the backpack, toward 50 at 3/s.
    repeat_ += (kRepeatTarget - repeat_) * dt * kRepeatRate;

    Gear::Vec3 stick{};
    controller_->menuStick(&stick);

    if (std::sqrt(stick.x * stick.x + stick.y * stick.y + stick.z * stick.z) > kStickMoveLength &&
        repeat_ > kRepeatReady) {
        i32 next = selection_;

        // The DLL first handles diagonals, then applies its cardinal branch too.
        if (stick.x > kStickDirection && stick.y > kStickDirection && selection_ % kKeypadColumns != 2)
            next -= 2;
        else if (stick.x < -kStickDirection && stick.y > kStickDirection && selection_ % kKeypadColumns != 0)
            next -= 4;
        else if (stick.x > kStickDirection && stick.y < -kStickDirection && selection_ % kKeypadColumns != 2)
            next += 4;
        else if (stick.x < -kStickDirection && stick.y < -kStickDirection && selection_ % kKeypadColumns != 0)
            next += 2;

        if (stick.x > kStickDirection && selection_ % kKeypadColumns != 2)
            ++next;
        else if (stick.x < -kStickDirection && selection_ % kKeypadColumns != 0)
            --next;
        else if (stick.y > kStickDirection)
            next -= kKeypadColumns;
        else if (stick.y < -kStickDirection)
            next += kKeypadColumns;

        if (next > kSelectionValid) next -= kKeypadColumns;

        if (next < 0) next += kKeypadColumns;

        buttonsReset();

        if (next != selection_) {
            selection_ = next;
            notice(kNoticeSelectionMoved);
        }

        repeat_ = 0;
    }

    HudElement* selected = nullptr;

    if (selection_ < kSelectionCancel)
        selected = digits_[size_t(selection_ + 1)].element.get();
    else if (selection_ == kSelectionZero)
        selected = digits_[0].element.get();
    else if (selection_ == kSelectionValid)
        selected = valid_.element.get();
    else
        selected = cancel_.element.get();

    selected->framePlaySet(kFramePressed, false);

    if (!controller_->menuPressed(kMenuActionPress)) return;

    if (selection_ < kSelectionCancel)
        digit(selection_ + 1);
    else if (selection_ == kSelectionZero)
        digit(0);
    else if (selection_ == kSelectionValid)
        validate();
    else
        erase();
}

void APPDigicode::update(f32 dt) {
    DRCApplication::update(dt);
    iconsUpdate();

    if (!on_ || !isReady()) return;

    const bool cancel = controller_ && (controller_->menuPressed(kMenuActionCancel) ||
                                        g_AIFunctionTable->IO_KeyboardKeyJustPressed(kKeyEscape));

    if (cancel || (manager_ && manager_->buttonReleased(kCloseButtonGroup, kCloseButtonWhich))) {
        if (manager_) manager_->currentClear(kDigicodeApplication);

        flags_ |= kScreenDone;
        notice_ = true;

        return;
    }

    if (controller_ && controller_->menuPressed(kMenuActionValidate)) validate();

    if (!manager_ || !manager_->askedIs(type_)) {
        if (!accepted_ && controller_) {
            if (controller_->touchFlags() & kTouchPressed) {
                buttonsReset();

                if (valid_.zone < kNoZone && controller_->zonePressed(valid_.zone)) validate();

                if (cancel_.zone < kNoZone && controller_->zonePressed(cancel_.zone)) erase();

                for (size_t i = 0; i < digits_.size(); ++i)
                    if (digits_[i].zone < kNoZone && controller_->zonePressed(digits_[i].zone)) {
                        digit(i32(i));
                        break;
                    }
            }

            selectionUpdate(dt);
        } else if (accepted_) {
            acceptedTime_ += dt;

            if (acceptedTime_ > kAcceptedWait) {
                if (manager_) manager_->currentClear(kDigicodeApplication);

                sound(kSoundClosing);
            }
        }
    }

    elementsUpdate(dt);
}

}  // namespace Rabbids
