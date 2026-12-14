#include "Rabbids/UserInterface/GamePad/APPMashing.h"

#include <cstdio>
#include <string>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Flow/Loading/LoadingKinds.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::APPMashing, the GamePad's mashing (DRC manager application 30): E (or a touch in its area) pressed again
// and again fills a gauge to 50 against its fall, then a short wait and the result, for a barricade or a bar
// (modes 4 and 5), the doctor's eye or a dose (modes 2 and 3) and a shortcut's manhole (mode 1). rabbids::AppSlider
// (DRC manager application 16) follows: only its reflected fields are read, its slides are not mirrored.
// Was: app_mashing.cpp (APPMashing), app_slider.cpp (AppSlider); the headers were app_mashing.h and app_slider.h.
// Specified in docs/gpe/doors.md 11.1 and docs/gameplay/flow/macro_map.md 5.

namespace Rabbids {

namespace {

constexpr u32 kPlayer = 1;  // FIRe's player 1

// The touch zones: 0x80 is "no zone" (PlayerManager::kZones)
constexpr u32 kNoZone = 0x80;

// The modes the DRC manager opens the application with (setup): what the mashing opens
constexpr i32 kModeManhole = 1;    // a shortcut's manhole (rabbids::ShortcutLoading)
constexpr i32 kModeEye = 2;        // the doctor's eye
constexpr i32 kModeDose = 3;       // the doctor's dose
constexpr i32 kModeBarricade = 4;  // a door's barricade
constexpr i32 kModeBar = 5;        // a door's bar

// The results (+0xE8)
constexpr i32 kResultSucceeded = 1;
constexpr i32 kResultGivenUp = 2;

// The presses the gauge's 50 takes, as the DRC manager gives them (setup) or as the application starts (3)
constexpr i32 kDefaultPresses = 3;

// The gauge: it holds 1 (its floor) to 50 (the top), and without a rise it falls by a third of 50 a second
constexpr f32 kGaugeFloor = 1.0f;
constexpr f32 kGaugeTop = 50.0f;
constexpr f32 kGaugeFallPerSecond = 50.0f;  // times 1/3 below (0x1022FB10)
constexpr f32 kOneThird = 0.33333334f;

// The wait after the top (timer_: -1 while none): past this many seconds the result is a success
constexpr f32 kNoWait = -1.0f;
constexpr f32 kWaitAfterTop = 0.7f;

// The frames of the mashing's elements: the area plays kAreaFrameRising on a rise and kAreaFrameFull at the top
constexpr i32 kBarFrameFirst = 1;
constexpr i32 kMessageFrameFirst = 1;
constexpr i32 kAreaFrameRising = 2;
constexpr i32 kAreaFrameFull = 0xD;

// The element flags the frame helper sets (HudElement): the frame plays, and the frame is to be sent
constexpr u32 kFlagFramePlays = HudElement::kFlagFramePlays;
constexpr u32 kFlagFrameToSend = HudElement::kFlagFrameToSend;

// The area's touch zone (0x10196AF0): its rectangle as ratios of the window, for the modes 1..5
constexpr f32 kAreaZoneLeft = 0.29099998f;
constexpr f32 kAreaZoneTop = 0.36099997f;
constexpr f32 kAreaZoneRight = 0.73799998f;
constexpr f32 kAreaZoneBottom = 0.60299999f;

// The DRC manager's sound of reaching the top in the manhole mode (0x102ABF90)
constexpr i32 kManagerSoundTop = 0x28;

// The sound kit's class (OBJ_MDFGet) of the application's object (DRC_AppMashing.skm)
constexpr i64 kSoundKitClass = 0x16;

// The items the doctor's modes add through the inventory (0x101F3720): the eye (mode 2) and a dose (mode 3)
constexpr i32 kItemEye = 0x217;
constexpr i32 kItemDose = 0x1FB;

// The generic actions a shortcut's manhole is told at the close (0x10212C40's vt+0xF8): succeeded, else failed
constexpr i32 kManholeSucceeded = 0x100002A;
constexpr i32 kManholeFailed = 0x100002B;

// The menus' action ids of the controller (menuPressed, the key and pad parts) and the Escape key's code
constexpr u32 kMenuActionPress = 0x103;  // E, and the pad's A
constexpr u32 kMenuActionCancel = 0x119;  // Q
constexpr i64 kKeyEscape = 0x1B;

// The touch flag of a press (PlayerManager::touchFlags, +0x33A8)
constexpr u32 kTouchPressed = 8;

// The DRC manager's close button (buttonReleased group, which)
constexpr i32 kCloseButtonGroup = 0;
constexpr i32 kCloseButtonWhich = 0;

// The text rank of the mashing's help label in file 5 of the menu bank (displayMashEvent)
constexpr i32 kTextFile = 5;
constexpr i32 kHelpTextRank = 0xDF;

// The element's frame, played or not (0x10096440, the DLL's inline form)
void frameSet(HudElement& element, i32 frame, bool play) {
    if (element.frame() != frame || (element.flags() & kFlagFramePlays) != (play ? kFlagFramePlays : 0u)) {
        element.frameSet(frame);
        element.flagsSet((element.flags() & ~kFlagFramePlays) | (play ? kFlagFramePlays : 0u) | kFlagFrameToSend);
    }
}

}  // namespace

APPMashing::APPMashing(const reflx::View& values) : DRCApplication(values) {
    // 0x1022F1D0: the bar's and the message's elements on FIRe's player 1 (0x101252B0)
    bar_ = std::make_unique<HudElement>("dps_mashing_bar", kPlayer);
    message_ = std::make_unique<HudElement>("dps_mashing_message", kPlayer);
}

APPMashing::~APPMashing() = default;

void APPMashing::setup(i32 mode, i32 presses, OBJ* target) {
    // 0x102304C0 retains an OBJ reference, not the object pointer.
    mode_ = mode;
    presses_ = presses;
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target) : nullptr;
}

