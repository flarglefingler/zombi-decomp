#include "Platform/Sdl/SdlInput.h"

#include <SDL3/SDL_keyboard.h>
#include <cstdlib>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"

// SdlInput (source): SDL3's keyboard and pads, portable to every OS SDL runs on. windowsKey and setKey turn SDL's
// scancodes into the Windows virtual keys the game's key table uses (Input::vk) and the lowercase characters of
// Input::keys; Gamepads opens SDL's pads as XInput's four user indices and reads each into the XINPUT_GAMEPAD that
// ZOMBI.exe's pad device polls (XInputGetState, 0x5677A0). MouseDiag (ZD_MOUSE_LOG) is all in the header.
// Was: keyboard.cpp (windowsKey, setKey), gamepad.cpp (Gamepads).
// Specified by docs/engine.md (Play mode) and docs/player.md (The pad).

namespace Host::Platform::Sdl {

namespace {

// The Windows virtual-key codes (winuser.h VK_*) the game's key table uses (Input::vk), by their Windows names
constexpr u8 kVkBackspace = 0x08;
constexpr u8 kVkTab = 0x09;
constexpr u8 kVkReturn = 0x0D;
constexpr u8 kVkShift = 0x10;        // the generic code: follows kVkLShift and kVkRShift
constexpr u8 kVkControl = 0x11;      // the generic code: follows kVkLControl and kVkRControl
constexpr u8 kVkMenu = 0x12;         // the generic code (Alt): follows kVkLMenu and kVkRMenu
constexpr u8 kVkCapital = 0x14;      // Caps Lock
constexpr u8 kVkEscape = 0x1B;
constexpr u8 kVkSpace = 0x20;
constexpr u8 kVkPrior = 0x21;        // Page Up
constexpr u8 kVkNext = 0x22;         // Page Down
constexpr u8 kVkEnd = 0x23;
constexpr u8 kVkHome = 0x24;
constexpr u8 kVkLeft = 0x25;
constexpr u8 kVkUp = 0x26;
constexpr u8 kVkRight = 0x27;
constexpr u8 kVkDown = 0x28;
constexpr u8 kVkInsert = 0x2D;
constexpr u8 kVkDelete = 0x2E;
constexpr u8 kVkLWin = 0x5B;
constexpr u8 kVkRWin = 0x5C;
constexpr u8 kVkNumpad0 = 0x60;
constexpr u8 kVkNumpad1 = 0x61;      // kVkNumpad1 to 9 follow
constexpr u8 kVkMultiply = 0x6A;
constexpr u8 kVkAdd = 0x6B;
constexpr u8 kVkSubtract = 0x6D;
constexpr u8 kVkDecimal = 0x6E;
constexpr u8 kVkDivide = 0x6F;
constexpr u8 kVkF1 = 0x70;           // kVkF1 to F12 follow
constexpr u8 kVkNumberLock = 0x90;
constexpr u8 kVkLShift = 0xA0;
constexpr u8 kVkRShift = 0xA1;
constexpr u8 kVkLControl = 0xA2;
constexpr u8 kVkRControl = 0xA3;
constexpr u8 kVkLMenu = 0xA4;
constexpr u8 kVkRMenu = 0xA5;
constexpr u8 kVkOem1 = 0xBA;         // ; :
constexpr u8 kVkOemPlus = 0xBB;      // = +
constexpr u8 kVkOemComma = 0xBC;
constexpr u8 kVkOemMinus = 0xBD;
constexpr u8 kVkOemPeriod = 0xBE;
constexpr u8 kVkOem2 = 0xBF;         // / ?
constexpr u8 kVkOem3 = 0xC0;         // ` ~
constexpr u8 kVkOem4 = 0xDB;         // [ {
constexpr u8 kVkOem5 = 0xDC;         // \ |
constexpr u8 kVkOem6 = 0xDD;         // ] }
constexpr u8 kVkOem7 = 0xDE;         // ' "

// The key's character with no modifier held, on the current layout ('a' for the A key on QWERTY),
// as SDL's key events give it (a layout without Latin letters gives QWERTY's, so Cmd+V and W/A/S/D
// work on it)
SDL_Keycode plainKey(SDL_Scancode code) { return SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, true); }

}  // namespace

