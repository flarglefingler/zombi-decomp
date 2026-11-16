#include "Platform/Sdl/Keyboard.h"

#include <SDL3/SDL_keyboard.h>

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

}  // namespace Host::Platform::Sdl
