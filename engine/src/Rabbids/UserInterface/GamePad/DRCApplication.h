#pragma once

#include <string>

#include "Abi/AiModel.h"
#include "Gear/Types.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::DRCApplication (hash 0xFB2A1704, size 0xD8, registration 0x101CF8C0 over 0xE244E7DD,
// constructor 0x101CE120, vtable 0x10339450): the base of the GamePad's ("DRC") applications (the
// inventory, the quest items, the scanner, the sniper's pad, the maps, …), the objects the DRC
// manager lists (m_AvailableApplications) and drives: their objects aren't applied (control flags
// 0xC51), so the manager's switch runs their update (vt+0x1C) for the present ones every frame
// (0x102AD010) and turns them on and off (vt+0x70). docs/gameplay/inventory.md 9.2.
//
// Reflected: m_status (+0x60, 0 off, 1 on, 2 closing, 3 opening), m_nameID (+0x64). The vtable's
// own slots are mirrored below, each with its base body; the GamePad's touch zones, cursor and
// debug drawing aren't (each [I] where it would be). An application overrides what the DLL's
// overrides (rabbids::AppInventory's vtable 0x1033C6A8, rabbids::APPQuestItems' 0x1033E0A8).
//
// The base's screen runs in phases (+0xD0): 8 opening (vt+0x8C), 0x10 shown (vt+0x90), 0x20
// closing (vt+0x94), 1 done (set by the closing phase), 2 ready (vt+0x80 said so).
namespace Rabbids {

class DRCManager;
class PlayerManager;
struct Player;

class DRCApplication : public ai::Model {
public:
    // +0xD0's bits: the screen's phases (opening, shown, closing: one at a time, 0x8, 0x10, 0x20), done (1: set by
    // the closing phase) and ready (2: vt+0x80 said so)
    static constexpr u32 kScreenDone = 1;
    static constexpr u32 kScreenReady = 2;
    static constexpr u32 kScreenOpening = 8;
    static constexpr u32 kScreenShown = 0x10;
    static constexpr u32 kScreenClosing = 0x20;

    // m_status (+0x60): 0 off, 1 on, 2 closing, 3 opening
    static constexpr i32 kStatusOff = 0;
    static constexpr i32 kStatusOn = 1;
    static constexpr i32 kStatusClosing = 2;
    static constexpr i32 kStatusOpening = 3;

    // The key guide: seven icons (+0x70..+0x88) and the actions the applications share (the DLL's own numbers, the
    // glyph and label tables of iconGlyph / iconLabel are indexed by them): 1 the close key (Q), 0xB and 0xC the
    // carousel's two keys (C and V)
    static constexpr i32 kKeyGuideSlots = 7;
    static constexpr i32 kKeyGuideActionClose = 1;
    static constexpr i32 kKeyGuideActionCarouselC = 0xB;
    static constexpr i32 kKeyGuideActionCarouselV = 0xC;

    // The constructor's defaults: the type of an application the manager does not list (0x21, the table's size) and
    // the seconds the shown phase lasts (+0x90, 10)
    static constexpr i32 kUnlistedType = 0x21;
    static constexpr f32 kDefaultShownSeconds = 10;

    // 0x101CE120 with the reflected m_status and m_nameID
    explicit DRCApplication(const reflx::View& values);

    // vt+0x10 (0x101CF890): not ready, +0xC4 cleared, no game player or controller
    void reset() override;

    // vt+0x14 (0x101CF6D0): off
    void init() override { on_ = false; }

    // vt+0x1C (0x101CF6E0): ready once vt+0x80 says so (+0xD0's 2); while ready and on, the
    // phase's vt+0x8C, +0x90 or +0x94 (+0xD0's 8, 0x10, 0x20) and the time on (+0x8C) counted
    void update(f32 dt) override;

    // vt+0x64 (0x101CF600, DRCApplication.cpp), the key guide, from the applications'
    // updates that ask for it (the inventory's, the quest items', the mashing's; the macro map's,
    // 0x10217C30, isn't mirrored: T89):
    // while on, the icons (+0x70..+0x88) cleared and slots 3 and 4 action 1, with a current
    // application of group 1 (0x102ABD30) slots 5 and 6 actions 11 and 12 (the carousel's two
    // keys), then shown (0x101CF510)
    virtual void iconsUpdate();

    // 0x101CE310: the seven icons' actions 0, slot 4's 1
    void iconsClear();

