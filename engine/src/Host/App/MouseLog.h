#pragma once

// ZD_MOUSE_LOG=1: the gamecode's side of the windowed mouse diagnostics (the host's side is
// Platform/Sdl/MouseDiag.h; docs/engine.md, Debug environment variables; docs/known-bugs.md, the
// mouse on the GamePad's screen). Off by default. The viewer hands it the controller's touch state
// once a frame; it prints a line when the application, the mouse hold or the touch zones change, and
// a "STUCK" line (once per episode) when the touch looks stuck:
//   - all (or all but a few) of the controller's 128 touch zones are taken: the zones the inventory,
//     the mashing and the close button make come back 0xFFFF and nothing answers the mouse there;
//   - the touch is down while the left button is up (a release that never came);
//   - a press has been pending (flags 0x200) for several frames (the controller isn't updating);
//   - the mouse hold (the keyboard input's +0x428) disagrees with the application that is open (an
//     application other than the minimap, the sniper's, the scanner's and the mounted weapon's lets
//     the mouse go; with none open it is held).
#include <cstdio>
#include <cstdlib>

#include "Abi/Inspection.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::App {

class MouseLog {
public:
    static bool enabled() {
        static const bool on = [] {
            const char* v = Gear::switchGet("ZD_MOUSE_LOG");
            return v && *v && *v != '0';
        }();

        return on;
    }

    // Once a frame in play, after the game's frame
    void frame(u32 number, const DrcInfo& d, bool leftDown) {
        if (!enabled() || !d.present) return;
        const bool freesMouse =
            d.current >= 0 && d.current != 7 && d.current != 11 && d.current != 0x12 && d.current != 0x13;
        if (!started_ || d.current != last_.current || d.mouseHeld != last_.mouseHeld ||
            d.zonesUsed != last_.zonesUsed || d.actionSet != last_.actionSet || leftDown != leftDown_)
            std::fprintf(
                stderr,
                "mouse-log %u game: application %d held %d action-set %d touch %X down %d zones %u/128 button %d\n",
                number, d.current, int(d.mouseHeld), d.actionSet, d.touchFlags, int(d.touchDown), d.zonesUsed,
                int(leftDown));
        started_ = true;

        if (d.zonesUsed >= 120) {
            if (!zonesFull_)
                stuck(number, "touch zones almost all taken: the UIs that need one stop answering the mouse");
            zonesFull_ = true;
        } else if (d.zonesUsed < 100) {
            zonesFull_ = false;
        }

        if (d.touchDown && !leftDown) {
            if (++downNoButton_ == 30) stuck(number, "the touch is down but the left button is up");
        } else {
            downNoButton_ = 0;
        }

        if (d.touchFlags & 0x200) {
            if (++pending_ == 5) stuck(number, "a press is pending: the controller isn't taking the touch");
        } else {
            pending_ = 0;
        }

        if (d.ready && d.mouseHeld == freesMouse) {
            if (++holdWrong_ == 30)
                stuck(number, freesMouse ? "an application is open but the mouse is still held at the window's centre"
                                         : "no application is open but the mouse is let go");
        } else {
            holdWrong_ = 0;
        }

        leftDown_ = leftDown;
        last_ = d;
    }

private:
    static void stuck(u32 number, const char* why) {
        std::fprintf(stderr, "mouse-log %u game: STUCK: %s\n", number, why);
    }

    DrcInfo last_;
    bool started_ = false, leftDown_ = false, zonesFull_ = false;
    u32 downNoButton_ = 0, pending_ = 0, holdWrong_ = 0;
};

}  // namespace Host::App
