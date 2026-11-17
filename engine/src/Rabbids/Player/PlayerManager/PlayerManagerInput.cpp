#include <algorithm>
#include <string>
#include <cmath>

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Gear/Logging/Log.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Camera/ViewportManager.h"

// PlayerManagerInput (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerManagerInput.cpp            (no class of its own)
//   PlayerManagerInput.cpp             (no class of its own)
//   PlayerManagerInput.cpp           (no class of its own)

namespace Rabbids {

// rabbids::PlayerManager: the keyboard's action table and the keys' names the HUD's movies show
// (docs/formats/fire.md 6), the pads' tables the HUD's icons come from (7.1), and the platform
// the movies draw their buttons for.
namespace {

// The keys' names by slot (DLL 0x10355200), layout 0 (the US keyboard; the layouts 1-7 the
// keyboard's Windows layout picks, 0x10001C90, aren't here [I]: docs/deviations.md T35)
constexpr const char* kKeyNames[128] = {
    "Esc",
    "F1",
    "F2",
    "F3",
    "F4",
    "F5",
    "F6",
    "F7",
    "F8",
    "F9",
    "F10",
    "F11",
    "F12",
    "Up",
    "Down",
    "Left",
    "Right",
    "PS",
    "SL",
    "PBr",
    "~",
    "-",
    "=",
    "Bksp",
    "Ins",
    "Hm",
    "PgUp",
    "PgDn",
    "Del",
    "End",
    "Tab",
    "Caps",
    "LSh",
    "RSh",
    "LCtl",
    "RCtl",
    "LAlt",
    "RAlt",
    "1",
    "2",
    "3",
    "4",
    "5",
    "6",
    "7",
    "8",
    "9",
    "0",
    "A",
    "B",
    "C",
    "D",
    "E",
    "F",
    "G",
    "H",
    "I",
    "J",
    "K",
    "L",
    "M",
    "N",
    "O",
    "P",
    "Q",
    "R",
    "S",
    "T",
    "U",
    "V",
    "W",
    "X",
    "Y",
    "Z",
    "[",
    "]",
    ";",
    "'",
    ",",
    ".",
    "/",
    "\\",
    "spc",
    "N1",
    "N2",
    "N3",
    "N4",
    "N5",
    "N6",
    "N7",
    "N8",
    "N9",
    "N0",
    "N-",
    "N+",
    "N.",
    "N/",
    "NLk",
    "N*",
    "NEn",
    "/",
    "En",
    "Mouse",
    "LMB",
    "MMB",
    "RMB",
    "MWUp",
    "MWDn",
    "MOUSE BUTTON 1",
    "MOUSE BUTTON 2",
    "MOUSE BUTTON 3",
    "MOUSE BUTTON 4",
    "MOUSE BUTTON 5",
    "MOUSE BUTTON 6",
    "MOUSE BUTTON 7",
    "MOUSE BUTTON 8",
    "MOUSE BUTTON 9",
    "MOUSE BUTTON 10",
    "non US-101 (1)",
    "non US-101 (2)",
    "non US-101 (3)",
    "non US-101 (4)",
    "non US-101 (5)",
    "non US-101 (6)",
    "non US-101 (7)",
    "non US-101 (8)",
    "non US-101 (9)",
    "non US-101 (10)",
};

// The action table's index (0x100016A0, 0x100017C0): the group (0 below 0x100, else 24 less the
// leading zeros of the action: 1 for 0x1xx, 2 for 0x2xx) x 0x21 + the low byte
size_t keyIndex(u32 action) {
    i32 group = 0;
    if (action & 0xFFFFFF00u) {
        i32 bit = 31;
        while (!(action >> bit)) bit--;
        group = 0x18 - (0x1F - bit);
    }

    return size_t(group) * 0x21 + (action & 0xFF);
}

// 0x10001E90's events, in its order: the movie's player, the event, the index (its first
// argument, "%d"), the action whose key's name is the second (−1: an empty name)
enum Event : u8 { kKey, kGuide, kTute };
struct KeyEvent {
    u8 player;
    Event event;
    u8 index;
    i32 action;
};

constexpr KeyEvent kKeyEvents[] = {
    {2, kKey, 1, 0x101},   {2, kKey, 2, 0x106},    {2, kKey, 3, 0x10b},    {2, kKey, 4, 0x119},   {2, kKey, 5, 0x103},
    {2, kKey, 12, 0x11b},  {2, kKey, 13, 0x11c},   {2, kKey, 16, -1},      {2, kKey, 24, 0x115},  {2, kKey, 25, 0x116},
    {2, kKey, 35, 0x117},  {2, kKey, 36, 0x118},   {2, kKey, 26, -1},      {2, kKey, 29, 0x113},  {2, kKey, 30, 0x114},
    {2, kKey, 31, 0x111},  {2, kKey, 32, 0x112},   {8, kKey, 1, 0x201},    {8, kKey, 2, 0x201},   {8, kKey, 4, 0x206},
    {8, kKey, 5, 0x200},   {1, kKey, 2, 0xa},      {1, kKey, 29, 0x113},   {1, kKey, 30, 0x114},  {1, kKey, 40, 0x110},
    {1, kKey, 31, 0x111},  {1, kKey, 32, 0x112},   {1, kKey, 41, 0x115},   {1, kKey, 1, 0x101},   {1, kKey, 4, 0x119},
    {1, kKey, 5, 0x103},   {1, kKey, 12, 0x11b},   {1, kKey, 13, 0x11c},   {1, kGuide, 1, 0x14},  {1, kGuide, 3, 0x6},
    {1, kGuide, 4, 0x8},   {1, kGuide, 5, 0xa},    {1, kGuide, 13, 0x20},  {1, kGuide, 17, 0x19}, {1, kGuide, 18, 0x2},
    {1, kGuide, 19, 0x10}, {1, kGuide, 20, 0x11},  {1, kGuide, 21, 0x18},  {1, kGuide, 22, 0x17}, {1, kGuide, 23, 0x1e},
    {1, kGuide, 24, 0xb},  {1, kGuide, 25, 0xc},   {1, kGuide, 27, 0x7},   {1, kGuide, 29, 0x1c}, {1, kGuide, 30, 0x1d},
    {1, kGuide, 31, 0x1a}, {1, kGuide, 32, 0x1b},  {1, kGuide, 34, 0x1f},  {1, kGuide, 35, 0xd},  {1, kGuide, 36, 0xe},
    {1, kGuide, 39, 0x5},  {1, kGuide, 44, 0x104}, {1, kGuide, 45, 0x105}, {4, kKey, 1, 0x8},     {4, kKey, 2, 0xa},
    {4, kKey, 4, 0x14},    {4, kKey, 7, 0x6},      {4, kTute, 1, 0x14},    {4, kTute, 2, 0x12},   {4, kTute, 3, 0x6},
    {4, kTute, 4, 0x8},    {4, kTute, 5, 0xa},     {4, kTute, 13, 0x20},   {4, kTute, 17, 0x19},  {4, kTute, 18, 0x2},
    {4, kTute, 19, 0x10},  {4, kTute, 20, 0x11},   {4, kTute, 21, 0x18},   {4, kTute, 22, 0x17},  {4, kTute, 23, 0x17},
    {4, kTute, 24, 0xb},   {4, kTute, 25, 0xc},    {4, kTute, 27, 0x7},    {4, kTute, 28, 0x7},   {4, kTute, 29, 0x1c},
    {4, kTute, 30, 0x1d},  {4, kTute, 31, 0x1a},   {4, kTute, 32, 0x1b},   {4, kTute, 34, 0x1f},  {4, kTute, 35, 0xd},
    {4, kTute, 36, 0xe},   {4, kTute, 38, 0x17},   {4, kTute, 39, 0x5},
};

// An event with two wide-string arguments ("%d" and a name)
void send(u32 player, const char* event, const std::string& a, const std::string& b) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* args[2] = {a.c_str(), b.c_str()};
    g_FIRe_FIRe_Interface->eventCall(player, event, 2, args);
}

}  // namespace

