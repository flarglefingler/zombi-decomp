#pragma once

// MouseLog: ZD_MOUSE_LOG=1, the gamecode's side of the windowed mouse diagnostics (the host's side is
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
// Host-only: it reads the inspection record (Abi/Inspection.h) and prints to stderr; nothing here
// reaches the game's state.
#include <cstdio>
#include <cstdlib>

#include "Abi/Inspection.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace Host::App {

class MouseLog {
public:
    static bool enabled() {
        static const bool on = [] {
            const char* value = Gear::switchGet("ZD_MOUSE_LOG");
            return value && *value && *value != '0';
        }();

        return on;
    }

    // Once a frame in play, after the game's frame
    void frame(u32 number, const DrcInfo& info, bool leftDown) {
        if (!enabled() || !info.present) return;

        // Every open application lets the mouse go except these four
        const bool freesMouse = info.current >= 0 && info.current != kSniperApplication &&
                                info.current != kMiniMapApplication && info.current != kScannerApplication &&
                                info.current != kMountedWeaponApplication;

        const bool changed = !started_ || info.current != last_.current || info.mouseHeld != last_.mouseHeld ||
                             info.zonesUsed != last_.zonesUsed || info.actionSet != last_.actionSet ||
                             leftDown != leftDown_;

        if (changed)
            Gear::trace(
                Gear::Channel::Mouse,
                "mouse-log %u game: application %d held %d action-set %d touch %X down %d zones %u/128 button %d\n",
                number, info.current, int(info.mouseHeld), info.actionSet, info.touchFlags, int(info.touchDown),
                info.zonesUsed, int(leftDown));
        started_ = true;

        if (info.zonesUsed >= kZonesFullFrom) {
            if (!zonesFull_)
                stuck(number, "touch zones almost all taken: the UIs that need one stop answering the mouse");
            zonesFull_ = true;
        } else if (info.zonesUsed < kZonesFreeBelow) {
            zonesFull_ = false;
        }

        if (info.touchDown && !leftDown) {
            if (++downNoButton_ == kFramesUntilStuckDown) stuck(number, "the touch is down but the left button is up");
        } else {
            downNoButton_ = 0;
        }

        if (info.touchFlags & kTouchPressPending) {
            if (++pending_ == kFramesUntilStuckPending)
                stuck(number, "a press is pending: the controller isn't taking the touch");
        } else {
            pending_ = 0;
        }

        if (info.ready && info.mouseHeld == freesMouse) {
            if (++holdWrong_ == kFramesUntilStuckHold)
                stuck(number, freesMouse ? "an application is open but the mouse is still held at the window's centre"
                                         : "no application is open but the mouse is let go");
        } else {
            holdWrong_ = 0;
        }

        leftDown_ = leftDown;
        last_ = info;
    }

private:
    // The DRC manager's application types the mouse stays held for (the gamecode's DRCManager::Application:
    // kSniper 7, kMiniMap 11, the scanner 18, kMountedWeaponApplication 19)
    static constexpr i32 kSniperApplication = 7;
    static constexpr i32 kMiniMapApplication = 11;
    static constexpr i32 kScannerApplication = 0x12;
    static constexpr i32 kMountedWeaponApplication = 0x13;

    // The thresholds of the diagnostics ([I]: ours, picked by the text above; the controller has 128 zones)
    static constexpr u32 kZonesFullFrom = 120;         // [I] "all but a few" of the 128 zones taken: report
    static constexpr u32 kZonesFreeBelow = 100;  // [I] fewer than this taken: the next episode may report again
    static constexpr u32 kTouchPressPending = 0x200;  // the controller's touch flag: a press waits to be taken
    static constexpr u32 kFramesUntilStuckDown = 30;  // [I] frames of touch down with the button up
    static constexpr u32 kFramesUntilStuckPending = 5;  // [I] frames of a press pending
    static constexpr u32 kFramesUntilStuckHold = 30;  // [I] frames of the mouse hold disagreeing

    static void stuck(u32 number, const char* why) {
        Gear::trace(Gear::Channel::Mouse, "mouse-log %u game: STUCK: %s\n", number, why);
    }

    DrcInfo last_;
    bool started_ = false;
    bool leftDown_ = false;
    bool zonesFull_ = false;
    u32 downNoButton_ = 0;
    u32 pending_ = 0;
    u32 holdWrong_ = 0;
};

}  // namespace Host::App
