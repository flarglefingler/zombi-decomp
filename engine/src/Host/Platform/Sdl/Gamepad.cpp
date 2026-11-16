#include "Platform/Sdl/Gamepad.h"

#include <cstdlib>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Platform::Sdl {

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
