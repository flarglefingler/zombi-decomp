#include "Rabbids/Flow/Loading/LoadingKinds.h"

#include <cmath>

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"

// LoadingKinds (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   dyn_loading.cpp                (no class of its own)
//   shortcut_loading.cpp           (no class of its own)
//   synchro_loading.cpp            (no class of its own)

namespace Rabbids {

namespace {
LoadingManager* loadingManager() {
    Universe* u = Universe::instance();
    return u ? &u->loading() : nullptr;
}

// The universe's +0x74 / +0x81 test the update and Exec_Load share: a whole-session load wanted (the
// loading manager's wanted state to be loaded, with WOR_Reinit after its commit)
bool sessionLoadWanted(const LoadingManager& lm) { return lm.isWantedLoad(lm.wanted()) && lm.reinitAfter(); }

// The tools' log (--flow): asked for (1) or dropped (0)
void loadingLog(const DynLoading& d, i32 what, u32 state) {
    FlowEvent e{FlowEvent::kLoading, what, 0, i32(state)};
    e.object = d.object;
    flowLogAdd(e);
}
}  // namespace

DynLoading::DynLoading(const reflx::View& values)
    : m_TriggerTest(values.structField("m_TriggerTest")),
      m_TargetMapByMission(values.structField("m_TargetMapByMission")) {}

void DynLoading::init() { m_TriggerTest.bind(modifier); }

void DynLoading::update(f32) {
    // 0x101B13F0
    LoadingManager* lm = loadingManager();
    if (!lm || sessionLoadWanted(*lm)) return;
    if (picked_ == 0) {
        if (m_TriggerTest.hasMethod() && m_TriggerTest.run() != 0) load();
        return;
    }

    if (lm->isLoaded(picked_)) {
        if (!lm->isWantedLoad(lm->wanted())) return;
    } else if (lm->isWantedLoad(picked_)) {
        return;
    }

    if (m_TriggerTest.hasMethod()) m_TriggerTest.run();
    loadingLog(*this, 0, picked_);
    picked_ = 0;
}

void DynLoading::load() {
    // 0x101B12B0
    picked_ = m_TargetMapByMission.key();
    LoadingManager* lm = loadingManager();
    if (picked_ != 0) {
        loadingLog(*this, 1, picked_);
        if (lm) lm->request(picked_, 3, true);  // 0x101B2310(state, 3, 1) (0x101B24D0 before it, unread)
        return;
    }

    g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
}

bool DynLoading::loaded() const {
    const LoadingManager* lm = loadingManager();
    return picked_ != 0 && lm && lm->isLoaded(picked_);
}

bool DynLoading::loading() const {
    const LoadingManager* lm = loadingManager();
    return picked_ != 0 && lm && lm->isWantedLoad(picked_);
}

void DynLoading::execLoad() {
    // 0x101B11A0
    LoadingManager* lm = loadingManager();
    if (lm && !sessionLoadWanted(*lm) && picked_ == 0) load();
}

namespace {
i32 isLoaded(ai::Model* instance, const reflx::MethodParams*) {
    const auto* d = dynamic_cast<const DynLoading*>(instance);
    return d && d->loaded() ? 1 : 0;
}

i32 isLoading(ai::Model* instance, const reflx::MethodParams*) {
    const auto* d = dynamic_cast<const DynLoading*>(instance);
    return d && d->loading() ? 1 : 0;
}

i32 execLoadMethod(ai::Model* instance, const reflx::MethodParams*) {
    if (auto* d = dynamic_cast<DynLoading*>(instance)) d->execLoad();
    return 1;
}

reflx::Method dynLoadingMethods[] = {
    {"Test_IsLoaded", 0, 0, &isLoaded},
    {"Test_IsLoading", 0, 0, &isLoading},
    {"Exec_Load", 0, 0, &execLoadMethod},
};
}  // namespace

void DynLoading::methodsRegister() { Rabbids::methodsRegister(kClassName, dynLoadingMethods); }

ShortcutLoading::ShortcutLoading(const reflx::View& values)
    : InteractiveCallback(values, kClassName), m_UnlockParams(values.structField("m_UnlockParams"), "m_Text"),
      m_NavigateParams(values.structField("m_NavigateParams"), "m_Text") {
    // 0x101B2FF0 and the fields 0x101B3F60 registers
    m_ShortcutId = enumValue(values, "m_ShortcutId");
    m_ClosedVisual = values.keyField("m_ClosedVisual").value_or(0);
    m_ActivatedVisual = values.keyField("m_ActivatedVisual").value_or(0);
}

void ShortcutLoading::reset() {
    // 0x101B3C50 (+0x98 0: a word nothing reads, T223)
    InteractiveCallback::reset();  // 0x1015E440
    enabledSet(true);                 // +0xA1
    if (object) baseSet(object->posGet(), object->sightGet());  // +0x228, +0x21C (vt+0x18, vt+0x2C)
    unlocked_ = false;
    textSet(m_UnlockParams);  // 0x10098A10(+0x278)
}

void ShortcutLoading::init() {
    // 0x101B3BB0: with the game manager, its item of m_ShortcutId (by +4) discovered and it locked:
    // unlocked; its visuals
    if (const GameManager* gm = GameManager::instance(); gm && m_ShortcutId != 0)
        for (const GameManager::ShortcutItem& item : gm->shortcuts())
            if (item.shortcutId == m_ShortcutId) {
                if (item.discovered && !unlocked_) unlock();  // 0x101B3AB0 (its visuals at its end)
                break;
            }
    visualsUpdate();  // 0x101B39E0
}

void ShortcutLoading::update(f32 dt) {
    // 0x101B3280
    callbackUpdate(dt);  // 0x1015D790
    if (object) baseSet(object->posGet(), object->sightGet());
}

void ShortcutLoading::startUse(Player* player) {
    // 0x101B3570
    savedActionSet(unlocked_ ? 0x100002C : 0x1000029);  // vt+0xFC
    InteractiveCallback::startUse(player);              // 0x1015E300
    OBJ* waypoint = reachWaypoint();                 // vt+0xD8
    if (!player || !waypoint || !reachTeleport() || !object) return;  // (vt+0xDC)

    // The player's puppet's object's place (its actor +0x44, the puppet +0xBC's vt+0x94(0))
    const PlayableActor* actor = player->actor;
    const OBJ* body = actor && actor->puppet() ? actor->puppet()->object : nullptr;
    const Gear::Vec3 p = body ? body->posGet() : Gear::Vec3{};
    const Gear::Vec3 w = waypoint->posGet();
    const Gear::Vec3 o = object->posGet();
    const f32 dist = std::sqrt((w.y - o.y) * (w.y - o.y) + (w.x - o.x) * (w.x - o.x) + (w.z - o.z) * (w.z - o.z));
    Gear::Vec3 d{o.x - p.x, o.y - p.y, 0.0f};

    if (!(1e-07f < std::fabs(d.x)) && !(1e-07f < std::fabs(d.y))) return;
    const f32 inv = 1.0f / std::sqrt(d.y * d.y + d.x * d.x);
    d = {inv * d.x, inv * d.y, inv * 0.0f};

    // The frame of that direction under the manhole's banking (vt+0x34, 0x102FF6F0), at its distance
    // back toward the player, set on the waypoint (vt+0x40)
    Gear::Vec3 rows[3];
    frameRows(d, object->bankingGet(), rows);
    Gear::Mat4 m;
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
    waypoint->matrixSetM44(&m);
}

void ShortcutLoading::use(Player* player) {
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
    textSet(m_NavigateParams);  // 0x10098A10(+0x28C)
    promptRefresh();         // 0x1015E020
    GameManager* gm = GameManager::instance();
    if (gm) gm->shortcutDiscover(m_ShortcutId);  // 0x101B38D0 on its +0x3E8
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
        OBJ* o = key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr;
        if (MDF* m = o ? ai.OBJ_MDFGet(o, 3, 0) : nullptr) ai.MDF_ControlRenderSet(m, on ? 1 : 0);
    };