bool APPMashing::ready() {
    // 0x1022F4E0
    if (!DRCApplication::ready()) return false;  // 0x101CF0B0

    const PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor || !actor->inventory()) return false;  // (vt+0x12C's +0xDB0)

    Hud* hud = gameHud();                      // 0x100241F0 (the game manager's HUD, +0x508)
    hudDrc_ = hud ? hud->drcPart() : nullptr;  // (its +0xD8)
    if (!hudDrc_) return false;

    bar_->elementCreate();  // vt+0x14
    message_->elementCreate();
    presses_ = kDefaultPresses;
    timer_ = kNoWait;
    kit_ = object ? g_AIFunctionTable->OBJ_MDFGet(object, kSoundKitClass, 0) : nullptr;

    return true;
}

void APPMashing::displayMashEvent(bool on) {
    // displayMashEvent(on ? "1" : "0", the mode (L"%d"), "5", "4", the menu bank's file 5 entry 0xDF
    // (0x101CEDD0(1) -> 0x101CECC0(0xDF): its text, L"" without))
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;

    const PlayerManager* playerManager = PlayerManager::instance();
    StringStruct text;
    text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    text.txtRank = kTextFile;
    text.txdRank = kHelpTextRank;
    text.subRank = 0;

    const std::string mode = std::to_string(mode_);
    const std::string icon = text.text();
    const char* argv[5] = {on ? "1" : "0", mode.c_str(), "5", "4", icon.c_str()};

    fire->eventCall(kPlayer, "displayMashEvent", 5, argv);  // vt+0xC
}

void APPMashing::activeSet(bool on) {
    // 0x1022F5B0
    DRCApplication::activeSet(on);  // 0x101CF350
    PlayerManager* controller = controller_;

    if (!on) {
        if (area_) area_->visibleSet(false);

        bar_->visibleSet(false);
        message_->visibleSet(false);
        displayMashEvent(false);
        area_.reset();  // (its vt+0: deleted)

        if (zone_ != kNoZone) {
            if (controller) controller->zoneRemove(zone_);  // 0x10196BE0

            zone_ = kNoZone;
        }

        mode_ = 0;
        presses_ = kDefaultPresses;

        return;
    }

    if (manager_) manager_->elementsShow(this);  // 0x102AF880

    started_ = false;
    timer_ = kNoWait;
    result_ = 0;
    displayMashEvent(true);
    area_ = std::make_unique<HudElement>("dps_mashing_area", kPlayer);
    area_->elementCreate();  // vt+0x14
    area_->placeRead();      // 0x101258C0: its size and place read (FIRe vt+0x94, vt+0x9C)

    // 0x10196AF0
    if (kModeManhole <= mode_ && mode_ <= kModeBar && controller)
        zone_ = controller->zoneAdd(kAreaZoneLeft, kAreaZoneTop, kAreaZoneRight, kAreaZoneBottom);

    area_->visibleSet(true);
    frameSet(*bar_, kBarFrameFirst, false);
    bar_->visibleSet(true);

    // The message at frame 1, played (flags 4 and 8 set)
    if (message_->frame() != kMessageFrameFirst || !(message_->flags() & kFlagFramePlays)) {
        message_->flagsSet(message_->flags() | kFlagFramePlays | kFlagFrameToSend);
        message_->frameSet(kMessageFrameFirst);
    }

    message_->visibleSet(true);
    gauge_ = keyLast_ = touchLast_ = padLast_ = 1.0f;
}

