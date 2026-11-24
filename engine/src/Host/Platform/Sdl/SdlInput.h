#pragma once

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Types.h"
#include "Platform/Platform.h"

// SdlInput (header): SDL3's side of the host's input, portable to every OS SDL runs on. The keyboard turns SDL's
// scancodes into the Windows virtual keys the game's key table uses (windowsKey, setKey); MouseDiag is the
// ZD_MOUSE_LOG diagnostic of the windowed host (a stuck pointer); Gamepads holds SDL's pads as XInput's four user
// indices. The window loop that feeds them is Platform/MacOS/App.mm.
// Was: keyboard.h (windowsKey, setKey), mouse_diag.h (MouseSample, MouseDiag), gamepad.h (Gamepads).
// Specified by docs/engine.md (Play mode, Debug environment variables) and docs/player.md (The pad).

namespace Host::Platform::Sdl {

// The keyboard (docs/engine.md, Play mode): SDL's key events to the Windows virtual keys the
// game's key table uses (Input::vk).
// SDL's scancode (a key's position) to its Windows virtual key; 0 for none
u8 windowsKey(SDL_Scancode code);

// A key down or up into Input: its virtual key (a modifier also sets the generic code), its
// character without modifiers in Input::keys, and Input::shift
void setKey(Input& input, const SDL_KeyboardEvent& key, bool down);

// ZD_MOUSE_LOG=1: the windowed host's mouse diagnostics (docs/engine.md, Debug environment variables;
// docs/known-bugs.md, the pointer that stops answering). Off by default. It prints one stderr line
// whenever the window's focus, the capture, SDL's relative mode or the buttons change, and a
// "STUCK" line (once per episode) when the pointer looks stuck:
//   - SDL's relative mode and the host's capture disagree for 3 frames (the cursor is held, or
//     free, when the host believes the opposite);
//   - the cursor is free but the pointer fraction hasn't moved for 90 frames although the mouse
//     reported movement (a cursor warped or held under a UI that reads it);
//   - a button has been down for 30 s without a press or release event (a release lost to a focus
//     change);
//   - a button is down while the window has no focus.
// The gamecode's side (the touch, its zones, the mouse hold) is the viewer's own line
// (Host/App/Viewer.cpp, mouseLog).
struct MouseSample {
    bool focus = false;        // the window has the keyboard focus
    bool captured = false;     // the host holds the mouse (SDL's relative mode asked)
    bool sdlRelative = false;  // SDL's own answer (SDL_GetWindowRelativeMouseMode)
    bool wanted = false;       // the handler wants the capture
    u32 buttons = 0;           // io mouse buttons
    f32 pointerX = 0;
    f32 pointerY = 0;
    f32 rawX = 0;  // the frame's mouse movement
    f32 rawY = 0;
    f64 seconds = 0;
};

class MouseDiag {
public:
    static bool enabled() {
        static const bool on = [] {
            const char* value = Gear::switchGet("ZD_MOUSE_LOG");
            return value && *value && *value != '0';
        }();

        return on;
    }

    // Once a frame, after the frame's input is gathered; buttonEvent when this frame's events
    // included a button press or release
    void frame(const MouseSample& sample, bool buttonEvent) {
        if (!enabled()) return;

        frameCount_++;
        if (buttonEvent) lastButtonEvent_ = sample.seconds;
        if (!started_ || sample.focus != last_.focus || sample.captured != last_.captured ||
            sample.sdlRelative != last_.sdlRelative || sample.buttons != last_.buttons ||
            sample.wanted != last_.wanted) {
            Gear::trace(
                Gear::Channel::Mouse,
                "mouse-log %u %.3f focus %d captured %d wanted %d sdl-relative %d buttons %X pointer %.3f %.3f\n",
                frameCount_, sample.seconds, int(sample.focus), int(sample.captured), int(sample.wanted),
                int(sample.sdlRelative), sample.buttons, sample.pointerX, sample.pointerY);
        }

        if (!started_) lastButtonEvent_ = sample.seconds;
        started_ = true;

        // 1) the capture and SDL's relative mode disagree
        if (sample.focus && sample.captured != sample.sdlRelative) {
            if (++disagreeFrames_ == kDisagreeFrames)
                stuck(sample, "SDL's relative mode and the host's capture disagree");
        } else {
            disagreeFrames_ = 0;
        }

        // 2) a free cursor whose pointer doesn't follow the mouse
        const bool moved = std::fabs(sample.pointerX - last_.pointerX) > kPointerMovedEpsilon ||
                           std::fabs(sample.pointerY - last_.pointerY) > kPointerMovedEpsilon;
        if (!sample.captured && sample.focus && !moved && (sample.rawX != 0 || sample.rawY != 0)) {
            if (++frozenFrames_ == kFrozenFrames) stuck(sample, "the mouse moves but the pointer doesn't");
        } else if (moved || sample.captured) {
            frozenFrames_ = 0;
        }

        // 3) a button down for a long time with no event
        if (sample.buttons != 0 && sample.seconds - lastButtonEvent_ > kButtonStuckSeconds) {
            if (!buttonStuck_) stuck(sample, "a button has been down for 30 s without an event");
            buttonStuck_ = true;
        } else if (sample.buttons == 0) {
            buttonStuck_ = false;
        }

        // 4) a button down in a window without focus
        if (sample.buttons != 0 && !sample.focus) {
            if (!unfocusedDown_)
                stuck(sample, "a button is down while the window has no focus (its release goes elsewhere)");
            unfocusedDown_ = true;
        } else {
            unfocusedDown_ = false;
        }

        last_ = sample;
    }

private:
    // The thresholds of the cases above
    static constexpr u32 kDisagreeFrames = 3;           // case 1: frames the capture and SDL's mode disagree
    static constexpr u32 kFrozenFrames = 90;            // case 2: frames the pointer stays although the mouse moves
    static constexpr f64 kButtonStuckSeconds = 30.0;    // case 3: seconds a button stays down with no event
    static constexpr f32 kPointerMovedEpsilon = 1e-6f;  // case 2: the pointer fraction's smallest change that moves

    void stuck(const MouseSample& sample, const char* why) const {
        Gear::trace(Gear::Channel::Mouse,
                    "mouse-log %u %.3f STUCK: %s (focus %d captured %d sdl-relative %d buttons %X pointer %.3f %.3f)\n",
                    frameCount_, sample.seconds, why, int(sample.focus), int(sample.captured), int(sample.sdlRelative),
                    sample.buttons, sample.pointerX, sample.pointerY);
    }

    MouseSample last_;
    bool started_ = false;
    bool buttonStuck_ = false;
    bool unfocusedDown_ = false;
    u32 frameCount_ = 0;
    u32 disagreeFrames_ = 0;
    u32 frozenFrames_ = 0;
    f64 lastButtonEvent_ = 0;
};

// The pads (docs/player.md, The pad): SDL's gamepads as XInput's four user indices, each read
// every frame into the XINPUT_GAMEPAD that ZOMBI.exe's pad device polls (XInputGetState, 0x5677A0).
// What the exe does with it (its buttons, dead zones and trigger threshold) is the engine's.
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
    void read(XInputPad (&pads)[kXInputUserCount]);

    // Gear's XInputSetState motors (0x567910), for the requested pulse duration.
    void rumble(i32 pad, u16 low, u16 high, u32 durationMs);

private:
    SDL_Gamepad* slots_[kXInputUserCount] = {};
    XInputPad last_[kXInputUserCount];  // the state last read (its packet number counts the changes)
    bool log_ = false;   // ZD_PAD_LOG: each change of a pad's state
};

}  // namespace Host::Platform::Sdl
