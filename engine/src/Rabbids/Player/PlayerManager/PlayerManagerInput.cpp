#include <algorithm>
#include <string>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Gear/Logging/Log.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Camera/ViewportManager.h"

// PlayerManagerInput.cpp: the controller side of rabbids::PlayerManager (Mng_Player.obj), the part of the class that
// turns keys, pads and the mouse into the frame's actions. Three parts, in this order:
//   keys:  the keyboard's action table (key slot per action), the keys' names the HUD's movies show, the events that
//          send them to FIRe's movies (0x10001E90), the platform's glyph set sent to the movies (0x101990B0)
//   pad:   the pads' button groups read into the held / changed arrays of the actions (0x10005210's groups), the
//          trigger presses (groups 20 and 21) and the d-pad double presses (groups 23 and 24)
//   touch: the controller's touch (the mouse's left button on PC), its pointer and its 128 zones
// The table of the keys and the pads is the DLL's data; the logic is recovered code (addresses on each function).
// Specified in docs/formats/fire.md 6 and 7.1 (the movies' key names and icons), docs/player.md (PC controls) and
// docs/gameplay/inventory.md 9.4 (the touch).
// Was: player_manager_keys.cpp, player_manager_pad.cpp, player_manager_touch.cpp

namespace Rabbids {

// rabbids::PlayerManager: the keyboard's action table and the keys' names the HUD's movies show
// (docs/formats/fire.md 6), the pads' tables the HUD's icons come from (7.1), and the platform
// the movies draw their buttons for.
namespace {

// The key table's shape (0x100016A0, 0x10001C30): 4 groups (0 the gameplay's, 1 the menus', 2 and 3 the other
// sets') of 0x21 entries, each the key slot of one action, -1 for none
constexpr i32 kKeyGroups = 4;
constexpr i32 kKeyGroupSize = 0x21;
constexpr size_t kKeyTableSize = size_t(kKeyGroups) * kKeyGroupSize;  // 0x84 words

// The key slots (the values of the table: the index into kKeyNames)
constexpr i32 kKeySlots = 128;

// An action id of the bindings' lists that stands for no action
constexpr u32 kNoAction = 0xFFFFFFFFu;

// An action id is its group (the high bytes) and its entry (the low byte)
constexpr u32 kActionLowByte = 0xFF;
constexpr u32 kActionGroupBits = 0xFFFFFF00u;
constexpr u32 kActionGroupShift = 8;

// 0x100016A0's group arithmetic: the top bit of the action (31) and the bits above the low byte (24)
constexpr i32 kTopBit = 0x1F;
constexpr i32 kBitsAboveLowByte = 0x18;

// The players the HUD's movies are sent the platform for (0x101990B0: a loop of 10) [I]: the count's meaning
// (the movies' player slots) isn't traced
constexpr u32 kMoviePlayers = 10;

// The keys' names by slot (DLL 0x10355200), layout 0 (the US keyboard; the layouts 1-7 the
// keyboard's Windows layout picks, 0x10001C90, aren't here [I]: docs/deviations.md T35).
// The slots, in order: 0 Esc, 1..12 F1..F12, 13..16 the arrows (up, down, left, right), 17 PrintScreen,
// 18 ScrollLock, 19 Pause/Break, 20 the tilde, 21 minus, 22 equals, 23 Backspace, 24 Insert, 25 Home,
// 26 PageUp, 27 PageDown, 28 Delete, 29 End, 30 Tab, 31 CapsLock, 32..33 left / right Shift, 34..35 left / right
// Ctrl, 36..37 left / right Alt, 38..47 the digits 1..9 and 0, 48..73 the letters A..Z, 74 [, 75 ], 76 ;,
// 77 ', 78 comma, 79 period, 80 /, 81 \, 82 space, 83..92 the keypad's digits 1..9 and 0, 93 keypad -,
// 94 keypad +, 95 keypad ., 96 keypad /, 97 NumLock, 98 keypad *, 99 keypad Enter, 100 /, 101 Enter,
// 102 Mouse, 103..105 the left / middle / right mouse buttons, 106..107 the wheel up / down,
// 108..117 "MOUSE BUTTON 1" .. "MOUSE BUTTON 10", 118..127 "non US-101 (1)" .. "(10)" (the keys of a
// non US-101 keyboard)
constexpr const char* kKeyNames[kKeySlots] = {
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
    if (action & kActionGroupBits) {
        i32 bit = kTopBit;
        while (!(action >> bit)) bit--;
        group = kBitsAboveLowByte - (kTopBit - bit);
    }

    return size_t(group) * kKeyGroupSize + (action & kActionLowByte);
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

// The rows are {player, event, index, action}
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
void send(u32 player, const char* event, const std::string& firstArgument, const std::string& secondArgument) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* args[2] = {firstArgument.c_str(), secondArgument.c_str()};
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
        keyTable_.assign(kKeyTableSize, -1);
        for (size_t slot = 0; slot < bindings_.size() && slot < kKeySlots; slot++)
            for (u32 action : bindings_[slot])
                if (action != kNoAction && keyIndex(action) < keyTable_.size()) keyTable_[keyIndex(action)] = i32(slot);
        defaultKeyTable_ = keyTable_;
        keyTableFilled_ = true;  // +0x10B0
    }