u8 windowsKey(SDL_Scancode code) {
    // By position, as the macOS key codes (Carbon kVK_*) were mapped before SDL: the same keys
    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) return u8('A' + (code - SDL_SCANCODE_A));
    if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9) return u8('1' + (code - SDL_SCANCODE_1));
    if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F12) return u8(kVkF1 + (code - SDL_SCANCODE_F1));
    if (code >= SDL_SCANCODE_KP_1 && code <= SDL_SCANCODE_KP_9) return u8(kVkNumpad1 + (code - SDL_SCANCODE_KP_1));

    switch (code) {
        case SDL_SCANCODE_0:
            return '0';
        case SDL_SCANCODE_RETURN:
            return kVkReturn;
        case SDL_SCANCODE_TAB:
            return kVkTab;
        case SDL_SCANCODE_SPACE:
            return kVkSpace;
        case SDL_SCANCODE_BACKSPACE:
            return kVkBackspace;
        case SDL_SCANCODE_ESCAPE:
            return kVkEscape;
        case SDL_SCANCODE_CAPSLOCK:
            return kVkCapital;
        case SDL_SCANCODE_LSHIFT:
            return kVkLShift;
        case SDL_SCANCODE_RSHIFT:
            return kVkRShift;
        case SDL_SCANCODE_LCTRL:
            return kVkLControl;
        case SDL_SCANCODE_RCTRL:
            return kVkRControl;
        case SDL_SCANCODE_LALT:
            return kVkLMenu;
        case SDL_SCANCODE_RALT:
            return kVkRMenu;  // option
        case SDL_SCANCODE_LGUI:
            return kVkLWin;
        case SDL_SCANCODE_RGUI:
            return kVkRWin;  // command
        case SDL_SCANCODE_LEFT:
            return kVkLeft;
        case SDL_SCANCODE_UP:
            return kVkUp;
        case SDL_SCANCODE_RIGHT:
            return kVkRight;
        case SDL_SCANCODE_DOWN:
            return kVkDown;
        case SDL_SCANCODE_INSERT:
            return kVkInsert;  // (Apple's Help key)
        case SDL_SCANCODE_DELETE:
            return kVkDelete;  // (forward delete)
        case SDL_SCANCODE_HOME:
            return kVkHome;
        case SDL_SCANCODE_END:
            return kVkEnd;
        case SDL_SCANCODE_PAGEUP:
            return kVkPrior;
        case SDL_SCANCODE_PAGEDOWN:
            return kVkNext;
        case SDL_SCANCODE_KP_0:
            return kVkNumpad0;
        case SDL_SCANCODE_KP_MULTIPLY:
            return kVkMultiply;
        case SDL_SCANCODE_KP_PLUS:
            return kVkAdd;
        case SDL_SCANCODE_KP_MINUS:
            return kVkSubtract;
        case SDL_SCANCODE_KP_PERIOD:
            return kVkDecimal;
        case SDL_SCANCODE_KP_DIVIDE:
            return kVkDivide;
        case SDL_SCANCODE_KP_ENTER:
            return kVkReturn;
        case SDL_SCANCODE_NUMLOCKCLEAR:
            return kVkNumberLock;  // (the keypad's Clear)
        case SDL_SCANCODE_SEMICOLON:
            return kVkOem1;
        case SDL_SCANCODE_EQUALS:
            return kVkOemPlus;
        case SDL_SCANCODE_COMMA:
            return kVkOemComma;
        case SDL_SCANCODE_MINUS:
            return kVkOemMinus;
        case SDL_SCANCODE_PERIOD:
            return kVkOemPeriod;
        case SDL_SCANCODE_SLASH:
            return kVkOem2;
        case SDL_SCANCODE_GRAVE:
            return kVkOem3;
        case SDL_SCANCODE_LEFTBRACKET:
            return kVkOem4;
        case SDL_SCANCODE_BACKSLASH:
            return kVkOem5;
        case SDL_SCANCODE_RIGHTBRACKET:
            return kVkOem6;
        case SDL_SCANCODE_APOSTROPHE:
            return kVkOem7;
        default:
            return 0;
    }
}

