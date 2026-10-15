#pragma once

#include <array>
#include <vector>

#include "abi/ai_model.h"
#include "rabbids/behaviours/behaviour_manager.h"
#include "rabbids/sound/sound_kit_player.h"
#include "reflx/reflection.h"

// rabbids::DRCManager (hash 0x0931241A, size 0x6E8, registration 0x102AFF70, vtable 0x1034A858;
// Mng_DRC.obj in the kit world _kit_interne, the AIManager's +0x5C): the GamePad's ("DRC")
// applications' manager. Here (docs/gameplay/inventory.md 2.3, 9): the applications it lists
// (m_AvailableApplications) and its table of them by type (+0x54, filled by its init from the AI
// manager), its readiness, whether the player has a backpack (+0x6D9) and the Prepper pad (+0x6DA),
// the requests to open and close (+0x62B, +0x62A: Tab, the close keys), the switch that turns the
// current application on and the others off, starts the player's behaviour 0x43 for a group-1
// application and runs the present applications' updates every frame, and the inventory's enter
// and exit events (+0x6E0). The GamePad's touch, its carousel and its call buttons, the jamming and
// the FIRe elements aren't mirrored.
namespace rabbids {

class AI_InteractiveObjectCallback;
class CAM_BaseCamera;
class APPQuestItems;
class AppInventory;
class DRCApplication;
class PlayerManager;
struct zd_Player;

class DRCManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::DRCManager";

    // The types of m_AvailableApplications' entries the inventory reaches
    enum Application : i32 {
        kSniper = 7,
        kMiniMap = 11,
        kInventory = 12,
        kAim = 18,
        kQuestItems = 20,
        kMacroMap = 24,
        kMashingApplication = 30
    };
    static constexpr i32 kTypes = 0x21;
    // +0x6E0's events: set by an application during the frame, seen the next one (the update's end
    // moves 0x800 to 0x200 and 0x1000 to 0x400, clearing the old)
    static constexpr u32 kInventoryEntering = 0x800, kInventoryExiting = 0x1000;
    static constexpr u32 kInventoryEntered = 0x200, kInventoryExited = 0x400;

    explicit DRCManager(const reflx::View& values);
    ~DRCManager() override;

    // vt+0x10 (0x102AFD30): its sound helper (+0x410) on its object, not ready, no backpack or
    // Prepper pad, the table emptied, no current application, no request. [I] Its other fields (the
    // touch zones +0x5C8..+0x5D8, +0x610, the carousel, the jamming) aren't mirrored
    void zd_Reset() override;
    // vt+0x0C (0x102AFD00): the attach, the AIManager's +0x5C. [I] As the other managers', the
    // instance's init does it here (docs/deviations.md T24).
    void zd_Init() override;

    // DAT_1038D7B4 +0x5C, null without either
    // m_DRCTouch_ClickMaxDistance (+0x50, 0x1019A060): how far a press may move and still be a tap
    f32 clickMaxDistance() const { return clickMaxDistance_; }
    // 0x102ABE70: the current application (+0x658) is the sniper's (7) or 0x13 (the table entry's
    // type): the controller's pointer isn't drawn
    bool zd_PointerHidden() const { return current_ == 7 || current_ == 0x13; }
    static DRCManager* instance();
    // 0x102AFF70's methods (vt+0x28; rabbids/managers/drc_manager_methods.cpp):
    // Exec_DisplayDRCTutorial (0x102A9E50 -> 0x102AA9C0), Exec_DisplayInteractMessageWithDRC
    // (0x102A9E80 -> 0x102AAA30)
    static void methodsRegister();
    // 0x102AA9C0's: the GamePad tutorial `slot`'s state (+0x6C4 + slot × 4) 2 (shown) or 5 (hidden)
    void tutorialSet(i32 slot, bool visible) { tutorials_[size_t(slot)] = visible ? 2 : 5; }

