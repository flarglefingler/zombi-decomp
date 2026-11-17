#pragma once

#include <memory>

#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Reflection/Reflection.h"

// APPMashing (header): APPMashing, AppSlider.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   APPMashing.h                      APPMashing
//   APPMashing.h                       AppSlider

namespace Rabbids {

class HudElement;

// rabbids::APPMashing (hash 0xE490B307, size 0x128, registration 0x102303B0, constructor 0x1022F1D0,
// vtable 0x10342598, base rabbids::DRCApplication; DRC_AppMashing.obj, the DRC manager's application
// 30): the GamePad's mashing: E pressed again and again (or the screen touched in its area: on PC the
// mouse clicked there) fills a gauge to 50 against its fall, then a short wait and the result; Q or
// Escape gives up. The DRC
// manager opens it for a door's barricade (mode 4) or bar (mode 5) with the lock's result flag, and
// for the doctor's eye (modes 2, 3) and a shortcut's manhole (mode 1, rabbids::ShortcutLoading: its unlock,
// docs/gameplay/flow/macro_map.md 5). docs/gpe/doors.md 11.1. Its screen is on
// FIRe's player 1: dps_mashing_bar (the gauge's frame), dps_mashing_message, dps_mashing_area and
// displayMashEvent / hideMashIconsEvent.
class APPMashing final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPMashing";

    explicit APPMashing(const reflx::View& values);
    ~APPMashing() override;

    // vt+0x80 (0x1022F4E0): the base's (0x101CF0B0), then the game player's actor with an inventory
    // and the HUD's GamePad part (+0xDC, the game manager's HUD +0xD8): the bar's and the message's
    // elements made (vt+0x14), 3 presses (+0xF4), no wait (+0xF8 −1), its object's sound kit (+0x124,
    // OBJ_MDFGet class 0x16)
    bool ready() override;

    // vt+0x70 (0x1022F5B0): the base's (0x101CF350); on: the manager's elements (0x102AF880), not
    // done (+0xF0), no wait, no result (+0xE8), displayMashEvent("1", the mode, "5", "4", the menu
    // bank's file 5 entry 0xDF), the area's element made (dps_mashing_area, its place and size read,
    // 0x101258C0) and shown, its touch zone (modes 1..5: 0.291..0.737 × 0.361..0.603), the bar at
    // frame 1 and the message at frame 1 shown, the sources' last gauges 1 (+0xFC..+0x108); off: the
    // three hidden, displayMashEvent("0", …), the area's element deleted, its zone freed, no mode
    // (+0xE4), 3 presses
    void activeSet(bool on) override;

    // vt+0x64 (0x1022F930): while on, the key guide hidden (0x101CF510(0): displayIconsEvent "0"
    // and seven empty pairs; the mash's own icons are displayMashEvent's)
    void iconsUpdate() override;

    // vt+0x1C (0x1022FB10): the base's (0x101CF6E0) and its key guide (vt+0x64); off, nothing.
    // Unless asked (0x102ABF60): during the wait (+0xF8), past 0.7 s the result 1 (success) and the
    // close (vt+0xA0), the mode 1's object's 0x101B3AB0, mode 2 / 3 an item added (0x217 / 0x1FB);
    // else each source's press (E, action 0x103, in the menus' set; the area's zone pressed) that
    // follows the gauge's last rise adds 50 / the presses (+0xF4) to the gauge (+0xFC), which falls
    // by 50 / 3 a second down to 1 without; a rise below 50 plays the area's frame 2, reaching it
    // hides the icons (hideMashIconsEvent), the area at frame 0xD, the message at frame 1 hidden, the
    // wait started (and mode 1's manager 0x102ABF90(0x28)); each rise plays its kit's item by the
    // mode (1: 1, 2: 4, 3: 5, 4: 3, 5: 2) at the game player's actor; the bar's frame the gauge
    // rounded; the elements' updates; the give-up's input (0x1022F950)
    void update(f32 dt) override;