void PlayerManager::reset() {
    preparedCinePlayer_ = nullptr;

    // 0x102DDC30 clears +0x1110 so the saved CCTV result waits for the new floors to register.
    minimapTime_ = 0.0f;

    // [I] The players' slots, the lists and the rest of the reset aren't mirrored.
    keyLayout_ = 0;  // 0x10001C90: [I] the US layout (Windows' GetKeyboardLayoutNameA isn't asked)
    if (!keyTableFilled_) {
        // (FUN_100016A0 writes the current table and the default copy, 4 x 0x21 entries each)
        keyTable_.assign(4 * 0x21, -1);
        for (size_t slot = 0; slot < bindings_.size() && slot < 0x80; slot++)
            for (u32 a : bindings_[slot])
                if (a != 0xFFFFFFFFu && keyIndex(a) < keyTable_.size()) keyTable_[keyIndex(a)] = i32(slot);
        defaultKeyTable_ = keyTable_;
        keyTableFilled_ = true;  // +0x10B0
    }

    if (Universe* universe = Universe::instance()) universe->saves().optionsApply();
    keyMappingSend();
}

const char* PlayerManager::keyName(i32 action) const {
    // 0x100017C0
    const size_t i = keyIndex(u32(action));
    const i32 slot = i < keyTable_.size() ? keyTable_[i] : -1;
    if (slot < 0) return "NONE";
    const char* name = keyLayout_ == 0 && slot < 128 ? kKeyNames[slot] : nullptr;

    return name ? name : "~TBL~";
}

i32 PlayerManager::keySlot(i32 action) const {
    const size_t at = keyIndex(u32(action));
    return at < keyTable_.size() ? keyTable_[at] : -1;
}

i32 PlayerManager::keyDefaultSlot(i32 action) const {
    const size_t at = keyIndex(u32(action));
    return at < defaultKeyTable_.size() ? defaultKeyTable_[at] : -1;
}

const char* PlayerManager::keySlotName(i32 slot) const {
    if (slot < 0) return "NONE";
    const char* name = keyLayout_ == 0 && slot < 128 ? kKeyNames[slot] : nullptr;
    return name ? name : "~TBL~";
}

bool PlayerManager::keyRemap(i32 action, i32 slot) {
    // 0x10001640 writes the current table's group + 4 and marks +0x429
    // dirty. The key tests and the name getter read this half. Keep the
    // slot-to-actions view used by readActions in step with that table.
    const size_t at = keyIndex(u32(action));
    if (at >= keyTable_.size() || slot < -1 || slot >= 128) return false;
    const i32 old = keyTable_[at];
    keyTable_[at] = slot;
    if (old >= 0 && old < i32(bindings_.size())) {
        auto& actions = bindings_[old];
        actions.erase(std::remove(actions.begin(), actions.end(), u32(action)), actions.end());
    }

    if (slot >= 0 && slot < i32(bindings_.size())) {
        auto& actions = bindings_[slot];
        if (std::find(actions.begin(), actions.end(), u32(action)) == actions.end()) actions.push_back(u32(action));
    }

    keyMappingSend();
    return true;
}

void PlayerManager::keyBindingsLoad(const std::vector<i32>& slots) {
    // 0x10001C30 copies 0x84 words from Options.keyBindings and replaces
    // invalid slots with the original half of the table. Thus a deleted
    // binding (-1) returns to its default after loading, as in the DLL.
    if (slots.size() != 0x84 || defaultKeyTable_.size() != 0x84) return;
    for (size_t i = 0; i < slots.size(); ++i) {
        const i32 slot = slots[i] < 0 || slots[i] > 128 ? defaultKeyTable_[i] : slots[i];
        if (slot == keyTable_[i]) continue;
        const i32 group = i32(i / 0x21), low = i32(i % 0x21);
        const u32 action = u32((group << 8) | low);
        if (slot >= 0 && slot < 128) keyRemap(i32(action), slot);
    }

    keyMappingSend();
}