    render(m_ActivatedVisual, unlocked_);
    render(m_ClosedVisual, !unlocked_);
}

SynchroLoading::SynchroLoading(const reflx::View& values)
    : m_TriggerTest(values.structField("m_TriggerTest")), m_TargetMapId(enumValue(values, "m_TargetMapId")),
      m_TargetMapByMission(values.structField("m_TargetMapByMission")),
      m_NoEllipseCine(values.boolField("m_NoEllipseCine").value_or(false)) {}

void SynchroLoading::reset() {
    // 0x101B48D0
    picked_ = 0;
    timer_ = -1.0f;
}

void SynchroLoading::init() {
    // 0x101B4780 (0x1019F8A0: nothing). [I] The trigger bound now (the original binds it as the
    // values load: ai::Trigger::bind)
    m_TriggerTest.bind(modifier);
}

void SynchroLoading::update(f32 dt) {
    // 0x101B47A0
    if (-1.0f < timer_) {
        if (timer_ <= 1.0f) {
            timer_ = timer_ + dt;
            return;
        }

        if (picked_ == 0) {
            load();
            return;
        }

        Universe* u = Universe::instance();
        const LoadingManager* lm = u ? &u->loading() : nullptr;
        if (lm && !lm->isWantedLoad(picked_) && !lm->isLoaded(picked_)) {  // 0x101B2500, 0x101B24D0
            picked_ = 0;
            g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
        }

        return;
    }

    if (picked_ == 0 && m_TriggerTest.hasMethod() && m_TriggerTest.run() != 0) {
        timer_ = 0.0f;
        if (MissionManager* mm = MissionManager::instance()) mm->recapReset(0);  // 0x102E8FC0(0)
    }
}

void SynchroLoading::load() {
    // 0x101B46E0
    if (picked_ != 0) return;
    picked_ = m_TargetMapByMission.key();  // 0x101B1F40 (with the object's name, vt+0xC: the log's)
    if (picked_ == 0) {
        g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
        return;
    }

    Universe* u = Universe::instance();
    if (!u) return;
    if (!u->gameFlow().lifeEnded()) u->saves().snapshot();  // GF+0x14, 0x101C0020
    u->gameFlow().levelChange(picked_, m_TargetMapId, m_NoEllipseCine ? 6 : 5, true);
}

namespace {
// Exec_Load (0x101B4500 -> 0x101B46D0): the load (0x101B46E0); 1
i32 execLoad(ai::Model* instance, const reflx::MethodParams*) {
    if (auto* s = dynamic_cast<SynchroLoading*>(instance)) s->load();
    return 1;
}

reflx::Method synchroLoadingMethods[] = {
    {"Exec_Load", 0, 0, &execLoad},
};
}  // namespace

void SynchroLoading::methodsRegister() { Rabbids::methodsRegister(kClassName, synchroLoadingMethods); }

}  // namespace Rabbids