    // 0x101CF4D0: icon `slot`'s action (+0x70 + 4 × slot)
    void iconSet(i32 slot, i32 action) { icons_[size_t(slot)] = action; }

    // 0x101CF510: displayIconsEvent on FIRe's player 2: "1" and each icon's glyph code
    // (0x101CEB70, by its action and whether the controller's buttons are the keyboard's, its
    // +0x2C5C 0) and label (0x101CEDD0: the menu bank's file 5), or "0" and seven empty pairs
    // ("10" and "")
    void iconsShow(bool show) const;

    // 0x101CEB70 / 0x101CEDD0: an action's glyph code and label (the CCTV's help icons, 0x10224480,
    // read them too)
    static const char* iconGlyph(i32 action, bool keyboard);
    static std::string iconLabel(i32 action);

    // vt+0x68 (0x101CED20): its name, m_nameID's entry of the players list's menu bank (file 7),
    // "Unamed Application" without one
    virtual std::string name() const;

    // vt+0x6C (0x1000E5E0): 1. The DRC manager never calls it (checked over the whole DLL, 2026-11-12)
    virtual bool vt6C() const { return true; }

    // vt+0x70 (0x101CF350): on or off. The base: rabbids::TrackingGlobalManager's time on of the
    // type's tracked slot (0x102E10C0(type) and 0x102E1280(0x24, …): the rendezvous tracking's, [I]
    // not mirrored); unless the inventory (type 12, which keeps its own):
    // the game player found (+0x98, +0xA0) when none, on (+0xA4); on: the opening phase (+0xD0 8),
    // m_status 1, +0xB4 0, the time 0, vt+0x9C(0); off: m_status 0, the time on (+0xA8) −1; then,
    // but for 11, 19, 7 and 18: the cursor's flag (0x1035C184's +0x428 toggled, 0x10001BA0 /
    // 0x100044E0: [I] not mirrored) and, with a controller, its action set (0x10196A90) 3 on, 0 off
    virtual void activeSet(bool on);

    // vt+0x74 (0x1000B910 in the base: false): asked by the manager's update before it closes the
    // current application ([I] taken as "busy")
    virtual bool busy() const { return false; }

    // vt+0x78 (0x10254C80 in the base: true): asked by the manager's update before it opens one
    // by the GamePad's touch ([I] taken as "may open")
    virtual bool mayOpen() const { return true; }

    // vt+0x7C (0x101CF330): +0xAC
    virtual void flagACSet(bool on) { flagAC_ = on; }

    // vt+0x80 (0x101CF0B0): the game player 0 (0x102DBCF0, the players list's +0x10C8) and its
    // controller (+0x34) found (+0x98, +0xA0): the views manager's +0x8C 2 (its 4 cleared) and its
    // layout (0x102DF440), the opening phase; false without them. The touch's set-up (+0x9C =
    // 0x1000E540(), the constant 2: the GamePad view's index, which the base's debug screens draw on)
    // isn't kept; +0x68 (the manager's +0x410) is the notice's sound helper
    virtual bool ready();

    // vt+0x84 (0x1000B910 in the base: false). The DRC manager never calls it either
    virtual bool vt84() const { return false; }

    // vt+0x88 (0x101CF4C0 in the base: the base's vt+0x70 body, 0x101CF350)
    virtual void activeSetBase(bool on) { DRCApplication::activeSet(on); }

    // vt+0x8C (0x101CE340): the opening phase. The base's debug screen ("PRESS BUTTON" / "START"
    // and a rectangle, STR_DisplayViewport_W, 0x101CE680: [I] not drawn); its touch zone pressed
    // (+0x6C, the controller's +0x2A1): vt+0x98
    virtual void openingPhase(f32 dt) { (void)dt; }

    // vt+0x90 (0x101CE470): the shown phase: past +0x90 seconds (when > 0), vt+0xA0; the time
    // (+0x8C) counted; with +0xAD, the debug rectangle ([I] not drawn)
    virtual void shownPhase(f32 dt);

    // vt+0x94 (0x101CE500): the closing phase. The base's debug screen ([I] not drawn); its touch
    // zone or the pad's button 0x200 just pressed: done (+0xD0's 1) ([I] the GamePad's: never)
    virtual void closingPhase(f32 dt) { (void)dt; }

    // vt+0x98 (0x101CF050): the shown phase (+0xD0: 0x10, 8 and 0x20 cleared)
    virtual void shownStart(f32 dt) {
        (void)dt;
        flags_ = (flags_ & ~(kScreenOpening | kScreenClosing)) | kScreenShown;
    }

