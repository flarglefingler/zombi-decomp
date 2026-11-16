#pragma once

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
// (Host/App/viewer.cpp, mouseLog).
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Gear/Core/Types.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Platform::Sdl {

struct MouseSample {
    bool focus = false;       // the window has the keyboard focus
    bool captured = false;    // the host holds the mouse (SDL's relative mode asked)
    bool sdlRelative = false; // SDL's own answer (SDL_GetWindowRelativeMouseMode)
    bool wanted = false;      // the handler wants the capture
    u32 buttons = 0;          // io mouse buttons
    f32 pointerX = 0, pointerY = 0;
    f32 rawX = 0, rawY = 0;   // the frame's mouse movement
    f64 seconds = 0;
};

class MouseDiag {
public:
    static bool enabled() {
        static const bool on = [] {
            const char* v = Gear::switchGet("ZD_MOUSE_LOG");
            return v && *v && *v != '0';
        }();

        return on;
    }

    // Once a frame, after the frame's input is gathered; buttonEvent when this frame's events
    // included a button press or release
    void frame(const MouseSample& s, bool buttonEvent) {
        if (!enabled()) return;
        n_++;
        if (buttonEvent) lastButtonEvent_ = s.seconds;
        if (!started_ || s.focus != last_.focus || s.captured != last_.captured || s.sdlRelative != last_.sdlRelative ||
            s.buttons != last_.buttons || s.wanted != last_.wanted) {
            std::fprintf(
                stderr,
                "mouse-log %u %.3f focus %d captured %d wanted %d sdl-relative %d buttons %X pointer %.3f %.3f\n", n_,
                s.seconds, int(s.focus), int(s.captured), int(s.wanted), int(s.sdlRelative), s.buttons, s.pointerX,
                s.pointerY);
        }

        if (!started_) lastButtonEvent_ = s.seconds;
        started_ = true;

        // 1) the capture and SDL's relative mode disagree
        if (s.focus && s.captured != s.sdlRelative) {
            if (++disagree_ == 3) stuck(s, "SDL's relative mode and the host's capture disagree");
        } else {
            disagree_ = 0;
        }

        // 2) a free cursor whose pointer doesn't follow the mouse
        const bool moved =
            std::fabs(s.pointerX - last_.pointerX) > 1e-6f || std::fabs(s.pointerY - last_.pointerY) > 1e-6f;
        if (!s.captured && s.focus && !moved && (s.rawX != 0 || s.rawY != 0)) {
            if (++frozen_ == 90) stuck(s, "the mouse moves but the pointer doesn't");
        } else if (moved || s.captured) {
            frozen_ = 0;
        }

        // 3) a button down for a long time with no event
        if (s.buttons != 0 && s.seconds - lastButtonEvent_ > 30.0) {
            if (!buttonStuck_) stuck(s, "a button has been down for 30 s without an event");
            buttonStuck_ = true;
        } else if (s.buttons == 0) {
            buttonStuck_ = false;
        }

        // 4) a button down in a window without focus
        if (s.buttons != 0 && !s.focus) {
            if (!unfocusedDown_)
                stuck(s, "a button is down while the window has no focus (its release goes elsewhere)");
            unfocusedDown_ = true;
        } else {
            unfocusedDown_ = false;
        }

        last_ = s;
    }

private:
    void stuck(const MouseSample& s, const char* why) const {
        std::fprintf(
            stderr, "mouse-log %u %.3f STUCK: %s (focus %d captured %d sdl-relative %d buttons %X pointer %.3f %.3f)\n",
            n_, s.seconds, why, int(s.focus), int(s.captured), int(s.sdlRelative), s.buttons, s.pointerX, s.pointerY);
    }

    MouseSample last_;
    bool started_ = false, buttonStuck_ = false, unfocusedDown_ = false;
    u32 n_ = 0, disagree_ = 0, frozen_ = 0;
    f64 lastButtonEvent_ = 0;
};

}  // namespace Host::Platform::Sdl
