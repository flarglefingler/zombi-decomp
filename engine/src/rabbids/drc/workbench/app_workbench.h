#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "rabbids/drc/drc_application.h"
#include "rabbids/weapons/weapon_stats.h"
#include "rabbids/reflx/reflection.h"

// rabbids::APPWorkbench (hash 0x9C4969FC, size 0x320, registration 0x10222B70 over
// rabbids::DRCApplication, constructors 0x1021D930 / 0x1021DCA0, vtable 0x103411C0;
// DRC_AppWorkbench.obj in _kit_PC_weapons, the DRC manager's application 26, of group 0): the
// GamePad's "My Workbench", which a workbench's use opens (rabbids::GPE_Workbench, the manager's
// 0x102ACB50). Its screen is on FIRe's player 1 (HUD_DRC_APPLICATION's mc_workbench, the
// manager's dps_workbench): the weapons the survivor has seen or holds in a carousel
// (dps_carousel_weapon, CarouselSetIconEvent), the current one's statistics now and with each perk
// (setWeaponStatsEvent), the four perk kits held (setAvailablePerkInInventoryEvent), and a popup
// asking to confirm (dps_workbench_popup, yes / no). A kit fitted to a weapon that can have its
// perk and that the survivor holds sets the game player's bit, upgrades the weapon in hand and is
// taken from the quest items. docs/gameplay/workbench.md 4, 5.
namespace rabbids {

class APPQuestItems;
class AppInventory;
class zd_HudDrc;
class zd_HudElement;

class APPWorkbench final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPWorkbench";

    // 0x1021D930 with the reflected m_weaponObjectList (+0xD8)
    explicit APPWorkbench(const reflx::View& values);
    ~APPWorkbench() override;

    // vt+0x10 (0x10222A70): the base's reset (0x101CF890); the five buttons' zones none (+0x13C,
    // +0x148, +0x154, +0x160, +0x16C), the carousel's state (+0x2D0 −1, +0x2D4 −1, +0x2D8 0, +0x2DC
    // 1, +0x2DD.. 0, +0x2E8 0, +0x2F0 −1, +0x318 0), the perk selected 0 (+0x1F8, +0x1FC), the
    // popup's zone none (+0x19C) and choice 0 (+0x194, +0x198)
    void zd_Reset() override;

    // vt+0x1C (0x102225A0)
    void zd_Update(f32 dt) override;

    // vt+0x64 (0x10221740): while on, the icons cleared (0x101CE310); slot 0 action 6 (E, "Use")
    // when the selected kit (+0x1F8) has a count and is available, else none; slot 3 action 1 (Q,
    // "Close"); with two weapons or more slots 5 and 6 actions 0xB, 0xC (C and V); shown
    void iconsUpdate() override;

    // vt+0x68 (0x1021E6D0): L"My Workbench"
    std::string name() const override { return "My Workbench"; }

    // vt+0x70 (0x1021FA00)
    void activeSet(bool on) override;

    // vt+0x80 (0x1021EEE0)
    bool ready() override;

    // vt+0x8C (0x101E3410): the shown phase at once (vt+0x98); vt+0x90 (0x1022D370): the closing
    // phase at once (vt+0xA0); vt+0x94 (0x101D3300): done (+0xD0's 1)
    void openingPhase(f32 dt) override { shownStart(dt); }
    void shownPhase(f32 dt) override { closingStart(dt); }
    void closingPhase(f32) override { flags_ |= 1u; }

    // +0xE8: the quest items' application (the DRC manager's 0x102ACB50 sets it before the on)
    void questItemsSet(APPQuestItems* q) { questItems_ = q; }

    // +0x17A: the close asked (Q, Escape, the close button; the off; no weapon to show), which the
    // workbench's update turns into its exit (0x1017E8A0)
    bool closeAsked() const { return closeAsked_; }

    // Tools (ZOMBI --headless --workbench)
    struct zd_WeaponLine {
        i32 type = -1;
        std::array<i32, 4> states{};  // the fire power's, the firing speed's, the precision's, the capacity's
    };