std::vector<i32> PlayerManager::keyBindingsSave() const { return keyTable_; }

i32 PlayerManager::keySlotJustPressed() const {
    // 0x100013D0 scans the 128 table slots in order, from slot 0 (Escape: the remap's caller,
    // 0x101A8850, ignores it)
    for (i32 slot = 0; slot < 128; ++slot)
        if (slotKeyJustPressed(slot, false)) return slot;

    return -1;
}

void PlayerManager::keyMappingSend() const {
    // 0x10001E90
    static const char* const kNames[] = {"setKeyMappingEvent", "setGuideKeyMappingEvent", "setTuteKeyMappingEvent"};
    for (const KeyEvent& e : kKeyEvents)
        send(e.player, kNames[e.event], std::to_string(e.index), e.action < 0 ? std::string() : keyName(e.action));
}

i32 PlayerManager::padGroup(i32 type, i32 action) const {
    const std::vector<std::vector<u32>>* table = nullptr;
    size_t groups = 0;
    switch (type) {
        case 1:  // 0x1012C800: +0x8B0, 28 groups
            table = &padXbox360_;
            groups = 0x1C;
            break;
        case 2:
        case 3:  // 0x1012C770: +0xE80, 23 groups
            table = &padWiiUPaddle_;
            groups = 0x17;
            break;
        case 4:  // 0x1012F490: +0xA70, 25 groups
            table = &padWiiUDRC_;
            groups = 0x19;
            break;
        case 5:  // 0x1012F4E0: +0xD20, 22 groups
            table = &padWiiUMote_;
            groups = 0x16;
            break;
        default:
            return -1;
    }

    for (size_t g = 0; g < groups && g < table->size(); g++) {
        const std::vector<u32>& actions = (*table)[g];
        for (size_t i = actions.size(); i-- > 0;)
            if (actions[i] == u32(action)) return i32(g);
    }

    return -1;
}

void PlayerManager::initializeEventSend() {
    // 0x101990B0: vt+0x2C and +0x64 decide whether this player's pad is registered; its
    // platform glyph set is the Xbox option's 0 + 1. 0x10196F80 asks vt+0x20 for type 1's pad.
    i32 pad = g_io_Interface ? g_io_Interface->xboxPadIndex() : -1;
    if (pad < 0) pad = 0;

    // [I] T356: and the pad is the device last used (retail shows the keyboard's keys once the keyboard
    // has been used, though no code of the exe or the DLL clears a pad's in-use flag)
    const i32 platform = g_io_Interface && g_io_Interface->padExists(pad) && g_io_Interface->padInUse(pad) &&
                                 g_io_Interface->padLastUsed(pad)
                             ? options.controllerIcons + 1  // 0x101990B0, global +0x10D8
                             : 0;

    if (Player* p = slot(0)) {
        p->pad = pad;
        p->type = inputType_;  // (0x102DB210: the controller's player)
    }

    if (lastPlatform_ == platform && platformForced_ == 0) return;
    for (u32 player = 0; player < 10; player++) send(player, "setInitalizeEvent", std::to_string(platform), "0");
    lastPlatform_ = platform;
    platformForced_ = 0;
}

void PlayerManager::mouseRecentre() const {
    // 0x10004500: with +0x428, and the display's window (lynutils::DisplayInterface vt+0x44) the
    // active one (GetActiveWindow), the cursor put at the window rectangle's centre (SetCursorPos)
    if (!mouseHeld_ || !g_io_Interface || !g_io_Interface->windowActive()) return;
    g_io_Interface->cursorCentre();
}

// The Xbox 360 groups built by 0x10005210 from Mng_Player's m_PadMapping_Xbox360Pad. The
// per-group actions remain data: PlayerManager reads the 28 lists from that reflection table.
namespace {
// The Xbox table's groups 20 and 21 (0x10005210: cases 0x14 and 0x15) and their threshold (+0x10,
// 0x3F000000)
constexpr u32 kShortTriggerGroup = 20, kLongTriggerGroup = 21;
constexpr f32 kTriggerLong = 0.5f;
}  // namespace

