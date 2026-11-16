#pragma once

#include "Input/Input.h"

namespace LyN::Input {

// [I] The input device the player last used, which decides whether the movies' buttons are the pad's
// or the keyboard's while a pad is connected (docs/deviations.md T356). The exe and the DLL keep no
// such state: no code was found that clears a registered pad's "in use" flag (io::Interface vt+0x5C
// and +0x60 are called only with 1 and, at a start screen's press, the chosen pad); the rule comes
// from the retail game as the user played it (a pad plugged in and untouched shows the pad's glyph
// at the start screen; after the keyboard has been used the prompts show the keyboard's keys, and
// the next time a prompt is shown after the pad was used, the pad's button).
enum class LastDevice { None, Keyboard, Pad };

// The state after this frame's input (`before` the last frame's): a key, a mouse button, the wheel or
// a mouse move makes the keyboard the last device; a pad button pressed, a trigger past the pad's
// threshold or a stick moved past its dead zone, or a pad that has just been connected, the pad.
// With the game's window not the active one nothing counts (0x10001A80). Called by io::set.
void lastDeviceUpdate(const Input& before, const Input& now);

LastDevice lastDevice();
void lastDeviceReset();

}  // namespace LyN::Input
