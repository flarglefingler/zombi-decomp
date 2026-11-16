// rabbids::MiniMap's icons: what's shown on the player's floor, the objectives and the player
// (docs/gameplay/minimap.md 4.3).
#include <cmath>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Gameplay/MiniMap/minimap_area_text.h"
#include "Rabbids/Gameplay/MiniMap/sonar_actor.h"
#include "Rabbids/Gameplay/Scanner/minimap_objective.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

OBJ* resolve(OBJRef* r) { return r ? g_AIFunctionTable->SCR_ObjRefResolve(r) : nullptr; }

constexpr f32 kPi = 3.1415927f;

// The arrow's angle of a point off the map's ellipse: the signed angle from X to its offset about Z
// (0x10300540) + π/2, kept positive
f32 arrowAngle(f32 dx, f32 dy) {
    f32 a = signedAngle({1.0f, 0.0f, 0.0f}, {dx, dy, 0.0f}, {0.0f, 0.0f, 1.0f}) + 1.5707964f;
    if (a < 0.0f) a = a + 6.2831855f;
    return a;
}

// The DLL's inline 0x10098A80
void shownSet(HudElement* e, bool shown) { e->visibleSet(shown); }

// The alpha 1 when it differs (the inline 0x100E2420)
void opaque(HudElement* e) { e->alphaSetIfChanged(1.0f); }

// The frame to send when it differs or plays (the DLL's inline: flag 4 cleared, 8 set)
void frameShow(HudElement* e, i32 frame) {
    if (e->frame() != frame || (e->flags() & 4)) {
        e->frameSet(frame);
        e->flagsSet((e->flags() & ~4u) | 8u);
    }
}

}  // namespace

bool MiniMap::shownOnFloor(OBJ* obj, i32 kind) const {
    // 0x101EBAA0
    if (m_IconDisplayMode == 3) return true;
    PlayerManager* pm = PlayerManager::instance();  // (DAT_103952F4)
    core::Vec3 pos = obj->posGet();  // vt+0x18

    // Its sonar entry's place with one (0x10006150, 0x101EB360)
    if (pm)
        for (const SonarActor* s : pm->sonarActors())
            if (s && resolve(s->object) == obj) {
                pos = s->position;
                break;
            }

    // Its AI instances (OBJ_MdfCountGet, OBJ_MdfByRankGet, the type 0x45's): the first
    // rabbids::MiniMap_Objective (0x299AA557), the first other rabbids::ScannerPickable (0x6BCC1851), the
    // first rabbids::MiniMap_AreaText (0x3E429644)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MiniMap_Objective* objective = nullptr;
    ScannerPickable* pickable = nullptr;
    const MiniMap_AreaText* text = nullptr;
    const i64 count = ai.OBJ_MdfCountGet(obj);

    for (i64 rank = 0; rank < count; rank++) {
        MDF* m = ai.OBJ_MdfByRankGet(obj, rank);
        if (!m || ai.MDF_GetType(m) != 0x45) continue;
        ai::Model* model = g_ai_EngineInterface->modelGet(m);
        if (!objective)
            if (auto* o = dynamic_cast<MiniMap_Objective*>(model)) {
                objective = o;
                continue;
            }
        if (!pickable)
            if (auto* p = dynamic_cast<ScannerPickable*>(model)) {
                pickable = p;
                continue;
            }
        if (!text) text = dynamic_cast<const MiniMap_AreaText*>(model);
    }

    if (count != 0) {
        if (objective) {
            // An objective's floor, else the floor its object stands in (0x102DAE30) with one
            if (objective->useObjectiveFloor()) return objective->objectiveFloor() == floorId_;
            if (pm) {
                u32 index = 0;
                pm->minimapFloorOf(objective->object->posGet(), &index);
                if (index < pm->minimapFloors().size()) return pm->minimapFloors()[index].floor == floorId_;
            }
        }

        if (pickable) {
            // A pickable's floor, found once (0x101DF420) but for a zombie's or a destructible's
            if (pickable->type() != ScannerPickable::kZombie && pickable->type() != ScannerPickable::kDestructible) {
                if (pickable->useSpecificFloor()) return pickable->specificFloor() == floorId_;
                pickable->minimapFloorFind();
            }

            if (pickable->useSpecificFloor()) return pickable->specificFloor() == floorId_;
        }

        if (text && text->useSpecificFloor()) return text->specificFloor() == floorId_;
    }

    if (m_IconDisplayMode != 0) {
        // 1: its floor's index against the player's (666 none)
        if (!pm) return false;
        u32 index = 0;
        pm->minimapFloorOf(pos, &index);

        return m_IconDisplayMode == 1 && floorIndex_ != 0x29A && index == floorIndex_;
    }

    // 0: its height against the player's within its kind's deltas (5..7 the zombies', 0x19 the fake
    // zombies', an objective's, the others')
    if (!player_) return false;
    const f32 dz = pos.z - playerPos().z;
    if (objective) return objectiveZMin_ <= dz && dz <= objectiveZMax_;
    if (4 < kind && kind < 8) return zombiesZMin_ <= dz && dz <= m_Floor_Delta_Z_max;
    if (kind == 0x19) return fakeZMin_ <= dz && dz <= fakeZMax_;

    return otherZMin_ <= dz && dz <= otherZMax_;
}