    struct zd_KitLine {
        i32 index = 0, icon = 0, count = 0, type = 0;
        bool available = false;
    };

    std::vector<zd_WeaponLine> zd_Weapons() const;
    std::vector<zd_KitLine> zd_Kits() const;
    i32 zd_Current() const { return current_; }        // +0xF4
    i32 zd_KitSelected() const { return kitSelected_; }  // +0x1F8
    bool zd_PopupShown() const { return popup_; }        // +0x190
    i32 zd_PopupChoice() const { return popupChoice_; }  // +0x194
    i32 zd_CarouselIndex() const { return carousel_; }   // +0x318

private:
    // The listed weapons (+0x118: data +0x11C, count +0x120; 0x18 bytes): the type, the weapon (the
    // kit's instance, here its values: [I] T71 (3)), and the perks' states, 1 available, 2 the weapon
    // can't have it, 3 on, 4 being fitted, at +8 the fire power's, +0xC the firing speed's, +0x10
    // the precision's, +0x14 the capacity's
    struct Weapon {
        i32 type = -1;           // +0
        zd_WeaponStats weapon;   // +4: the WE* of m_weaponObjectList's object (0x100D9140)
        std::array<i32, 4> states{1, 1, 1, 1};  // +8, +0xC, +0x10, +0x14 (perks 0, 1, 3, 2)
    };

    // The kits (+0xFC: data, +0x100 count; 0x18 bytes, 0x1021F2F0)
    struct Kit {
        i32 index = 0;         // +0: 1..4
        i32 icon = 0;          // +4 (0x1021E840)
        i32 count = 0;         // +8: the quest items' count (0x10210B30)
        u32 zone = 0x80;       // +0xC (0x1021E5D0)
        i32 type = 0;          // +0x10: 0x1C3, 0x1C4, 0x1C8, 0x1C7
        bool available = false;  // +0x14
    };

    // A button (+0x138 + 0xC × i: +4 its zone, +8 its element)
    struct Button {
        u32 zone = 0x80;
        std::unique_ptr<zd_HudElement> element;
    };

    // The carousel's table (+0x200 + 0x10 × i, 13 of them, 0x1021E0D0): set (+0), the icon's text
    // (+2, "3", "2", "1", "7", "4", "5", "6", "13", "8", "9", "12", "10", "11"), the index (+8) and
    // its number (+0xC, the index + 1)
    struct Icon {
        bool set = false;
        std::string text;
        i32 index = 0, number = 0;
    };

    // --- app_workbench.cpp ---
    void buttonZone(Button& b, bool small);   // 0x1021ECA0
    void carouselIconSet(i32 i);              // 0x1021E0D0

    // The weapon in hand when it's of the current weapon's type (the game player's actor's vt+0x1D4),
    // null without
    class Weapon_Entity* weaponInHandOfCurrent() const;

    // The weapon of a state's perk (0x1021E6E0 on a kit's type: 0x1C3 0, 0x1C4 1, 0x1C5 4, 0x1C6 5,
    // 0x1C7 2, 0x1C8 3, else −1) and the weapon entry's state of a perk (0x102201B0's offsets)
    static i32 perkOfKit(i32 type);
    static i32* stateOf(Weapon& w, i32 perk);
    static i32 stateOf(const Weapon& w, i32 perk);

    // --- app_workbench_perks.cpp ---
    void kitsMake();                     // 0x1021F2F0
    void kitZonesRemove();               // 0x1021E270
    void kitSend(const Kit& k) const;    // 0x1021F7D0: setAvailablePerkInInventoryEvent
    void statsSend() const;              // 0x10220200: setWeaponStatsEvent
    void fittingRefresh();               // 0x10222420
    void fit();                          // 0x1021E310
    void popupYes();                     // 0x1021F2B0
    void popupNo();                      // 0x1021F250
    void kitsInput(f32 dt);              // 0x102217C0
    void popupInput();                   // 0x102217C0's popup part
    void kitPick(size_t i);              // 0x102217C0's pick of a kit (the touch's and E's)
    bool kitAvailable(const Kit& k) const;  // (0x1021F2F0 / 0x102217C0's +0x179 test)

