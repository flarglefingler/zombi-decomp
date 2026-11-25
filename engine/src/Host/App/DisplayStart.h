#pragma once

#include <vector>

#include "Gear/Types.h"

// DisplayStart: the display state the exe starts with, before its window exists. ZOMBI.exe's boot (0x45B830) first
// builds the engine's interfaces (0x6073D0), and the constructor of the one named lynutils::CommandLineInterface
// (0x6D80C0) reads the game's global profile, the file `ZombiU_global` (0x6D81B0): the profile's saved window mode,
// size and vertical sync become `DAT_00D9D3DC`, `DAT_00D326F0` / `DAT_00D326F4` and `DAT_00D9D3EC`. Only then does the
// boot parse its options (0x5FEA10), create the window (0x45B590: a pop-up of the saved size when the profile says full
// screen, else a captioned window) and the display (0x45B710): so the window is full screen from the first frame, the
// start-up logos included, when the profile says so, and a game with no profile file starts full screen as well.
// The gamecode applies the same saved fields again once the universe has read the file (SaveManager::globalApply);
// this is what the engine knows before that.
// Specified by docs/formats/engine_options.md (1) and docs/formats/video.md (the boot).
namespace Host::App {

// What 0x6D81B0 sets; each field is the exe's variable with its static initial value
struct DisplayStart {
    bool fullscreen = false;  // DAT_00D9D3DC (static 0)
    i32 width = -1;           // DAT_00D326F0 (static -1: the window's own, 0x500)
    i32 height = -1;          // DAT_00D326F4 (static -1: 0x2D0)
    i32 vsync = 0;            // DAT_00D9D3EC (static 0)
};

// 0x6D81B0 over the payload of `ZombiU_global` (the file without its 16-byte envelope): the first 0x800 bytes are
// scanned for the signature `DMC_` and the version word 2, and the record's fullscreen flag, width, height and vsync
// are taken (the last record found wins). A file with no such record leaves the static values. `profile` null is the
// file missing, unreadable or invalid (the read's status is not 0): the exe then starts full screen at 0x500 by 0x2D0
// with no vsync.
DisplayStart displayStartFromProfile(const std::vector<u8>* profile);

// The parser's options over what the profile set (0x5FEA10 runs after 0x6D81B0 in the boot, 0x45B830): `/fullscreen`
// sets DAT_00D9D3DC, `/res<W>x<H>` DAT_00D326F0 / DAT_00D326F4 (a width alone leaves the height) and `/vsync`
// DAT_00D9D3EC, each over the profile's value; an option not given leaves the profile's. The shipped exe only parses
// "/linfsz Data /nocpp", so this is the developer build's reading of the command line (deviations.md 23).
struct ExeOptions;
void displayStartOptionsApply(DisplayStart& display, const ExeOptions& options);

// How the window opens: its size in points (the windowed mode's), whether it opens full screen and its vertical sync
// (0x45B710 hands DAT_00D9D3EC to the display: windowed on or off, full screen 0, 1 or 2 frames; the port's layer
// has on and off)
struct WindowStart {
    bool fullscreen = false;
    u32 width = 0;
    u32 height = 0;
    bool vsync = true;
};

// The window's start state on macOS. Only the plain launch (the retail boot with no size asked for) follows the
// profile, as the exe's window does; every other window (the inspector's, `--size`, `--play`) is windowed at the size
// the caller gives. [I] The exe's full screen is a Direct3D display mode of the saved size; the port opens the
// window full screen at the desktop's resolution (docs/deviations.md T361). The windowed size is the profile's when
// it has one, else `defaultWidth` by `defaultHeight`. The saved vertical sync applies from the first frame too (the
// window's own is on).
WindowStart windowStart(const DisplayStart& display, bool plainLaunch, u32 defaultWidth, u32 defaultHeight);

}  // namespace Host::App
