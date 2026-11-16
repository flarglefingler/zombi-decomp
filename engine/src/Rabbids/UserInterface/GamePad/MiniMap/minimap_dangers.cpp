// rabbids::MiniMap's dangers: the players list's MiniMap_Dangers as circles (docs/gameplay/minimap.md 4.5).
#include <cmath>

#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Gameplay/MiniMap/minimap_danger.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

void MiniMap::dangersUpdate(f32 dt) {
    // 0x101E8BB0 (Ghidra drops its loops; read from its code): a copy of the players list's dangers
    // (+0x1134, 0x101E7DF0); with the HUD's GamePad part
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    PlayerManager* pm = PlayerManager::instance();
    if (!pm || !hudDrc()) return;
    const auto list = pm->minimapDangers();
    const u32 n = u32(list.size());

    // The icons to the count: past it removed from the last (0x1012AE10 with the count, #181), short of
    // it made (0x10129DD0: shown, opaque, scale 1)
    while (n < dangerIcons_.size()) {
        HudDrc::dangerRemove(u32(dangerIcons_.size()));
        dangerIcons_.pop_back();
    }
    while (dangerIcons_.size() < n) {
        auto icon = HudDrc::dangerAdd(u32(dangerIcons_.size()));
        icon->elementCreate();  // vt+0x14
        icon->visibleSet(true);
        icon->alphaSetIfChanged(1.0f);
        icon->scaleSet(1.0f, 1.0f);
        dangerIcons_.push_back(std::move(icon));
    }

    for (u32 i = 0; i < n; i++) {
        HudElement* icon = dangerIcons_[i].get();
        OBJ* obj = list[i].object ? ai.SCR_ObjRefResolve(list[i].object) : nullptr;
        const GameManager* gm = GameManager::instance();

        if (!obj || !shownOnFloor(obj, 0) || !gm || !gm->hudGaugesShown()) {
            icon->visibleSet(false);
            icon->update(dt);
            continue;
        }

        const core::Vec3 pos = obj->posGet();
        f32 scale = 1.0f;

        // Shown while its object's first AI modifier applies (OBJ_MDFGet, MDF_IsApply) and its circle's
        // edge toward the player is within the map (0.13..0.87, 0.02..0.98): its icon's state (+0x3C) as
        // the frame, at its centre, of m_UI_DangerCircleScale × its radius
        MDF* aiMdf = ai.OBJ_MDFGet(obj, 0x45, 0);
        bool shown = aiMdf && ai.MDF_IsApply(aiMdf) != 0;
        const MiniMap_Danger* danger = list[i].instance;

        if (!danger) {
            shown = false;
        } else {
            const f32 radius = danger->radius();  // +0x34
            const core::Vec3 player = playerPos();
            f32 vx = player.x - pos.x, vy = player.y - pos.y, vz = 0.0f;
            const f32 len = std::sqrt(vy * vy + vx * vx);

            if (0.01f < len) {
                const f32 k = 1.0f / len;
                vx = vx * k * radius;
                vy = vy * k * radius;
                vz = radius * (k * 0.0f);
            }

            core::Vec3 edge{vx + pos.x, vy + pos.y, pos.z + vz};

            // (MTH_VecDotProduct of the offset with itself, below 0: the edge at the centre; never)
            if ((vx * vx + vy * vy) + vz * vz < 0.0f) edge = pos;
            core::Vec3 at{};
            ai.CAM_View3Dto2D(1, &edge, &at);
            if (0.13f <= at.x && at.x <= 0.87f && 0.02f <= at.y && at.y <= 0.98f) {
                const i32 frame = danger->iconState();
                if (icon->frame() != frame || (icon->flags() & 4)) {
                    icon->frameSet(frame);
                    icon->flagsSet((icon->flags() & ~4u) | 8u);
                }

                scale = m_UI_DangerCircleScale * radius;
                ai.CAM_View3Dto2D(1, &pos, &at);
                icon->positionSetRatio(at.x, at.y, 1, true);
            } else {
                shown = false;
            }
        }

        icon->visibleSet(shown);
        icon->alphaSetIfChanged(1.0f);
        icon->scaleSet(scale, scale);
        icon->update(dt);
    }
}

}  // namespace rabbids
