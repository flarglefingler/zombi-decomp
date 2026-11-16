#pragma once

#include <SDL3/SDL_events.h>

#include "Platform/App.h"

// The keyboard (docs/engine.md, Play mode): SDL's key events to the Windows virtual keys the
// game's key table uses (Input::vk).
namespace Host::Platform::Sdl {

// SDL's scancode (a key's position) to its Windows virtual key; 0 for none
u8 windowsKey(SDL_Scancode code);

// A key down or up into Input: its virtual key (a modifier also sets the generic code), its
// character without modifiers in Input::keys, and Input::shift
void setKey(Input& input, const SDL_KeyboardEvent& key, bool down);

}  // namespace Host::Platform::Sdl
