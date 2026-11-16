#include "Rabbids/UserInterface/Menus/Developer/debug_text.h"

#include "Gear/Logging/DebugSwitches.h"

namespace rabbids {

namespace {
std::vector<DebugTextLine> g_current, g_last;
}

bool DebugText::available() {
    static const bool on =
        core::debugFeature(core::DebugFeature::Menu) || core::debugFeature(core::DebugFeature::Displays);
    return on;
}

void DebugText::print(f32 x, f32 y, u32 argb, const std::string& text) {
    if (!available()) return;
    g_current.push_back({x, y, argb, text});
}

void DebugText::beginFrame() {
    g_last.swap(g_current);
    g_current.clear();
}

const std::vector<DebugTextLine>& DebugText::lastFrame() { return g_last; }

}  // namespace rabbids
