// rabbids::MiniMap's exits: the players list's area texts as the minimap's exits (docs/gameplay/minimap.md 4.7).
#include <string>

#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Gameplay/MiniMap/minimap_area_text.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/string_struct.h"

namespace rabbids {

void MiniMap::exitsUpdate() {
    // 0x101E86E0: a copy of the players list's area texts (+0x1144, 0x101E7DF0); the first four shown,
    // with the game manager's HUD gauges (0x10288C10), on the player's floor (kind 0xD), become the exits
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    PlayerManager* pm = PlayerManager::instance();
    u32 n = 0;

    if (pm) {
        const auto list = pm->minimapAreaTexts();
        for (size_t i = 0; i < list.size() && n != 4; i++) {
            OBJ* obj = list[i].object ? ai.SCR_ObjRefResolve(list[i].object) : nullptr;
            const MiniMap_AreaText* text = list[i].instance;
            if (!obj || !text) continue;

            // Its text: m_AreaTextNameToOasis's first entry of its m_AreaText, the menu bank's (the players
            // list's +0x1000) file 9 entry; "??? oasis(-1)" without one or with −1
            std::string name = "??? oasis(-1)";
            for (const AreaTextOasis& e : m_AreaTextNameToOasis)
                if (e.name == text->areaText()) {
                    if (e.oasis != -1) {
                        StringStruct s;  // (0x1004EF70 with DAT_103817C4, 0x10010D10)
                        s.owner = pm->localizationMenuBank();
                        s.txtRank = 9;
                        s.txdRank = e.oasis;
                        s.subRank = 0;
                        name = s.text();
                    }

                    break;
                }
            const GameManager* gm = GameManager::instance();
            if (!text->shown() || !gm || !gm->hudGaugesShown() || !shownOnFloor(obj, 0xD)) continue;

            // The pair (0x101EB6D0): dps_minimap_sortieN at its place in view 1, its text in its alignment
            // (m_TextAlign: 0 left, 1 right, else center; "<p align=\"%s\">%ls</p>", 0x80 characters at most)
            // turned by the camera's banking against X plus X against its object's sight (0x10300540)
            HudElement* sortie = exits_[size_t(n) * 2].get();
            HudElement* label = exits_[size_t(n) * 2 + 1].get();
            label->visibleSet(true);
            sortie->visibleSet(true);
            const char* align = text->textAlign() == 0 ? "left" : text->textAlign() == 1 ? "right" : "center";
            std::string html = std::string("<p align=\"") + align + "\">" + name + "</p>";
            if (html.size() > 0x7F) html.resize(0x7F);
            label->textSet(html);  // 0x10125720
            const core::Vec3 pos = obj->posGet();
            core::Vec3 at{};
            ai.CAM_View3Dto2D(1, &pos, &at);
            sortie->positionSetRatio(at.x, at.y, 1, true);
            const core::Vec3 x{1.0f, 0.0f, 0.0f}, z{0.0f, 0.0f, 1.0f};
            const f32 a = signedAngle(x, object->bankingGet(), z);  // the camera's banking (vt+0x34)
            const f32 b = signedAngle(obj->sightGet(), x, z);       // its object's sight (vt+0x2C)
            f32 r = b + a;

            if (r < 0.0f) r = r + 6.2831855f;
            label->rotationSet(r);  // vt+0xC
            minimapLog(12, obj, i32(n));  // (tools)
            n++;
        }
    }

    exitCount_ = n;

    // The pairs past them hidden
    for (u32 k = n; k < 4; k++) {
        exits_[size_t(k) * 2]->visibleSet(false);
        exits_[size_t(k) * 2 + 1]->visibleSet(false);
    }
}

}  // namespace rabbids
