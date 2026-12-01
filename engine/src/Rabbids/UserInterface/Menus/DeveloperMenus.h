#pragma once

#include <string>
#include <vector>

#include "Gear/Types.h"

// DeveloperMenus (header): the DLL's developer menus and the debug text they draw with. Only shown with ZD_DEBUG=menu.
//   DebugMenuList    the selection of a page's rows, with wrap-around
//   CheatMenu        the CHEAT page (BasicGlobal +0x40)
//   DebugMenu        the DEBUG pages (BasicGlobal +0x38)
//   PauseDebugMenu   the pause menu (BasicGlobal +0x3C)
//   DeveloperMenus   the three menus together
//   DebugInput       the buttons the pages read: the pads' masks and the host's keys
//   DebugTextLine / DebugText   the printed lines, drawn by the host over the frame
// Was: developer_menus.h, debug_input.h, debug_text.h (docs/after-finishing/target-structure.csv; each part keeps its
// own comments, addresses and markers).

namespace Rabbids {

class DeveloperMenus;

// The rows of the Cheat page and of the Debug pages, in the order of their labels (0x10124FE0, 0x10122500): the
// pages' own code and the console's rows (DeveloperRows.cpp) name them
// The Cheat page's rows (0x10124FE0), kItems in the class
enum CheatItem : i32 {
    kCheatItemGodMode,
    kCheatItemBuddhaMode,
    kCheatItemInvisible,
    kCheatItemFlyMode,
    kCheatItemSpeedMode,
    kCheatItemUnlimitedAmmo,
    kCheatItemUnlimitedAdrenalin,
    kCheatItemSwitchWeapons,
    kCheatItemFullfillFeverMeter,
    kCheatItemUnlimitedStamina,
    kCheatItemWeaponXpLevel,
    kCheatItemDrcUpgradeLevel,
    kCheatItemForcePerkWeapon
};

enum GeneralItem : i32 {
    kGeneralItemReinitMap,
    kGeneralItemKillAllBunnies,
    kGeneralItemAllowBonus,
    kGeneralItemActivateRts,
    kGeneralItemUnlockAll,
    kGeneralItemForceGameOver,
    kGeneralItemStartAutoTest,
    kGeneralItemSprayPaintOffline,
    kGeneralItemCount
};

enum DisplayItem : i32 {
    kDisplayItemDebugHelp,
    kDisplayItemHud,
    kDisplayItemDrcViewport,
    kDisplayItemLookAtHud,
    kDisplayItemPadMotionInfo,
    kDisplayItemMapping,
    kDisplayItemWeaponsXp,
    kDisplayItemDrcTouch,
    kDisplayItemScoreUpdates,
    kDisplayItemEnemyCount,
    kDisplayItemCount
};

enum TrackingItem : i32 { kTrackingItemCurves, kTrackingItemStatistics, kTrackingItemAnim, kTrackingItemCount };

enum AiDirectorItem : i32 {
    kAiDirectorItemDisplayNotes,
    kAiDirectorItemForceInitLevel,
    kAiDirectorItemDifficultyMax,
    kAiDirectorItemCount
};

// The three developer menus of rabbids::BasicGlobal (_global.obj's AI, 0x1018DB00): the pause menu
// (+0x3C, vtable 0x1032C3EC, ctor 0x10122B20), the Debug pages (+0x38, vtable 0x1032C03C, ctor
// 0x10120900) and the Cheat page (+0x40, vtable 0x1032C744, ctor 0x10124160). The game flow's state
// 0x16 (0x1019D010 / 0x1019D060 / 0x1019CFE0) opens the pause menu; its Debug and Cheat items hand
// the screen to the other two, which give it back when they are left. Nothing in the shipped game
// posts the game flow's event 0xE that enters state 0x16, and nothing sets the text printer the pages
// draw with, so retail never shows them (docs/debug_features.md, 1). ZD_DEBUG=menu does both: the
// window's F10 posts the event ([I], docs/deviations.md T346), the host prints the text over the
// frame.
// The pages' list: the selection moved down or up with a wrap (0x10122110, 0x101236F0, 0x10124950)
struct DebugMenuList {
    i32 selection = 0;
    i32 first = 0;
    i32 count = 0;

