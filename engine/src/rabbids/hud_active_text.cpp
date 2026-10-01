#include "rabbids/hud_active_text.h"

namespace rabbids {

namespace {
std::string g_text;
}

void zd_HudActiveTextSet(bool show, const std::string& text) { g_text = show ? text : std::string(); }

const std::string& zd_HudActiveText() { return g_text; }

}  // namespace rabbids
