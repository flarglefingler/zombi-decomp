#pragma once

#include <array>
#include <string>
#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Behaviours/BehaviourManager.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::DRCManager (hash 0x0931241A, size 0x6E8, registration 0x102AFF70, vtable 0x1034A858;
// Mng_DRC.obj in the kit world _kit_interne, the AIManager's +0x5C): the GamePad's ("DRC")
// applications' manager. Here (docs/gameplay/inventory.md 2.3, 9): the applications it lists
// (m_AvailableApplications) and its table of them by type (+0x54, filled by its init from the AI
// manager), its readiness, whether the player has a backpack (+0x6D9) and the Prepper pad (+0x6DA),
// the requests to open and close (+0x62B, +0x62A: Tab, the close keys), the switch that turns the
// current application on and the others off, starts the player's behaviour 0x43 for a group-1
// application and runs the present applications' updates every frame, and the inventory's enter
// and exit events (+0x6E0), the jamming (DrcManagerApps.cpp). The GamePad's touch, its carousel
// and its call buttons and the FIRe elements are mirrored (DrcManagerCarousel.cpp); the touch's pulls and swipes aren't.
namespace Rabbids {

class AI_InteractiveObjectCallback;
class HudDrc;
class CAM_BaseCamera;
class APPMacroMap;
class APPQuestItems;
class AppInventory;
class DRCApplication;
class PlayerManager;
struct Player;

class DRCManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::DRCManager";

    // The types of m_AvailableApplications' entries the inventory reaches
    enum Application : i32 {
        kSniper = 7,
        kMiniMap = 11,
        kInventory = 12,
        kAim = 18,
        kMountedWeaponApplication = 19,  // 0x13: the mounted weapon's pad (AppMountedWeapon)
        kQuestItems = 20,
        kMacroMap = 24,
        kWorkbenchApplication = 26,
        kCctvApplication = 27,
        kMashingApplication = 30
    };

    static constexpr i32 kTypes = 0x21;

    // The GamePad tutorials: five slots (+0x6C4 + slot × 4, tutorials_) and their states (0x102AE110 moves them; the
    // names are by what the update does with each, [I] where the DLL doesn't say)
    static constexpr i32 kTutorialSlots = 5;
    static constexpr size_t kSonarTutorialSlot = 2;  // the minimap's sonar (+0x6CC, sonarTutorialUsed)
    static constexpr i32 kTutorialIdle = 0;        // reset; the update leaves it
    static constexpr i32 kTutorialRaised = 1;      // [I] where 4 goes on the next update

    // shown on the pad (the aim application current); 0x102AA9C0's visible
    static constexpr i32 kTutorialPadShown = 2;
    static constexpr i32 kTutorialPadParked = 3;   // shown, the aim application not current
    static constexpr i32 kTutorialLowered = 4;     // [I] the update turns it into 1
    static constexpr i32 kTutorialToTv = 5;        // hidden from the pad: the update shows it on the TV (0x102AAF90)
    static constexpr i32 kTutorialDone = 6;        // shown on the TV, or not to be triggered again

    // +0x6E0's events: set by an application during the frame, seen the next one (the update's end
    // moves 0x800 to 0x200 and 0x1000 to 0x400, clearing the old)
    static constexpr u32 kInventoryEntering = 0x800;
    static constexpr u32 kInventoryExiting = 0x1000;
    static constexpr u32 kInventoryEntered = 0x200;
    static constexpr u32 kInventoryExited = 0x400;

    // The lockpick application's pair (AppDoorPicking::activeSet, 0x10207C80): 0x20000 / 0x40000 set on the
    // frame it turns on / off, seen as 0x80000 / 0x100000 the next (Test_EnterDoorPicking, 0x10030A00)
    static constexpr u32 kDoorPickingEntering = 0x20000;
    static constexpr u32 kDoorPickingExiting = 0x40000;
    static constexpr u32 kDoorPickingEntered = 0x80000;
    static constexpr u32 kDoorPickingExited = 0x100000;

    explicit DRCManager(const reflx::View& values);
    ~DRCManager() override;