    // vt+0x48 (0x102AB360), from the AI manager's init (0x10284DB0): every listed application's
    // manager (+0x94, 0x102A9DB0), then the table's entries (0x102AA660) for the types in its order
    // (the campaign's 11, 17, 16, 21, 22, 31, 26, 28, 29, 30, 10, 24, 25, 27, 19, 32, then 12, 7,
    // 18, 20, 23): the first listed object of the type, its m_Group and type, its AI instance (its
    // +0xC8 the type). [I] An application whose instance isn't a mirrored DRC application (the
    // minimap's, the scanner's, …) or whose object the world doesn't have keeps its entry with no
    // instance: the switch keeps its on state (zd_on) where the DLL asks the instance; the entries'
    // names (+0x60, 0x102FDC20), the minimap's sounds (0x10039B30, 0x10039B10) and the FIRe elements
    // (dps_application_*) aren't mirrored
    void appsInit();
    // vt+0x4C (0x102ACE00), from the AI manager's update: in the campaign, once ready (0x102AB000):
    // the backpack (0x102AE950), the Prepper pad (0x102AE9B0), the requests (0x102AEA00), the switch
    // (0x102AD010), the close by the keys (0x102AD320), the tutorials' states (0x102AE110), Tab
    // (0x102AE1D0); then +0x6E0's events moved on. [I] The call buttons (0x102AE350) and the jamming
    // (0x102AE7A0) aren't mirrored
    void update(f32 dt);