    // --- app_workbench_carousel.cpp ---
    void weaponPrevious();               // 0x10220910
    void weaponNext();                   // 0x10220930
    i32 carouselRight(i32 steps);        // 0x1021F6F0
    void carouselLeft(i32 steps);        // 0x1021F760
    void carouselStart();                // 0x10220720
    void carouselIconsSend(const std::array<i32, 7>& weapons, const std::string& title) const;  // 0x1021F8B0
    std::string carouselTitle(i32 i) const;  // "%d - %ls" of the table's entry i (+0x20C, 0x1021E990(+0x208))
    void carouselUpdate();               // 0x10220960
    void carouselSwitch();               // 0x10220D50
    void carouselInput(f32 dt);          // 0x102212B0

    std::vector<u32> weaponObjects_;      // +0xD8 m_weaponObjectList (+0xDC data, +0xE0 count)
    APPQuestItems* questItems_ = nullptr; // +0xE8
    AppInventory* inventory_ = nullptr;   // +0xEC (0x102AABF0(0xC))
    zd_HudDrc* hudDrc_ = nullptr;         // +0xF0: the HUD's GamePad part (the HUD's +0xD8)
    i32 current_ = 0;                     // +0xF4: the current weapon (an index into weapons_)
    std::vector<Kit> kits_;               // +0xFC
    std::vector<Weapon> weapons_;         // +0x118: the weapons shown
    std::vector<Weapon> all_;             // +0x128: every listed weapon (0x1021E680's)
    std::array<Button, 5> buttons_;       // +0x138: dps_workbench_frame, dps_workbench_remove_button_1..4
    i32 field174_ = -1;                   // +0x174 (the on's −1; [I] no reader found)
    bool statsRefresh_ = false;           // +0x178
    bool kitsRefresh_ = false;            // +0x179
    bool closeAsked_ = false;             // +0x17A
    bool field17B_ = false;               // +0x17B (the on's 0; [I] no reader found)
    std::unique_ptr<zd_HudElement> popupEl_, popupContentEl_, textEl_, yesEl_, noEl_;  // +0x17C..+0x18C
    bool popup_ = false;                  // +0x190
    bool popupClosed_ = false;            // +0x191: the popup closed this update
    i32 popupChoice_ = 0;                 // +0x194: 0 yes, 1 no
    f32 popupStick_ = 0;                  // +0x198: the stick's wait (blended to 50 at 3 a second)
    u32 popupZone_ = 0x80;                // +0x19C: the whole screen
    i32 kitSelected_ = 0;                 // +0x1F8: the kit the keys and the stick select (0..3)
    f32 kitStick_ = 0;                    // +0x1FC
    std::array<Icon, 13> icons_;          // +0x200

    // The carousel (+0x2D0..+0x31D)
    i32 asked_ = -1;                      // +0x2D0
    u32 carouselZone_ = ~0u;              // +0x2D4: (0.3, 0.18)-(0.7, 0.27), −1 none
    f32 slide_ = 0;                       // +0x2D8
    bool iconsSend_ = true;               // +0x2DC
    bool slideDone_ = false;              // +0x2DD
    bool field2DE_ = false;               // +0x2DE
    bool switchSkip_ = false;             // +0x2E4
    bool sliding_ = false;                // +0x2E5
    i32 switching_ = 0;                   // +0x2E8: ±1, ±2
    bool titleNext_ = false;              // +0x2EC
    bool titleFar_ = false;               // +0x2ED
    i32 carouselFrame_ = -1;              // +0x2F0: the strip's frame to set, −1 none
    std::array<i32, 7> neighbours_{};     // +0x2F4..+0x30C
    i32 carouselEl_ = -1;                 // +0x310: dps_carousel_weapon (player 1)
    i32 fadeEl_ = -1;                     // +0x314: dps_fade_screen (player 1)
    i32 carousel_ = 0;                    // +0x318: the weapon the strip shows
    bool movedLeft_ = false;              // +0x31C
    bool movedRight_ = false;             // +0x31D
};

}  // namespace rabbids