void APPMashing::iconsUpdate() {
    // 0x1022F930
    if (on_) iconsShow(false);
}

void APPMashing::update(f32 dt) {
    // 0x1022FB10
    DRCApplication::update(dt);  // 0x101CF6E0
    iconsUpdate();               // vt+0x64

    if (!on_) {
        if (wasOn_) wasOn_ = false;  // (0x101FFEF0: nothing)

        return;
    }

    if (!wasOn_) wasOn_ = true;

    PlayerManager* controller = controller_;
    const bool asked = manager_ && manager_->askedIs(type_);  // 0x102ABF60

    if (!asked) {
        if (timer_ != kNoWait) {
            // The wait after the top: past 0.7 s, succeeded and closed (vt+0xA0); mode 1: its target's
            // manhole (0x1001E210 -> 0x10212C40) unlocked (0x101B3AB0).
            // Modes 2/3 add the eye or a dose through the inventory (0x101F3720).
            timer_ = timer_ + dt;

            if (kWaitAfterTop < timer_) {
                result_ = kResultSucceeded;
                closingStart(dt);  // vt+0xA0
                timer_ = kNoWait;

                if (mode_ == kModeManhole) {
                    OBJ* target = target_ ? g_AIFunctionTable->SCR_ObjRefResolve(target_) : nullptr;

                    if (ShortcutLoading* shortcut = target ? instanceOf<ShortcutLoading>(target) : nullptr) {
                        shortcut->unlock();
                        CoopLink::manholeOpened(*shortcut);  // ours (co-op, coop.md 12.67): every player's copy
                    }
                } else if (mode_ == kModeEye || mode_ == kModeDose) {
                    if (AppInventory* inventory = manager_ ? manager_->inventory() : nullptr)
                        inventory->add(mode_ == kModeEye ? kItemEye : kItemDose, Gear::Mat4::identity(), 1, 1);
                }
            }
        } else {
            const f32 before = gauge_;
            const f32 step = kGaugeTop / f32(f64(presses_));

            // Action 0x103's binding in the menus' set (the controller's +0xBC, with the pad's slot,
            // the sequence check 0x10288D60 and the set's mask), a key and pad button binding
            // (vtable 0x103194D0, made by 0x10005210): its keyboard source, the key held (vt+0x8,
            // 0x100051B0's key part of 0x10001A80) and changed (vt+0x10, 0x10005AD0: just pressed or
            // released), E; its pad source, the button held (vt+0x4, 0x10005160) and changed (vt+0xC,
            // 0x10005A60), A
            if (controller && controller->menuKeyPressed(kMenuActionPress)) {
                if (keyLast_ == gauge_) gauge_ = step + gauge_;

                keyLast_ = gauge_;
            }

            if (controller && controller->menuPadPressed(kMenuActionPress)) {
                if (padLast_ == gauge_) gauge_ = step + gauge_;

                padLast_ = gauge_;
            }

            // The touch's: pressed (+0x33A8's 8) in the area's zone (0x101CEFE0)
            if (controller && (controller->touchFlags() & kTouchPressed) && zone_ < kNoZone &&
                controller->zonePressed(zone_)) {
                if (touchLast_ == gauge_) gauge_ = step + gauge_;

                touchLast_ = gauge_;
            }

            if (gauge_ <= before) {
                // No rise: down by 50 / 3 a second, at least 1; the sources' last gauges with it
                gauge_ = gauge_ - dt * kGaugeFallPerSecond * kOneThird;

                if (gauge_ < kGaugeFloor) gauge_ = kGaugeFloor;

                if (gauge_ < keyLast_) keyLast_ = gauge_;

                if (gauge_ < padLast_) padLast_ = gauge_;

                if (gauge_ < touchLast_) touchLast_ = gauge_;
            } else {
                if (gauge_ < kGaugeTop) {
                    if (area_) frameSet(*area_, kAreaFrameRising, true);
                } else {
                    // The top: the icons hidden, the gauge 50, the area at frame 0xD, the message at
                    // frame 1 and hidden, the wait started (mode 1: the manager's sound 0x28, 0x102ABF90)
                    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
                        fire->eventCall(kPlayer, "hideMashIconsEvent", 0, nullptr);

                    gauge_ = kGaugeTop;

                    if (area_) frameSet(*area_, kAreaFrameFull, true);

                    frameSet(*message_, kMessageFrameFirst, false);
                    message_->visibleSet(false);
                    timer_ = 0.0f;

                    if (mode_ == kModeManhole && manager_) manager_->soundPlay(kManagerSoundTop);
                }

                // Each rise: its kit's item by the mode at the game player's actor (SND_Play)
                if (player_) {
                    // The kit's item by the mode: none for 0, then the manhole, the eye, the dose, the barricade
                    // and the bar
                    static const i32 kItems[6] = {-1, 1, 4, 5, 3, 2};
                    const i32 item = kModeManhole <= mode_ && mode_ <= kModeBar ? kItems[mode_] : -1;

                    if (kit_ && item != -1 && player_->actor) {
                        g_AIFunctionTable->SND_Play(kit_, item, player_->actor->object, 0);
                        // Door button taps are local feedback. Share the animation sounds instead.
                        if (mode_ != kModeBarricade && mode_ != kModeBar)
                            CoopLink::bodyEventSend(u8(PlayableActor::RemoteBodyEvent::Mash), 0, item);
                    }
                }
            }

            // The bar's frame: the gauge rounded (away from 0)
            const f32 roundedGauge = gauge_ <= 0.0f ? gauge_ - 0.5f : gauge_ + 0.5f;
            frameSet(*bar_, i32(roundedGauge), false);
        }
    }

    // (LAB_1023026B) The elements' updates, then the give-up
    if (area_) area_->update(dt);

    bar_->update(dt);
    message_->update(dt);
    giveUpInput(dt);
}

