#include "rabbids/hud/fire_localizer.h"

#include <cstdio>
#include <cstring>

#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"

namespace rabbids {

FireLocalizer::FireLocalizer(const reflx::View&) {}

const char* FireLocalizer::zd_Localize(const char* reference) {
    // 0x1024F640: the player manager's menu text owner (+0x1000; none, no text); "blank" has none;
    // the reference's three space-separated numbers, the TXT file, its entry and sub-entry
    // (0x10010D10). [I] Our strings are UTF-8 where the original's are wchar_t (T35).
    if (!reference || !*reference || std::strcmp(reference, "blank") == 0) return nullptr;
    int file = -1, entry = -1, sub = -1;
    char extra = 0;
    if (std::sscanf(reference, "%d %d %d %c", &file, &entry, &sub, &extra) != 3) return nullptr;
    const PlayerManager* pm = PlayerManager::instance();
    if (!pm || !pm->localizationMenuBank()) return nullptr;
    zd_OBJ* owner = g_ai_EngineInterface->zd_ObjectGet(pm->localizationMenuBank());
    if (!owner) return nullptr;
    text_ = StringStruct::textOf(owner, file, entry, sub);

    return text_.empty() ? nullptr : text_.c_str();
}

}  // namespace rabbids