    // 0x102AAB80: the AI instance of the listed object of that type (m_AvailableApplications'
    // m_Object, the first entry whose m_Type it is); null without one. [I] The object is the one the
    // world runs (ai::EngineInterface::zd_KitObjectGet)
    ai::Model* application(i32 type) const;
    // 0x102AABF0: the table's application of that type, null when absent
    DRCApplication* applicationAt(i32 type) const;
    // 0x102AAF70: the quest items' (+0x284, the table's 20)
    APPQuestItems* questItems() const;
    // +0x1A4: the inventory's (the table's 12)
    AppInventory* inventory() const;
    // +0x6D9 (0x102AE950): the quest items' application holds a backpack (532, 533 or 534);
    // 0x102AC010 reads it (or the game flags' bit 6, [I] 0)
    bool hasBackpack() const { return hasBackpack_; }
    // 0x102AE950
    void backpackUpdate();
    // +0x6DA (0x102AE9B0): the quest items' application holds the Prepper pad (0x208 or 0x209)
    bool hasPrepperPad() const { return hasPrepperPad_; }
    // +0x658: the current application (−1 none), +0x650 the one asked (12)
    i32 current() const { return current_; }
    // 0x102AC480 / 0x102ACBB0: the aim behaviour's held sniper Pad application.
    void sniperOpen();
    // 0x102AC5F0: application 10's, when listed (+0x170; none in the PC data): current when its group
    // isn't 0, nothing is current or the current one's group is 0, and its vt+0x70(1)
    void tenOpen();
    void sniperClose();
    // 0x102AC4B0(type, 1): the type's application current when its group isn't 0, nothing is
    // current or the current one's group isn't 0
    void applicationOpen(i32 type);
    // 0x102ACA00 (a door lock's use: a barricade's mode 4, a bar's 5): with the mashing application
    // listed (entry 30's +4), its set-up (0x102304C0: the mode, 8 presses, the target) and current
    // (30) when its group isn't 0, nothing is current or the current one's group isn't 0
    void mashingOpen(i32 mode, zd_OBJ* target);
    // 0x102ACD50 (the mashing's closing): with it listed, none current when it's current
    void mashingClose();
    // --- The scanner (rabbids/managers/drc_manager_scanner.cpp; docs/gameplay/scanner.md 3) ---
    // 0x102ACAF0 (behaviour 0x47's raise, 0x10102830): unless it's current or the pad is jammed
    // (+0x660): current (+0x658 18) when its group isn't 0, nothing is current or the current one's
    // group isn't 0; turned on (vt+0x70(1)) and the scanner's enter (+0x6E0's 0x20, seen as 0x80 the
    // next frame: Test_EnterScanner)
    void scannerOpen();
    // 0x102ACDC0 (behaviour 0x47's exit, 0x100F9FB0): when current, none current (−1) and the
    // scanner's exit (0x40, seen as 0x100: Test_ExitScanner)
    void scannerClose();
    // +0x660: the pad jammed by a jammer (the jamming 0x102AE7A0). [I] Not mirrored: never
    bool jammed() const { return false; }
    // +0x69C: dps_application_scanner on FIRe's player 4, which the scanner shows while it runs
    i32 scannerElement() const { return elements_[kScanner]; }
    static constexpr u32 kScannerEntering = 0x20, kScannerExiting = 0x40;
    static constexpr u32 kScannerEntered = 0x80, kScannerExited = 0x100;
    bool ready() const { return ready_; }  // +0x5B8
    // +0x6C0 (0x102AFCB0): the application the switch last turned off was of group 1
    bool groupOneOff() const { return groupOneOff_; }
    // 0x102ABD30: the current application is of group 1
    bool currentGroupOne() const;
    // 0x102ABEA0 (rabbids/managers/drc_manager_touch.cpp): the current application of group `group`
    // and the touch released this frame (+0x33A8's 0x20) on a button's zone, released there and
    // pressed there (0x101D3560, 0x10196CC0): `which` 1 the zone +0x5D4, 2 +0x5D8, else the close
    // button's +0x5D0 (the mashing's give-up, 0x1022F950, asks 0, 0)
    bool buttonReleased(i32 group, i32 which) const;
    // 0x102ABDD0: the inventory shown: the current application the inventory, not looting (+0x9C4);
    // or a request to open or close (+0x62B, +0x62A) with the asked one the inventory; or the current
    // one of group 1; or a request with the asked one of group 1
    bool inventoryShown() const;
    // 0x102AA5F0: the close asked (+0x62A); the inventory's looting ended (0x101FA320(0)); the
    // macro map's (0x102ACCF0: [I] not mirrored); the GamePad's screen off (the game player's
    // 0x1019A8E0(0))
    void close(i32 type);
    // 0x102AF880: the applications' FIRe elements hidden, then the shown application's shown
    // (the inventory's dps_application_backpack and dps_application_backpack_all_items on player 2,
    // the quest items' dps_quest_items, …)
    void elementsShow(const DRCApplication* app);
    // The minimap's on or off (its entry's vt+0x70; rabbids/managers/drc_manager_minimap.cpp). [I]
    // rabbids::MiniMap isn't mirrored: of its vt+0x70 (0x101EBEF0) only its shown flag (+0xC4) and,
    // turned on while not shown, the elements laid out for it (0x102AF880 with it: all hidden, then
    // player 2's +0x674 and player 7's dps_application_minimap shown), so an application's elements
    // (the scanner's, …) go when the minimap comes back
    void minimapActiveSet(bool on);
    // The minimap's manager part: the base's 0x101CF790, which the switch runs on every present
    // application's instance, for its type 0xB: while on, its game player's (+0x98, the base's on
    // takes the game player 0) GamePad screen off (0x1019A8E0(0)). So an application that showed it
    // (the mashing's, …) leaves it on only until the minimap is back
    void minimapManagerUpdate();
    // The manager's FIRe elements (0x102AB360's end, vt+0x58 on their players)
    i32 backpackElement() const { return elements_[kBackpack]; }      // +0x698: dps_application_backpack
    i32 allItemsElement() const { return elements_[kAllItems]; }      // +0x674
    // +0x410: the sound helper the applications' notices play through (0x101CF150)
    zd_SoundKitPlayer& sounds() { return sounds_; }
    // 0x102ABF60: a request to open or close (+0x62B, +0x62A) with the asked application (+0x650)
    // of that type
    bool askedIs(i32 type) const { return (open_ || close_) && asked_ == type; }
    // 0x102ACC00: the close asked (+0x62A)
    void closeAsk() { close_ = true; }
    // 0x102AC8C0 (a container's open, docs/gameplay/loot.md 4): with the inventory present (+0x1A8),
    // dps_application_backpack and dps_application_backpack_all_items shown on player 2 (FIRe
    // vt+0x74), the inventory looting it (0x101FA320), the inventory asked (+0x650, +0x654 12) and
    // the open asked (+0x62B)
    void lootOpen(AI_InteractiveObjectCallback* container);
    // 0x102ACC70: the close asked (+0x62A); unless from the exit callback's use, the container
    // closed by the game player (+0x5BC, 0x10177710)
    void lootClose(AI_InteractiveObjectCallback* container, bool fromExit);
    // 0x102ACBE0(app, 1): no current application when the current one is `app`
    void currentClear(i32 app) {
        if (current_ == app) current_ = -1;
    }
    // 0x102AAB50: no current application when the current one is of group 1 (and its entry's type
    // is its own)
    void groupOneCurrentClear() {
        if (currentGroupOne() && entries_[size_t(current_)].type == current_) current_ = -1;
    }
    // +0x6E0
    u32 events() const { return events_; }
    void eventSet(u32 bits) { events_ |= bits; }
    // A bit of +0x6E0 set or cleared (the scanner's 0x1000000 as its look's flag, 0x101DBA40)
    void zd_EventBitSet(u32 bit, bool on) { events_ = on ? events_ | bit : events_ & ~bit; }
    // +0x66C: the player's behaviour 0x43 (the switch's, 0x102AC4F0)
    const zd_BehaviourHandle& backpackBehaviour() const { return backpack_; }

private:
    struct zd_Entry {
        DRCApplication* app = nullptr;  // +0x00: null for an application not mirrored (appsInit)
        bool present = false;           // +0x04
        i32 group = 0;                  // +0x08: m_Group (1: the backpack's group)
        i32 type = -1;                  // +0x14: m_Type
        i32 groupIndex = 0;             // +0x18: a group-1 application's index (12 → 1, 20 → 2, …)
        bool zd_on = false;             // [I] the on state of an application not mirrored
        bool on() const;
        void activeSet(bool on);
    };