    void down() {
        if (++selection > count - 1) selection = first;
    }

    void up() {
        if (--selection < first) selection = count - 1;
    }

    void reset(i32 items) {
        selection = first = 0;
        count = items;
    }
};

// BasicGlobal +0x40: the CHEAT page (0x101244A0 and its drawing and toggles)
class CheatMenu {
public:
    explicit CheatMenu(DeveloperMenus& owner) : owner_(owner) {}

    // 0x10124210 (the pause menu's Cheat item), then the page's enter (0x10125260: m_CheatMode_SwitchWeapon
    // set, +0x5C, +0x48, +0x4C and +0x54 cleared)
    void start();
    bool active() const { return active_; }

    // 0x10124240 (event 6): the page left
    void stop();

    // 0x101244A0, once a frame while active
    void update();

    // The page's rows, as the console reaches them by name (DeveloperRows.cpp): the confirm of a row is `change`
    static constexpr i32 kItems = 13;   // 0x10124690
    std::string label(i32 item) const;  // 0x10124FE0
    std::string value(i32 item) const;  // 0x10124BE0
    void change(i32 item);              // 0x101250B0

private:
    void draw() const;  // 0x101246B0, 0x101248A0

    DeveloperMenus& owner_;
    bool active_ = false;
    bool skip_ = false;  // the frame that opened it: its button press isn't the page's
    DebugMenuList list_;
};

// BasicGlobal +0x38: the DEBUG pages (0x10121C60 and the pages below it)
class DebugMenu {
public:
    explicit DebugMenu(DeveloperMenus& owner) : owner_(owner) {}

    // 0x10124210 on this menu (the pause menu's Debug item)
    void start();
    bool active() const { return active_; }
    void stop();

    // 0x10121C60 and the page states' updates, once a frame while active
    void update();

    // The states of 0x10120970's registration, and the pages' rows as the console reaches them by name
    // (DeveloperRows.cpp): the confirm of a row is `pick`
    enum Page : i32 { kTop = 6, kGeneral = 8, kDifficulty = 9, kDisplay = 10, kTracking = 0xC, kAiDirector = 0xF };
    static i32 itemCount(Page page);
    std::string label(Page page, i32 item) const;  // 0x10122500
    std::string value(Page page, i32 item) const;  // 0x101221C0
    void pick(Page page, i32 item);                // 0x10122740

private:
    void draw() const;  // 0x10121F20, 0x10122030
    void enter(Page page);
    void back();
    bool animTracker() const;  // m_DebugMode_AnimTracker, +0x108A

    DeveloperMenus& owner_;
    bool active_ = false;
    Page page_ = kTop;
    DebugMenuList list_;

    // The AI director's two settings the Ai Director page shows and changes (the AI manager's +0x60, the
    // AIDirector: +0x27C "Display notes", +0x27D "Force Init Level", 100 from its constructor 0x1029ACE0, so
    // "Hard" until the item is confirmed: 0x101220E0 reads 1 Easy, 2 Medium, any other Hard). [I] The
    // director's object isn't reachable from here (its update never runs, AI_HordeMerged.h), so the menu holds
    // them
    bool displayNotes_ = false;
    u8 forceInitLevel_ = 100;
};

// BasicGlobal +0x3C: the pause menu (0x10123C20 and the states of 0x10122BA0): RESUME, OPTIONS,
// DEBUG, CHEAT, RESTART, and the OPTIONS page
class PauseDebugMenu {
public:
    explicit PauseDebugMenu(DeveloperMenus& owner) : owner_(owner) {}

    // 0x10123B10 (the state 0x16's enter, and the Debug and Cheat pages' return): the player's
    // context, the list shown
    void show();

    // 0x10123BA0: closed, the controller's action set put back
    void hide();
    bool active() const { return active_; }

    // 0x10124030, once a frame: the page's update while the pause menu holds the screen; whichever of the
    // three menus holds the screen, the controller is kept in the action set the pages read (2)
    void update();

