#pragma once

#include <SDL3/SDL_events.h>

#include "platform/app.h"

// The keyboard (docs/engine.md, Play mode): SDL's key events to the Windows virtual keys the
// game's key table uses (Input::vk) and to the key presses a text field reads (KeyPress).
namespace platform::sdl {

// SDL's scancode (a key's position) to its Windows virtual key; 0 for none
u8 windowsKey(SDL_Scancode code);

// A key down or up into Input: its virtual key (a modifier also sets the generic code), its
// character without modifiers in Input::keys, and Input::shift
void setKey(Input& input, const SDL_KeyboardEvent& key, bool down);

// A key down as the handler's keyPress gets it
KeyPress keyPress(const SDL_KeyboardEvent& key);

}  // namespace platform::sdl
