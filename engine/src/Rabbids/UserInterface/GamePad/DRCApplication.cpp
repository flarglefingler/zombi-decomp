#include "Rabbids/UserInterface/GamePad/DRCApplication.h"

#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Library/Library.h"

// DRCApplication (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   DRCApplication.cpp                (no class of its own)
//   DRCApplication.cpp          (no class of its own)

namespace Rabbids {

DRCApplication::DRCApplication(const reflx::View& values) {
    m_status = values.i32Field("m_status").value_or(0);
    m_nameID = values.i32Field("m_nameID").value_or(-1);
}

void DRCApplication::reset() {
    // 0x101CF890
    flags_ &= ~2u;
    player_ = nullptr;
    controller_ = nullptr;
}

void DRCApplication::update(f32 dt) {
    // 0x101CF6E0
    if (!(flags_ & 2)) flags_ = (flags_ & ~2u) | (ready() ? 2u : 0u);
    if (!(flags_ & 2) || !on_) return;
    if (flags_ & 8)
        openingPhase(dt);
    else if (flags_ & 0x10)
        shownPhase(dt);
    else if (flags_ & 0x20)
        closingPhase(dt);
    time_ += dt;
}

std::string DRCApplication::name() const {
    // 0x101CED20: m_nameID's entry in the players list's menu bank (+0x1000), file 7
    if (m_nameID == -1) return "Unamed Application";
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = 7;
    s.txdRank = m_nameID;
    s.subRank = 0;

    return s.text();
}

void DRCApplication::activeSet(bool on) {
    // 0x101CF350's mirrored part
    onTime_ = 0;
    if (type_ != 0xC) {
        if (!player_) {
            PlayerManager* pm = PlayerManager::instance();
            player_ = pm ? pm->slot(0) : nullptr;
            if (player_) controller_ = player_->controller;
        }

        on_ = on;
        if (!on) {
            m_status = 0;
            onTime_ = -1;
        } else {
            flags_ = (flags_ & ~0x31u) | 8;
            m_status = 1;
            time_ = 0;  // (+0xB4 0 too)
            openingStart(0);
        }
    }

    if (type_ == 0xB || type_ == 0x13 || type_ == 7 || type_ == 0x12) return;

    // The keyboard input's mouse hold flipped (DAT_1035C184: 0x10001BA0, 0x100044E0(!held)): set
    // by the manager's readiness, an application on lets the mouse go, off holds it again
    if (PlayerManager* pm = PlayerManager::instance()) pm->mouseHeldSet(!pm->mouseHeld());
    if (controller_) controller_->actionSetSet(on ? 3 : 0);
}

bool DRCApplication::ready() {
    // 0x101CF0B0
    PlayerManager* pm = PlayerManager::instance();
    player_ = pm ? pm->slot(0) : nullptr;
    if (!player_) return false;
    controller_ = player_->controller;
    if (!controller_) return false;
    if (ViewportManager* views = ViewportManager::instance()) {
        views->flags = (views->flags & ~4u) | 2;
        views->layout();
    }

    flags_ = (flags_ & ~0x30u) | 8;
    sounds_ = manager_ != nullptr;  // (+0x68 = the manager's +0x410)
    return true;
}

void DRCApplication::notice(i32 item) const {
    // 0x101CF150: the game player's camera (the actor's 0x100DF330(4)) and the item at its object
    if (!sounds_ || !manager_ || !player_) return;
    const CAM_PlayableActorCamera* cam = player_->camera();
    manager_->sounds().playItem(item, false, cam ? cam->object : nullptr, 0, false, i64(0xFFFFFFFFu));  // 0x1003A180
}

void DRCApplication::shownPhase(f32 dt) {
    // 0x101CE470 (the time counted here and again by the update)
    if (0.0f < duration_ && duration_ < time_) closingStart(dt);
    time_ += dt;
}

void DRCApplication::closingStart(f32 dt) {
    // 0x101CF070
    if (flags_ & 0x20) return;
    flags_ = (flags_ & ~0x18u) | 0x20;
    m_status = 2;
    closingPhase(dt);
}

void DRCApplication::managerUpdate(f32 dt) {
    // 0x101CF790
    if (const AIManager* m = AIManager::instance()) updates_ = m->updates();
    if (on_) onTime_ += dt;
    if (!on_) return;
    const bool groupOneOff = manager_ && manager_->groupOneOff();          // 0x102AFCB0
    const bool currentGroupOne = manager_ && manager_->currentGroupOne();  // 0x102ABD30
    const bool vip = false;  // (the VIP manager's vt+0x18(0): [I])

    if ((currentGroupOne && onTime_ < 1.0f && !groupOneOff) || type_ == 0xB || type_ == 0x13 || type_ == 7 ||
        type_ == 0x12 || vip) {
        if (player_) player_->drcDisplaySet(false);
    } else if (player_) {
        if (controller_) controller_->actionSetSet(1);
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
    switch (action) {
        case 1:
            return "4";
        case 2:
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
        case 5:
        case 0x10:
        case 0x1A:
            return "1";
        case 9:
        case 10:
            return "2";
        case 0xB:
            return "12";
        case 0xC:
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
        case 0x14:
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
    static constexpr i32 kEntries[30] = {0xDF,  0xE4,  0xE1, 0xE2, 0xE0, 0xE5,  0xE3,  0xE8,  0xE6,  0xE7,
                                         -1,    -1,    0xF0, 0xF1, 0xEB, 0xED,  0xF2,  0xF3,  0xEC,  0x112,
                                         0x111, 0x113, 0xEE, 0xEF, 0xEA, 0x10B, 0x10A, 0x129, 0x124, 0x110};

    if (action < 1 || action > 30 || kEntries[action - 1] == -1) return "";
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = 5;
    s.txdRank = kEntries[action - 1];
    s.subRank = 0;

    return s.text();
}

void DRCApplication::iconsClear() {
    // 0x101CE310
    for (i32& a : icons_) a = 0;
    icons_[4] = 1;
}

void DRCApplication::iconsShow(bool show) const {
    // 0x101CF510: the glyphs for the keyboard when the controller's platform (+0x2C5C) is 0
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    const bool keyboard = controller_ && controller_->platform() == 0;
    std::string texts[15];
    texts[0] = show ? "1" : "0";
    for (i32 i = 0; i < 7; i++) {
        texts[1 + 2 * i] = show ? iconGlyph(icons_[i], keyboard) : "10";
        texts[2 + 2 * i] = show ? iconLabel(icons_[i]) : "";
    }

    const char* argv[15];
    for (i32 i = 0; i < 15; i++) argv[i] = texts[i].c_str();
    fire->eventCall(2, "displayIconsEvent", 15, argv);  // vt+0xC
}

void DRCApplication::iconsUpdate() {
    // 0x101CF600
    if (!on_) return;
    const bool groupOne = manager_ && manager_->currentGroupOne();  // 0x102ABD30
    for (i32& a : icons_) a = 0;
    icons_[4] = 1;  // +0x80
    icons_[3] = 1;  // +0x7C
    if (groupOne) {
        icons_[5] = 0xB;  // +0x84
        icons_[6] = 0xC;  // +0x88
    }

    iconsShow(true);
}

}  // namespace Rabbids
