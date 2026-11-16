// rabbids::MiniMap's doors: the players list's doors as bars, red while they're being bashed
// (docs/gameplay/minimap.md 4.6).
#include <cmath>

#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Gameplay/Doors/door.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

// 0x10300540: the angle from `a` to `b` (acos of their normalised dot, 0 for a null one, clamped to
// [−1, 1]), negative when (a × b) · axis is below 0
f32 signedAngle(const core::Vec3& a, const core::Vec3& b, const core::Vec3& axis) {
    const f32 lengths = (b.x * b.x + b.y * b.y + b.z * b.z) * (a.x * a.x + a.y * a.y + a.z * a.z);
    f32 c = 0.0f;
    if (-lengths < 0.0f) c = (a.x * b.x + a.y * b.y + a.z * b.z) / std::sqrt(lengths);
    f32 clamped = -1.0f;
    if (0.0f <= c - -1.0f) clamped = c;
    if (1.0f - c < 0.0f) clamped = 1.0f;
    const f32 angle = std::acos(clamped);
    const core::Vec3 cross{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};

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
    const core::Vec3 x{1.0f, 0.0f, 0.0f}, z{0.0f, 0.0f, 1.0f};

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
            const core::Vec3 ax = door->object->xAxisGet();
            markerIconPlace(icon, frame, door->object, {ax.x * 0.8f, ax.y * 0.8f, ax.z * 0.8f}, 1.0f);

            // Turned by its initial sight (D+0x5AC) from X and X from the camera's banking (+0x37C),
            // about Z, + π/2 (DAT_10325AFC), brought above 0 by 2π (DAT_1031B040)
            f32 angle = signedAngle(door->initSight(), x, z) + signedAngle(x, cameraBanking_, z) + 1.5707964f;
            if (angle < 0.0f) angle += 6.2831855f;
            icon->rotationSet(angle);  // vt+0xC
            if (frame == 2) icon->visibleSet(false);  // 0x10098A80(0)
        } else {
            icon->visibleSet(false);
        }

        icon->update(dt);  // vt+0x10
    }
}

}  // namespace rabbids