    // 0x102AA660: the table's entry of a type from the first listed object of it
    void entryFill(i32 type);
    // 0x102AB000: ready (+0x5B8) once player 0 (the players list holding one) has its actor with an
    // inventory, the HUD its GamePad part and the player its controller: its six touch zones made
    // once (0x10196AF0, each while −1: zones_), the current application none, the asked one 12, the
    // cursor (0x100044E0(1)). [I] FIRe's dps_call elements and the tutorials' states (+0x6C4..+0x6D4)
    // aren't mirrored
    bool readyTest();
    // 0x102AE9B0
    void prepperPadUpdate();
    // 0x102AA510: the applications may open: the game player's Prepper pad level not 0
    // (0x1019A070), the crouched behaviour 0x46 not running, the puppet (+0xBC's vt+0x94(0)) not in
    // water deeper than 1 (0x10273F90), the game manager's 0x10288D60 ([I] true)
    bool appsUsable() const;
    // 0x102AA490: a group-1 application current, or the applications usable, behaviour 0x43 may
    // start (CanDo(0x43, 0)) and the inventory not naked (with its entry present)
    bool groupOneMayOpen() const;
    // 0x102AEA00: the requests (paused: nothing). Neither shown (the current one of group 1, or the
    // inventory looting) nor allowed (groupOneMayOpen): the close asked. An open (+0x62B): the
    // current one the asked one (+0x650). A close (+0x62A): the current one the minimap when one of
    // group 1 was shown; the requests cleared; the screen's elements (0x102AF880: [I]). [I] The
    // GamePad's carousel (+0x62C, +0x62D, +0x5C4), its touch zones' requests (+0x628, +0x629) and the
    // tutorials' state (+0x6C4) aren't mirrored
    void requests();
    // 0x102AD010: with no current application, the minimap on and current; the present
    // applications other than the current one switched off (vt+0x70(0); +0x6C0 whether that one was
    // of group 1), the current one on (vt+0x70(1); of group 1 and +0x6C0 clear: groupOneStart); every
    // present one's manager part (0x101CF790) and update (vt+0x1C); last the close button
    // (closeButtonInput). [I] The switch to the macro map (+0x6C1) isn't mirrored
    void switchUpdate(f32 dt);
    // 0x102AD010's end (rabbids/managers/drc_manager_touch.cpp): a group-1 application current, the
    // touch released this frame (+0x33A8's 0x20) on the close button's zone (+0x5D0: released there,
    // 0x101D3560, and pressed there, 0x10196CC0), the inputs not locked: the close asked (+0x62A),
    // the inventory's looting ended (0x101FA320(0)), the game player's GamePad screen off
    // (0x1019A8E0(0)). (The macro map's own close, 0x10214850 / 0x10217C20 and +0x8B4: [I] T89)
    void closeButtonInput();
    // 0x102AC4F0: the sound 9 of its kit (+0x410) at the game player's camera (0x100DF330(4)'s
    // object); unless the macro map with +0x6C1, the player's behaviour 0x43: when it runs and its
    // handle (+0x66C) holds it, its vt+0x20 and 0x10105E30 ([I] not mirrored); else, when it may
    // start (CanDo(0x43, 1)), made (0x102A9C40: the table's has no factory, so its class) and
    // started directly (0x10253F60) into +0x66C
    void groupOneStart(i32 type);
    // 0x102AD320's close: a group-1 application current (not the macro map with +0x8B5 / +0x8B6)
    // and the game player with a controller: the keys 0x119 (Q) or 0x11A (Tab) just pressed in the
    // menus' set (0x10007220), Escape just pressed (IO_KeyboardKeyJustPressed(0x1B)) or the actor
    // falling (its fall reference 5 cm or more above its object): close (0x102AA5F0). [I] Its
    // GamePad parts (the touch's +0x5E8, the screen fade +0x5E0, the carousel) aren't mirrored
    void closeInput();
    // 0x102AE110 (rabbids/managers/drc_manager_methods.cpp): the five GamePad tutorials' states
    // (+0x6C4..+0x6D4): 2 → 3 unless the current application is the aim (18), 3 → 2 when it is, 4 → 1,
    // 5: the TV's tutorial of the slot (0x102AAF90: tutorials 10 to 14) shown by the tutorial manager
    // (0x102F1410(1, id, −1)), then 6
    void tutorialsUpdate();
    // 0x102AE1D0: with a backpack, player 0's actor on the ground (vt+0xCC: its puppet's vt+0x164),
    // the game player's controller with a pad, the game manager's 0x10288D60 ([I] true): unless the
    // scope (action 5) is held, Tab (action 25) held and changed asks to open (+0x62B)
    void tabInput();