    // vt+0x9C (0x101CF030): the opening phase (+0xD0: 8, 0x10 and 0x20 cleared), m_status 3
    virtual void openingStart(f32 dt) {
        (void)dt;
        flags_ = (flags_ & ~(kScreenShown | kScreenClosing)) | kScreenOpening;
        m_status = kStatusOpening;
    }

    // vt+0xA0 (0x101CF070): once, the closing phase (+0xD0: 0x20, 8 and 0x10 cleared), m_status 2,
    // vt+0x94
    virtual void closingStart(f32 dt);

    // vt+0xA4 (0x1000B910 in the base: false): asked by the manager's update on the current
    // application before its touch's own handling (0x102AEA00, its only caller; taken as "handles the touch itself")
    virtual bool vtA4() const { return false; }

    // vt+0xA8 (0x101CF500): +0xC0
    virtual void fieldC0Set(i32 value) { fieldC0_ = value; }

    // 0x101CF340 / 0x101CF320: where the application writes its result (+0xB8: a door lock's
    // succeeded, +0x3D5; the mashing's closing writes it) and a second flag (+0xBC: a lock's +0x3E0;
    // [I] what writes through it isn't traced)
    void resultPointerSet(bool* result) { resultPointer_ = result; }
    void closedPointerSet(bool* closed) { closedPointer_ = closed; }

    // +0xD0's 1 cleared (a door lock's use, before its application opens)
    void doneClear() { flags_ &= ~kScreenDone; }

    // 0x101CF150: the application's notice, its manager's sound helper's (+0x68, the manager's
    // +0x410, set by the readiness) item at the game player's camera
    void notice(i32 item) const;

    // 0x101CF790 (the manager's switch, before vt+0x1C): +0xCC the AI manager's +0x34; on, the
    // time on (+0xA8) counted, then the GamePad's screen: off (the game player's 0x1019A8E0(0))
    // during a group-1 application's first second (unless the manager's +0x6C0), for 11, 19, 7 and
    // 18, with the game flags' 0x200 ([I] 0) or the VIP manager's vt+0x18(0) ([I] false); else the
    // controller's action set 1 (the menus') and the screen on (0x1019A8E0(1))
    void managerUpdate(f32 dt);

    // 0x102AB360 / 0x102AA660: the manager that lists it (+0x94) and its type there (+0xC8)
    void managerSet(DRCManager* manager, i32 type) {
        manager_ = manager;
        type_ = type;
    }

    DRCManager* manager() const { return manager_; }             // +0x94
    i32 type() const { return type_; }                           // +0xC8
    bool on() const { return on_; }                              // +0xA4
    bool shown() const { return (flags_ & kScreenShown) != 0; }  // +0xD0's shown phase
    bool isReady() const { return (flags_ & kScreenReady) != 0; }
    bool done() const { return (flags_ & kScreenDone) != 0; }    // +0xD0's 1
    i32 status() const { return m_status; }                      // m_status (+0x60)
    Player* player() const { return player_; }                   // +0x98
    f32 onTime() const { return onTime_; }                       // +0xA8

protected:
    i32 m_status = kStatusOff;             // m_status (+0x60)
    i32 m_nameID = -1;                     // m_nameID (+0x64)
    f32 time_ = 0;                         // +0x8C: the time on (the phases')
    f32 duration_ = kDefaultShownSeconds;  // +0x90 (the constructor's 10)
    DRCManager* manager_ = nullptr;        // +0x94
    Player* player_ = nullptr;             // +0x98
    PlayerManager* controller_ = nullptr;  // +0xA0: the game player's controller (+0x34; [I] the
                                           // player manager stands in, T10)
    bool on_ = false;                      // +0xA4
    f32 onTime_ = -1;                      // +0xA8
    bool flagAC_ = false;                  // +0xAC
    bool flagAD_ = true;                   // +0xAD (the constructor's 1)
    i32 fieldC0_ = 0;                      // +0xC0
    i32 type_ = kUnlistedType;             // +0xC8 (the constructor's 0x21)
    u32 updates_ = 0;                      // +0xCC
    u32 flags_ = 0;                        // +0xD0
    bool sounds_ = false;                  // +0x68: the manager's sound helper, set by the readiness
    bool* resultPointer_ = nullptr;        // +0xB8
    bool* closedPointer_ = nullptr;        // +0xBC
    i32 icons_[kKeyGuideSlots] = {};       // +0x70..+0x88: the key guide's actions (iconSet)
};

}  // namespace Rabbids