    // vt+0x10 (0x102AFD30): its sound helper (+0x410) on its object, not ready, no backpack or
    // Prepper pad, the table emptied, no current application, no request. [I] Its other fields (the
    // touch zones +0x5C8..+0x5D8, +0x610, the carousel, the jamming's but its mask +0x670) aren't
    // mirrored
    void reset() override;

    // vt+0x0C (0x102AFD00): the attach, the AIManager's +0x5C. [I] As the other managers', the
    // instance's init does it here (docs/deviations.md T24).
    void init() override;

    // DAT_1038D7B4 +0x5C, null without either
    // m_DRCTouch_ClickMaxDistance (+0x50, 0x1019A060): how far a press may move and still be a tap
    f32 clickMaxDistance() const { return m_DRCTouch_ClickMaxDistance; }

    // 0x102ABE70: the current application (+0x658) is the sniper's (7) or 0x13 (the table entry's
    // type): the controller's pointer isn't drawn
    bool pointerHidden() const { return current_ == kSniper || current_ == kMountedWeaponApplication; }
    static DRCManager* instance();

    // 0x102AFF70's methods (vt+0x28; Rabbids/UserInterface/GamePad/DrcManager/DRCManager.cpp):
    // Exec_DisplayDRCTutorial (0x102A9E50 -> 0x102AA9C0), Exec_DisplayInteractMessageWithDRC
    // (0x102A9E80 -> 0x102AAA30)
    static void methodsRegister();

    // 0x102AA9C0's: the GamePad tutorial `slot`'s state (+0x6C4 + slot × 4) 2 (shown) or 5 (hidden)
    void tutorialSet(i32 slot, bool visible) { tutorials_[size_t(slot)] = visible ? kTutorialPadShown : kTutorialToTv; }

    // vt+0x48 (0x102AB360), from the AI manager's init (0x10284DB0): every listed application's
    // manager (+0x94, 0x102A9DB0), then the table's entries (0x102AA660) for the types in its order
    // (the campaign's 11, 17, 16, 21, 22, 31, 26, 28, 29, 30, 10, 24, 25, 27, 19, 32, then 12, 7,
    // 18, 20, 23): the first listed object of the type, its m_Group and type, its AI instance (its
    // +0xC8 the type). [I] An application whose instance isn't a mirrored DRC application (the
    // sniper's, 10's, …) or whose object the world doesn't have keeps its entry with no
    // instance: the switch keeps its on state (onState) where the DLL asks the instance; the entries'
    // names (+0x60, 0x102FDC20), the minimap's sounds (0x10039B30, 0x10039B10) and the FIRe elements
    // (dps_application_*) aren't mirrored
    void appsInit();

    // vt+0x4C (0x102ACE00), from the AI manager's update: in the campaign, once ready (0x102AB000):
    // the backpack (0x102AE950), the Prepper pad (0x102AE9B0), the requests (0x102AEA00), the call
    // buttons (0x102AE350), the switch (0x102AD010), the carousel and the close by the keys (0x102AD320),
    // the jamming (0x102AE7A0), the tutorials' states (0x102AE110), Tab (0x102AE1D0); then +0x6E0's
    // events moved on
    void managerUpdate(f32 dt);

    // 0x102AAB80: the AI instance of the listed object of that type (m_AvailableApplications'
    // m_Object, the first entry whose m_Type it is); null without one. [I] The object is the one the
    // world runs (ai::EngineInterface::kitObjectGet)
    ai::Model* application(i32 type) const;

    // 0x102AABF0: the table's application of that type, null when absent
    DRCApplication* applicationAt(i32 type) const;

    // 0x102AAF70: the quest items' (+0x284, the table's 20)
    APPQuestItems* questItems() const;

    // +0x1A4: the inventory's (the table's 12)
    AppInventory* inventory() const;

    // --- The macro map (Rabbids/UserInterface/GamePad/DrcManager/DrcManagerApps.cpp; docs/gameplay/flow/macro_map.md 5) ---
    // 0x102AAE70: the table's 24 (+0x2F4), rabbids::APPMacroMap
    APPMacroMap* macroMap() const;

    // +0x6A8 / +0x6AC: dps_macro_map and dps_macro_map_content on player 2
    i32 macroMapElement() const { return elements_[kElMacroMap]; }
    i32 macroMapContentElement() const { return elements_[kMacroMapContent]; }