bool MiniMap::ellipseClamp(const core::Vec3& point, core::Vec3* out, f32* angle, bool inner, const core::Vec3& centre,
                           bool arrow) const {
    // 0x101EB450
    core::Vec3 p{};
    g_AIFunctionTable->CAM_View3Dto2D(1, &point, &p);
    f32 dx = p.x - centre.x, dy = p.y - centre.y;
    bool inside = true;
    const f32 e = std::sqrt(dy * dy * 1.5f + dx * dx * 2.0f) * 2.5f;

    if (e > 1.0f) {
        dx = (1.0f / e) * dx;
        dy = (1.0f / e) * dy;
        inside = false;
    }

    const f32 x = centre.x + dx, y = centre.y + dy;
    auto keep = [](f32 v, f32 lo, f32 hi) {
        f32 r = lo;
        if (0.0f <= v - lo) r = v;
        if (hi - v < 0.0f) r = hi;
        return r;
    };

    if (!inner) {
        out->x = keep(x, 0.0f, 1.0f);
        out->y = keep(y, 0.0f, 1.0f);
    } else {
        out->x = keep(x, 0.05f, 0.95f);
        out->y = keep(y, 0.2f, 0.95f);
    }

    out->z = 0.0f;
    *angle = kPi;
    if (e <= 1.0f && !arrow) return true;
    *angle = arrowAngle(x - centre.x, y - centre.y);

    return inside;
}

void MiniMap::playerUpdate() {
    // 0x101EAF60: the player's place in view 1 within the map's ellipse (kept to 0.05..0.95, 0.2..0.95):
    // inside, dps_player there and dps_playerArrow hidden; outside, dps_player there at frame 1 and the
    // arrow at frame 1 turned to it
    HudDrc* hud = hudDrc();
    if (!hud) return;
    HudElement* icon = hud->playerIcon();    // +0x10
    HudElement* arrow = hud->playerArrow();  // +0x0C
    const core::Vec3 player = playerPos();
    core::Vec3 out;
    f32 angle = 0;
    const bool inside = ellipseClamp(player, &out, &angle, true, {0.5f, 0.5f, 0.0f}, false);

    if (!inside) {
        frameShow(icon, 1);
        icon->positionSetRatio(out.x, out.y, 1, true);
        shownSet(icon, true);
        opaque(icon);
        icon->scaleSet(1.0f, 1.0f);
        frameShow(arrow, 1);
        shownSet(arrow, true);
        opaque(arrow);
        arrow->rotationSet(angle);  // vt+0xC

        return;
    }

    icon->positionSetRatio(out.x, out.y, 1, true);
    shownSet(icon, true);
    shownSet(arrow, false);
}

