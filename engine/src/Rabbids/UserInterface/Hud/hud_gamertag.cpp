// The HUD's survivor name tags (the former survivor's zombie, rabbids::BunnyActor +0xE7A): the part of
// rabbids::Hud that 0x10094640's tail asks for once (the tag) and the zombie's teardown, and the HUD's
// own deletion, ask to remove (docs/gameplay/zombie_actor_fields.md 7).
//
// [V data, 2026-11-13] No shipped FIRe movie draws it: HUD.feu (FIRe's player 4, where the tag's event
// goes) has no listener of gamerTagAdderEvent / gamerTagRemoverEvent and no display object with a
// _fireDPSId "gamertag_<id>" (none of the nine HUD movies holds the string "gamer"), so the event
// reaches no listener, the element's movie element never exists (the element's update sends nothing
// while FIRe holds none) and nothing is drawn. The code runs as the DLL's all the same.

#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/UserInterface/StringStruct.h"

namespace Rabbids {

namespace {
constexpr i32 kLabelText = 7;       // 0x10010D10's text file (the menus' bank, as the rebirth log's)
constexpr i32 kLabelEntry = 0x31;   // its entry: the word before the score
}  // namespace

HudElement* Hud::gamerTagAdd(i32 id, const std::string& name, i32 score, bool identity, OBJRef* zombie) {
    // 0x1012D2F0
    const std::string tag = formatW(0x40, 0x3F, "gamertag_%d", id);
    StringStruct label;
    if (PlayerManager* pm = PlayerManager::instance()) label.owner = pm->localizationMenuBank();  // +0x1000
    label.txtRank = kLabelText;
    label.subRank = 0;
    label.txdRank = kLabelEntry;
    const std::string line = formatW(0x40, 0x3F, "%s %d", label.text().c_str(), score);
    const std::string valid = formatW(0x40, 0x3F, "%d", identity ? 1 : 0);
    if (g_FIRe_FIRe_Interface) {
        const char* args[4] = {tag.c_str(), name.c_str(), line.c_str(), valid.c_str()};
        g_FIRe_FIRe_Interface->eventCall(firePlayer_, "gamerTagAdderEvent", 4, args);  // vt+0xC
    }

    GamerTag entry;
    entry.element = std::make_unique<HudElement>(tag, firePlayer_);  // 0x101252B0
    entry.id = id;
    entry.zombie = zombie;
    HudElement* made = entry.element.get();
    tags_.push_back(std::move(entry));  // 0x10131790

    return made;
}

void Hud::gamerTagRemove(i32 id, bool partsDelete) {
    // 0x1012FBC0
    const std::string tag = formatW(0x20, 0x1F, "gamertag_%d", id);
    if (g_FIRe_FIRe_Interface) {
        const char* args[1] = {tag.c_str()};
        g_FIRe_FIRe_Interface->eventCall(firePlayer_, "gamerTagRemoverEvent", 1, args);  // vt+0xC
    }

    for (size_t i = 0; i < tags_.size(); i++) {
        GamerTag& entry = tags_[i];
        if (entry.id != id || !entry.element) continue;
        entry.element.reset();  // the element's destructor (vt+0), 0x10125350
        if (!partsDelete) {
            tags_.erase(tags_.begin() + i);  // 0x10131290
            return;
        }

        // The zombie, if its reference still resolves, no longer holds the element (+0xEB4)
        if (entry.zombie && g_AIFunctionTable)
            if (OBJ* object = g_AIFunctionTable->SCR_ObjRefResolve(entry.zombie))
                if (BunnyActor* actor = instanceOf<BunnyActor>(object)) actor->gamerTagForget();  // 0x10049490

        return;
    }
}

}  // namespace Rabbids