    // 0x102AC9A0 (a manhole's use, rabbids::ShortcutLoading 0x101B37D0): the travel asked (+0x6C1); the
    // macro map current when its entry has a group, none is current or the current one's has one; the
    // macro map travelling from the manhole (+0x8B4, +0x8C4)
    void macroMapTravelOpen(OBJ* manhole);

    // 0x102AC930 (the CCTV application's, 0x10228FE0): the quick view asked (+0x6C2); the CCTV application
    // (27) current: none; the macro map current as above, in its quick view of the level (0x102159B0)
    void macroMapQuickView(i32 level);

    // 0x102ACCF0 (the macro map's back button and travel, a manhole's end 0x101B3840, the close
    // 0x102AA5F0): the travel's ask cleared, the macro map current: none; its travel closed (0x10215A40,
    // +0x8B4, +0x8C4)
    void macroMapTravelClose();

    // 0x102ACCA0 (the macro map's quick view's end): the quick view's ask cleared, the macro map current:
    // none; then the CCTV application (27) current when its entry has a group, none is current or the
    // current one's has one
    void macroMapQuickViewClose();

    // 0x102ABE50: the macro map current and travelling (+0x8B4)
    bool macroMapTravelling() const;

    // The macro map's off (0x10215500): the travel's and the quick view's asks (+0x6C1, +0x6C2) cleared
    void macroMapAsksClear() { travelAsked_ = quickViewAsked_ = false; }
    bool travelAsked() const { return travelAsked_; }        // +0x6C1
    bool quickViewAsked() const { return quickViewAsked_; }  // +0x6C2

    // +0x6D9 (0x102AE950): the quest items' application holds a backpack (532, 533 or 534);
    // 0x102AC010 reads it (or the game flags' bit 6, [I] 0)
    bool hasBackpack() const { return hasBackpack_; }

    // 0x102AE950
    void backpackUpdate();

    // +0x6DA (0x102AE9B0): the quest items' application holds the Prepper pad (0x208 or 0x209)
    bool hasPrepperPad() const { return hasPrepperPad_; }

    // +0x658: the current application (−1 none), +0x650 the one asked (12)
    i32 current() const { return current_; }

    // 0x102AA5C0 (the game flow's play update, 0x1019EFF0, for Esc and for a pad's Start): whether those keys may
    // pause this frame. The current application's entry (+0x5C + type × 0x1C: its m_Group) holds 2 or more
    // (the minimap's), or the type is 0x12 or 0x13; an application of group 0 or 1 (the backpack's group, the
    // sniper's, the workbench's, the digicode's...) takes the key itself (0x102AD320 closes a group-1 one on Esc).
    // With none current (−1) the DLL reads 0x1C bytes before the table, the manager's +0x40 (the application
    // list's allocator slot, in front of its data pointer +0x44 and count +0x48): 0 (the allocator zeroes the
    // instance, nothing writes the slot), so the gate is false with nothing current
    bool pauseMayCome() const;

    // 0x102AC480 / 0x102ACBB0: the aim behaviour's held sniper Pad application.
    void sniperOpen();
    void mountedWeaponOpen();  // 0x102ACA60
    void mountedWeaponClose(); // 0x102ACD70
    void fadeRestore();        // 0x101DB420: player 2's fade at frame 99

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
    void mashingOpen(i32 mode, OBJ* target);

    // 0x102ACD50 (the mashing's closing): with it listed, none current when it's current
    void mashingClose();

    // 0x102ACB50 (a workbench's activation, 0x1017E960): with the workbench application's entry
    // present (+0x330), it current (26) when its group isn't 0, nothing is current or the current
    // one's group isn't 0; it given the quest items' application (its +0xE8 = +0x284) and turned on
    // (vt+0x70(1))
    void workbenchOpen();

    // 0x102ACDE0 (a workbench's end, 0x1017E930): with it present, none current when it's current
    void workbenchClose();
    void cctvOpen();   // 0x102AC640
    void cctvClose();  // 0x102ACC30

    // +0x684 / +0x688: dps_workbench and dps_back_workbench on FIRe's player 1; +0x630 dps_call (player 2's)
    i32 workbenchElement() const { return elements_[kWorkbench]; }
    i32 callElement() const { return callEl_; }