void PlayerManager::readPadActions(f32 dt) {
    io::Interface* io = g_io_Interface;
    const i32 pad = player_.pad;
    if (triggerPress_.empty()) triggerPressMake();
    if (!io || !io->windowActive() || !io->padExists(pad)) {
        padGroupHeld_.fill(false);
        triggerPressApply();  // (their reads don't depend on a pad)
        listenersUpdate(dt);  // (the updates read io with their own window test)
        return;
    }

    const auto button = [&](u32 mask) { return io->padHeld(pad, mask); };
    const bool rt = button(0x80);

    // Groups 23 and 24, the double presses: read as their update left them (0x10004DB0 held: the
    // button held while pressed twice; 0x100057F0 changed: the button just pressed at that update
    // and pressed twice; a release isn't a change), before this frame's update. The DLL's readers
    // of their actions are the inventory's (13, 14, 0x117, 0x118 in 0x101FA990), which the DRC
    // manager runs from the AI manager before the actor's controller updates the bindings, so they
    // see the second press a frame after the single press's own (11, 12, 0x115, 0x116: groups 11
    // and 9, read live) and the hotkeys' first-wins loop reaches quick slot 3 / 4 then. The engine's
    // applications read the actions of the last controlInput, the buttons too (docs/deviations.md
    // T265), so the double press read before its update keeps that frame between them
    std::array<bool, 2> doubleHeld{}, doubleChanged{};
    for (size_t i = 0; i < 2; i++) {
        const DoublePress& d = dpadDouble_[i];
        doubleHeld[i] = button(d.mask) && d.active;
        doubleChanged[i] = d.justPressed && d.active;
    }

    Gear::Vec3 left{}, right{};
    io->padStick(&left, pad, 0);
    io->padStick(&right, pad, 1);
    for (size_t group = 0; group < 28 && group < padXbox360_.size(); group++) {
        bool down = false;
        switch (group) {
            case 0:
                down = button(0x1);
                break;       // A
            case 1:
                down = button(0x2);
                break;       // B
            case 2:
                down = button(0x4);
                break;       // X
            case 3:
                down = button(0x8);
                break;       // Y
            case 4:
                down = button(0x100);
                break;     // Back
            case 5:
                down = button(0x200);
                break;     // Start
            case 6:
                down = button(0x400);
                break;     // left stick click (0x10004B00)
            case 7:
                down = button(0x800);
                break;     // right stick click
            case 8:
                down = button(0x1000);
                break;    // D-pad up
            case 9:
                down = button(0x2000);
                break;    // right
            case 10:
                down = button(0x4000);
                break;   // down
            case 11:
                down = button(0x8000);
                break;   // left
            case 12:
                down = button(0x10000);
                break;  // Gear button 9, absent on XInput
            case 13:
                down = button(0x10);
                break;     // LB
            case 14:
                down = button(0x20);
                break;     // RB
            case 15:
                down = button(0x40);
                break;     // LT
            case 16:
                down = rt;
                break;               // RT
            case 17:
                down = left.x != 0 || left.y != 0;
                break;
            case 18:
                down = right.x != 0 || right.y != 0;
                break;
            case 19:
                down = button(0x10) && button(0x20);
                break;    // LB + RB (0x10004D50)
            case 20:
            case 21:  // the trigger presses: their listeners' state (triggerPressApply)
                padGroupHeld_[group] = false;
                continue;
            case 22:
                down = rt || button(0x800);
                break;             // 0x10004B80's two alternatives
            case 23:
                down = doubleHeld[0];
                break;
            case 24:
                down = doubleHeld[1];
                break;
            case 25:
                down = button(0x40) && button(0x1000);
                break; // LT + up
            case 26:
                down = button(0x40) && button(0x4000);
                break; // LT + down
            case 27:
                break;                                        // mask 0
        }

        bool changed = down != padGroupHeld_[group];
        if (group == 23 || group == 24) changed = doubleChanged[group - 23];  // (0x100057F0)
        padGroupHeld_[group] = down;
        for (u32 action : padXbox360_[group]) {
            // The menus' actions (0x100..0x120: B 0x119 and Back 0x11A the screens' close, A 0x103,
            // X 0x101, Y 0x106, LB / RB 0x11B / 0x11C, ...) take the group's binding into the same
            // condition as their keys (0x10005210; read by 0x10007220 in the menus' set)
            if (action - 0x100 < 0x21) {
                if (down) menuHeld_[action - 0x100] = menuPadHeld_[action - 0x100] = true;
                if (changed) menuChanged_[action - 0x100] = menuPadChanged_[action - 0x100] = true;
            }

            // The group-2 actions (0x200..0x208: A, B, up, down, right, left, Start) are conditions
            // of the same kind (0x10005210): the notebook's popup scrolls with up and down (0x202,
            // 0x203, 0x1021B700)
            if (action - 0x200 < 0x21) {
                if (down) group2Held_[action - 0x200] = true;
                if (changed) group2Changed_[action - 0x200] = true;
            }

            if (action >= action::kCount) continue;
            if (down) held_[action] = true;
            if (down && group <= 16) padButtonHeld_[action] = true;
            if (changed) changed_[action] = true;
        }
    }

    triggerPressApply();

    // The listeners' updates at the controller's update's end (0x10197FE0: each one's vt+0x2C)
    listenersUpdate(dt);
}

void PlayerManager::triggerPressApply() {
    // Groups 20 and 21, the trigger presses, read as their update left them, like the double
    // presses (readPadActions): the short press's held test 0x10005070 (the result with a time past
    // 0) and changed test 0x10005A50 (the result, so for the two frames the result stays set); the
    // long press's 0x10004FC0 (a time past 0.5 s, or its action's key held) and 0x10005940 (its
    // action's key just pressed or released, or the result). Each action has its binding; the read
    // doesn't depend on a pad
    for (const TriggerPress& t : triggerPress_) {
        bool down = false, changed = false;
        if (t.group == kShortTriggerGroup) {
            down = t.result && 0 < t.timer;
            changed = t.result;
        } else {
            down = kTriggerLong < t.timer || actionKeyHeld(t.action);
            changed = actionKeyChanged(t.action) || t.result;
        }

        padGroupHeld_[t.group] = padGroupHeld_[t.group] || down;
        const u32 action = t.action;
        if (action - 0x100 < 0x21) {
            if (down) menuHeld_[action - 0x100] = menuPadHeld_[action - 0x100] = true;
            if (changed) menuChanged_[action - 0x100] = menuPadChanged_[action - 0x100] = true;
        }

        if (action - 0x200 < 0x21) {
            if (down) group2Held_[action - 0x200] = true;
            if (changed) group2Changed_[action - 0x200] = true;
        }

        if (action >= action::kCount) continue;
        if (down) held_[action] = true;
        if (changed) changed_[action] = true;
    }
}

void PlayerManager::actionSetSet(i32 set) {
    // 0x10196A90
    if (actionSet_ == set) return;
    actionSet_ = set;

    // vt+0x24 of the bindings that keep a history: 0x10005B40 (the double presses: timer, waiting,
    // pressed twice and the just-pressed flag cleared) and 0x10005B60 (the trigger's short and long
    // presses: timer and result cleared)
    for (DoublePress& d : dpadDouble_) {
        d.timer = 0;
        d.waiting = false;
        d.active = false;
        d.justPressed = false;
    }

    // 0x10005B60: the trigger presses' timer and result cleared
    for (TriggerPress& t : triggerPress_) {
        t.timer = 0;
        t.result = false;
    }
}

