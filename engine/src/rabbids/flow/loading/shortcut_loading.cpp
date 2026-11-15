#include "rabbids/flow/loading/shortcut_loading.h"

#include <cmath>

#include "rabbids/class_registration.h"
#include "rabbids/flow/key_by_mission.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/matrix.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

ShortcutLoading::ShortcutLoading(const reflx::View& values)
    : InteractiveCallback(values, kClassName), unlockText_(values.structField("m_UnlockParams"), "m_Text"),
      navigateText_(values.structField("m_NavigateParams"), "m_Text") {
    // 0x101B2FF0 and the fields 0x101B3F60 registers
    shortcutId_ = zd_EnumValue(values, "m_ShortcutId");
    closedVisual_ = values.keyField("m_ClosedVisual").value_or(0);
    activatedVisual_ = values.keyField("m_ActivatedVisual").value_or(0);
}

void ShortcutLoading::zd_Reset() {
    // 0x101B3C50 (+0x98 0: a word nothing reads, T223)
    InteractiveCallback::zd_Reset();  // 0x1015E440
    enabledSet(true);                 // +0xA1
    if (object) baseSet(object->zd_PosGet(), object->zd_SightGet());  // +0x228, +0x21C (vt+0x18, vt+0x2C)
    unlocked_ = false;
    textSet(unlockText_);  // 0x10098A10(+0x278)
}

void ShortcutLoading::zd_Init() {
    // 0x101B3BB0: with the game manager, its item of m_ShortcutId (by +4) discovered and it locked:
    // unlocked; its visuals
    if (const GameManager* gm = GameManager::instance(); gm && shortcutId_ != 0)
        for (const GameManager::zd_ShortcutItem& item : gm->shortcuts())
            if (item.shortcutId == shortcutId_) {
                if (item.discovered && !unlocked_) unlock();  // 0x101B3AB0 (its visuals at its end)
                break;
            }
    visualsUpdate();  // 0x101B39E0
}

void ShortcutLoading::zd_Update(f32 dt) {
    // 0x101B3280
    update(dt);  // 0x1015D790
    if (object) baseSet(object->zd_PosGet(), object->zd_SightGet());
}

void ShortcutLoading::startUse(zd_Player* player) {
    // 0x101B3570
    savedActionSet(unlocked_ ? 0x100002C : 0x1000029);  // vt+0xFC
    InteractiveCallback::startUse(player);              // 0x1015E300
    zd_OBJ* waypoint = reachWaypoint();                 // vt+0xD8
    if (!player || !waypoint || !reachTeleport() || !object) return;  // (vt+0xDC)

    // The player's puppet's object's place (its actor +0x44, the puppet +0xBC's vt+0x94(0))
    const PlayableActor* actor = player->actor;
    const zd_OBJ* body = actor && actor->puppet() ? actor->puppet()->object : nullptr;
    const core::Vec3 p = body ? body->zd_PosGet() : core::Vec3{};
    const core::Vec3 w = waypoint->zd_PosGet();
    const core::Vec3 o = object->zd_PosGet();
    const f32 dist = std::sqrt((w.y - o.y) * (w.y - o.y) + (w.x - o.x) * (w.x - o.x) + (w.z - o.z) * (w.z - o.z));
    core::Vec3 d{o.x - p.x, o.y - p.y, 0.0f};

    if (!(1e-07f < std::fabs(d.x)) && !(1e-07f < std::fabs(d.y))) return;
    const f32 inv = 1.0f / std::sqrt(d.y * d.y + d.x * d.x);
    d = {inv * d.x, inv * d.y, inv * 0.0f};

    // The frame of that direction under the manhole's banking (vt+0x34, 0x102FF6F0), at its distance
    // back toward the player, set on the waypoint (vt+0x40)
    core::Vec3 rows[3];
    frameRows(d, object->zd_BankingGet(), rows);
    core::Mat4 m;
    for (int a = 0; a < 3; a++) {
        m.m[a * 4 + 0] = rows[a].x;
        m.m[a * 4 + 1] = rows[a].y;
        m.m[a * 4 + 2] = rows[a].z;
        m.m[a * 4 + 3] = 0.0f;
    }

    m.m[12] = o.x - rows[1].x * dist;
    m.m[13] = o.y - rows[1].y * dist;
    m.m[14] = o.z - rows[1].z * dist;
    m.m[15] = 1.0f;
    waypoint->zd_MatrixSetM44(&m);
}

void ShortcutLoading::use(zd_Player* player) {
    // 0x101B37D0
    InteractiveCallback::use(player);  // 0x1015E380 (its activation delegate: none)
    DRCManager* drc = DRCManager::instance();
    if (!drc) return;
    if (unlocked_)
        drc->macroMapTravelOpen(object);  // 0x102AC9A0
    else
        drc->mashingOpen(1, object);                // 0x102ACA00(1, object)
}

void ShortcutLoading::endUse(bool aborted) {
    // 0x101B3840: aborted, the macro map travelling: its travel closed, else the mashing's close
    if (aborted)
        if (DRCManager* drc = DRCManager::instance()) {
            if (drc->macroMapTravelling())
                drc->macroMapTravelClose();  // 0x102ABE50, 0x102ACCF0
            else
                drc->mashingClose();                                    // 0x102ACD50
        }
    InteractiveCallback::endUse(aborted);  // 0x1015E3E0
}

void ShortcutLoading::unlock() {
    // 0x101B3AB0
    unlocked_ = true;
    textSet(navigateText_);  // 0x10098A10(+0x28C)
    promptRefresh();         // 0x1015E020
    GameManager* gm = GameManager::instance();
    if (gm) gm->shortcutDiscover(shortcutId_);  // 0x101B38D0 on its +0x3E8
    if (ScannerPickable* p = object ? instanceOf<ScannerPickable>(object) : nullptr)  // 0x1001B0F0
        if (!gm || gm->shortcutsTwoDiscovered()) {
            p->markAdd(0x13, nullptr, nullptr, 0, 0);  // 0x101DF010
            p->stateSet(5, true);                      // 0x101E0800(5, 1)
        }
    visualsUpdate();
}

void ShortcutLoading::visualsUpdate() {
    // 0x101B39E0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto render = [&](u32 key, bool on) {
        zd_OBJ* o = key ? g_ai_EngineInterface->zd_LevelObjectGet(key) : nullptr;
        if (zd_MDF* m = o ? ai.OBJ_MDFGet(o, 3, 0) : nullptr) ai.MDF_ControlRenderSet(m, on ? 1 : 0);
    };

    render(activatedVisual_, unlocked_);
    render(closedVisual_, !unlocked_);
}

}  // namespace rabbids
