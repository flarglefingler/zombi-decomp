#include "Platform/Sdl/SdlInput.h"

#include <SDL3/SDL_keyboard.h>
#include <cstdlib>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/DebugSwitches.h"

// SdlInput (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   keyboard.cpp                       windowsKey, setKey
//   gamepad.cpp                        Gamepads

namespace Host::Platform::Sdl {

namespace {

// The key's character with no modifier held, on the current layout ('a' for the A key on QWERTY),
// as SDL's key events give it (a layout without Latin letters gives QWERTY's, so Cmd+V and W/A/S/D
// work on it)
SDL_Keycode plainKey(SDL_Scancode code) { return SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, true); }

}  // namespace

u8 windowsKey(SDL_Scancode code) {
    // By position, as the macOS key codes (Carbon kVK_*) were mapped before SDL: the same keys
    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) return u8('A' + (code - SDL_SCANCODE_A));
    if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9) return u8('1' + (code - SDL_SCANCODE_1));
    if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F12) return u8(0x70 + (code - SDL_SCANCODE_F1));
    if (code >= SDL_SCANCODE_KP_1 && code <= SDL_SCANCODE_KP_9) return u8(0x61 + (code - SDL_SCANCODE_KP_1));

    switch (code) {
        case SDL_SCANCODE_0:
            return '0';
        case SDL_SCANCODE_RETURN:
            return 0x0D;
        case SDL_SCANCODE_TAB:
            return 0x09;
        case SDL_SCANCODE_SPACE:
            return 0x20;
        case SDL_SCANCODE_BACKSPACE:
            return 0x08;
        case SDL_SCANCODE_ESCAPE:
            return 0x1B;
        case SDL_SCANCODE_CAPSLOCK:
            return 0x14;
        case SDL_SCANCODE_LSHIFT:
            return 0xA0;
        case SDL_SCANCODE_RSHIFT:
            return 0xA1;
        case SDL_SCANCODE_LCTRL:
            return 0xA2;
        case SDL_SCANCODE_RCTRL:
            return 0xA3;
        case SDL_SCANCODE_LALT:
            return 0xA4;
        case SDL_SCANCODE_RALT:
            return 0xA5;      // option
        case SDL_SCANCODE_LGUI:
            return 0x5B;
        case SDL_SCANCODE_RGUI:
            return 0x5C;      // command
        case SDL_SCANCODE_LEFT:
            return 0x25;
        case SDL_SCANCODE_UP:
            return 0x26;
        case SDL_SCANCODE_RIGHT:
            return 0x27;
        case SDL_SCANCODE_DOWN:
            return 0x28;
        case SDL_SCANCODE_INSERT:
            return 0x2D;  // (Apple's Help key)
        case SDL_SCANCODE_DELETE:
            return 0x2E;  // (forward delete)
        case SDL_SCANCODE_HOME:
            return 0x24;
        case SDL_SCANCODE_END:
            return 0x23;
        case SDL_SCANCODE_PAGEUP:
            return 0x21;
        case SDL_SCANCODE_PAGEDOWN:
            return 0x22;
        case SDL_SCANCODE_KP_0:
            return 0x60;
        case SDL_SCANCODE_KP_MULTIPLY:
            return 0x6A;
        case SDL_SCANCODE_KP_PLUS:
            return 0x6B;
        case SDL_SCANCODE_KP_MINUS:
            return 0x6D;
        case SDL_SCANCODE_KP_PERIOD:
            return 0x6E;
        case SDL_SCANCODE_KP_DIVIDE:
            return 0x6F;
        case SDL_SCANCODE_KP_ENTER:
            return 0x0D;
        case SDL_SCANCODE_NUMLOCKCLEAR:
            return 0x90;  // (the keypad's Clear)
        case SDL_SCANCODE_SEMICOLON:
            return 0xBA;
        case SDL_SCANCODE_EQUALS:
            return 0xBB;
        case SDL_SCANCODE_COMMA:
            return 0xBC;
        case SDL_SCANCODE_MINUS:
            return 0xBD;
        case SDL_SCANCODE_PERIOD:
            return 0xBE;
        case SDL_SCANCODE_SLASH:
            return 0xBF;
        case SDL_SCANCODE_GRAVE:
            return 0xC0;
        case SDL_SCANCODE_LEFTBRACKET:
            return 0xDB;
        case SDL_SCANCODE_BACKSLASH:
            return 0xDC;
        case SDL_SCANCODE_RIGHTBRACKET:
            return 0xDD;
        case SDL_SCANCODE_APOSTROPHE:
            return 0xDE;
        default:
            return 0;
    }
}