void PlayerManager::doublePressUpdate(f32 dt) {
    // 0x10005B80 for groups 23 and 24 (io::Interface +0xA4 just pressed, +0xA8 just released; the
    // window's test is the reads', not the update's)
    io::Interface* io = g_io_Interface;
    if (!io) return;
    for (DoublePress& d : dpadDouble_) {
        d.justPressed = io->padJustPressed(player_.pad, d.mask);
        if (d.active) {
            if (io->padJustReleased(player_.pad, d.mask)) d.waiting = d.active = false;
            continue;
        }

        if (!d.waiting) {
            if (d.justPressed) d.waiting = true;
            continue;
        }

        d.timer += dt;  // (TIME_GetDT)
        if (d.window < d.timer) {
            d.timer = 0;
            d.waiting = false;
        } else if (d.justPressed) {
            d.timer = 0;
            d.active = true;
        }
    }
}

i32 PlayerManager::padBindingGroup(u32 action) const {
    // 0x102D90A0: the groups in order, an action's binding is the first one's that lists it (the
    // later groups find it set already)
    for (size_t g = 0; g < padXbox360_.size(); g++)
        for (u32 a : padXbox360_[g])
            if (a == action) return i32(g);

    return -1;
}

void PlayerManager::triggerPressMake() {
    // 0x102D90A0 makes a binding per action (vt+0x94: 0x10004BA0 for group 20, 0x10004B40 for
    // group 21), each one a listener (0x10197D40: vt+0x28 true puts it in the list at +0x240)
    for (u32 group : {kShortTriggerGroup, kLongTriggerGroup}) {
        if (group >= padXbox360_.size()) continue;
        for (u32 action : padXbox360_[group])
            if (padBindingGroup(action) == i32(group)) triggerPress_.push_back({group, action, 0, false});
    }
}

bool PlayerManager::keyBypassed(u32 action) const {
    // A short trigger press reads no key in its held and changed tests (0x10005070, 0x10005A50): its
    // action's key only feeds its timer (0x10005CC0 -> 0x10004E00 -> 0x10001A80)
    return padBindingGroup(action) == i32(kShortTriggerGroup);
}

void PlayerManager::listenersUpdate(f32 dt) {
    // 0x10197FE0's end: every listener's vt+0x2C(controller, pad); the listeners are independent
    // of each other, so the list's order (the bindings' creation order) does not show
    triggerPressUpdate(dt);
    doublePressUpdate(dt);
}

void PlayerManager::triggerPressUpdate(f32 dt) {
    io::Interface* io = g_io_Interface;

    // The binding's button part (0x10004E00 -> 0x10001A80): its action's key or the pad's button
    // 0x80 (RT), read only while the game's window is the active one
    const bool windowActive = io && io->windowActive();
    for (TriggerPress& t : triggerPress_) {
        const bool held = windowActive && (actionKeyHeld(t.action) || io->padHeld(player_.pad, 0x80));
        if (t.group == kShortTriggerGroup) {
            // 0x10005CC0: held, the time counted; let go within the threshold, the result set (the
            // time kept); the result seen for a frame, then the time cleared, then the result taken back
            if (!t.result) {
                if (held) {
                    t.timer = dt + t.timer;  // (TIME_GetDT)
                    continue;
                }

                if (0 < t.timer && t.timer <= kTriggerLong) {
                    t.result = true;
                    continue;
                }
            } else if (t.timer <= 0) {
                t.result = false;
                continue;
            }

            t.timer = 0;
        } else {
            // 0x10005C30: the result is set in the update that takes the time past the threshold,
            // or that finds the button let go after it was passed
            t.result = false;
            if (held) {
                if (t.timer <= kTriggerLong && kTriggerLong < dt + t.timer) t.result = true;
                t.timer = dt + t.timer;
                continue;
            }

            if (kTriggerLong < t.timer) t.result = true;
            t.timer = 0;
        }
    }
}

