#include <cmath>
#include <string>

#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"

// MiniMapPlaces (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   MiniMapPlaces.cpp                  (no class of its own)
//   MiniMapPlaces.cpp                  (no class of its own)
//   MiniMapPlaces.cpp                  (no class of its own)
//   MiniMapPlaces.cpp                (no class of its own)

namespace Rabbids {

// rabbids::MiniMap's trust question: an online loot's "Trusted" / "Not trusted" on the GamePad's touch
// (docs/gameplay/minimap.md 4.8). Nothing in the DLL asks it (+0x444's 0x200000 is never set): it stays
// closed.
void MiniMap::trustZonesFree() {
    // 0x101E8560 (the controller's 0x10196BE0)
    PlayerManager* pm = PlayerManager::instance();
    for (u32& z : trustZones_) {
        if (z == PlayerManager::kZones) continue;
        if (pm) pm->zoneRemove(z);
        z = PlayerManager::kZones;
    }
}

void MiniMap::trustReset() {
    // 0x101EBE60
    state_ &= ~0x600000u;
    trustTarget_ = nullptr;
    trustTimer_ = 5.0f;
    if (controller_) trustZonesFree();  // 0x101E8560
}

void MiniMap::trustUpdate(f32 dt) {
    // 0x101ECB50: asked (0x100000, 0x200000, +0x350) with time left (+0x34C): the time counted; the loot's
    // trust asked (0x101D8290) has its zones (0x101E8470) and answers (0x101E8130): unanswered, the
    // question drawn (0x400000); else its zones freed and not drawn. Not asked: closed (0x101EBE60).
    // [I] The online loot (0x101D8290, 0x101E8130's 0x1017FBB0 / 0x1017F5F0) isn't mirrored: never asked
    if ((state_ & 0x100000) && (state_ & 0x200000) && trustTarget_ && 0.0f <= trustTimer_) {
        trustTimer_ = trustTimer_ - dt;
        trustZonesFree();
        state_ &= ~0x400000u;
        return;
    }

    trustReset();
}

void MiniMap::trustDraw() {
    // 0x101E98E0: asked with a target: the loot's question (0x1017F2C0) and, drawn, "+" and "−" at the
    // rectangles (+0x30C, +0x318) in the controller's view (STR). [I] Never asked (0x101ECB50)
    if (!(state_ & 0x200000) || !trustTarget_) return;
}

// rabbids::MiniMap's doors: the players list's doors as bars, red while they're being bashed
// (docs/gameplay/minimap.md 4.6).
namespace {

// 0x10300540: the angle from `a` to `b` (acos of their normalised dot, 0 for a null one, clamped to
// [−1, 1]), negative when (a × b) · axis is below 0
f32 signedAngleOfSight(const Gear::Vec3& a, const Gear::Vec3& b, const Gear::Vec3& axis) {
    const f32 lengths = (b.x * b.x + b.y * b.y + b.z * b.z) * (a.x * a.x + a.y * a.y + a.z * a.z);
    f32 c = 0.0f;
    if (-lengths < 0.0f) c = (a.x * b.x + a.y * b.y + a.z * b.z) / std::sqrt(lengths);
    f32 clamped = -1.0f;
    if (0.0f <= c - -1.0f) clamped = c;
    if (1.0f - c < 0.0f) clamped = 1.0f;
    const f32 angle = std::acos(clamped);
    const Gear::Vec3 cross{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};

    return axis.x * cross.x + axis.y * cross.y + axis.z * cross.z < 0.0f ? -angle : angle;
}

}  // namespace

void MiniMap::doorsUpdate(f32 dt) {
    // 0x101E91D0 (Ghidra drops its loop as unreachable, the copy's count looking constant; read from
    // its code): with the players list, a copy of its doors (+0x1114, 0x101D1E10); each door takes the
    // next marker icon (0x101EC270, before the markers') and counts (+0x374)
    PlayerManager* pm = PlayerManager::instance();
    if (!pm) return;
    const std::vector<Door*> doors = pm->doors();
    const GameManager* gm = GameManager::instance();
    const Gear::Vec3 x{1.0f, 0.0f, 0.0f}, z{0.0f, 0.0f, 1.0f};

    for (Door* door : doors) {
        if (!door) continue;
        HudElement* icon = markerIcon();
        field374_++;
        if (!icon) continue;

        // Shown with its floor's plan visible (0x10155D00), on the minimap's floor (0x101EBAA0, kind 0)
        // and the HUD's gauges shown (the AI manager's game manager, 0x10288C10)
        if (door->minimapFloorShown() && shownOnFloor(door->object, 0) && gm && gm->hudGaugesShown()) {
            // Its frame of MINI_MAP_ITEM: closed 1 (mc_door_closed), 3 while its damage changed this
            // frame (D+0x690's 0x40: mc_door_attack, its red blink), 2 open, opening or not displayed
            // (mc_door_open, hidden below)
            const u32 f = door->flags();
            i32 frame = 2;
            if (!(f & Door::kFlagOpen) && door->displayVisual() && !(f & Door::kFlagOpening))
                frame = i32(((f >> 6) & 1) * 2 | 1);

            // At its place plus 0.8 (DAT_1031AFE0) along its X axis (vt+0x24), unscaled (0x101EC3A0)
            const Gear::Vec3 ax = door->object->xAxisGet();
            markerIconPlace(icon, frame, door->object, {ax.x * 0.8f, ax.y * 0.8f, ax.z * 0.8f}, 1.0f);

            // Turned by its initial sight (D+0x5AC) from X and X from the camera's banking (+0x37C),
            // about Z, + π/2 (DAT_10325AFC), brought above 0 by 2π (DAT_1031B040)
            f32 angle =
                signedAngleOfSight(door->initSight(), x, z) + signedAngleOfSight(x, cameraBanking_, z) + 1.5707964f;
            if (angle < 0.0f) angle += 6.2831855f;
            icon->rotationSet(angle);  // vt+0xC
            if (frame == 2) icon->visibleSet(false);  // 0x10098A80(0)
        } else {
            icon->visibleSet(false);
        }

        icon->update(dt);  // vt+0x10
    }
}

// rabbids::MiniMap's exits: the players list's area texts as the minimap's exits (docs/gameplay/minimap.md 4.7).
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
            const Gear::Vec3 pos = obj->posGet();
            Gear::Vec3 at{};
            ai.CAM_View3Dto2D(1, &pos, &at);
            sortie->positionSetRatio(at.x, at.y, 1, true);
            const Gear::Vec3 x{1.0f, 0.0f, 0.0f}, z{0.0f, 0.0f, 1.0f};
            const f32 a = signedAngleOfSight(x, object->bankingGet(), z);  // the camera's banking (vt+0x34)
            const f32 b = signedAngleOfSight(obj->sightGet(), x, z);       // its object's sight (vt+0x2C)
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

// rabbids::MiniMap's dangers: the players list's MiniMap_Dangers as circles (docs/gameplay/minimap.md 4.5).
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

        const Gear::Vec3 pos = obj->posGet();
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
            const Gear::Vec3 player = playerPos();
            f32 vx = player.x - pos.x, vy = player.y - pos.y, vz = 0.0f;
            const f32 len = std::sqrt(vy * vy + vx * vx);

            if (0.01f < len) {
                const f32 k = 1.0f / len;
                vx = vx * k * radius;
                vy = vy * k * radius;
                vz = radius * (k * 0.0f);
            }

            Gear::Vec3 edge{vx + pos.x, vy + pos.y, pos.z + vz};

            // (MTH_VecDotProduct of the offset with itself, below 0: the edge at the centre; never)
            if ((vx * vx + vy * vy) + vz * vz < 0.0f) edge = pos;
            Gear::Vec3 at{};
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

}  // namespace Rabbids
