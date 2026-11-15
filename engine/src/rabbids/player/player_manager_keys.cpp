// rabbids::PlayerManager: the keyboard's action table and the keys' names the HUD's movies show
// (docs/formats/fire.md 6), the pads' tables the HUD's icons come from (7.1), and the platform
// the movies draw their buttons for.

#include <algorithm>
#include <string>

#include "rabbids/interfaces.h"
#include "rabbids/flow/universe.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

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
    g_FIRe_FIRe_Interface->zd_EventCall(player, event, 2, args);
}

}  // namespace

void PlayerManager::zd_Reset() {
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
        if (zd_KeySlotJustPressed(slot, false)) return slot;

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
    i32 pad = g_io_Interface ? g_io_Interface->zd_XboxPadIndex() : -1;
    if (pad < 0) pad = 0;

    // [I] T356: and the pad is the device last used (retail shows the keyboard's keys once the keyboard
    // has been used, though no code of the exe or the DLL clears a pad's in-use flag)
    const i32 platform = g_io_Interface && g_io_Interface->zd_PadExists(pad) && g_io_Interface->zd_PadInUse(pad) &&
                                 g_io_Interface->zd_PadLastUsed(pad)
                             ? options.controllerIcons + 1  // 0x101990B0, global +0x10D8
                             : 0;

    if (zd_Player* p = slot(0)) {
        p->pad = pad;
        p->type = inputType_;  // (0x102DB210: the controller's player)
    }

    if (lastPlatform_ == platform && platformForced_ == 0) return;
    for (u32 player = 0; player < 10; player++) send(player, "setInitalizeEvent", std::to_string(platform), "0");
    lastPlatform_ = platform;
    platformForced_ = 0;
}

void PlayerManager::zd_MouseRecentre() const {
    // 0x10004500: with +0x428, and the display's window (lynutils::DisplayInterface vt+0x44) the
    // active one (GetActiveWindow), the cursor put at the window rectangle's centre (SetCursorPos)
    if (!mouseHeld_ || !g_io_Interface || !g_io_Interface->zd_WindowActive()) return;
    g_io_Interface->zd_CursorCentre();
}

}  // namespace rabbids