// rabbids::PlayerManager's touch: the controller's (+0x2C68..+0x33A8, +0x29) and its 128 zones
// (+0x254): on PC the mouse's left button through the game flow (0x1019EFF0 -> 0x10199460), turned
// into the frame's events by the controller's update (0x10197FE0), with the pointer (vt+0x90:
// 0x101991C0 -> 0x10198190, its "+" in STR's viewport 3) and the zones it's in (0x10199200).
// docs/gameplay/inventory.md 9.4.
namespace {

f32 touchLength(const Gear::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// 0x1019A060: the game manager's DRC manager's m_DRCTouch_ClickMaxDistance (+0x50)
f32 clickMaxDistance() {
    const DRCManager* drc = DRCManager::instance();
    return drc ? drc->clickMaxDistance() : 0.0f;
}

// With the game manager, its 0x10288D60 (the inputs not locked by a cinematic)
bool inputsRead() {
    const GameManager* gm = GameManager::instance();
    return !gm || gm->stickRead();
}

}  // namespace

void PlayerManager::touchMouse(f32 x, f32 y, i32 event) {
    // 0x10199460: with the players list, for a controller other than the GamePad's (+0x2C54 != 4)
    if (inputType_ == 4) return;
    Touch& t = touch_;
    const bool owned = player_.controller == this;  // 0x102DB210: the game player of this controller
    const Gear::Vec3 at{x, y, 0};

    if (event == 0) {
        // Pressed: unless a press is pending (0x200), pressed and held (0x600), the press's and the
        // last move's positions here, the time and the depths 0, touching
        if (t.flags & 0x200) return;
        t.flags |= 0x600;
        t.start = at;
        t.last = at;
        t.time = 0;
        t.down = true;
    } else if (event == 1) {
        // Released: held off, released (0x800), not touching; with its game player, a tap (0x100)
        // when the press moved less than the click distance
        t.flags = (t.flags & ~0x400u) | 0x800;
        t.down = false;
        if (!owned) return;
        const Gear::Vec3 d{t.last.x - t.start.x, t.last.y - t.start.y, t.last.z - t.start.z};
        if (touchLength(d) < clickMaxDistance()) t.flags |= 0x100;

        return;
    } else if (event == 8 && t.down && !g_AIFunctionTable->IO_MouseButtonPressed(1)) {
        // [I, T285] The host can consume the release while the play update is paused.
        // Release the pending touch without generating a click on the current UI.
        t.flags = (t.flags & ~0x600u) | 0x800;
        t.down = false;
    } else if (!t.down) {
        // Neither, not touching: a hover (0x2000) when the mouse moved while it isn't held
        // (0x10001BA0: the keyboard input's +0x428 clear)
        if (event == 8 && !mouseHeld_) {
            Gear::Vec3 move{};
            g_AIFunctionTable->IO_MouseMove(&move);
            if (move.x != 0 || move.y != 0) t.flags |= 0x2000;
        }
    } else {
        // Neither, touching: the time; a move (0x21400), past 0.05 from the press 0x40; the move's
        // delta x3 (+0x338C), the last move here
        t.time += g_AIFunctionTable->TIME_GetDT();
        if (event != 8) return;
        t.flags |= 0x21400;
        const Gear::Vec3 d{t.start.x - x, t.start.y - y, t.start.z};
        if (0.05f < touchLength(d)) t.flags |= 0x40;
        t.delta = {(x - t.last.x) * 3.0f, (y - t.last.y) * 3.0f, -t.last.z * 3.0f};
        t.last = at;
    }

    t.position = at;  // +0x2C68
}

u32 PlayerManager::zoneAdd(f32 x0, f32 y0, f32 x1, f32 y1) {
    // 0x10196AF0: the first free zone, a rectangle (shape 0), its centre, its state cleared
    for (u32 i = 0; i < kZones; i++) {
        TouchZone& z = touch_.zones[i];
        if (!z.free) continue;
        z = TouchZone{};
        z.free = false;
        z.shape = 0;
        z.x0 = x0;
        z.y0 = y0;
        z.x1 = x1;
        z.y1 = y1;
        z.centre = {(x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0};

        return i;
    }

    // All 128 taken: the caller keeps 0xFFFF as its zone, which nothing is ever in (the mouse then
    // reaches none of the GamePad applications). A controller made afresh with each actor (below)
    // can't run out; this says so if one ever does. [diagnostic, not the exe's; docs/known-bugs.md]
    static u32 reported = 0;
    if (reported++ < 3)
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9009,
                       "rabbids::PlayerManager: all %u touch zones are in use: the mouse won't answer", kZones);

    return 0xFFFF;
}

void PlayerManager::controllerRenew() {
    // 0x102DC1D0 (the actor's making, createPlayer) -> 0x102D90A0 -> 0x1019A870: the game player's
    // controller is a new object (operator new 0x33B0, its zones all free by its constructor, no
    // touch, the action set 0, 0x10196A90(0)) each time an actor is made, and the old one is
    // deleted. The port's controller is the manager itself, so the state of that object is
    // made again here: the touch and its 128 zones. The GamePad applications forget their zones with
    // their own resets (the manager's 0x102AFD30, the inventory's 0x101FF8C0: "forgets them
    // without freeing them", which the old controller's deletion made good), which the world's reinit runs
    // before the next actor; before this, the zones those resets forgot stayed taken for good
    // (nine a reinit, 128 in all: docs/known-bugs.md, the mouse on the GamePad's screen)
    touch_ = Touch{};

    // The constructor (0x10196727) sets the platform sent (+0x2C5C) and the forced resend (+0x2C60)
    // to -1: the new controller's first update (0x101990B0) sends the platform to the movies again
    lastPlatform_ = platformForced_ = -1;
    actionSetSet(0);  // 0x10196A90(0)
}

void PlayerManager::zoneRemove(u32 zone) {
    // 0x10196BE0: its state cleared, free (+0x2A6), its rectangle and centre zero (no bound test)
    if (zone >= kZones) return;
    touch_.zones[zone] = TouchZone{};
}

void PlayerManager::zoneMove(u32 zone, f32 x0, f32 y0, f32 x1, f32 y1) {
    // 0x10197DE0
    if (zone >= kZones) return;
    TouchZone& z = touch_.zones[zone];
    z.x0 = x0;
    z.y0 = y0;
    z.x1 = x1;
    z.y1 = y1;
    z.centre = {(x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0};
}

bool PlayerManager::zonePressed(u32 zone) const {
    // 0x101CEFE0
    if (zone >= kZones || touch_.zones[zone].free || !inputsRead()) return false;
    return touch_.zones[zone].pressed;
}

bool PlayerManager::zoneHeld(u32 zone) const {
    // 0x10196F30
    if (zone >= kZones || touch_.zones[zone].free || !inputsRead()) return false;
    return touch_.zones[zone].held;
}

bool PlayerManager::zoneReleased(u32 zone) const {
    // 0x101D3560
    if (zone >= kZones || touch_.zones[zone].free || !inputsRead()) return false;
    return touch_.zones[zone].released;
}

bool PlayerManager::zoneStartInside(u32 zone) const {
    // 0x10196CC0
    if (zone >= kZones) return false;
    const TouchZone& z = touch_.zones[zone];
    return z.x0 < touch_.start.x && touch_.start.x < z.x1 && z.y0 < touch_.start.y && touch_.start.y < z.y1;
}

namespace {
Gear::Vec3 onScreen(const Gear::Vec3& p) {
    // 0x10196D20's: (p - the views manager's main view origin +0x44 / +0x48) / its scale +0x38
    const ViewportManager* views = ViewportManager::instance();
    if (!views) return {p.x, p.y, 0};
    const f32 inverse = 1.0f / views->mainScale();

    return {(p.x - views->mainOrigin(0)) * inverse, (p.y - views->mainOrigin(1)) * inverse, 0};
}
}  // namespace

Gear::Vec3 PlayerManager::touchScreen() const { return onScreen(touch_.position); }    // 0x10196D20
Gear::Vec3 PlayerManager::touchScreenStart() const { return onScreen(touch_.start); }  // 0x10196D90
Gear::Vec3 PlayerManager::touchScreenLast() const { return onScreen(touch_.last); }    // 0x10196E00

void PlayerManager::touchUpdate(f32 dt) {
    // 0x10197FE0's part after the platform and the gyro: last frame's events dropped (& 0xFFFBFF13);
    // in the GamePad applications' set 3 every touch event dropped (& 0xFFECC0E7) and no pointer;
    // else the raw events turned into the frame's, then the pointer (vt+0x90); then the zones
    u32& f = touch_.flags;
    f &= 0xFFFBFF13u;
    if (actionSet_ == 3) {
        f &= 0xFFECC0E7u;
    } else {
        if (f & 0x200) f = (f & ~0x200u) | 0x18;
        if (f & 0x400) f = (f & ~0x400u) | 0x10;
        if (f & 0x800) f = (f & ~0x810u) | 0x20;
        if (f & 0x100) f = (f & ~0x100u) | 4;
        if (f & 0x100000) f = (f & ~0x100000u) | 0x40000;
        if (f & 0x1000) f = (f & ~0x1000u) | 0x40;
        if (f & 0x2000) f = (f & ~0x2000u) | 0x80;
        if (f & 0x20000) f = (f & ~0x20000u) | 0x10000;
        pointerUpdate(dt);
    }

    zonesUpdate();
    // (Then the controller's listeners, vt+0x2C each: listenersUpdate, at the end of readPadActions, which
    // the controller's control read runs before this: [I] their place between the two, T156)
}

namespace {
// The pad's binding of an action for a controller of type 1 (0x102D90A0: each action bound to the
// first Xbox group that lists it; action 0x100 to the pad's button 0x800 whatever the table, its
// binding 0x1034E034)
i32 padGroupOf(const std::vector<std::vector<u32>>& groups, u32 action) {
    for (size_t g = 0; g < groups.size(); g++)
        for (u32 a : groups[g])
            if (a == action) return i32(g);
    return -1;
}
}  // namespace

bool PlayerManager::pointerInputUsed() const {
    // 0x10197080: with a pad (+4), outside a cinematic's lock and in the menus' set (each action's
    // set test), the pad's stick bindings of 0x110, 0x107, 0x108 past 0.45, or its bindings of 0x100
    // (the button 0x800) .. 0x106, 0x109, 0x115 .. 0x11E held. [I] The sets' enabled masks are taken
    // as on (T81)
    io::Interface* io = g_io_Interface;
    if (!io || !io->padExists(player_.pad) || actionSet_ != 1 || !inputsRead()) return false;
    for (u32 action : {0x110u, 0x107u, 0x108u}) {
        const i32 g = padGroupOf(padXbox360_, action);
        if (g != 17 && g != 18) continue;  // (a stick's group: 0x10004EA0's value)
        Gear::Vec3 v{};
        io->padStick(&v, player_.pad, g == 17 ? 0 : 1);
        if (0.45f < touchLength(v)) return true;
    }

    if (io->padHeld(player_.pad, 0x800)) return true;  // 0x100
    for (u32 action = 0x101; action <= 0x11E; action++) {
        if ((action > 0x106 && action < 0x109) || (action > 0x109 && action < 0x115)) continue;
        const i32 g = padGroupOf(padXbox360_, action);
        if (0 <= g && g < i32(padGroupHeld_.size()) && padGroupHeld_[size_t(g)]) return true;
    }

    return false;
}

void PlayerManager::pointerUpdate(f32 dt) {
    // 0x10198190 (from 0x101991C0, its position into +0x2C68), for its game player's controller with
    // the GamePad flag (+0x25); (the second argument taken as 0: the click distance the DRC
    // manager's)
    Touch& t = touch_;
    Player& gp = player_;
    if (gp.controller != this || !gp.drc) return;
    const f32 click = clickMaxDistance();
    io::Interface* io = g_io_Interface;
    const i32 pad = gp.pad;  // +4: on PC the Xbox pad's index, 0 without one (0x10004BE0)
    const bool padThere = io && pad != -1 && io->padExists(pad);

    // The bindings' tests (vt+0x1C held, vt+0x20 changed): action 0x100's, the pad's button 0x800
    // (0x102D90A0 binds it for every type, binding 0x1034E034), action 7's the first Xbox group
    // listing it (+0x48: none when no group does)
    const auto pointerHeld = [&] { return padThere && io->padHeld(pad, 0x800); };
    const auto pointerChanged = [&] {
        return padThere && (io->padJustPressed(pad, 0x800) || io->padJustReleased(pad, 0x800));
    };

    const i32 aimGroup = padGroupOf(padXbox360_, 7);
    const bool aimBound = aimGroup >= 0;
    const bool aimHeld =
        padThere && aimBound && aimGroup < i32(padGroupHeld_.size()) && padGroupHeld_[size_t(aimGroup)];
    const Gear::Vec3 pos = t.position;
    const Gear::Vec3 last0 = t.last;
    bool released = false, pressed = false, held = false;

    if (t.down) {
        t.flags |= 0x10000;
        released = (t.flags & 0x20) != 0;
        pressed = (t.flags & 8) != 0;
        held = (t.flags & 0x10) != 0;
        t.time += dt;
    }

    bool end = false;  // (goto LAB_101986fe)
    bool pointer = false;  // local_5
    if (pad == -1 || !inputsRead() || actionSet_ != 1) {
        // (LAB_1019835c: on only while touching; the sets' enabled masks taken as on, T81)
        if (!t.down) end = true;
    } else {
        pointer = pointerHeld();
    }

    if (!end) {
        const bool aim = pad != -1 && aimBound && aimHeld;  // local_6
        if ((pointer && aim) || held || pressed) {
            if (!pointerChanged() && !pressed) {
                // A move while pressed: the time, past the click distance 0x40, the delta x3
                if (t.flags & 0x8000) {
                    end = true;
                } else {
                    t.flags |= 0x21400;
                    t.time += dt;
                    const Gear::Vec3 d{t.start.x - pos.x, t.start.y - pos.y, t.start.z - pos.z};
                    if (click < touchLength(d)) t.flags |= 0x40;
                    t.delta = {(pos.x - last0.x) * 3.0f, (pos.y - last0.y) * 3.0f, (pos.z - last0.z) * 3.0f};
                }
            } else if (!(t.flags & 0x4000)) {
                // A press without the input map's user flag 0x4000 (nothing sets it on PC): the views
                // manager's display bits 1-2 at least 1 (+0x8C), its layout, and 0x8000 (used)
                if (ViewportManager* views = ViewportManager::instance()) {
                    u32 bits = (views->flags >> 1) & 3;
                    if (bits == 0) bits = 1;
                    views->flags = (views->flags & ~6u) | (bits << 1);
                    views->layout();
                }

                t.flags |= 0x8000;
                end = true;
            } else if (t.flags & 0x8000) {
                end = true;
            } else {
                t.flags |= 0x200;
                t.time = 0;
                t.start = pos;
            }

            if (!end) t.last = pos;
            end = true;
        }

        if (!end) {
            // A release (the touch's, or the pad's pointer button changing with action 7 held): a
            // tap (4) when it moved less than the click distance, 0x100, the double tap's 0x80000
            if (released || (aim && pointerChanged())) {
                if (!(t.flags & 0x8000)) {
                    t.flags |= 0x800;
                    const Gear::Vec3 d{t.start.x - t.last.x, t.start.y - t.last.y, t.start.z - t.last.z};
                    if (!(t.flags & 0x40) && touchLength(d) < click) t.flags |= 4;
                    t.flags |= 0x100;
                    if (!(t.flags & 0x80000))
                        t.flags |= 0x80000;
                    else
                        t.flags = (t.flags & ~0x80000u) | 0x100100;
                    t.tapTime = 0;
                }

                t.flags &= ~0x8000u;
            }

            if (!t.down) t.flags &= ~0x10000u;
        }
    }

    // (LAB_101986fe) The double tap's window: 0.35 s
    if (t.flags & 0x80000) {
        if (t.tapTime <= 0.35f)
            t.tapTime += dt;
        else
            t.flags &= ~0x80000u;
    }

    // The pointer: shown once a hover or a move came (0xC0) until the pad's menu input is used
    // (0x10197080); none while the current GamePad application is the sniper's or 0x13 (0x102ABE70)
    // when the views manager's GamePad view (kind 2) has a player (0x102DF690)
    bool draw = true;
    i32 viewPlayer = -1;
    if (const ViewportManager* views = ViewportManager::instance())
        for (const View& v : views->views())
            if (v.kind == 2) {
                viewPlayer = v.player;
                break;
            }
    if (viewPlayer != -1)
        if (const DRCManager* drc = DRCManager::instance()) draw = !drc->pointerHidden();
    if (!t.cursor) {
        if (t.flags & 0xC0) t.cursor = true;
    } else if (pointerInputUsed()) {
        t.cursor = false;
    }

    if (!t.cursor) draw = false;

    // STR's "+" at the position less (0.009, 0.037) in viewport 3 (option 0x3727C5AC)
    const Gear::Vec3 at{pos.x - 0.009f, pos.y - 0.037f, 0};
    if (!(t.flags & 0x4000) && !t.down) {
        // Not touching: white; the tap (4) and 0x40000 dropped
        if (draw) g_AIFunctionTable->STR_DisplayViewport_W(u"/CFFFFFFFF/+", &at, 0x3727C5AC, 3);
        t.flags &= 0xFFFBFFFBu;
        return;
    }

    // Touching: the pad pointer's tap (action 7 held, the button just let go) as the tap flag
    // (0x100) of the GamePad view's player's controller, or this one's without a player; the "+" in
    // /CFF0000FF/ while pressed, held or released
    const bool padTap = pad != -1 && aimBound && aimHeld && !pointerHeld() && pointerChanged();
    if (viewPlayer == -1) {
        t.flags = (t.flags & ~0x100u) | (padTap ? 0x100u : 0u);
    } else if (padTap) {
        if (Player* p = player(u32(viewPlayer)); p && p->controller) p->controller->touch_.flags |= 0x100;
    }

    const bool marked = (t.flags & 0x10) || (t.flags & 8) || (t.flags & 0x20);
    if (draw) g_AIFunctionTable->STR_DisplayViewport_W(marked ? u"/CFF0000FF/+" : u"/CFFFFFFFF/+", &at, 0x3727C5AC, 3);
}

void PlayerManager::zonesUpdate() {
    // 0x10199200 (+0x2C68): every zone in use cleared, then, the position in it (a rectangle's inside,
    // its edges out), its state from the frame's flags
    const f32 x = touch_.position.x, y = touch_.position.y;
    const u32 f = touch_.flags;
    for (TouchZone& z : touch_.zones) {
        if (z.free) continue;
        z.touching = z.pressed = z.held = z.released = z.tapped = z.moved = z.flag18 = false;
        bool inside = false;
        if (z.shape == 0) inside = z.x0 < x && x < z.x1 && z.y0 < y && y < z.y1;
        if (!inside) continue;
        z.touching = (f >> 16) & 1;
        z.pressed = (f >> 3) & 1;
        if (f & 0x10) z.held = true;
        z.released = (f >> 5) & 1;
        z.tapped = (f >> 2) & 1;
        z.flag18 = (f >> 18) & 1;
        z.moved = (f >> 6) & 1;
    }
}

}  // namespace Rabbids