void APPMashing::giveUpInput(f32 dt) {
    // 0x1022F950
    PlayerManager* controller = controller_;
    const bool quit = controller && controller->menuPressed(kMenuActionCancel);
    const bool escape = g_AIFunctionTable->IO_KeyboardKeyJustPressed(kKeyEscape) != 0;

    if (quit || escape) {
        result_ = kResultGivenUp;
        closingStart(dt);  // vt+0xA0
    }

    // The close button (the manager's 0x102ABEA0(0, 0): the X, zone +0x5D0, released on it)
    if (manager_ && manager_->buttonReleased(kCloseButtonGroup, kCloseButtonWhich)) {
        result_ = kResultGivenUp;
        closingStart(dt);  // vt+0xA0
    }
}

void APPMashing::closingPhase(f32 dt) {
    // 0x1022F3A0
    (void)dt;
    flags_ &= ~kScreenDone;

    if (manager_) manager_->mashingClose();  // 0x102ACD50

    if (mode_ == kModeManhole) {
        // The target's manhole (0x10212C40) told its generic action: 0x100002A succeeded, else 0x100002B
        OBJ* target = target_ ? g_AIFunctionTable->SCR_ObjRefResolve(target_) : nullptr;

        if (ShortcutLoading* shortcut = target ? instanceOf<ShortcutLoading>(target) : nullptr)
            shortcut->animToPlaySet(result_ == kResultSucceeded ? kManholeSucceeded : kManholeFailed);  // (vt+0xF8)

        return;
    }

    if (mode_ == kModeEye || mode_ == kModeDose) {
        OBJ* target = target_ ? g_AIFunctionTable->SCR_ObjRefResolve(target_) : nullptr;

        if (BunnyActor* zombie = target ? instanceOf<BunnyActor>(target) : nullptr)
            zombie->virucideExtractionResult(result_ == kResultSucceeded);  // 0x10096050 / 0x10096090

        return;
    }

    if (mode_ == kModeBarricade || mode_ == kModeBar) {
        if (resultPointer_) *resultPointer_ = result_ == kResultSucceeded;

        flags_ |= kScreenDone;
    }
}

AppSlider::AppSlider(const reflx::View& values) : DRCApplication(values) {
    // 0x10206190 with the reflected fields (0x10206200). ([I] m_templates isn't read: the slides
    // aren't mirrored)
    Tuning tuning(values, kClassName);
    m_ZombieMode = tuning.readBool("m_ZombieMode");
    m_TimeToDisplayZombie = tuning.readFloat("m_TimeToDisplayZombie");
    m_TimeToWaitDisplayingZombie = tuning.readFloat("m_TimeToWaitDisplayingZombie");
}

}  // namespace Rabbids
