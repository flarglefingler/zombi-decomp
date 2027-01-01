#include "Rabbids/UserInterface/GamePad/DRCApplication.h"

#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Library/Library.h"

// DRCApplication (source): the code of rabbids::DRCApplication, the base class of every GamePad ("DRC") application
// (vtable 0x10339450, constructor 0x101CE120): its constructor and the slots of its vtable (reset, update, the name,
// on and off, ready, the phases of the screen, the notice's sound, the manager's per-frame update), and the key guide
// (the seven icons at the bottom of the GamePad's screen: their actions, glyph codes and labels, and their event).
// The applications that derive from it override what the DLL's overrides and call its bodies.
// Was: drc_application.cpp, drc_application_icons.cpp.
// Specified in docs/gameplay/inventory.md 9.2 and 9.4 (The key guide).

namespace Rabbids {

namespace {

// The FIRe player the GamePad's screen is drawn on (HUD_COMMANDER)
constexpr u32 kFirePlayer = 2;

// The menu bank's files (the players list's +0x1000) the base reads: the applications' names and the key guide's labels
constexpr i32 kMenuFileApplicationNames = 7;
constexpr i32 kMenuFileKeyLabels = 5;

// The controller's action sets (PlayerManager::actionSetSet, 0x10196A90): the gameplay's, the menus', and the GamePad
// applications' (which drops the touch's events during their first second)
constexpr i32 kActionSetGameplay = 0;
constexpr i32 kActionSetMenus = 1;
constexpr i32 kActionSetGamePadApplications = 3;

// [I] named by use: the application types looked through in the world (the minimap, the mounted weapon's, the sniper's
// pad and the scanner): they leave the mouse held (0x101CF350) and keep the GamePad's screen off (0x101CF790).
// The mounted weapon (DRC_AppMountedWeapon) is the manager's type 0x13
constexpr i32 kMountedWeaponType = 0x13;

// The first second of an application on, when the GamePad's screen of a group-1 application stays off (0x101CF790)
constexpr f32 kScreenOffSeconds = 1.0f;

// The sixth argument 0x1003A180 gets for the notice's sound: [I] the -1 the DLL passes, widened
constexpr u32 kSoundItemNoSlot = 0xFFFFFFFFu;

// The key guide: the controller's platform that makes the glyphs the keyboard's (the last input's platform, +0x2C5C),
// the menu bank's file 5 having 30 labels for actions 1..30 (iconLabel), and the event's strings (the shown flag,
// then a glyph code and a label for each of the seven icons)
constexpr i32 kPlatformKeyboard = 0;
constexpr i32 kKeyGuideActionCount = 30;
constexpr i32 kKeyGuideEventArguments = 1 + 2 * DRCApplication::kKeyGuideSlots;

// The slots of the key guide the base fills (+0x70 + 4 * slot): the close key twice (the last of them is the one the
// clear keeps) and the carousel's two keys
constexpr i32 kKeyGuideSlotClose = 3;
constexpr i32 kKeyGuideSlotCloseKept = 4;
constexpr i32 kKeyGuideSlotCarouselC = 5;
constexpr i32 kKeyGuideSlotCarouselV = 6;

// An application type the GamePad's screen is left off for, and the mouse is not flipped for
bool worldViewType(i32 type) {
    return type == DRCManager::kMiniMap || type == kMountedWeaponType || type == DRCManager::kSniper ||
           type == DRCManager::kAim;
}

}  // namespace

DRCApplication::DRCApplication(const reflx::View& values) {
    m_status = values.i32Field("m_status").value_or(0);
    m_nameID = values.i32Field("m_nameID").value_or(-1);
}

void DRCApplication::reset() {
    // 0x101CF890
    flags_ &= ~kScreenReady;
    player_ = nullptr;
    controller_ = nullptr;
}

void DRCApplication::update(f32 dt) {
    // 0x101CF6E0
    if (!(flags_ & kScreenReady)) flags_ = (flags_ & ~kScreenReady) | (ready() ? kScreenReady : 0u);
    if (!(flags_ & kScreenReady) || !on_) return;
    if (flags_ & kScreenOpening)
        openingPhase(dt);
    else if (flags_ & kScreenShown)
        shownPhase(dt);
    else if (flags_ & kScreenClosing)
        closingPhase(dt);
    time_ += dt;
}

std::string DRCApplication::name() const {
    // 0x101CED20: m_nameID's entry in the players list's menu bank (+0x1000), file 7
    if (m_nameID == -1) return "Unamed Application";
    const PlayerManager* playerManager = PlayerManager::instance();
    StringStruct text;
    text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    text.txtRank = kMenuFileApplicationNames;
    text.txdRank = m_nameID;
    text.subRank = 0;

    return text.text();
}

void DRCApplication::activeSet(bool on) {
    // 0x101CF350's mirrored part
    onTime_ = 0;
    if (type_ != DRCManager::kInventory) {  // the inventory keeps its own (0x101CF350)
        if (!player_) {
            PlayerManager* playerManager = PlayerManager::instance();
            player_ = playerManager ? playerManager->slot(0) : nullptr;
            if (player_) controller_ = player_->controller;
        }

        on_ = on;
        if (!on) {
            m_status = kStatusOff;
            onTime_ = -1;
        } else {
            flags_ = (flags_ & ~(kScreenDone | kScreenShown | kScreenClosing)) | kScreenOpening;
            m_status = kStatusOn;
            time_ = 0;  // (+0xB4 0 too)
            openingStart(0);
        }
    }

    if (worldViewType(type_)) return;

    // The keyboard input's mouse hold flipped (DAT_1035C184: 0x10001BA0, 0x100044E0(!held)): set
    // by the manager's readiness, an application on lets the mouse go, off holds it again
    if (PlayerManager* playerManager = PlayerManager::instance())
        playerManager->mouseHeldSet(!playerManager->mouseHeld());
    if (controller_) controller_->actionSetSet(on ? kActionSetGamePadApplications : kActionSetGameplay);
}

bool DRCApplication::ready() {
    // 0x101CF0B0
    PlayerManager* playerManager = PlayerManager::instance();
    player_ = playerManager ? playerManager->slot(0) : nullptr;
    if (!player_) return false;
    controller_ = player_->controller;
    if (!controller_) return false;
    if (ViewportManager* views = ViewportManager::instance()) {
        views->flags = (views->flags & ~ViewportManager::kFlagCleared) | ViewportManager::kFlagApplicationReady;
        views->layout();
    }

    flags_ = (flags_ & ~(kScreenShown | kScreenClosing)) | kScreenOpening;
    sounds_ = manager_ != nullptr;  // (+0x68 = the manager's +0x410)
    return true;
}

void DRCApplication::notice(i32 item) const {
    // 0x101CF150: the game player's camera (the actor's 0x100DF330(4)) and the item at its object
    if (!sounds_ || !manager_ || !player_) return;
    const CAM_PlayableActorCamera* camera = player_->camera();
    manager_->sounds().playItem(item, false, camera ? camera->object : nullptr, 0, false,
                                i64(kSoundItemNoSlot));  // 0x1003A180
}

void DRCApplication::shownPhase(f32 dt) {
    // 0x101CE470 (the time counted here and again by the update)
    if (0.0f < duration_ && duration_ < time_) closingStart(dt);
    time_ += dt;
}

void DRCApplication::closingStart(f32 dt) {
    // 0x101CF070
    if (flags_ & kScreenClosing) return;
    flags_ = (flags_ & ~(kScreenOpening | kScreenShown)) | kScreenClosing;
    m_status = kStatusClosing;
    closingPhase(dt);
}

void DRCApplication::managerUpdate(f32 dt) {
    // 0x101CF790
    if (const AIManager* aiManager = AIManager::instance()) updates_ = aiManager->updates();
    if (on_) onTime_ += dt;
    if (!on_) return;
    const bool groupOneOff = manager_ && manager_->groupOneOff();          // 0x102AFCB0
    const bool currentGroupOne = manager_ && manager_->currentGroupOne();  // 0x102ABD30
    const bool vip = false;  // (the VIP manager's vt+0x18(0): [I])

    f32 screenOff = kScreenOffSeconds;
#ifdef ZD_VR
    if (player_ && player_->actor && player_->actor->padInHand()) screenOff = 0;  // the kneel's, which there is not
#endif

    if ((currentGroupOne && onTime_ < screenOff && !groupOneOff) || worldViewType(type_) || vip) {
        if (player_) player_->drcDisplaySet(false);
    } else if (player_) {
        if (controller_) controller_->actionSetSet(kActionSetMenus);
        player_->drcDisplaySet(true);
    }
}

// rabbids::DRCApplication's key guide: the seven icons an application shows at the bottom of the
// GamePad's screen (HUD_COMMANDER's displayIconsEvent on FIRe's player 2): each an action whose
// glyph code the movie draws as the device's key or button and whose label is the menu bank's
// file 5 text. docs/gameplay/inventory.md 9.4, The key guide.
const char* DRCApplication::iconGlyph(i32 action, bool keyboard) {
    // 0x101CEB70: the glyph code by the action: setKeyMappingEvent's index (0x10001E90) whose key
    // the movie draws (1 R 0x101, 2 T 0x106, 4 Q 0x119, 5 E 0x103, 12 C 0x11B, 13 V 0x11C, …; "10"
    // none); four pick another for a pad
    //
    // The cases are the DLL's table: the key guide's action ids (the ones the applications know by name are
    // kKeyGuideActionClose, 1, and the carousel's kKeyGuideActionCarouselC and kKeyGuideActionCarouselV, 0xB and 0xC),
    // each group with its glyph code and the key it draws
    switch (action) {
        case kKeyGuideActionClose:  // Q, the close key
            return "4";
        case 2:  // E (equip and the like)
        case 3:
        case 6:
        case 7:
        case 8:
        case 0x17:
        case 0x18:
        case 0x19:
        case 0x1B:
            return "5";
        case 4:
            return "16";
        case 5:  // R (drop)
        case 0x10:
        case 0x1A:
            return "1";
        case 9:  // T
        case 10:
            return "2";
        case kKeyGuideActionCarouselC:  // C
            return "12";
        case kKeyGuideActionCarouselV:  // V
            return "13";
        case 0xD:
            return "29";
        case 0xE:
            return "30";
        case 0xF:
        case 0x1C:
            return "40";
        case 0x11:
            return "31";
        case 0x12:
            return "32";
        case 0x13:
        case 0x1D:
            return "41";
        case 0x14:  // the four that pick another glyph for a pad: the keyboard's, then the pad's
            return keyboard ? "31" : "37";
        case 0x15:
            return keyboard ? "32" : "38";
        case 0x16:
            return keyboard ? "43" : "42";
        case 0x1E:
            return keyboard ? "3" : "40";
        default:
            return "10";
    }
}

std::string DRCApplication::iconLabel(i32 action) {
    // 0x101CEDD0 (a jump table over action − 1, 0x101CEF5C) -> 0x101CECC0: the players list's menu
    // bank (+0x1000), file 5, the entry by the action; "" for 11, 12 and the others
    //
    // The table: the menu bank's file 5 entry of each action, for actions 1..30 in order (-1: no label)
    static constexpr i32 kLabelRanks[kKeyGuideActionCount] = {
        0xDF,  0xE4,  0xE1, 0xE2, 0xE0, 0xE5,  0xE3,  0xE8,  0xE6,  0xE7,   // actions 1..10
        -1,    -1,    0xF0, 0xF1, 0xEB, 0xED,  0xF2,  0xF3,  0xEC,  0x112,  // actions 11..20
        0x111, 0x113, 0xEE, 0xEF, 0xEA, 0x10B, 0x10A, 0x129, 0x124, 0x110  // actions 21..30
    };

    if (action < 1 || action > kKeyGuideActionCount || kLabelRanks[action - 1] == -1) return "";
    const PlayerManager* playerManager = PlayerManager::instance();
    StringStruct text;
    text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    text.txtRank = kMenuFileKeyLabels;
    text.txdRank = kLabelRanks[action - 1];
    text.subRank = 0;

    return text.text();
}

void DRCApplication::iconsClear() {
    // 0x101CE310
    for (i32& action : icons_) action = 0;
    icons_[kKeyGuideSlotCloseKept] = kKeyGuideActionClose;
}

void DRCApplication::iconsShow(bool show) const {
    // 0x101CF510: the glyphs for the keyboard when the controller's platform (+0x2C5C) is 0
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    const bool keyboard = controller_ && controller_->platform() == kPlatformKeyboard;
    std::string texts[kKeyGuideEventArguments];
    texts[0] = show ? "1" : "0";
    for (i32 i = 0; i < kKeyGuideSlots; i++) {
        texts[1 + 2 * i] = show ? iconGlyph(icons_[i], keyboard) : "10";
        texts[2 + 2 * i] = show ? iconLabel(icons_[i]) : "";
    }

    const char* argv[kKeyGuideEventArguments];
    for (i32 i = 0; i < kKeyGuideEventArguments; i++) argv[i] = texts[i].c_str();
    fire->eventCall(kFirePlayer, "displayIconsEvent", kKeyGuideEventArguments, argv);  // vt+0xC
}

void DRCApplication::iconsUpdate() {
    // 0x101CF600
    if (!on_) return;
    const bool groupOne = manager_ && manager_->currentGroupOne();  // 0x102ABD30
    for (i32& action : icons_) action = 0;
    icons_[kKeyGuideSlotCloseKept] = kKeyGuideActionClose;  // +0x80
    icons_[kKeyGuideSlotClose] = kKeyGuideActionClose;      // +0x7C
    if (groupOne) {
        icons_[kKeyGuideSlotCarouselC] = kKeyGuideActionCarouselC;  // +0x84
        icons_[kKeyGuideSlotCarouselV] = kKeyGuideActionCarouselV;  // +0x88
    }

    iconsShow(true);
}

}  // namespace Rabbids