    // --- The scanner (Rabbids/UserInterface/GamePad/DrcManager/DrcManagerApps.cpp; docs/gameplay/scanner.md 3) ---
    // 0x102ACAF0 (behaviour 0x47's raise, 0x10102830): unless it's current or the pad is jammed
    // (+0x660): current (+0x658 18) when its group isn't 0, nothing is current or the current one's
    // group isn't 0; turned on (vt+0x70(1)) and the scanner's enter (+0x6E0's 0x20, seen as 0x80 the
    // next frame: Test_EnterScanner)
    void scannerOpen();

    // 0x102ACDC0 (behaviour 0x47's exit, 0x100F9FB0): when current, none current (−1) and the
    // scanner's exit (0x40, seen as 0x100: Test_ExitScanner)
    void scannerClose();

    // --- The jamming (Rabbids/UserInterface/GamePad/DrcManager/DrcManagerApps.cpp; docs/gameplay/minimap.md 4.10) ---
    // +0x660: the pad jammed (the jamming 0x102AE7A0): the minimap on with the mask's 1 or the scanner on
    // with its 2, which the scanner's raise reads (0x102ACAF0)
    bool jammed() const { return jammed_; }

    // +0x670: the jamming's mask this frame (1 the minimap, 2 the scanner, 3 both), which the minimap's
    // update reads before the jamming clears it
    u32 jamMask() const { return jamMask_; }

    // 0x102AC2E0 (a jammer within her m_RadarJammer_Radius, her command update 0x10094640): the mask
    // (+0x670: set when it's 3 or none was, else 3 when it differs); the source closest to the game player's
    // actor kept (+0x664, its distance +0x668)
    void jam(OBJ* source, i32 mask);

    // 0x102AE7A0 (the update, after the close): jammed (+0x660) as the mask and the applications on say;
    // the jam's sound (0x23 at its start, 0x24 at its end, the tracked list; the distance as the parameter
    // 0xB0 of the own list), dps_jam shown while jammed; the mask and the source cleared
    void jammingUpdate();

    // +0x69C: dps_application_scanner on FIRe's player 4, which the scanner shows while it runs
    i32 scannerElement() const { return elements_[kScanner]; }
    static constexpr u32 kScannerEntering = 0x20;
    static constexpr u32 kScannerExiting = 0x40;
    static constexpr u32 kScannerEntered = 0x80;
    static constexpr u32 kScannerExited = 0x100;
    bool ready() const { return ready_; }  // +0x5B8

    // +0x6C0 (0x102AFCB0): the application the switch last turned off was of group 1
    bool groupOneOff() const { return groupOneOff_; }

    // 0x102ABD30: the current application is of group 1
    bool currentGroupOne() const;

    // 0x102ABEA0 (Rabbids/UserInterface/GamePad/DrcManager/DRCManager.cpp): the current application of group `group`
    // and the touch released this frame (+0x33A8's 0x20) on a button's zone, released there and
    // pressed there (0x101D3560, 0x10196CC0): `which` 1 the zone +0x5D4, 2 +0x5D8, else the close
    // button's +0x5D0 (the mashing's give-up, 0x1022F950, asks 0, 0)
    bool buttonReleased(i32 group, i32 which) const;

    // 0x102ABDD0: the inventory shown: the current application the inventory, not looting (+0x9C4);
    // or a request to open or close (+0x62B, +0x62A) with the asked one the inventory; or the current
    // one of group 1; or a request with the asked one of group 1
    bool inventoryShown() const;

    // 0x102AA5F0: the close asked (+0x62A); the inventory's looting ended (0x101FA320(0)); the
    // macro map's travel close (0x102ACCF0, macroMapTravelClose); the GamePad's screen off (the game player's
    // 0x1019A8E0(0))
    void close(i32 type);

    // 0x102AF880: the applications' FIRe elements hidden, then the shown application's shown
    // (the inventory's dps_application_backpack and dps_application_backpack_all_items on player 2,
    // the quest items' dps_quest_items, …)
    void elementsShow(const DRCApplication* app);

    // 0x102AC460, called when the lockpick opens: clear the pending pull/key requests.
    void applicationInputClear();

    // Direct FIRe visibility writes in 0x10207C80 and 0x1022D860 (+0x630, +0x634).
    void callElementsShow(bool shown, bool includeBack);