void setKey(Input& input, const SDL_KeyboardEvent& key, bool down) {
    bool* vk = input.vk;
    if (const u8 code = windowsKey(key.scancode)) vk[code] = down;

    // The generic codes follow their left and right keys
    vk[kVkShift] = vk[kVkLShift] || vk[kVkRShift];
    vk[kVkControl] = vk[kVkLControl] || vk[kVkRControl];
    vk[kVkMenu] = vk[kVkLMenu] || vk[kVkRMenu];
    input.shift = vk[kVkShift];

    const SDL_Keycode character = plainKey(key.scancode);
    if (character > 0 && character < Input::kKeyCount) input.keys[character] = down;  // (letters are lowercase)
}

namespace {

// XINPUT_GAMEPAD's wButtons (XInput.h)
enum : u16 {
    kDpadUp = 0x0001,
    kDpadDown = 0x0002,
    kDpadLeft = 0x0004,
    kDpadRight = 0x0008,
    kStart = 0x0010,
    kBack = 0x0020,
    kLeftThumb = 0x0040,
    kRightThumb = 0x0080,
    kLeftShoulder = 0x0100,
    kRightShoulder = 0x0200,
    kA = 0x1000,
    kB = 0x2000,
    kX = 0x4000,
    kY = 0x8000
};

// SDL's buttons by position (south is the Xbox pad's A) to XInput's
struct ButtonBit {
    SDL_GamepadButton button;
    u16 bit;
};

constexpr ButtonBit kButtons[] = {
    {SDL_GAMEPAD_BUTTON_DPAD_UP, kDpadUp},
    {SDL_GAMEPAD_BUTTON_DPAD_DOWN, kDpadDown},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, kDpadLeft},
    {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, kDpadRight},
    {SDL_GAMEPAD_BUTTON_START, kStart},
    {SDL_GAMEPAD_BUTTON_BACK, kBack},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK, kLeftThumb},
    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, kRightThumb},
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, kLeftShoulder},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, kRightShoulder},
    {SDL_GAMEPAD_BUTTON_SOUTH, kA},
    {SDL_GAMEPAD_BUTTON_EAST, kB},
    {SDL_GAMEPAD_BUTTON_WEST, kX},
    {SDL_GAMEPAD_BUTTON_NORTH, kY},
};

// The ranges of SDL's axis values and XInput's trigger bytes
constexpr i32 kSdlAxisMax = 32767;  // SDL's largest axis value (a trigger's 0..32767, a stick's -32768..32767)
constexpr i32 kSdlAxisHalfRound = 16383;  // half of kSdlAxisMax rounded down: the rounding term of the trigger's scale
constexpr i32 kXInputTriggerMax = 255;  // XInput's trigger is a byte
constexpr Sint16 kSdlAxisMin = -32768;  // a stick's far end: its negation does not fit

// [I] SDL's values back to XInput's ranges (docs/deviations.md T63). A trigger: SDL's XInput driver
// sends t * 257 - 32768, which the gamepad mapping scales to 0..32767, so t is v * 255 / 32767
// rounded. A stick's y is down in SDL: -y, its centre 0 (exact for the GameController framework's
// pads, -y * 32767; one count off for the drivers that send ~y)
u8 trigger(Sint16 value) {
    return value <= 0 ? 0 : u8((i32(value) * kXInputTriggerMax + kSdlAxisHalfRound) / kSdlAxisMax);
}

i16 thumbY(Sint16 value) { return i16(value == kSdlAxisMin ? kSdlAxisMax : -value); }

bool same(const XInputPad& left, const XInputPad& right) {
    return left.connected == right.connected && left.buttons == right.buttons &&
           left.leftTrigger == right.leftTrigger && left.rightTrigger == right.rightTrigger &&
           left.thumbLX == right.thumbLX && left.thumbLY == right.thumbLY && left.thumbRX == right.thumbRX &&
           left.thumbRY == right.thumbRY;
}

}  // namespace

