#include "Rabbids/UserInterface/Menus/Developer/debug_input.h"

#include <array>

#include "Rabbids/Library/Interfaces.h"

namespace Rabbids {

namespace {
std::array<bool, DebugInput::kCount> g_host{}, g_now{};

// The LyN pad masks (io::Interface vt+0xA4)
constexpr u32 kMask[DebugInput::kCount] = {0x1000, 0x4000, 0x8000, 0x2000, 1, 2, 0x200, 4, 8, 0};
}  // namespace

void DebugInput::hostPress(Button button) { g_host[button] = true; }

void DebugInput::frame() {
    g_now = g_host;
    g_host = {};
    if (!g_io_Interface) return;
    for (i32 pad = 0, n = 7; pad < n; ++pad) {
        if (!g_io_Interface->padExists(pad)) continue;
        for (u8 b = 0; b < kFlyCombo; ++b)  // (the pad's own LB + RB is action 1, read by the controller)
            if (g_io_Interface->padJustPressed(pad, kMask[b])) g_now[b] = true;
    }
}

bool DebugInput::pressed(Button button) { return g_now[button]; }

}  // namespace Rabbids