    // The manager's FIRe elements (0x102AB360's end, vt+0x58 on their players)
    i32 backpackElement() const { return elements_[kBackpack]; }      // +0x698: dps_application_backpack
    i32 notebookElement() const { return elements_[kNotebookApp]; }   // +0x6B0: dps_notebook_application (player 1)
    i32 mcNotebookElement() const { return elements_[kMcNotebook]; }  // +0x6B4: dps_mc_notebook
    i32 characterIdElement() const { return elements_[kCharacterId]; }      // +0x6B8: dps_character_id
    i32 timeSurvivedElement() const { return elements_[kTimeSurvived]; }    // +0x6BC: dps_time_survived
    i32 weaponLevelElement() const { return elements_[kWeaponLevel]; }      // +0x6A0: dps_application_weapon_level
    i32 questItemsElement() const { return elements_[kElQuestItems]; }      // +0x6A4: dps_quest_items
    i32 allItemsElement() const { return elements_[kAllItems]; }      // +0x674

    // +0x410: the sound helper the applications' notices play through (0x101CF150)
    SoundKitPlayer& sounds() { return sounds_; }

    // 0x102ABF40: a request to open or close (+0x62B, +0x62A)
    bool requestPending() const { return open_ || close_; }

    // The GamePad tutorials' states (+0x6C4 + slot × 4; slot n is the TV tutorial 10 + n, 0x102AAF90):
    // 0x101EE790 whether `slot` is active (2 or 3), 0x101EE5F0 whether it is shown on the TV (5 or 6)
    i32 tutorialState(i32 slot) const { return tutorials_[size_t(slot)]; }
    bool tutorialActive(i32 slot) const {
        return tutorials_[size_t(slot)] == kTutorialPadShown || tutorials_[size_t(slot)] == kTutorialPadParked;
    }

    bool tutorialShown(i32 slot) const {
        return tutorials_[size_t(slot)] == kTutorialToTv || tutorials_[size_t(slot)] == kTutorialDone;
    }

    // The screens' writes (the inventory's 0x101F31E0, 0x101FD700 and 0x101FFB30): the state set
    void tutorialStateSet(i32 slot, i32 state) { tutorials_[size_t(slot)] = state; }

    // The minimap's sonar used (0x101ECBE0): the sonar's GamePad tutorial (+0x6CC, slot 2) hidden (5) when
    // shown (2 or 3: 0x101EE790, not 5 or 6: 0x101EE5F0)
    void sonarTutorialUsed() {
        i32& state = tutorials_[kSonarTutorialSlot];
        if (state != kTutorialIdle && state != kTutorialToTv && state != kTutorialDone &&
            (state == kTutorialPadParked || state == kTutorialPadShown))
            state = kTutorialToTv;
    }

    // 0x102ABF60: a request to open or close (+0x62B, +0x62A) with the asked application (+0x650)
    // of that type
    bool askedIs(i32 type) const { return (open_ || close_) && asked_ == type; }

    // 0x102ABF90 (the carousel's; the macro map's popup, the mashing's top in mode 1, the notebook's and the
    // game manual's page turned 0x1E, the skills' level gained 0x18): the sound helper's (+0x410) item at
    // the game player's camera (0x100DF330(4))
    void soundPlay(i32 item);

    // 0x102ACC00: the close asked (+0x62A)
    void closeAsk() { close_ = true; }

#ifdef ZD_VR
    // The tab on the pad in the player's hand: whether the backpack may be opened, and the request, as Tab makes it
    bool padOpens() const { return ready_ && hasBackpack_ && groupOneMayOpen(); }
    void padOpen() { open_ = padOpens(); }
#endif

    // 0x102AC8C0 (a container's open, docs/gameplay/loot.md 4): with the inventory present (+0x1A8),
    // dps_application_backpack and dps_application_backpack_all_items shown on player 2 (FIRe
    // vt+0x74), the inventory looting it (0x101FA320), the inventory asked (+0x650, +0x654 12) and
    // the open asked (+0x62B)
    void lootOpen(AI_InteractiveObjectCallback* container);