    // vt+0x94 (0x1022F3A0), each update of the closing phase: not done, the manager's current
    // application none if it's this (0x102ACD50); a barricade or bar (4, 5): its result flag (+0xB8)
    // the success, done (+0xD0's 1). Modes 1–3 give the result to the target's generic action
    // (0x10212C40's vt+0xF8 for the manhole, 0x10096050 / 0x10096090 for extraction).
    void closingPhase(f32 dt) override;

    // 0x102304C0 (the manager's 0x102ACA00): the mode (+0xE4), the presses (+0xF4) and the target
    // object (+0xEC)
    void setup(i32 mode, i32 presses, OBJ* target);
    f32 gauge() const { return gauge_; }   // +0xFC (tools)
    i32 result() const { return result_; } // +0xE8: 1 succeeded, 2 given up (tools)

private:
    // 0x1022F950: Q (action 0x119 in the menus' set, held and changed) or Escape
    // (IO_KeyboardKeyJustPressed(0x1B)), then the close button (the manager's 0x102ABEA0(0, 0): the
    // X released on): each given up (+0xE8 2) and the close (vt+0xA0)
    void giveUpInput(f32 dt);

    // displayMashEvent on FIRe's player 1 with "1" (on) or "0" (off)
    void displayMashEvent(bool on);

    void* hudDrc_ = nullptr;      // +0xDC: the HUD's GamePad part (the game manager's HUD +0xD8)
    i32 mode_ = 0;                // +0xE4
    i32 result_ = 0;              // +0xE8
    OBJRef* target_ = nullptr;    // +0xEC (0x1000B810)
    bool started_ = false;        // +0xF0
    i32 presses_ = 0;             // +0xF4
    f32 timer_ = -1.0f;           // +0xF8: the wait after the gauge's top, −1 none
    f32 gauge_ = 0;               // +0xFC
    f32 keyLast_ = 0;             // +0x100: the keyboard's press source's last gauge
    f32 touchLast_ = 0;           // +0x104: the touch's
    f32 padLast_ = 0;             // +0x108: the pad's
    u32 zone_ = 0x80;             // +0x110: the area's touch zone
    std::unique_ptr<HudElement> area_;     // +0x114: dps_mashing_area (on)
    std::unique_ptr<HudElement> bar_;      // +0x118: dps_mashing_bar
    std::unique_ptr<HudElement> message_;  // +0x11C: dps_mashing_message
    bool wasOn_ = false;          // +0x120
    MDF* kit_ = nullptr;       // +0x124: DRC_AppMashing.skm
};

// rabbids::AppSlider (hash 0xB03866A2, size 0x178, registration 0x10206200, factory 0x10206190, base
// rabbids::DRCApplication; DRC_AppSlider.obj in _kit_interne, the DRC manager's application 16): the
// GamePad's slides (its m_templates: sequences of points to slide through). What's mirrored is its
// presence in the DRC manager's table: a key-card lock's update switches the lock at the use's end
// only with the GamePad application of its type there (0x1016C0C0: 0xE, DRC_AppDoorInteraction,
// which the table's init never fills, else 0x10, this one; docs/gpe/doors.md 11.1). Reflected:
// m_templates (+0xD8), m_ZombieMode (+0xE8), m_TimeToDisplayZombie (+0xEC),
// m_TimeToWaitDisplayingZombie (+0xF0). [I] Its own slots (the slides on the GamePad's touch screen,
// never on PC) aren't mirrored: it keeps the base's.
class AppSlider final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::AppSlider";

    explicit AppSlider(const reflx::View& values);

private:
    bool m_ZombieMode = false;          // +0xE8 m_ZombieMode
    f32 m_TimeToDisplayZombie = 0;      // +0xEC m_TimeToDisplayZombie
    f32 m_TimeToWaitDisplayingZombie = 0;     // +0xF0 m_TimeToWaitDisplayingZombie
};

}  // namespace Rabbids