void MiniMap::objectivesUpdate(f32 dt) {
    // 0x101E9F10
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    arrowsUsed_ = 0;
    if (touched_) selected_ = nullptr;
    PlayerManager* pm = PlayerManager::instance();
    if (!pm) return;
    const auto list = pm->minimapObjectives();  // (0x101E7FF0's copy)
    const u32 n = u32(list.size());
    if (!hudDrc()) return;

    // The icons to the list's count: past it removed from the last (0x1012AEB0 with the count, not the
    // index: docs/known-bugs.md #181), short of it made (0x10129EB0: shown, opaque, scale 1)
    while (n < objectiveIcons_.size()) {
        HudDrc::objectiveRemove(u32(objectiveIcons_.size()), false);
        objectiveIcons_.pop_back();
    }
    while (objectiveIcons_.size() < n) {
        auto icon = HudDrc::objectiveAdd(u32(objectiveIcons_.size()), false);
        icon->elementCreate();  // vt+0x14
        shownSet(icon.get(), true);
        opaque(icon.get());
        icon->scaleSet(1.0f, 1.0f);
        objectiveIcons_.push_back(std::move(icon));
    }

    f32 best = 999.0f;
    for (u32 i = 0; i < n; i++) {
        const auto& entry = list[i];
        HudElement* icon = objectiveIcons_[i].get();
        OBJ* obj = resolve(entry.object);
        bool shown = obj != nullptr;

        // The save manager's +0xBF8 with the active mission of m_HasGenericObjective: its objectives
        // hidden but the generic one 0xB's (0x101E9F10)
        const bool lostHidden = shown && entry.instance && entry.instance->hiddenByLostItems();
        if (lostHidden) shown = false;
        if (lostHiddenLogged_.size() != n) lostHiddenLogged_.resize(n, false);
        if (lostHidden != lostHiddenLogged_[i]) {  // (tools only: the original keeps no such record)
            lostHiddenLogged_[i] = lostHidden;
            minimapLog(14, obj, lostHidden);
        }

        // The game manager's HUD gauges hidden by a cinematic (0x10288C10): hidden
        if (shown)
            if (const GameManager* gm = GameManager::instance(); gm && !gm->hudGaugesShown()) shown = false;
        if (!shown) {
            shownSet(icon, false);
            icon->update(dt);
            continue;
        }

        const core::Vec3 pos = obj->posGet();
        MiniMap_Objective* objective = entry.instance;
        const bool big = objective && objective->icon() == 2;  // m_icon
        const bool onFloor = shownOnFloor(obj, 0);
        bool circle = false;  // (local_6)
        bool arrow = false;   // (local_30)
        f32 angle = 0.0f;
        f32 scale = 1.0f;
        core::Vec3 at{};

        if (!onFloor || !objective || objective->icon() != 1) {
            // An icon: within the map's ellipse at the screen's edge, its arrow outside
            arrow = !ellipseClamp(pos, &at, &angle, false, {0.5f, 0.5f, 0.0f}, false);
            icon->positionSetRatio(at.x, at.y, 1, true);
            frameShow(icon, !onFloor ? 8 : !big ? 1 : 4);
        } else {
            // A circle (m_icon 1) on the floor: of m_CircleRadius, its edge toward the player
            scale = objective->circleRadius();
            circle = true;
            const core::Vec3 player = playerPos();
            f32 vx = player.x - pos.x, vy = player.y - pos.y, vz = 0.0f;
            const f32 len = std::sqrt(vy * vy + vx * vx);

            if (0.01f < len) {
                const f32 k = 1.0f / len;
                const f32 r = objective->circleRadius();
                vx = r * k * vx;
                vy = r * vy * k;
                vz = r * k * 0.0f;
            }

            core::Vec3 edge{vx + pos.x, vy + pos.y, vz + pos.z};

            // (MTH_VecDotProduct of the offset with itself, below 0: the edge at the centre; never)
            if ((vx * vx + vy * vy) + vz * vz < 0.0f) edge = pos;
            ai.CAM_View3Dto2D(1, &edge, &at);
            if (at.x < 0.13f || 0.87f < at.x || at.y < 0.02f || 0.98f < at.y) {
                // Its edge off the map: an icon at frame 1 within the ellipse, its arrow
                circle = false;
                arrow = true;
                icon->framePlaySet(1, false);
                scale = 1.0f;
                arrow = true;
                ellipseClamp(pos, &at, &angle, true, {0.5f, 0.5f, 0.0f}, false);
                // (0x101EB450's inline copy: the angle only when outside the ellipse)
            } else {
                icon->framePlaySet(2, false);
                scale = m_UI_ObjectiveCircleScale * scale;
                ai.CAM_View3Dto2D(1, &pos, &at);
            }

            icon->positionSetRatio(at.x, at.y, 1, true);
        }

        // Shown while its object's first AI modifier applies (MDF_IsApply), opaque
        MDF* aiMdf = ai.OBJ_MDFGet(obj, 0x45, 0);
        shownSet(icon, aiMdf && ai.MDF_IsApply(aiMdf) != 0);
        opaque(icon);

        // A new icon's grow (m_crvNewIconScale over the entry's time, +8: the players list's own counted)
        if (!circle && m_crvNewIconScale) {
            const f32 last = ai.MTH_FloatCurveMaxXGet(m_crvNewIconScale);
            if (entry.time < last) {
                pm->minimapObjectiveTimeAdd(i, dt);
                scale = ai.MTH_FloatCurve(m_crvNewIconScale, entry.time) * scale;
            }
        }

        icon->scaleSet(scale, scale);
        if (arrow) {
            // Its arrow (miniMapObjArrow_%d, made when there are too few), at the icon's place, turned
            arrowsUsed_++;
            HudElement* a = nullptr;
            if (arrowIcons_.size() < arrowsUsed_) {
                auto made = HudDrc::objectiveAdd(u32(arrowIcons_.size()), true);
                made->elementCreate();
                a = made.get();
                arrowIcons_.push_back(std::move(made));
            } else {
                a = arrowIcons_[arrowsUsed_ - 1].get();
            }

            shownSet(a, true);
            opaque(a);
            a->scaleSet(scale, scale);
            frameShow(a, !shownOnFloor(obj, 0) ? 9 : !big ? 5 : 6);
            a->rotationSet(angle);
            f32 ax = 0, ay = 0;
            icon->positionGetRatio(&ax, &ay, 1, true);  // 0x10125430
            a->positionSetRatio(ax, ay, 1, true);
            a->update(dt);
        }

        // The GamePad's touch's selection (+0x410) and popup (+0x430): [I] never on PC
        if (touched_ || popupShown_) {
            const f32 tx = touchPos_.x - at.x, ty = touchPos_.y - at.y;
            const f32 dist = std::sqrt(ty * ty + tx * tx);
            if (!popupShown_) {
                if (dist < best && dist < 0.025f) {
                    best = dist;
                    selected_ = entry.object;
                    selectedPos_ = {at.x, at.y, at.z};
                }
            } else if (resolve(popupObject_) == obj) {
                selectedPos_ = {at.x, at.y, at.z};
            }
        }

        icon->update(dt);
    }

    // The arrows past those used removed from the last (with the count, #181)
    while (arrowsUsed_ < arrowIcons_.size()) {
        HudDrc::objectiveRemove(u32(arrowIcons_.size()), true);
        arrowIcons_.pop_back();
    }
}

}  // namespace rabbids