    // ZD_LOOT_TRACE (DrcManagerApps.cpp): one line of the manager's and the inventory
    // application's state, for the loot's steps. A read only
    void lootTrace(const char* why) const;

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
    void eventBitSet(u32 bit, bool on) { events_ = on ? events_ | bit : events_ & ~bit; }

    // +0x66C: the player's behaviour 0x43 (the switch's, 0x102AC4F0)
    const BehaviourHandle& backpackBehaviour() const { return backpack_; }

private:
    struct Entry {
        DRCApplication* app = nullptr;  // +0x00: null for an application not mirrored (appsInit)
        bool present = false;           // +0x04
        i32 group = 0;                  // +0x08: m_Group (1: the backpack's group)
        i32 type = -1;                  // +0x14: m_Type
        i32 groupIndex = 0;             // +0x18: a group-1 application's index (12 → 1, 20 → 2, …)
        std::string icon;               // +0x0C: a group-1 application's carousel icon ("1" the inventory, …)
        bool onState = false;             // [I] the on state of an application not mirrored
        bool on() const;
        void activeSet(bool on);
    };

    // 0x102AA660: the table's entry of a type from the first listed object of it
    void entryFill(i32 type);

    // 0x102AB000: ready (+0x5B8) once player 0 (the players list holding one) has its actor with an
    // inventory, the HUD its GamePad part and the player its controller: its six touch zones made
    // once (0x10196AF0, each while −1: zones_), FIRe's elements on player 2 (dps_call, shown,
    // dps_call_txt, dps_call_back, dps_call_back_txt, dps_carousel, dps_fade_screen), the current
    // application none, the asked one 12, the cursor (0x100044E0(1)), and each GamePad tutorial's state
    // (+0x6C4..+0x6D4): 0, or 6 (done) when the tutorial manager's tutorial 10 + slot can no longer be
    // triggered (0x102F1890)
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
    // group 1 was shown; the requests cleared; the screen's elements (0x102AF880: [I]). An open
    // (+0x62B) also puts the first GamePad tutorial (+0x6C4) on the TV (5) from the states 1 to 4
    // (the byte +0x6D8 that would stop it is only ever cleared: the reset and the mission recap's
    // opening). [I] The GamePad's carousel (+0x62C, +0x62D, +0x5C4) and its touch zones' requests
    // (+0x628, +0x629) aren't mirrored
    void requests();

    // 0x102AD010: with no current application, the minimap on and current; the present
    // applications other than the current one switched off (vt+0x70(0); +0x6C0 whether that one was
    // of group 1), the current one on (vt+0x70(1); of group 1 and +0x6C0 clear: groupOneStart); every
    // present one's manager part (0x101CF790) and update (vt+0x1C); last the close button
    // (closeButtonInput). [I] The switch to the macro map (+0x6C1) isn't mirrored
    void switchUpdate(f32 dt);

    // 0x102AD010's end (Rabbids/UserInterface/GamePad/DrcManager/DRCManager.cpp): a group-1 application current, the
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

    // --- The carousel (Rabbids/UserInterface/GamePad/DrcManager/DrcManagerCarousel.cpp; docs/gameplay/inventory.md 9.4,
    // The carousel): the group-1 applications' strip at the screen's top (dps_carousel), its title
    // ("1 - MY RESOURCES") and its switch by C and V or a tap on it ---
    // 0x102AD320, each update after the switch (and by the switch when it turns an application on):
    // the carousel's pending frame (+0x5F0); a switch running (+0x5E8): 0x102ADA50 alone. Else the
    // close: a group-1 application current (not the macro map with +0x8B5 / +0x8B6) and the game
    // player with a controller: the keys 0x119 (Q, B) or 0x11A (Tab, Back) just pressed in the menus'
    // set (0x10007220), Escape just pressed (IO_KeyboardKeyJustPressed(0x1B)) or the actor falling
    // (its fall reference 5 cm or more above its object): close (0x102AA5F0). Then the fade
    // (dps_fade_screen, +0x5E0 blended to 0 at 5 a second, its frame 1 + the rounded fade, shown
    // while not 0); the strip back to its middle (+0x5BA: +0x5B4 0, frame 0x33); with a group-1
    // application current or a request: the slide's end (+0x5E5, +0x5B4: never off 0 on PC), the
    // strip's frame (+0x5B4 × 50 + 51) and, each update, its icons and title (0x102AC1D0)
    void carouselUpdate();

