#pragma once

#include "gear/types.h"
#include <utility>
#include <vector>

// lynutils::DisplayInterface (the name the DLL asks the registry for, string 0x10319F20; the exe's,
// registered by 0x607F40 with the constructor 0x609700, vtable 0xC8FAA0): which displays a view
// renders to. The views are the exe's four (0x615560: the world's +0x7618 + index × 0x178, the
// same CAM_View* reach); the DLL's views manager (rabbids::ViewportManager, 0x102E0040) sets them.
// The DLL keeps the interface in 0x10397C8C.
namespace lynutils {

class DisplayInterface {
public:
    // vt+0x18 (0x6D8FE0): view `view` (below 4)'s +0x16C = (+0x16C & ~mask) | value: the displays it
    // renders to (0x100 the TV, 0x200 the GamePad, 0x400 both by the views manager's mode 6; 1 << the
    // view's index; the views manager's 0x10, 0x20, 0x40, 0x100000 by its mode)
    virtual void zd_ViewDisplaySet(u32 view, u32 value, u32 mask) = 0;

    // vt+0x1C (0x6D9030): its +0x170 the same way (the views manager's 0x10000 / 0x20000 by the game
    // manager's tests, 0x200000 by its mode 6)
    virtual void zd_ViewDisplay2Set(u32 view, u32 value, u32 mask) = 0;

    // vt+0x40 (0x6D8F80): its +0x174, on or off
    virtual void zd_ViewDisplayOnSet(u32 view, bool on) = 0;

    // vt+0x48 (0x6D8DD0): sends WM_CLOSE (0x10) to the main window.
    virtual void zd_Quit() = 0;

    // vt+0x20/0x24/0x30 (0x6D84C0/0x6D84A0/0x6D8F50): brightness
    // maps the menu's 0..100 to a gamma setting in [0.5, 2.0].
    virtual f32 zd_GammaMinGet() const = 0;
    virtual f32 zd_GammaMaxGet() const = 0;
    virtual void zd_GammaSet(f32 gamma) = 0;

    // vt+0x34 (0x6D8520): PC adapter display modes, enumerated at 0x5A1000.
    virtual std::vector<std::pair<u32, u32>> zd_DisplayModesGet() const = 0;

    // [I] Host presentation bridge for 0x101A9BF0's pending resolution,
    // fullscreen and VSync fields. The original commits them through its
    // D3D9 display reset; SDL/Metal performs the equivalent window change.
    virtual void zd_PresentationSet(u32 width, u32 height, bool fullscreen, bool vsync) = 0;

protected:
    ~DisplayInterface() = default;
};

}  // namespace lynutils