    // 0x10124030's end: while the menu's context is held (+0x30), the controller's action set is 2
    // (0x10196A90(2)): the nine actions 0x200..0x208 of group 2 only, so the gameplay's and the HUD's
    // menu actions stay silent under the pages
    void actionSetKeep();

    // The Debug and Cheat pages have the screen: this menu waits (its states 10..12)
    void suspend() { suspended_ = true; }
    void resume() { suspended_ = false; }

private:
    enum Page : i32 { kList = 6, kOptions = 7 };
    std::string label(Page page, i32 item) const;  // 0x10123C20
    void confirm(Page page, i32 item);             // 0x10123DD0
    void draw(Page page) const;                    // 0x101230A0, 0x10123390

    DeveloperMenus& owner_;
    bool active_ = false;
    bool suspended_ = false;
    Page page_ = kList;
    DebugMenuList list_;
    i32 savedActionSet_ = 0;  // +0x4C
    static constexpr i32 kPagesActionSet = 2;  // 0x10124030's argument to 0x10196A90
    bool forceUseDrc_ = false;
};

class DeveloperMenus {
public:
    DeveloperMenus() : pause_(*this), debug_(*this), cheat_(*this) {}

    // The three menus' update (0x1018DE90: +0x38, +0x3C, +0x40), after the frame's buttons were read
    void update(f32 dt);

    // The game flow's state 0x16: enter (0x1019D010), exit (0x1019D060)
    void open();
    void close();
    bool active() const { return pause_.active() || debug_.active() || cheat_.active(); }

    PauseDebugMenu& pause() { return pause_; }
    DebugMenu& debug() { return debug_; }
    CheatMenu& cheat() { return cheat_; }

private:
    PauseDebugMenu pause_;
    DebugMenu debug_;
    CheatMenu cheat_;
};

// What the developer menus read as buttons. The DLL's pages read the pads' LyN masks (io::Interface
// vt+0xA4: A 1, B 2, X 4, Y 8, Start 0x200, up 0x1000, right 0x2000, down 0x4000, left 0x8000) and
// the controller's menu actions 0x200..0x207; a keyboard has neither in the menus' set, so the host's
// keys (the arrows and W, A, S, D, Return, Backspace/Escape: tools.cpp's debugMenuKey) are added
// as the same buttons ([I], docs/deviations.md T346).
class DebugInput {
public:
    // kFlyCombo is not a menu button: it stands for the pad's LB and RB held together (the Fly cheat's
    // combination, action 1), which a keyboard has no key for; the host sends it every frame the key is held
    enum Button : u8 { kUp, kDown, kLeft, kRight, kConfirm, kBack, kStart, kX, kY, kFlyCombo, kCount };

    // A key the host saw (any thread of the frame's update)
    static void hostPress(Button button);

    // Once a frame: the pads' presses and the host's become this frame's
    static void frame();

    // This frame's press of the button
    static bool pressed(Button button);
};

// DAT_10397C88: the printer the DLL's developer menus and debug displays draw their text with
// (vtable +0x18: this, x, y, 0, ARGB colour, 0, text). On Wii U it was the developer overlay's; on PC
// nothing in the DLL or the exe ever sets it, so retail draws none of it (docs/debug_features.md).
// With the developer features on, the host draws what was printed over the frame: x and y are
// fractions of the screen, the colour is ARGB. The lines of a frame are those printed between two
// beginFrame calls (the Universe's update); lastFrame is the complete previous frame.
struct DebugTextLine {
    static constexpr u32 kWhiteArgb = 0xFFFFFFFF;

    f32 x = 0;
    f32 y = 0;
    u32 argb = kWhiteArgb;
    std::string text;
};

class DebugText {
public:
    // The pointer's null test: false unless ZD_DEBUG turned a developer feature on
    static bool available();
    static void print(f32 x, f32 y, u32 argb, const std::string& text);
    static void beginFrame();
    static const std::vector<DebugTextLine>& lastFrame();
};

}  // namespace Rabbids