    // 0x102ADA50: a switch's update (+0x5E8: 1 / 2 one or two to the left, −1 / −2 to the right):
    // its first update skipped (+0x5E4); the fade up to 99 (110 at 10 or 5 a second); the slide
    // (+0x5B4) to 1.1 (12.5 a second, 5.125 for two), the strip's frame by it, the title changed at
    // its middle (+0x5EC, +0x5ED); past 1, the current one moved (0x102AC150 / 0x102AC0B0), the
    // switch over, the icons and title from the new one and the strip's frame 0x33 next (+0x5F0)
    void carouselSwitch();

    // 0x102AC690: a switch's start: the seven icons around the asked application (+0x5F4..+0x60C)
    // for the slide, sent (0x102AC1D0) with the current one's title; +0x5E4 and +0x5E5 set
    void carouselNeighbours();

    // 0x102AC1D0: CarouselSetIconEvent on FIRe's player 2: the seven types' icons (their entries'
    // +0x0C) and the title
    void carouselIconsSend(const std::array<i32, 7>& types, const std::string& title) const;

    // "%d - %ls" (0x102FDC20): the type's group index (+0x18) and its application's name (vt+0x68)
    std::string carouselTitle(i32 type) const;

    // 0x102AAEC0 / 0x102AAF20: the next / the previous type of group 1 after `type` (around the 33),
    // −1 none
    i32 groupOneNext(i32 type) const;
    i32 groupOnePrevious(i32 type) const;

    // 0x102AAE80: the present applications of group 1
    i32 groupOneCount() const;

    // 0x102AC0B0 / 0x102AC150: with two or more of group 1, the asked application (+0x650) `steps`
    // of group 1 to the right / to the left; the current one (+0x658) with it when they were the same
    void carouselRight(i32 steps);
    void carouselLeft(i32 steps);

    // 0x102AA860: the strip shown: the inventory current neither looting nor dragging (+0x854 −1),
    // the macro map without its +0x8B4 / +0x8B5, the quest items or another of group 1; another
    // application with a request whose asked one is the inventory not looting, or of group 1
    bool carouselShown() const;

    // 0x102ABD50: the current one of group 1, but the inventory looting or the macro map with its
    // +0x8B4 / +0x8B5
    bool carouselUsable() const;

    // 0x102AE350, each update before the switch: the call buttons (dps_call, its alpha +0x614 to 1 at
    // 15 a second with the applications usable (0x102AA490) and the minimap on or a request, with the
    // flags' bit 6 or a backpack; else to 0.2, or 0; at (427, 480)), dps_call_back and its text shown
    // with the minimap off or a request (neither +0x6C2 nor +0x6C1), the strip (dps_carousel) shown
    // at (427, 0) by carouselShown; the events' last two pairs moved on (as the update's end)
    void callButtonsUpdate();

    // 0x102AEA00's carousel part (with the current application of group 1 and its vt+0xA4 false):
    // a tap on the strip (the touch released this frame on +0x5CC, pressed there, moved less than 0.05,
    // carouselUsable, no switch nor slide): by its x on the GamePad's screen 0.3..0.38 two to the
    // left (2), 0.38..0.46 one (1), 0.54..0.62 one to the right (−1), 0.62..0.7 two (−2); else, with a
    // pad (+4) and the menus' set, C (0x11B) just pressed one to the left, else V (0x11C) one to the
    // right; a switch's start: the sound 0x11, 0x102AC690, +0x5EC; the strip's +0x5DC cleared
    void carouselInput();

    // 0x102AE110 (Rabbids/UserInterface/GamePad/DrcManager/DRCManager.cpp): the five GamePad tutorials' states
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
    enum Zone : u32 { kZoneTop, kZoneStrip, kZoneBottom, kZoneClose, kZoneButton1, kZoneButton2, kZoneCount };
    std::array<u32, kZoneCount> zones_{~0u, ~0u, ~0u, ~0u, ~0u, ~0u};