Gamepads::Gamepads() : log_(Gear::switchGet("ZD_PAD_LOG") != nullptr) {}

Gamepads::~Gamepads() {
    for (SDL_Gamepad*& gamepad : slots_) {
        if (gamepad) {
            SDL_CloseGamepad(gamepad);
            gamepad = nullptr;
        }
    }
}

void Gamepads::added(SDL_JoystickID id) {
    for (SDL_Gamepad* gamepad : slots_)
        if (gamepad && SDL_GetGamepadID(gamepad) == id) return;

    // The user index: the pad's player index when it has a free one, else the first free (XInput
    // has four)
    i32 slot = SDL_GetGamepadPlayerIndexForID(id);
    if (slot < 0 || slot >= kXInputUserCount || slots_[slot]) {
        slot = -1;
        for (i32 i = 0; i < kXInputUserCount && slot < 0; i++)
            if (!slots_[i]) slot = i;
    }

    if (slot < 0) {
        LOG_WARN("pad: %s ignored (XInput's four user indices are taken)", SDL_GetGamepadNameForID(id));
        return;
    }

    SDL_Gamepad* gamepad = SDL_OpenGamepad(id);
    if (!gamepad) {
        LOG_WARN("pad: %s", SDL_GetError());
        return;
    }

    SDL_SetGamepadPlayerIndex(gamepad, slot);
    slots_[slot] = gamepad;
    LOG_INFO("pad %d: %s connected", slot, SDL_GetGamepadName(gamepad));
}

void Gamepads::removed(SDL_JoystickID id) {
    for (i32 i = 0; i < kXInputUserCount; i++) {
        if (!slots_[i] || SDL_GetGamepadID(slots_[i]) != id) continue;

        LOG_INFO("pad %d: %s disconnected", i, SDL_GetGamepadName(slots_[i]));
        SDL_CloseGamepad(slots_[i]);
        slots_[i] = nullptr;
    }
}

void Gamepads::read(XInputPad (&pads)[kXInputUserCount]) {
    for (i32 i = 0; i < kXInputUserCount; i++) {
        XInputPad pad;
        if (SDL_Gamepad* gamepad = slots_[i]) {
            pad.connected = true;
            for (const ButtonBit& entry : kButtons)
                if (SDL_GetGamepadButton(gamepad, entry.button)) pad.buttons |= entry.bit;

            pad.leftTrigger = trigger(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
            pad.rightTrigger = trigger(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
            pad.thumbLX = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX);
            pad.thumbLY = thumbY(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY));
            pad.thumbRX = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTX);
            pad.thumbRY = thumbY(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTY));
        }

        // XInput's packet number changes with the state (the exe's device reads a state only when
        // it does, 0x567340)
        pad.packet = same(pad, last_[i]) ? last_[i].packet : last_[i].packet + 1;
        if (log_ && pad.packet != last_[i].packet)
            Gear::traceWrite(Gear::Channel::PadLog,
                             "pad %d: %s packet %u buttons %04X triggers %u %u left %d,%d right %d,%d\n", i,
                             pad.connected ? "on" : "off", pad.packet, pad.buttons, pad.leftTrigger, pad.rightTrigger,
                             pad.thumbLX, pad.thumbLY, pad.thumbRX, pad.thumbRY);

        last_[i] = pad;
        pads[i] = pad;
    }
}

void Gamepads::rumble(i32 pad, u16 low, u16 high, u32 durationMs) {
    if (pad < 0 || pad >= kXInputUserCount || !slots_[pad]) return;

    // [I] SDL's timed motor pulse is the macOS equivalent of the PC's XInputSetState.
    if (log_)
        Gear::traceWrite(Gear::Channel::PadLog, "pad %d: rumble low %u high %u duration %u ms\n", pad, low, high,
                         durationMs);
    if (!SDL_RumbleGamepad(slots_[pad], low, high, durationMs))
        LOG_WARN("pad %d: rumble failed: %s", pad, SDL_GetError());
}

}  // namespace Host::Platform::Sdl