    if (Universe* universe = Universe::instance()) universe->saves().optionsApply();
    keyMappingSend();
}

const char* PlayerManager::keyName(i32 action) const {
    // 0x100017C0
    const size_t index = keyIndex(u32(action));
    const i32 slot = index < keyTable_.size() ? keyTable_[index] : -1;
    if (slot < 0) return "NONE";
    const char* name = keyLayout_ == 0 && slot < kKeySlots ? kKeyNames[slot] : nullptr;

    return name ? name : "~TBL~";
}

i32 PlayerManager::keySlot(i32 action) const {
    const size_t index = keyIndex(u32(action));
    return index < keyTable_.size() ? keyTable_[index] : -1;
}

i32 PlayerManager::keyDefaultSlot(i32 action) const {
    const size_t index = keyIndex(u32(action));
    return index < defaultKeyTable_.size() ? defaultKeyTable_[index] : -1;
}

const char* PlayerManager::keySlotName(i32 slot) const {
    if (slot < 0) return "NONE";
    const char* name = keyLayout_ == 0 && slot < kKeySlots ? kKeyNames[slot] : nullptr;
    return name ? name : "~TBL~";
}

bool PlayerManager::keyRemap(i32 action, i32 slot) {
    // 0x10001640 writes the current table's group + 4 and marks +0x429
    // dirty. The key tests and the name getter read this half. Keep the
    // slot-to-actions view used by readActions in step with that table.
    const size_t index = keyIndex(u32(action));
    if (index >= keyTable_.size() || slot < -1 || slot >= kKeySlots) return false;
    const i32 oldSlot = keyTable_[index];
    keyTable_[index] = slot;
    if (oldSlot >= 0 && oldSlot < i32(bindings_.size())) {
        auto& actions = bindings_[oldSlot];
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
    if (slots.size() != kKeyTableSize || defaultKeyTable_.size() != kKeyTableSize) return;
    for (size_t index = 0; index < slots.size(); ++index) {
        const i32 slot = slots[index] < 0 || slots[index] > kKeySlots ? defaultKeyTable_[index] : slots[index];
        if (slot == keyTable_[index]) continue;
        const i32 group = i32(index / kKeyGroupSize);
        const i32 low = i32(index % kKeyGroupSize);
        const u32 action = u32((group << kActionGroupShift) | low);

        if (slot >= 0 && slot < kKeySlots) keyRemap(i32(action), slot);
    }

    keyMappingSend();
}

std::vector<i32> PlayerManager::keyBindingsSave() const { return keyTable_; }

i32 PlayerManager::keySlotJustPressed() const {
    // 0x100013D0 scans the 128 table slots in order, from slot 0 (Escape: the remap's caller,
    // 0x101A8850, ignores it)
    for (i32 slot = 0; slot < kKeySlots; ++slot)
        if (slotKeyJustPressed(slot, false)) return slot;

    return -1;
}

void PlayerManager::keyMappingSend() const {
    // 0x10001E90
    static const char* const kEventNames[] = {"setKeyMappingEvent", "setGuideKeyMappingEvent",
                                              "setTuteKeyMappingEvent"};
    for (const KeyEvent& keyEvent : kKeyEvents)
        send(keyEvent.player, kEventNames[keyEvent.event], std::to_string(keyEvent.index),
             keyEvent.action < 0 ? std::string() : keyName(keyEvent.action));
}

namespace {

// The pads' tables, by the controller type padGroup() is asked for (0x1012C800, 0x1012C770, 0x1012F490, 0x1012F4E0):
// the Xbox 360 pad's has PlayerManager::kPadGroupCount groups, the Wii U's paddle, GamePad and Wii mote's these
constexpr size_t kWiiUPaddleGroups = 0x17;
constexpr size_t kWiiUDrcGroups = 0x19;
constexpr size_t kWiiUMoteGroups = 0x16;

}  // namespace

i32 PlayerManager::padGroup(i32 type, i32 action) const {
    const std::vector<std::vector<u32>>* table = nullptr;
    size_t groups = 0;
    switch (type) {
        case 1:  // 0x1012C800: +0x8B0, 28 groups
            table = &padXbox360_;
            groups = kPadGroupCount;
            break;
        case 2:
        case 3:  // 0x1012C770: +0xE80, 23 groups
            table = &padWiiUPaddle_;
            groups = kWiiUPaddleGroups;
            break;
        case 4:  // 0x1012F490: +0xA70, 25 groups
            table = &padWiiUDRC_;
            groups = kWiiUDrcGroups;
            break;
        case 5:  // 0x1012F4E0: +0xD20, 22 groups
            table = &padWiiUMote_;
            groups = kWiiUMoteGroups;
            break;
        default:
            return -1;
    }

    for (size_t group = 0; group < groups && group < table->size(); group++) {
        const std::vector<u32>& actions = (*table)[group];
        for (size_t i = actions.size(); i-- > 0;)
            if (actions[i] == u32(action)) return i32(group);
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
    const bool padInUseLast = g_io_Interface && g_io_Interface->padExists(pad) && g_io_Interface->padInUse(pad) &&
                              g_io_Interface->padLastUsed(pad);

    // (0x101990B0, global +0x10D8)
    const i32 platform = padInUseLast ? options.controllerIcons + 1 : 0;

    if (Player* localPlayer = slot(0)) {
        localPlayer->pad = pad;
        localPlayer->type = inputType_;  // (0x102DB210: the controller's player)
    }

    if (lastPlatform_ == platform && platformForced_ == 0) return;
    for (u32 player = 0; player < kMoviePlayers; player++)
        send(player, "setInitalizeEvent", std::to_string(platform), "0");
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

// The pad's button masks (io::Interface::padHeld; the XInput layout, 0x10005210's groups 0..16 read them)
constexpr u32 kPadA = 0x1;
constexpr u32 kPadB = 0x2;
constexpr u32 kPadX = 0x4;
constexpr u32 kPadY = 0x8;
constexpr u32 kPadLeftBumper = 0x10;
constexpr u32 kPadRightBumper = 0x20;
constexpr u32 kPadLeftTrigger = 0x40;
constexpr u32 kPadRightTrigger = 0x80;
constexpr u32 kPadBack = 0x100;
constexpr u32 kPadStart = 0x200;
constexpr u32 kPadLeftStickClick = 0x400;
constexpr u32 kPadRightStickClick = 0x800;
constexpr u32 kPadDpadUp = 0x1000;
constexpr u32 kPadDpadDown = 0x4000;
constexpr u32 kPadGearButton9 = 0x10000;  // absent on XInput

// The Xbox table's button groups, by index (0x10005210's cases; the table lists the actions each one drives).
// Groups 20 and 21 are the trigger presses (kShortTriggerGroup, kLongTriggerGroup)
enum XboxGroup : u32 {
    kGroupA = 0,
    kGroupB = 1,
    kGroupX = 2,
    kGroupY = 3,
    kGroupBack = 4,
    kGroupStart = 5,
    kGroupLeftStickClick = 6,  // 0x10004B00
    kGroupRightStickClick = 7,
    kGroupDpadUp = 8,
    kGroupDpadRight = 9,
    kGroupDpadDown = 10,
    kGroupDpadLeft = 11,
    kGroupGearButton9 = 12,
    kGroupLeftBumper = 13,
    kGroupRightBumper = 14,
    kGroupLeftTrigger = 15,
    kGroupRightTrigger = 16,
    kGroupLeftStickMoved = 17,
    kGroupRightStickMoved = 18,
    kGroupBothBumpers = 19,          // 0x10004D50
    kGroupRightTriggerOrStick = 22,  // 0x10004B80's two alternatives
    kGroupDpadRightTwice = 23,
    kGroupDpadLeftTwice = 24,
    kGroupLeftTriggerAndUp = 25,
    kGroupLeftTriggerAndDown = 26,
    kGroupNoButton = 27,  // mask 0
};

// The groups that are a single button's state (0..16), whose actions also set padButtonHeld_
constexpr size_t kLastSingleButtonGroup = 16;

// One frame's reading of the pad that the groups are looked at against
struct PadReading {
    io::Interface& io;
    i32 pad;
    bool rightTrigger = false;         // RT, read first (groups 16 and 22)
    Gear::Vec3 leftStick{};
    Gear::Vec3 rightStick{};
    std::array<bool, 2> doubleHeld{};  // groups 23 and 24 as their update left them (read before it)

    bool held(u32 mask) const { return io.padHeld(pad, mask); }
};

// Whether the group's button is down: 0x10005210's cases, each one the binding's held test (vt+0x1C)
bool padGroupDown(size_t group, const PadReading& reading) {
    bool down = false;
    switch (group) {
        case kGroupA:
            down = reading.held(kPadA);
            break;
        case kGroupB:
            down = reading.held(kPadB);
            break;
        case kGroupX:
            down = reading.held(kPadX);
            break;
        case kGroupY:
            down = reading.held(kPadY);
            break;
        case kGroupBack:
            down = reading.held(kPadBack);
            break;
        case kGroupStart:
            down = reading.held(kPadStart);
            break;
        case kGroupLeftStickClick:
            down = reading.held(kPadLeftStickClick);
            break;
        case kGroupRightStickClick:
            down = reading.held(kPadRightStickClick);
            break;
        case kGroupDpadUp:
            down = reading.held(kPadDpadUp);
            break;
        case kGroupDpadRight:
            down = reading.held(PlayerManager::kDpadRightMask);
            break;
        case kGroupDpadDown:
            down = reading.held(kPadDpadDown);
            break;
        case kGroupDpadLeft:
            down = reading.held(PlayerManager::kDpadLeftMask);
            break;
        case kGroupGearButton9:
            down = reading.held(kPadGearButton9);
            break;
        case kGroupLeftBumper:
            down = reading.held(kPadLeftBumper);
            break;
        case kGroupRightBumper:
            down = reading.held(kPadRightBumper);
            break;
        case kGroupLeftTrigger:
            down = reading.held(kPadLeftTrigger);
            break;
        case kGroupRightTrigger:
            down = reading.rightTrigger;
            break;
        case kGroupLeftStickMoved:
            down = reading.leftStick.x != 0 || reading.leftStick.y != 0;
            break;
        case kGroupRightStickMoved:
            down = reading.rightStick.x != 0 || reading.rightStick.y != 0;
            break;
        case kGroupBothBumpers:
            down = reading.held(kPadLeftBumper) && reading.held(kPadRightBumper);
            break;
        case kGroupRightTriggerOrStick:
            down = reading.rightTrigger || reading.held(kPadRightStickClick);
            break;
        case kGroupDpadRightTwice:
            down = reading.doubleHeld[0];
            break;
        case kGroupDpadLeftTwice:
            down = reading.doubleHeld[1];
            break;
        case kGroupLeftTriggerAndUp:
            down = reading.held(kPadLeftTrigger) && reading.held(kPadDpadUp);
            break;
        case kGroupLeftTriggerAndDown:
            down = reading.held(kPadLeftTrigger) && reading.held(kPadDpadDown);
            break;
        case kGroupNoButton:
            break;
    }

    return down;
}

// The manager's arrays of the actions' states, which a group's actions are written into
struct PadActionTables {
    std::array<bool, action::kCount>& held;
    std::array<bool, action::kCount>& changed;
    std::array<bool, action::kCount>& padButtonHeld;
    std::array<bool, PlayerManager::kGroupActionCount>& menuHeld;
    std::array<bool, PlayerManager::kGroupActionCount>& menuChanged;
    std::array<bool, PlayerManager::kGroupActionCount>& menuPadHeld;
    std::array<bool, PlayerManager::kGroupActionCount>& menuPadChanged;
    std::array<bool, PlayerManager::kGroupActionCount>& group2Held;
    std::array<bool, PlayerManager::kGroupActionCount>& group2Changed;
};

// A group's state into each of its actions' arrays
void applyGroupToActions(const PadActionTables& tables, const std::vector<u32>& groupActions, size_t group, bool down,
                         bool changed) {
    for (u32 action : groupActions) {
        // The menus' actions (0x100..0x120: B 0x119 and Back 0x11A the screens' close, A 0x103,
        // X 0x101, Y 0x106, LB / RB 0x11B / 0x11C, ...) take the group's binding into the same
        // condition as their keys (0x10005210; read by 0x10007220 in the menus' set)
        if (action - PlayerManager::kMenuActionBase < PlayerManager::kGroupActionCount) {
            const u32 menuIndex = action - PlayerManager::kMenuActionBase;
            if (down) {
                tables.menuPadHeld[menuIndex] = true;
                tables.menuHeld[menuIndex] = true;
            }

            if (changed) {
                tables.menuPadChanged[menuIndex] = true;
                tables.menuChanged[menuIndex] = true;
            }
        }

        // The group-2 actions (0x200..0x208: A, B, up, down, right, left, Start) are conditions
        // of the same kind (0x10005210): the notebook's popup scrolls with up and down (0x202,
        // 0x203, 0x1021B700)
        if (action - PlayerManager::kGroup2ActionBase < PlayerManager::kGroupActionCount) {
            const u32 group2Index = action - PlayerManager::kGroup2ActionBase;
            if (down) tables.group2Held[group2Index] = true;
            if (changed) tables.group2Changed[group2Index] = true;
        }

        if (action >= action::kCount) continue;
        if (down) tables.held[action] = true;
        if (down && group <= kLastSingleButtonGroup) tables.padButtonHeld[action] = true;
        if (changed) tables.changed[action] = true;
    }
}

}  // namespace

void PlayerManager::readPadActions(f32 dt) {
    io::Interface* io = g_io_Interface;
    const i32 pad = players_[kLocalSlot].pad;
    if (triggerPress_.empty()) triggerPressMake();
    if (!io || !io->windowActive() || !io->padExists(pad)) {
        padGroupHeld_.fill(false);
        triggerPressApply();  // (their reads don't depend on a pad)
        listenersUpdate(dt);  // (the updates read io with their own window test)
        return;
    }

    PadReading reading{*io, pad};
    reading.rightTrigger = reading.held(kPadRightTrigger);

    // Groups 23 and 24, the double presses: read as their update left them (0x10004DB0 held: the
    // button held while pressed twice; 0x100057F0 changed: the button just pressed at that update
    // and pressed twice; a release isn't a change), before this frame's update. The DLL's readers
    // of their actions are the inventory's (13, 14, 0x117, 0x118 in 0x101FA990), which the DRC
    // manager runs from the AI manager before the actor's controller updates the bindings, so they
    // see the second press a frame after the single press's own (11, 12, 0x115, 0x116: groups 11
    // and 9, read live) and the hotkeys' first-wins loop reaches quick slot 3 / 4 then. The engine's
    // applications read the actions of the last controlInput, the buttons too (docs/deviations.md
    // T265), so the double press read before its update keeps that frame between them
    std::array<bool, 2> doubleChanged{};
    for (size_t i = 0; i < 2; i++) {
        const DoublePress& doublePress = dpadDouble_[i];
        reading.doubleHeld[i] = reading.held(doublePress.mask) && doublePress.active;
        doubleChanged[i] = doublePress.justPressed && doublePress.active;
    }

    io->padStick(&reading.leftStick, pad, 0);
    io->padStick(&reading.rightStick, pad, 1);

    const PadActionTables tables{held_,        changed_,        padButtonHeld_, menuHeld_,     menuChanged_,
                                 menuPadHeld_, menuPadChanged_, group2Held_,    group2Changed_};
    for (size_t group = 0; group < kPadGroupCount && group < padXbox360_.size(); group++) {
        if (group == kShortTriggerGroup || group == kLongTriggerGroup) {
            // the trigger presses: their listeners' state (triggerPressApply)
            padGroupHeld_[group] = false;
            continue;
        }

        const bool down = padGroupDown(group, reading);
        bool changed = down != padGroupHeld_[group];
        if (group == kGroupDpadRightTwice || group == kGroupDpadLeftTwice)
            changed = doubleChanged[group - kGroupDpadRightTwice];  // (0x100057F0)
        padGroupHeld_[group] = down;

        applyGroupToActions(tables, padXbox360_[group], group, down, changed);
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
    for (const TriggerPress& press : triggerPress_) {
        bool down = false;
        bool changed = false;
        if (press.group == kShortTriggerGroup) {
            down = press.result && 0 < press.timer;
            changed = press.result;
        } else {
            down = kTriggerLong < press.timer || actionKeyHeld(press.action);
            changed = actionKeyChanged(press.action) || press.result;
        }

        padGroupHeld_[press.group] = padGroupHeld_[press.group] || down;
        const u32 action = press.action;
        if (action - kMenuActionBase < kGroupActionCount) {
            const u32 menuIndex = action - kMenuActionBase;
            if (down) {
                menuPadHeld_[menuIndex] = true;
                menuHeld_[menuIndex] = true;
            }

            if (changed) {
                menuPadChanged_[menuIndex] = true;
                menuChanged_[menuIndex] = true;
            }
        }

        if (action - kGroup2ActionBase < kGroupActionCount) {
            const u32 group2Index = action - kGroup2ActionBase;
            if (down) group2Held_[group2Index] = true;
            if (changed) group2Changed_[group2Index] = true;
        }

        if (action >= action::kCount) continue;
        if (down) held_[action] = true;
        if (changed) changed_[action] = true;
    }
}

void PlayerManager::actionSetSet(i32 newSet) {
    // 0x10196A90
    if (actionSet_ == newSet) return;
    actionSet_ = newSet;

    // vt+0x24 of the bindings that keep a history: 0x10005B40 (the double presses: timer, waiting,
    // pressed twice and the just-pressed flag cleared) and 0x10005B60 (the trigger's short and long
    // presses: timer and result cleared)
    for (DoublePress& doublePress : dpadDouble_) {
        doublePress.timer = 0;
        doublePress.waiting = false;
        doublePress.active = false;
        doublePress.justPressed = false;
    }

    // 0x10005B60: the trigger presses' timer and result cleared
    for (TriggerPress& press : triggerPress_) {
        press.timer = 0;
        press.result = false;
    }
}

void PlayerManager::doublePressUpdate(f32 dt) {
    // 0x10005B80 for groups 23 and 24 (io::Interface +0xA4 just pressed, +0xA8 just released; the
    // window's test is the reads', not the update's)
    io::Interface* io = g_io_Interface;
    if (!io) return;
    for (DoublePress& doublePress : dpadDouble_) {
        doublePress.justPressed = io->padJustPressed(players_[kLocalSlot].pad, doublePress.mask);
        if (doublePress.active) {
            if (io->padJustReleased(players_[kLocalSlot].pad, doublePress.mask)) {
                doublePress.active = false;
                doublePress.waiting = false;
            }

            continue;
        }

        if (!doublePress.waiting) {
            if (doublePress.justPressed) doublePress.waiting = true;
            continue;
        }

        doublePress.timer += dt;  // (TIME_GetDT)
        if (doublePress.window < doublePress.timer) {
            doublePress.timer = 0;
            doublePress.waiting = false;
        } else if (doublePress.justPressed) {
            doublePress.timer = 0;
            doublePress.active = true;
        }
    }
}

i32 PlayerManager::padBindingGroup(u32 action) const {
    // 0x102D90A0: the groups in order, an action's binding is the first one's that lists it (the
    // later groups find it set already)
    for (size_t group = 0; group < padXbox360_.size(); group++)
        for (u32 groupAction : padXbox360_[group])
            if (groupAction == action) return i32(group);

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
    for (TriggerPress& press : triggerPress_) {
        const bool held =
            windowActive && (actionKeyHeld(press.action) || io->padHeld(players_[kLocalSlot].pad, kPadRightTrigger));
        if (press.group == kShortTriggerGroup) {
            // 0x10005CC0: held, the time counted; let go within the threshold, the result set (the
            // time kept); the result seen for a frame, then the time cleared, then the result taken back
            if (!press.result) {
                if (held) {
                    press.timer = dt + press.timer;  // (TIME_GetDT)
                    continue;
                }

                if (0 < press.timer && press.timer <= kTriggerLong) {
                    press.result = true;
                    continue;
                }
            } else if (press.timer <= 0) {
                press.result = false;
                continue;
            }

            press.timer = 0;
        } else {
            // 0x10005C30: the result is set in the update that takes the time past the threshold,
            // or that finds the button let go after it was passed
            press.result = false;
            if (held) {
                if (press.timer <= kTriggerLong && kTriggerLong < dt + press.timer) press.result = true;
                press.timer = dt + press.timer;
                continue;
            }

            if (kTriggerLong < press.timer) press.result = true;
            press.timer = 0;
        }
    }
}

// rabbids::PlayerManager's touch: the controller's (+0x2C68..+0x33A8, +0x29) and its 128 zones
// (+0x254): on PC the mouse's left button through the game flow (0x1019EFF0 -> 0x10199460), turned
// into the frame's events by the controller's update (0x10197FE0), with the pointer (vt+0x90:
// 0x101991C0 -> 0x10198190, its "+" in STR's viewport 3) and the zones it's in (0x10199200).
// docs/gameplay/inventory.md 9.4.
namespace {

// The touch's flags (+0x33A8; the list is in PlayerManager.h): the raw events the mouse sets, which the update
// (0x10197FE0) turns into the frame's events
constexpr u32 kRawTap = 0x100;
constexpr u32 kRawPress = 0x200;  // a press, with kRawHold
constexpr u32 kRawHold = 0x400;
constexpr u32 kRawRelease = 0x800;
constexpr u32 kRawMove = 0x1000;  // a move while pressed (with kRawDrag and kRawHold)
constexpr u32 kRawHover = 0x2000;
constexpr u32 kRawDrag = 0x20000;
constexpr u32 kRawDoubleTap = 0x100000;

// The frame's events, by the bit the zones read (zonesUpdate)
constexpr u32 kBitTap = 2;
constexpr u32 kBitPressed = 3;
constexpr u32 kBitHeld = 4;
constexpr u32 kBitReleased = 5;
constexpr u32 kBitMoved = 6;
constexpr u32 kBitHovered = 7;
constexpr u32 kBitTouching = 16;
constexpr u32 kBitDoubleTap = 18;
constexpr u32 kFrameTap = 1u << kBitTap;
constexpr u32 kFramePressed = 1u << kBitPressed;
constexpr u32 kFrameHeld = 1u << kBitHeld;
constexpr u32 kFrameReleased = 1u << kBitReleased;
constexpr u32 kFrameMoved = 1u << kBitMoved;  // also a press that went past the click distance
constexpr u32 kFrameHovered = 1u << kBitHovered;
constexpr u32 kFrameTouching = 1u << kBitTouching;
constexpr u32 kFrameDoubleTap = 1u << kBitDoubleTap;

// The input map's user flag (nothing sets it on PC), the "used" mark of a press the pointer took, and the open
// window of a double tap
constexpr u32 kUserFlag = 0x4000;
constexpr u32 kUsed = 0x8000;
constexpr u32 kDoubleTapOpen = 0x80000;

// A move while pressed: the raw events it sets (0x21400)
constexpr u32 kRawMoveWhilePressed = kRawDrag | kRawMove | kRawHold;

// The frame's events, dropped at the start of each update (& 0xFFFBFF13), and every touch event, dropped in the
// GamePad applications' set 3 (& 0xFFECC0E7)
constexpr u32 kFrameEvents = kFrameTap | kFramePressed | kFrameReleased | kFrameMoved | kFrameHovered | kFrameDoubleTap;
constexpr u32 kAllTouchEvents = kRawTap | kRawPress | kRawHold | kRawRelease | kRawMove | kRawHover | kRawDrag |
                                kRawDoubleTap | kFrameTouching | kFramePressed | kFrameHeld;
static_assert(~kFrameEvents == 0xFFFBFF13u);
static_assert(~kAllTouchEvents == 0xFFECC0E7u);
static_assert(kRawMoveWhilePressed == 0x21400u);

// touchMouse's events (0x10199460)
constexpr i32 kMousePressed = 0;
constexpr i32 kMouseReleased = 1;
constexpr i32 kMouseMoved = 8;

// The controller type of the GamePad (+0x2C54): the mouse isn't its touch
constexpr i32 kInputTypeGamePad = 4;

// The mouse button the touch follows (IO_MouseButtonPressed's left button, mask 1)
constexpr i64 kTouchMouseButton = 1;

// The controller's action sets (+0x250): the menus' one, the GamePad applications' (no pointer, no touch events)
constexpr i32 kActionSetMenus = 1;
constexpr i32 kActionSetGamePadApplications = 3;

// The press's distance (0x10199460) past which a press counts as moved, the move's delta scale (+0x338C: x3), the
// double tap's window (0x10198190) and the pointer's stick threshold (0x10197080)
constexpr f32 kPressMovedDistance = 0.05f;
constexpr f32 kMoveDeltaScale = 3.0f;
constexpr f32 kDoubleTapSeconds = 0.35f;
constexpr f32 kStickPointerThreshold = 0.45f;

// The zone that no zone is ([the caller keeps it as its zone]) and the number of the warnings said at most
constexpr u32 kNoZone = 0xFFFF;
constexpr u32 kZoneWarningLimit = 3;
constexpr int kZonesExhaustedCode = 9009;

// The pointer's "+" (0x10198190): STR's option (0x3727C5AC) and viewport, its offset from the position, and its
// two colours (white; red while pressed, held or released)
constexpr i64 kPointerOption = 0x3727C5AC;
constexpr i64 kPointerViewport = 3;
constexpr f32 kPointerOffsetX = 0.009f;
constexpr f32 kPointerOffsetY = 0.037f;
constexpr const char16_t* kPointerWhite = u"/CFFFFFFFF/+";
constexpr const char16_t* kPointerRed = u"/CFF0000FF/+";

// The views manager's display bits 1-2 (+0x8C): its layout
constexpr u32 kViewDisplayShift = 1;
constexpr u32 kViewDisplayMask = 3;
constexpr u32 kViewDisplayBits = 6;

// The view of the GamePad (View::kind 2), whose player the pointer's taps go to (0x102DF690)
constexpr i32 kViewKindGamePad = 2;

// The menus' actions the pad's pointer reads (0x10197080): 0x100 is the pad's button 0x800 whatever the table (its
// binding 0x1034E034), 0x110, 0x107 and 0x108 are the stick actions (a stick's group 17 or 18), 0x101..0x11E the
// buttons held (but the sticks' 0x107, 0x108 and the run 0x10A..0x114)
constexpr u32 kMenuActionRightStick = 0x107;
constexpr u32 kMenuActionStickOther = 0x108;
constexpr u32 kMenuActionLeftStick = 0x110;
constexpr u32 kMenuActionHeldFirst = 0x101;
constexpr u32 kMenuActionHeldLast = 0x11E;
constexpr u32 kMenuActionSkipFirst = 0x10A;
constexpr u32 kMenuActionSkipLast = 0x114;

f32 touchLength(const Gear::Vec3& vector) {
    return std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
}

// 0x1019A060: the game manager's DRC manager's m_DRCTouch_ClickMaxDistance (+0x50)
f32 clickMaxDistance() {
    const DRCManager* drc = DRCManager::instance();
    return drc ? drc->clickMaxDistance() : 0.0f;
}

// With the game manager, its 0x10288D60 (the inputs not locked by a cinematic)
bool inputsRead() {
    const GameManager* gameManager = GameManager::instance();
    return !gameManager || gameManager->stickRead();
}

// The pad's binding of an action for a controller of type 1 (0x102D90A0: each action bound to the
// first Xbox group that lists it; action 0x100 to the pad's button 0x800 whatever the table, its
// binding 0x1034E034)
i32 padGroupOf(const std::vector<std::vector<u32>>& groups, u32 action) {
    for (size_t group = 0; group < groups.size(); group++)
        for (u32 groupAction : groups[group])
            if (groupAction == action) return i32(group);
    return -1;
}

}  // namespace

void PlayerManager::touchMouse(f32 x, f32 y, i32 event) {
    // 0x10199460: with the players list, for a controller other than the GamePad's (+0x2C54 != 4)
    if (inputType_ == kInputTypeGamePad) return;
    Touch& touch = touch_;
    const bool owned = players_[kLocalSlot].controller == this;  // 0x102DB210: the game player of this controller
    const Gear::Vec3 at{x, y, 0};

    if (event == kMousePressed) {
        // Pressed: unless a press is pending (0x200), pressed and held (0x600), the press's and the
        // last move's positions here, the time and the depths 0, touching
        if (touch.flags & kRawPress) return;
        touch.flags |= kRawPress | kRawHold;
        touch.start = at;
        touch.last = at;
        touch.time = 0;
        touch.down = true;
    } else if (event == kMouseReleased) {
        // Released: held off, released (0x800), not touching; with its game player, a tap (0x100)
        // when the press moved less than the click distance
        touch.flags = (touch.flags & ~kRawHold) | kRawRelease;
        touch.down = false;
        if (!owned) return;
        const Gear::Vec3 travelled{touch.last.x - touch.start.x, touch.last.y - touch.start.y,
                                   touch.last.z - touch.start.z};
        if (touchLength(travelled) < clickMaxDistance()) touch.flags |= kRawTap;

        return;
    } else if (event == kMouseMoved && touch.down && !g_AIFunctionTable->IO_MouseButtonPressed(kTouchMouseButton)) {
        // [I, T285] The host can consume the release while the play update is paused.
        // Release the pending touch without generating a click on the current UI.
        touch.flags = (touch.flags & ~(kRawPress | kRawHold)) | kRawRelease;
        touch.down = false;
    } else if (!touch.down) {
        // Neither, not touching: a hover (0x2000) when the mouse moved while it isn't held
        // (0x10001BA0: the keyboard input's +0x428 clear)
        if (event == kMouseMoved && !mouseHeld_) {
            Gear::Vec3 move{};
            g_AIFunctionTable->IO_MouseMove(&move);
            if (move.x != 0 || move.y != 0) touch.flags |= kRawHover;
        }
    } else {
        // Neither, touching: the time; a move (0x21400), past 0.05 from the press 0x40; the move's
        // delta x3 (+0x338C), the last move here
        touch.time += g_AIFunctionTable->TIME_GetDT();

        if (event != kMouseMoved) return;
        touch.flags |= kRawMoveWhilePressed;
        const Gear::Vec3 fromStart{touch.start.x - x, touch.start.y - y, touch.start.z};
        if (kPressMovedDistance < touchLength(fromStart)) touch.flags |= kFrameMoved;
        touch.delta = {(x - touch.last.x) * kMoveDeltaScale, (y - touch.last.y) * kMoveDeltaScale,
                       -touch.last.z * kMoveDeltaScale};
        touch.last = at;
    }

    touch.position = at;  // +0x2C68
}

u32 PlayerManager::zoneAdd(f32 x0, f32 y0, f32 x1, f32 y1) {
    // 0x10196AF0: the first free zone, a rectangle (shape 0), its centre, its state cleared
    for (u32 index = 0; index < kZones; index++) {
        TouchZone& zone = touch_.zones[index];
        if (!zone.free) continue;
        zone = TouchZone{};
        zone.free = false;
        zone.shape = 0;
        zone.x0 = x0;
        zone.y0 = y0;
        zone.x1 = x1;
        zone.y1 = y1;
        zone.centre = {(x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0};

        return index;
    }

    // All 128 taken: the caller keeps 0xFFFF as its zone, which nothing is ever in (the mouse then
    // reaches none of the GamePad applications). A controller made afresh with each actor (below)
    // can't run out; this says so if one ever does. [diagnostic, not the exe's; docs/known-bugs.md]
    static u32 reported = 0;
    if (reported++ < kZoneWarningLimit)
        Gear::logCoded("Rabbids", Gear::Severity::Warning, kZonesExhaustedCode,
                       "rabbids::PlayerManager: all %u touch zones are in use: the mouse won't answer", kZones);

    return kNoZone;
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
    platformForced_ = -1;
    lastPlatform_ = -1;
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
    TouchZone& touchZone = touch_.zones[zone];
    touchZone.x0 = x0;
    touchZone.y0 = y0;
    touchZone.x1 = x1;
    touchZone.y1 = y1;
    touchZone.centre = {(x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0};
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
    const TouchZone& touchZone = touch_.zones[zone];
    return touchZone.x0 < touch_.start.x && touch_.start.x < touchZone.x1 && touchZone.y0 < touch_.start.y &&
           touch_.start.y < touchZone.y1;
}

namespace {
Gear::Vec3 onScreen(const Gear::Vec3& position) {
    // 0x10196D20's: (p - the views manager's main view origin +0x44 / +0x48) / its scale +0x38
    const ViewportManager* views = ViewportManager::instance();
    if (!views) return {position.x, position.y, 0};
    const f32 inverse = 1.0f / views->mainScale();

    return {(position.x - views->mainOrigin(0)) * inverse, (position.y - views->mainOrigin(1)) * inverse, 0};
}
}  // namespace

Gear::Vec3 PlayerManager::touchScreen() const { return onScreen(touch_.position); }    // 0x10196D20
Gear::Vec3 PlayerManager::touchScreenStart() const { return onScreen(touch_.start); }  // 0x10196D90
Gear::Vec3 PlayerManager::touchScreenLast() const { return onScreen(touch_.last); }    // 0x10196E00

void PlayerManager::touchUpdate(f32 dt) {
    // 0x10197FE0's part after the platform and the gyro: last frame's events dropped (& 0xFFFBFF13);
    // in the GamePad applications' set 3 every touch event dropped (& 0xFFECC0E7) and no pointer;
    // else the raw events turned into the frame's, then the pointer (vt+0x90); then the zones
    u32& flags = touch_.flags;
    flags &= ~kFrameEvents;
    if (actionSet_ == kActionSetGamePadApplications) {
        flags &= ~kAllTouchEvents;
    } else {
        if (flags & kRawPress) flags = (flags & ~kRawPress) | (kFramePressed | kFrameHeld);
        if (flags & kRawHold) flags = (flags & ~kRawHold) | kFrameHeld;
        if (flags & kRawRelease) flags = (flags & ~(kRawRelease | kFrameHeld)) | kFrameReleased;
        if (flags & kRawTap) flags = (flags & ~kRawTap) | kFrameTap;
        if (flags & kRawDoubleTap) flags = (flags & ~kRawDoubleTap) | kFrameDoubleTap;
        if (flags & kRawMove) flags = (flags & ~kRawMove) | kFrameMoved;
        if (flags & kRawHover) flags = (flags & ~kRawHover) | kFrameHovered;
        if (flags & kRawDrag) flags = (flags & ~kRawDrag) | kFrameTouching;
        pointerUpdate(dt);
    }

    zonesUpdate();
    // (Then the controller's listeners, vt+0x2C each: listenersUpdate, at the end of readPadActions, which
    // the controller's control read runs before this: [I] their place between the two, T156)
}

bool PlayerManager::pointerInputUsed() const {
    // 0x10197080: with a pad (+4), outside a cinematic's lock and in the menus' set (each action's
    // set test), the pad's stick bindings of 0x110, 0x107, 0x108 past 0.45, or its bindings of 0x100
    // (the button 0x800) .. 0x106, 0x109, 0x115 .. 0x11E held. [I] The sets' enabled masks are taken
    // as on (T81)
    io::Interface* io = g_io_Interface;
    if (!io || !io->padExists(players_[kLocalSlot].pad) || actionSet_ != kActionSetMenus || !inputsRead()) return false;
    for (u32 action : {kMenuActionLeftStick, kMenuActionRightStick, kMenuActionStickOther}) {
        const i32 group = padGroupOf(padXbox360_, action);

        // (a stick's group: 0x10004EA0's value)
        if (group != kGroupLeftStickMoved && group != kGroupRightStickMoved) continue;
        Gear::Vec3 stick{};
        io->padStick(&stick, players_[kLocalSlot].pad, group == kGroupLeftStickMoved ? 0 : 1);
        if (kStickPointerThreshold < touchLength(stick)) return true;
    }

    if (io->padHeld(players_[kLocalSlot].pad, kPadRightStickClick)) return true;  // 0x100
    for (u32 action = kMenuActionHeldFirst; action <= kMenuActionHeldLast; action++) {
        const bool stickAction = action >= kMenuActionRightStick && action <= kMenuActionStickOther;
        const bool skippedRun = action >= kMenuActionSkipFirst && action <= kMenuActionSkipLast;
        if (stickAction || skippedRun) continue;
        const i32 group = padGroupOf(padXbox360_, action);
        if (0 <= group && group < i32(padGroupHeld_.size()) && padGroupHeld_[size_t(group)]) return true;
    }

    return false;
}

namespace {

// References to the fields of the manager's touch (a private type) the pointer's steps read and write
struct TouchRefs {
    u32& flags;
    f32& time;
    f32& tapTime;
    bool& cursor;
    const bool& down;
    Gear::Vec3& start;
    Gear::Vec3& last;
    Gear::Vec3& delta;
};

// 0x10198190, a press or a move while the pointer's button is down or pressed (the part inside "(pointer && aim) ||
// held || pressed"): a move while pressed takes the time, the move's distance from the press against the click
// distance (0x40) and the delta x3; a press without the input map's user flag 0x4000 (nothing sets it on PC) sets
// the views manager's display bits and the used mark and ends here; with the used mark the press ends here too;
// else the press starts (0x200, the time 0, its place). Returns whether the position was taken (the last move's
// place follows it)
template <class PointerChanged>
bool trackPress(TouchRefs& touch, const PointerChanged& pointerChanged, bool pressed, const Gear::Vec3& position,
                const Gear::Vec3& lastPosition, f32 click, f32 dt) {
    if (!pointerChanged() && !pressed) {
        // A move while pressed: the time, past the click distance 0x40, the delta x3
        if (touch.flags & kUsed) return false;

        touch.flags |= kRawMoveWhilePressed;
        touch.time += dt;
        const Gear::Vec3 fromStart{touch.start.x - position.x, touch.start.y - position.y, touch.start.z - position.z};
        if (click < touchLength(fromStart)) touch.flags |= kFrameMoved;
        touch.delta = {(position.x - lastPosition.x) * kMoveDeltaScale, (position.y - lastPosition.y) * kMoveDeltaScale,
                       (position.z - lastPosition.z) * kMoveDeltaScale};

        return true;
    }

    if (!(touch.flags & kUserFlag)) {
        // A press without the input map's user flag 0x4000 (nothing sets it on PC): the views
        // manager's display bits 1-2 at least 1 (+0x8C), its layout, and 0x8000 (used)
        if (ViewportManager* views = ViewportManager::instance()) {
            u32 bits = (views->flags >> kViewDisplayShift) & kViewDisplayMask;
            if (bits == 0) bits = 1;
            views->flags = (views->flags & ~kViewDisplayBits) | (bits << kViewDisplayShift);
            views->layout();
        }

        touch.flags |= kUsed;
        return false;
    }

    if (touch.flags & kUsed) return false;

    touch.flags |= kRawPress;
    touch.time = 0;
    touch.start = position;
    return true;
}

// 0x10198190, a release (the touch's, or the pad's pointer button changing with action 7 held): a tap (4) when it
// moved less than the click distance, 0x100, the double tap's 0x80000
void releasePointer(TouchRefs& touch, f32 click) {
    if (!(touch.flags & kUsed)) {
        touch.flags |= kRawRelease;
        const Gear::Vec3 travelled{touch.start.x - touch.last.x, touch.start.y - touch.last.y,
                                   touch.start.z - touch.last.z};
        if (!(touch.flags & kFrameMoved) && touchLength(travelled) < click) touch.flags |= kFrameTap;
        touch.flags |= kRawTap;
        if (!(touch.flags & kDoubleTapOpen))
            touch.flags |= kDoubleTapOpen;
        else  // the second tap: the window closed, a double tap (0x100100) raised
            touch.flags = (touch.flags & ~kDoubleTapOpen) | (kRawDoubleTap | kRawTap);
        touch.tapTime = 0;
    }

    touch.flags &= ~kUsed;
}

// (LAB_101986fe) The double tap's window: 0.35 s
void doubleTapWindow(TouchRefs& touch, f32 dt) {
    if (touch.flags & kDoubleTapOpen) {
        if (touch.tapTime <= kDoubleTapSeconds)
            touch.tapTime += dt;
        else
            touch.flags &= ~kDoubleTapOpen;
    }
}

// The player of the views manager's GamePad view (kind 2), -1 without one (0x102DF690)
i32 gamePadViewPlayer() {
    if (const ViewportManager* views = ViewportManager::instance())
        for (const View& view : views->views())
            if (view.kind == kViewKindGamePad) return view.player;
    return -1;
}

// No pointer while the current GamePad application is the sniper's or 0x13 (0x102ABE70) when the views manager's
// GamePad view has a player
bool pointerAllowed(i32 viewPlayer) {
    bool draw = true;
    if (viewPlayer != -1)
        if (const DRCManager* drc = DRCManager::instance()) draw = !drc->pointerHidden();
    return draw;
}

// STR's "+" in viewport 3 (option 0x3727C5AC)
void displayPointer(const Gear::Vec3& at, const char16_t* text) {
    g_AIFunctionTable->STR_DisplayViewport_W(text, &at, kPointerOption, kPointerViewport);
}

}  // namespace

void PlayerManager::pointerUpdate(f32 dt) {
    // 0x10198190 (from 0x101991C0, its position into +0x2C68), for its game player's controller with
    // the GamePad flag (+0x25); (the second argument taken as 0: the click distance the DRC
    // manager's)
    Player& gamePadPlayer = players_[kLocalSlot];
    if (gamePadPlayer.controller != this || !gamePadPlayer.drc) return;
    TouchRefs touch{touch_.flags, touch_.time,  touch_.tapTime, touch_.cursor,
                    touch_.down,  touch_.start, touch_.last,    touch_.delta};
    const f32 click = clickMaxDistance();
    io::Interface* io = g_io_Interface;
    const i32 pad = gamePadPlayer.pad;  // +4: on PC the Xbox pad's index, 0 without one (0x10004BE0)
    const bool padThere = io && pad != -1 && io->padExists(pad);

    // The bindings' tests (vt+0x1C held, vt+0x20 changed): action 0x100's, the pad's button 0x800
    // (0x102D90A0 binds it for every type, binding 0x1034E034), action 7's the first Xbox group
    // listing it (+0x48: none when no group does)
    const auto pointerHeld = [&] { return padThere && io->padHeld(pad, kPadRightStickClick); };
    const auto pointerChanged = [&] {
        return padThere &&
               (io->padJustPressed(pad, kPadRightStickClick) || io->padJustReleased(pad, kPadRightStickClick));
    };

    const i32 aimGroup = padGroupOf(padXbox360_, action::Aim);
    const bool aimBound = aimGroup >= 0;
    const bool aimHeld =
        padThere && aimBound && aimGroup < i32(padGroupHeld_.size()) && padGroupHeld_[size_t(aimGroup)];
    const Gear::Vec3 position = touch_.position;
    const Gear::Vec3 lastPosition = touch.last;
    bool released = false;
    bool pressed = false;
    bool held = false;

    if (touch.down) {
        touch.flags |= kFrameTouching;
        released = (touch.flags & kFrameReleased) != 0;
        pressed = (touch.flags & kFramePressed) != 0;
        held = (touch.flags & kFrameHeld) != 0;
        touch.time += dt;
    }

    bool end = false;      // (goto LAB_101986fe)
    bool pointer = false;  // local_5
    if (pad == -1 || !inputsRead() || actionSet_ != kActionSetMenus) {
        // (LAB_1019835c: on only while touching; the sets' enabled masks taken as on, T81)
        if (!touch.down) end = true;
    } else {
        pointer = pointerHeld();
    }

    if (!end) {
        const bool aim = pad != -1 && aimBound && aimHeld;  // local_6
        if ((pointer && aim) || held || pressed) {
            if (trackPress(touch, pointerChanged, pressed, position, lastPosition, click, dt)) touch.last = position;
            end = true;
        }

        if (!end) {
            // A release (the touch's, or the pad's pointer button changing with action 7 held)
            if (released || (aim && pointerChanged())) releasePointer(touch, click);

            if (!touch.down) touch.flags &= ~kFrameTouching;
        }
    }

    doubleTapWindow(touch, dt);

    // The pointer: shown once a hover or a move came (0xC0) until the pad's menu input is used
    // (0x10197080); none while the current GamePad application is the sniper's or 0x13 (0x102ABE70)
    // when the views manager's GamePad view (kind 2) has a player (0x102DF690)
    const i32 viewPlayer = gamePadViewPlayer();
    bool draw = pointerAllowed(viewPlayer);
    if (!touch.cursor) {
        if (touch.flags & (kFrameHovered | kFrameMoved)) touch.cursor = true;
    } else if (pointerInputUsed()) {
        touch.cursor = false;
    }

    if (!touch.cursor) draw = false;

    // STR's "+" at the position less (0.009, 0.037) in viewport 3 (option 0x3727C5AC)
    const Gear::Vec3 at{position.x - kPointerOffsetX, position.y - kPointerOffsetY, 0};
    if (!(touch.flags & kUserFlag) && !touch.down) {
        // Not touching: white; the tap (4) and 0x40000 dropped
        if (draw) displayPointer(at, kPointerWhite);
        touch.flags &= ~(kFrameTap | kFrameDoubleTap);
        return;
    }

    // Touching: the pad pointer's tap (action 7 held, the button just let go) as the tap flag
    // (0x100) of the GamePad view's player's controller, or this one's without a player; the "+" in
    // /CFF0000FF/ while pressed, held or released
    const bool padTap = pad != -1 && aimBound && aimHeld && !pointerHeld() && pointerChanged();
    if (viewPlayer == -1) {
        touch.flags = (touch.flags & ~kRawTap) | (padTap ? kRawTap : 0u);
    } else if (padTap) {
        if (Player* viewPlayerSlot = player(u32(viewPlayer)); viewPlayerSlot && viewPlayerSlot->controller)
            viewPlayerSlot->controller->touch_.flags |= kRawTap;
    }

    const bool marked = (touch.flags & kFrameHeld) || (touch.flags & kFramePressed) || (touch.flags & kFrameReleased);
    if (draw) displayPointer(at, marked ? kPointerRed : kPointerWhite);
}

void PlayerManager::zonesUpdate() {
    // 0x10199200 (+0x2C68): every zone in use cleared, then, the position in it (a rectangle's inside,
    // its edges out), its state from the frame's flags
    const f32 x = touch_.position.x;
    const f32 y = touch_.position.y;
    const u32 flags = touch_.flags;

    for (TouchZone& zone : touch_.zones) {
        if (zone.free) continue;
        zone.flag18 = false;
        zone.moved = false;
        zone.tapped = false;
        zone.released = false;
        zone.held = false;
        zone.pressed = false;
        zone.touching = false;
        bool inside = false;
        if (zone.shape == 0) inside = zone.x0 < x && x < zone.x1 && zone.y0 < y && y < zone.y1;
        if (!inside) continue;
        zone.touching = (flags >> kBitTouching) & 1;
        zone.pressed = (flags >> kBitPressed) & 1;
        if (flags & kFrameHeld) zone.held = true;
        zone.released = (flags >> kBitReleased) & 1;
        zone.tapped = (flags >> kBitTap) & 1;
        zone.flag18 = (flags >> kBitDoubleTap) & 1;
        zone.moved = (flags >> kBitMoved) & 1;
    }
}

}  // namespace Rabbids