    // The carousel's (the reset 0x102AFD30's values)
    f32 slide_ = 0;                  // +0x5B4: the strip's slide (−1..1, 0 its middle)
    bool iconsSend_ = true;          // +0x5B9: the icons to send (always, 0x102AD320)
    bool slideDone_ = false;         // +0x5BA: the strip back to its middle next
    f32 swipe_ = 0;                  // +0x5C4: the swipe's blend (+0x62C / +0x62D's)
    bool fadeOn_ = false;            // +0x5DC (never set: the fade falls)
    f32 fade_ = 0;                   // +0x5E0: dps_fade_screen's frame − 1
    bool switchSkip_ = false;        // +0x5E4: a switch's first update skipped
    bool sliding_ = false;           // +0x5E5
    i32 switching_ = 0;              // +0x5E8: the switch running (±1, ±2), 0 none
    bool titleNext_ = false;         // +0x5EC
    bool titleFar_ = false;          // +0x5ED
    i32 carouselFrame_ = -1;         // +0x5F0: the strip's frame to set, −1 none
    std::array<i32, 7> neighbours_{};  // +0x5F4..+0x60C: the slide's seven icons
    f32 callAlpha_ = 1.0f;           // +0x614: dps_call's alpha
    bool callShown_ = false;         // +0x40C: the call buttons' state (callButtonsUpdate)
    bool touchClose_ = false;        // +0x628: the touch's pull from the top ([I] not mirrored: never)
    bool touchOpen_ = false;         // +0x629: the touch's pull from the bottom ([I] not mirrored: never)
    bool swipeLeft_ = false;         // +0x62C: the swipe's switch to the left (the slide's end)
    bool swipeRight_ = false;        // +0x62D: to the right

    // The readiness's elements on FIRe's player 2 (0x102AB000, vt+0x58): dps_call (+0x630, shown),
    // dps_call_txt (+0x640), dps_call_back (+0x634), dps_call_back_txt (+0x644), dps_carousel (+0x638),
    // dps_fade_screen (+0x63C)
    i32 callEl_ = -1;
    i32 callTxtEl_ = -1;
    i32 callBackEl_ = -1;
    i32 callBackTxtEl_ = -1;
    i32 carouselEl_ = -1;
    i32 fadeEl_ = -1;

    // 0x102AB360's FIRe elements, in the order of their offsets' fields
    enum Element : u32 {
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
    struct AvailableApplication {
        u32 object = 0;  // m_Object (+0)
        i32 type = -1;   // m_Type (+8)
        i32 group = 0;   // m_Group (+0xC)
    };

    std::vector<AvailableApplication> m_AvailableApplications;  // m_AvailableApplications (+0x40: +0x44 / +0x48)
    std::array<Entry, kTypes> entries_{};    // +0x54: the table by type, 0x1C each
    SoundKitPlayer sounds_;                  // +0x410: its object's sound kits
    bool ready_ = false;                        // +0x5B8
    Player* player_ = nullptr;               // +0x5BC: the game player 0
    std::array<i32, kTutorialSlots> tutorials_{};  // +0x6C4: the GamePad tutorials' states (0 at the reset)
    PlayerManager* controller_ = nullptr;  // +0x620: its controller (+0x34; [I] the player manager)
    bool close_ = false;  // +0x62A
    bool open_ = false;  // +0x62B
    i32 asked_ = 12;  // +0x650
    i32 current_ = -1;  // +0x658
    BehaviourHandle backpack_;  // +0x66C
    bool groupOneOff_ = false;  // +0x6C0
    bool travelAsked_ = false;  // +0x6C1: the macro map's travel (0x102AC9A0)
    bool quickViewAsked_ = false;  // +0x6C2: its quick view (0x102AC930)
    f32 m_DRCTouch_ClickMaxDistance = 0;  // m_DRCTouch_ClickMaxDistance (+0x50)
    bool hasBackpack_ = false;  // +0x6D9
    bool hasPrepperPad_ = false;  // +0x6DA
    HudDrc* hudDrc_ = nullptr;  // +0x6DC: the HUD's GamePad part (the HUD's +0xD8)
    u32 events_ = 0;  // +0x6E0
    bool jammed_ = false;  // +0x660
    bool jamSound_ = false;  // +0x661: the jam's sound playing
    OBJRef* jamSource_ = nullptr;  // +0x664: the closest jammer this frame
    f32 jamDistance_ = 0;  // +0x668
    u32 jamMask_ = 0;  // +0x670
};

}  // namespace Rabbids