    // The readiness's touch zones (0x102AB000; window-normalised rectangles, −1 until made: the
    // reset's): +0x5C8 the top's pull (0.4, 0, 0.6, 0.2), +0x5CC the carousel's strip (0.3, 0.18, 0.7,
    // 0.27), +0x610 the bottom's call (0.4, 0.85, 0.6, 1), +0x5D0 the close button, the X (0.738,
    // 0.217, 0.765, 0.261), +0x5D4 (0.635, 0.307, 0.661, 0.351) and +0x5D8 (0.769, 0.239, 0.795,
    // 0.285), the applications' two other buttons (buttonReleased 1 and 2)
    enum zd_Zone : u32 { kZoneTop, kZoneStrip, kZoneBottom, kZoneClose, kZoneButton1, kZoneButton2, kZoneCount };
    std::array<u32, kZoneCount> zones_{~0u, ~0u, ~0u, ~0u, ~0u, ~0u};

    // 0x102AB360's FIRe elements, in the order of their offsets' fields
    enum zd_Element : u32 {
        kAllItems,         // +0x674, player 2: dps_application_backpack_all_items
        kHack,             // +0x678, 4: dps_application_hack
        kMinimap,          // +0x67C, 7: dps_application_minimap
        kCctv,             // +0x680, 1: dps_cctv
        kWorkbench,        // +0x684, 1: dps_workbench
        kBackWorkbench,    // +0x688, 1: dps_back_workbench
        kTags,             // +0x68C, 1: dps_tags_application
        kDigicode,         // +0x690, 1: dps_digicode
        kMashing,          // +0x694, 1: dps_mashing_application
        kBackpack,         // +0x698, 2: dps_application_backpack
        kScanner,          // +0x69C, 4: dps_application_scanner
        kWeaponLevel,      // +0x6A0, 2: dps_application_weapon_level
        kElQuestItems,     // +0x6A4, 2: dps_quest_items
        kElMacroMap,       // +0x6A8, 2: dps_macro_map
        kMacroMapContent,  // +0x6AC, 2: dps_macro_map_content
        kNotebookApp,      // +0x6B0, 1: dps_notebook_application
        kMcNotebook,       // +0x6B4, 2: dps_mc_notebook
        kCharacterId,      // +0x6B8, 2: dps_character_id
        kTimeSurvived,     // +0x6BC, 2: dps_time_survived
        kJam,              // +0x65C, 2: dps_jam
        kElements
    };
    std::array<i32, kElements> elements_{};
    struct zd_Application {
        u32 object = 0;  // m_Object (+0)
        i32 type = -1;   // m_Type (+8)
        i32 group = 0;   // m_Group (+0xC)
    };
    std::vector<zd_Application> applications_;  // m_AvailableApplications (+0x40: +0x44 / +0x48)
    std::array<zd_Entry, kTypes> entries_{};    // +0x54: the table by type, 0x1C each
    zd_SoundKitPlayer sounds_;                  // +0x410: its object's sound kits
    bool ready_ = false;                        // +0x5B8
    zd_Player* player_ = nullptr;               // +0x5BC: the game player 0
    std::array<i32, 5> tutorials_{};            // +0x6C4: the GamePad tutorials' states (0 at the reset)
    PlayerManager* controller_ = nullptr;       // +0x620: its controller (+0x34; [I] the player manager)
    bool close_ = false;                        // +0x62A
    bool open_ = false;                         // +0x62B
    i32 asked_ = 12;                            // +0x650
    i32 current_ = -1;                          // +0x658
    zd_BehaviourHandle backpack_;               // +0x66C
    bool groupOneOff_ = false;                  // +0x6C0
    f32 clickMaxDistance_ = 0;                  // m_DRCTouch_ClickMaxDistance (+0x50)
    bool minimapShown_ = false;                 // the minimap's +0xC4 (minimapActiveSet)
    // The minimap's +0x1E0: the game player's camera slot 1 its on took over (a reference to that
    // camera's object, 0x1000B810), given back at its off; none when the slot was empty
    CAM_BaseCamera* minimapSaved_ = nullptr;
    // The minimap's own camera (its object's CAM_BaseCamera, DRC_AppMiniMap_0.reflx: m_DisplayTarget
    // 1, m_cameraContext 2), which its on puts in the game player's slot 1 (0x1001AE70, 0x1019A7C0)
    CAM_BaseCamera* minimapCamera() const;
    bool hasBackpack_ = false;                  // +0x6D9
    bool hasPrepperPad_ = false;                // +0x6DA
    void* hudDrc_ = nullptr;                    // +0x6DC: the HUD's GamePad part
    u32 events_ = 0;                            // +0x6E0
};

}  // namespace rabbids