void setKey(Input& input, const SDL_KeyboardEvent& key, bool down) {
    bool* vk = input.vk;
    if (const u8 code = windowsKey(key.scancode)) vk[code] = down;

    // The generic codes follow their left and right keys
    vk[0x10] = vk[0xA0] || vk[0xA1];
    vk[0x11] = vk[0xA2] || vk[0xA3];
    vk[0x12] = vk[0xA4] || vk[0xA5];
    input.shift = vk[0x10];
    const SDL_Keycode c = plainKey(key.scancode);
    if (c > 0 && c < 128) input.keys[c] = down;  // (letters are lowercase)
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

// [I] SDL's values back to XInput's ranges (docs/deviations.md T63). A trigger: SDL's XInput driver
// sends t * 257 - 32768, which the gamepad mapping scales to 0..32767, so t is v * 255 / 32767
// rounded. A stick's y is down in SDL: -y, its centre 0 (exact for the GameController framework's
// pads, -y * 32767; one count off for the drivers that send ~y)
u8 trigger(Sint16 v) { return v <= 0 ? 0 : u8((i32(v) * 255 + 16383) / 32767); }
i16 thumbY(Sint16 v) { return i16(v == -32768 ? 32767 : -v); }

bool same(const XInputPad& a, const XInputPad& b) {
    return a.connected == b.connected && a.buttons == b.buttons && a.leftTrigger == b.leftTrigger &&
           a.rightTrigger == b.rightTrigger && a.thumbLX == b.thumbLX && a.thumbLY == b.thumbLY &&
           a.thumbRX == b.thumbRX && a.thumbRY == b.thumbRY;
}

}  // namespace

Gamepads::Gamepads() : log_(Gear::switchGet("ZD_PAD_LOG") != nullptr) {}

Gamepads::~Gamepads() {
    for (SDL_Gamepad*& g : slots_)
        if (g) SDL_CloseGamepad(g), g = nullptr;
}

void Gamepads::added(SDL_JoystickID id) {
    for (SDL_Gamepad* g : slots_)
        if (g && SDL_GetGamepadID(g) == id) return;

    // The user index: the pad's player index when it has a free one, else the first free (XInput
    // has four)
    i32 slot = SDL_GetGamepadPlayerIndexForID(id);
    if (slot < 0 || slot >= 4 || slots_[slot]) {
        slot = -1;
        for (i32 i = 0; i < 4 && slot < 0; i++)
            if (!slots_[i]) slot = i;
    }

    if (slot < 0) {
        LOG_WARN("pad: %s ignored (XInput's four user indices are taken)", SDL_GetGamepadNameForID(id));
        return;
    }

    SDL_Gamepad* g = SDL_OpenGamepad(id);
    if (!g) {
        LOG_WARN("pad: %s", SDL_GetError());
        return;
    }

    SDL_SetGamepadPlayerIndex(g, slot);
    slots_[slot] = g;
    LOG_INFO("pad %d: %s connected", slot, SDL_GetGamepadName(g));
}

void Gamepads::removed(SDL_JoystickID id) {
    for (i32 i = 0; i < 4; i++) {
        if (!slots_[i] || SDL_GetGamepadID(slots_[i]) != id) continue;
        LOG_INFO("pad %d: %s disconnected", i, SDL_GetGamepadName(slots_[i]));
        SDL_CloseGamepad(slots_[i]);
        slots_[i] = nullptr;
    }
}

void Gamepads::read(XInputPad (&pads)[4]) {
    for (i32 i = 0; i < 4; i++) {
        XInputPad p;
        if (SDL_Gamepad* g = slots_[i]) {
            p.connected = true;
            for (const ButtonBit& b : kButtons)
                if (SDL_GetGamepadButton(g, b.button)) p.buttons |= b.bit;
            p.leftTrigger = trigger(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
            p.rightTrigger = trigger(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
            p.thumbLX = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX);
            p.thumbLY = thumbY(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY));
            p.thumbRX = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTX);
            p.thumbRY = thumbY(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTY));
        }

        // XInput's packet number changes with the state (the exe's device reads a state only when
        // it does, 0x567340)
        p.packet = same(p, last_[i]) ? last_[i].packet : last_[i].packet + 1;
        if (log_ && p.packet != last_[i].packet)
            LOG_INFO("pad %d: %s packet %u buttons %04X triggers %u %u left %d,%d right %d,%d", i,
                     p.connected ? "on" : "off", p.packet, p.buttons, p.leftTrigger, p.rightTrigger, p.thumbLX,
                     p.thumbLY, p.thumbRX, p.thumbRY);
        last_[i] = p;
        pads[i] = p;
    }
}

void Gamepads::rumble(i32 pad, u16 low, u16 high, u32 durationMs) {
    if (pad < 0 || pad >= 4 || !slots_[pad]) return;

    // [I] SDL's timed motor pulse is the macOS equivalent of the PC's XInputSetState.
    if (log_) LOG_INFO("pad %d: rumble low %u high %u duration %u ms", pad, low, high, durationMs);
    if (!SDL_RumbleGamepad(slots_[pad], low, high, durationMs))
        LOG_WARN("pad %d: rumble failed: %s", pad, SDL_GetError());
}

}  // namespace Host::Platform::Sdl
