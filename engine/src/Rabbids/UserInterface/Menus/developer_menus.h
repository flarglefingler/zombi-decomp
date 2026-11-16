#pragma once

#include <string>

#include "Gear/Core/Types.h"

// The three developer menus of rabbids::BasicGlobal (_global.obj's AI, 0x1018DB00): the pause menu
// (+0x3C, vtable 0x1032C3EC, ctor 0x10122B20), the Debug pages (+0x38, vtable 0x1032C03C, ctor
// 0x10120900) and the Cheat page (+0x40, vtable 0x1032C744, ctor 0x10124160). The game flow's state
// 0x16 (0x1019D010 / 0x1019D060 / 0x1019CFE0) opens the pause menu; its Debug and Cheat items hand
// the screen to the other two, which give it back when they are left. Nothing in the shipped game
// posts the game flow's event 0xE that enters state 0x16, and nothing sets the text printer the pages
// draw with, so retail never shows them (docs/debug_features.md, 1). ZD_DEBUG=menu does both: the
// window's F10 posts the event ([I], docs/deviations.md T346), the host prints the text over the
// frame.
namespace Rabbids {

// The pages' list: the selection moved down or up with a wrap (0x10122110, 0x101236F0, 0x10124950)
struct DebugMenuList {
    i32 selection = 0, first = 0, count = 0;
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

class DeveloperMenus;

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

private:
    static constexpr i32 kItems = 13;  // 0x10124690
    std::string label(i32 item) const;  // 0x10124FE0
    std::string value(i32 item) const;  // 0x10124BE0
    void change(i32 item);              // 0x101250B0
    void draw() const;                  // 0x101246B0, 0x101248A0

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

private:
    // The states of 0x10120970's registration
    enum Page : i32 { kTop = 6, kGeneral = 8, kDifficulty = 9, kDisplay = 10, kTracking = 0xC, kAiDirector = 0xF };
    static i32 itemCount(Page page);
    std::string label(Page page, i32 item) const;  // 0x10122500
    std::string value(Page page, i32 item) const;  // 0x101221C0
    void pick(Page page, i32 item);                // 0x10122740
    void draw() const;                             // 0x10121F20, 0x10122030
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
    // director's object isn't reachable from here (its update never runs, ai_director.h), so the menu holds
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

}  // namespace Rabbids
