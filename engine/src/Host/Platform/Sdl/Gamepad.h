#pragma once

#include <SDL3/SDL_gamepad.h>

#include "Platform/App.h"

// The pads (docs/player.md, The pad): SDL's gamepads as XInput's four user indices, each read
// every frame into the XINPUT_GAMEPAD that ZOMBI.exe's pad device polls (XInputGetState, 0x5677A0).
// What the exe does with it (its buttons, dead zones and trigger threshold) is the engine's.
namespace Host::Platform::Sdl {

class Gamepads {
public:
    Gamepads();
    ~Gamepads();
    Gamepads(const Gamepads&) = delete;
    Gamepads& operator=(const Gamepads&) = delete;

    // SDL_EVENT_GAMEPAD_ADDED / _REMOVED (SDL sends ADDED for the pads already there at start)
    void added(SDL_JoystickID id);
    void removed(SDL_JoystickID id);

    // This frame's state of each user index
    void read(XInputPad (&pads)[4]);

    // Gear's XInputSetState motors (0x567910), for the requested pulse duration.
    void rumble(i32 pad, u16 low, u16 high, u32 durationMs);

private:
    SDL_Gamepad* slots_[4] = {};
    XInputPad last_[4];  // the state last read (its packet number counts the changes)
    bool log_ = false;   // ZD_PAD_LOG: each change of a pad's state
};

}  // namespace Host::Platform::Sdl
