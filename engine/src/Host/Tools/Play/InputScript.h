#pragma once

#include <string>
#include <vector>

#include "Input/Input.h"

// A scripted input for offline runs of the player (ZOMBI --play --play-input, the headless mode):
// not the game's. Each step is the IO input (Input/Input.h) held for a number of frames. One step
// per line, `frames [keys] [mouseX,mouseY] [pad:button] [pad:axis=value]`:
//
//   # 2 s walking forward, then half a second sprinting while turning right
//   120 W
//   30 W+LShift 40,0
//   60 .              (nothing held)
//
// Keys are joined with '+': letters and digits, LShift, RShift, LCtrl, LAlt, Space, Tab, Enter,
// Esc, Delete, Up, Down, Left, Right, Grave (the key of ` and ~), Minus, Period, Comma, Semicolon, the mouse buttons LMB, RMB,
// MMB, and the wheel's WheelUp and WheelDown (a notch, 120 of DirectInput's lZ, each frame the step lasts). The mouse numbers are counts per
// frame (x right, y down, like IO_MouseMove).
// `pad:` supplies XInput slot 0: A/B/X/Y, Back/Start, LB/RB, LS/RS clicks, Up/Right/Down/Left,
// LT/RT=0..255, LX/LY/RX/RY=-32768..32767. `pad:on` connects without an active control.
// `unfocused`: the game's window isn't the active one for the step (io::Input::windowActive).
namespace Host::Tools {

struct InputStep {
    u32 frames = 0;
    LyN::Input::Input input;
};

// From the text of a script, or a file path. Throws core::LoadError on a bad line.
std::vector<InputStep> parseInputScript(const std::string& text);
std::vector<InputStep> loadInputScript(const std::string& pathOrText);

// The Windows virtual key for a key name, 0 if unknown ("W" 0x57, "LShift" 0xA0, ...).
int virtualKey(const std::string& name);

}  // namespace Host::Tools
