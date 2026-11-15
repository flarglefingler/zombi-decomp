// The players list's minimap lists: the objectives, dangers, area texts and sonar entries the
// minimap draws, and the floors of the rabbids::NavGeometryGhosts (docs/gameplay/minimap.md 2).
#include "rabbids/gpe/minimap/minimap_area_text.h"
#include "rabbids/gpe/minimap/minimap_danger.h"
#include "rabbids/gpe/minimap/nav_geometry_ghost.h"
#include "rabbids/gpe/minimap/sonar_actor.h"
#include "rabbids/gpe/scanner/minimap_objective.h"
#include "rabbids/class_registration.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

namespace {

zd_OBJ* resolve(zd_OBJRef* r) { return r ? g_AIFunctionTable->SCR_ObjRefResolve(r) : nullptr; }

// What a removal compares the entries with (0x10006150: a reference to the object, through its
// vt+0x14): the object its reference resolves to, none once it's destroyed. So an instance's
// destructor at an area's flush, its object gone, takes out the first entry whose object is gone
// too (0x101E11E0, 0x101F0AD0, 0x101F1CD0, 0x102DCAD0 compare the resolved objects, none with none)
zd_OBJ* refKey(zd_OBJ* object) { return object ? resolve(g_AIFunctionTable->OBJ_ObjRefGet(object)) : nullptr; }

// A list's entry of an object (the lists compare their references' objects)
template <class E>
auto entryOf(std::vector<E>& list, zd_OBJ* object) {
    return std::find_if(list.begin(), list.end(), [object](const E& e) { return resolve(e.object) == object; });
}

}  // namespace

void PlayerManager::minimapObjectiveAdd(zd_OBJ* object, MiniMap_Objective* objective) {
    // 0x101E0630
    if (entryOf(objectives_, object) != objectives_.end()) return;
    objectives_.push_back({object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr, objective});  // 0x101E1810
    zd_MinimapLog(5, object, 0, 1);  // (tools)
}

void PlayerManager::minimapObjectiveRemove(zd_OBJ* object) {
    // 0x101E11E0
    zd_OBJ* key = refKey(object);
    if (auto it = entryOf(objectives_, key); it != objectives_.end()) {
        objectives_.erase(it);  // 0x101E15B0
        zd_MinimapLog(5, key, 0, 0);  // (tools: "-" for a gone object)
    }
}

void PlayerManager::minimapDangerAdd(zd_OBJ* object, MiniMap_Danger* danger) {
    // 0x101F09F0
    if (entryOf(dangers_, object) != dangers_.end()) return;
    dangers_.push_back({object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr, danger});  // 0x10024890
    zd_MinimapLog(5, object, 1, 1);  // (tools)
}

void PlayerManager::minimapDangerRemove(zd_OBJ* object) {
    // 0x101F0AD0
    zd_OBJ* key = refKey(object);
    if (auto it = entryOf(dangers_, key); it != dangers_.end()) {
        dangers_.erase(it);  // 0x100930D0
        zd_MinimapLog(5, key, 1, 0);  // (tools: "-" for a gone object)
    }
}

void PlayerManager::minimapAreaTextAdd(zd_OBJ* object, MiniMap_AreaText* text) {
    // 0x101F1BD0
    if (entryOf(areaTexts_, object) != areaTexts_.end()) return;
    areaTexts_.push_back({object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr, text});
    zd_MinimapLog(5, object, 2, 1);  // (tools)
}

void PlayerManager::minimapAreaTextRemove(zd_OBJ* object) {
    // 0x101F1CD0
    zd_OBJ* key = refKey(object);
    if (auto it = entryOf(areaTexts_, key); it != areaTexts_.end()) {
        areaTexts_.erase(it);
        zd_MinimapLog(5, key, 2, 0);  // (tools: "-" for a gone object)
    }
}

bool PlayerManager::sonarActorAdd(zd_SonarActor* actor) {
    // 0x101F0F60: an entry whose object resolves and is the same as the new one's: not added
    if (!actor) return false;
    zd_OBJ* o = resolve(actor->object);
    for (const zd_SonarActor* a : sonarActors_)
        if (zd_OBJ* ao = resolve(a->object); ao && ao == o) return false;
    sonarActors_.push_back(actor);
    zd_MinimapLog(5, o, 3, 1);  // (tools)

    return true;
}

void PlayerManager::zd_SonarActorForget(const zd_SonarActor* actor) { std::erase(sonarActors_, actor); }

void PlayerManager::sonarActorRemove(const zd_SonarActor* actor) {
    // 0x101F1150: the first entry whose object resolves and is the entry's
    if (!actor) return;
    zd_OBJ* o = resolve(actor->object);
    for (auto it = sonarActors_.begin(); it != sonarActors_.end(); ++it) {
        zd_OBJ* ao = resolve((*it)->object);
        if (ao && ao == o) {
            if (*it == actor) actor->listedIn = nullptr;
            sonarActors_.erase(it);
            zd_MinimapLog(5, o, 3, 0);  // (tools)
            return;
        }
    }
}

void PlayerManager::minimapGhostAdd(zd_OBJ* object, NavGeometryGhost* ghost) {
    // 0x102DC3B0: unless the first floor of the ghost's ID and hub (0x102DACF0) still has its ghost
    // (its reference resolving: a floor whose ghost went with an area doesn't hold the new one
    // back), its entry before the first of a higher ID (0x102DD840)
    if (!ghost) return;
    zd_OBJ* hub = ghost->hub();
    for (const zd_MinimapFloor& f : floors_)
        if (f.floor == ghost->floor() && resolve(f.hub) == hub) {
            if (resolve(f.ghost)) return;
            break;
        }
    zd_MinimapFloor e;
    e.ghost = object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr;
    e.layer = ghost->layer();
    e.floor = ghost->floor();
    e.hub = hub ? g_AIFunctionTable->OBJ_ObjRefGet(hub) : nullptr;
    e.instance = ghost;
    auto at = std::find_if(floors_.begin(), floors_.end(), [&](const zd_MinimapFloor& f) { return f.floor > e.floor; });
    floors_.insert(at, e);
    zd_MinimapLog(1, object, e.floor);  // (tools)
    floorsChanged_ = true;
    const AIManager* aim = AIManager::instance();
    floorsFrame_ = aim ? aim->updates() : 0xFFFFFFFFu;  // +0x11A0 (the AI manager's +0x34; −1 without it)
}

void PlayerManager::minimapGhostRemove(zd_OBJ* object) {
    // 0x102DCAD0: by the object the ghost's reference resolves to (refKey: none once it's destroyed,
    // so its destructor at an area's flush takes out the first floor, shown ghost and current whose
    // ghost is gone)
    zd_OBJ* key = refKey(object);
    for (auto it = floors_.begin(); it != floors_.end(); ++it)
        if (resolve(it->ghost) == key) {
            zd_MinimapLog(2, key, it->floor);  // (tools: "-" for a gone object)
            floors_.erase(it);                 // 0x102DD5E0
            break;
        }
    for (auto it = shownGhosts_.begin(); it != shownGhosts_.end(); ++it)
        if (resolve(*it) == key) {
            shownGhosts_.erase(it);  // 0x100E7740
            break;
        }
    if (resolve(currentGhost_) == key) currentGhost_ = nullptr;
    floorsChanged_ = true;
    const AIManager* aim = AIManager::instance();
    floorsFrame_ = aim ? aim->updates() : 0xFFFFFFFFu;
}

bool PlayerManager::minimapFloorOf(const core::Vec3& point, u32* index, zd_OBJ* hub) const {
    // 0x102DAE30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    *index = 0;
    u32 i = 0;
    for (const zd_MinimapFloor& f : floors_) {
        if (hub && resolve(f.hub) != hub) continue;  // (an entry of another hub is skipped, not counted)
        zd_OBJ* o = resolve(f.ghost);
        bool in = false;
        if (o) {
            const core::Vec3 pos = o->zd_PosGet();
            if (ai.OBJ_MDFGet(o, 0x35, 0)) {
                core::Vec3 lo{}, hi{};
                ai.OBJ_BVMinGet(o, &lo);
                ai.OBJ_BVMaxGet(o, &hi);
                lo = pos + lo;
                hi = pos + hi;
                in = lo.x < point.x && point.x < hi.x && lo.y < point.y && point.y < hi.y && lo.z < point.z &&
                     point.z < hi.z;
            } else if (zd_MDF* zone = ai.OBJ_MDFGet(o, 0x13, 0)) {
                in = ai.ZDE_OverlapBvPos(zone, &point) != 0;
            }
        }

        if (in) {
            *index = i;
            return true;
        }

        i++;
    }

    return false;
}

i32 PlayerManager::minimapFloorMin(zd_OBJ* hub) const {
    // 0x102DA990
    i32 m = 0x29A;
    for (const zd_MinimapFloor& f : floors_)
        if (!hub || resolve(f.hub) == hub) m = std::min(m, f.floor);

    return m;
}

i32 PlayerManager::minimapFloorMax(zd_OBJ* hub) const {
    // 0x102DA900
    i32 m = -0x29A;
    for (const zd_MinimapFloor& f : floors_)
        if (!hub || resolve(f.hub) == hub) m = std::max(m, f.floor);

    return m;
}

i32 PlayerManager::minimapFloorCount(zd_OBJ* hub) const {
    // 0x102DAA20: 1, and one more for each ID that differs from the one before (the lowest first)
    i32 n = 1;
    if (floors_.empty()) return n;
    i32 prev = minimapFloorMin(hub);
    for (const zd_MinimapFloor& f : floors_) {
        if (hub && resolve(f.hub) != hub) continue;
        if (f.floor != prev) {
            n++;
            prev = f.floor;
        }
    }

    return n;
}

i32 PlayerManager::minimapFloorRange(zd_OBJ* hub) const {
    // 0x102DAB00
    if (floors_.empty()) return 1;
    i32 lo = 0x29A, hi = -0x29A;
    for (const zd_MinimapFloor& f : floors_) {
        if (hub && resolve(f.hub) != hub) continue;
        hi = std::max(hi, f.floor);
        lo = std::min(lo, f.floor);
    }

    return std::abs(hi - lo) + 1;
}

i32 PlayerManager::minimapFloorRank(i32 floor) const {
    // 0x102D9040
    if (floors_.empty()) return 0;
    i32 rank = 0, prev = minimapFloorMin(nullptr);
    for (const zd_MinimapFloor& f : floors_) {
        if (f.floor != prev) rank++;
        if (f.floor == floor) return rank;
        prev = f.floor;
    }

    return 0;
}

std::vector<i32> PlayerManager::minimapFloorList() const {
    // 0x102DABC0: (with floors) 666 first, overwritten by the first ID; each ID differing from the
    // one before; then 666 up to six
    std::vector<i32> out;
    if (floors_.empty()) return out;
    out.push_back(0x29A);
    u32 n = 0;
    for (const zd_MinimapFloor& f : floors_) {
        if (n == 0) {
            out[0] = f.floor;
            n = 1;
        } else if (f.floor != out[n - 1]) {
            out.push_back(f.floor);
            n++;
        }
    }
    while (n < 6) {
        out.push_back(0x29A);
        n++;
    }

    return out;
}

u32 PlayerManager::minimapFloorShow(i32 floor, bool blink) {
    // 0x102DC050: the shown ones hidden and forgotten (0x102DC140), then the floor's visible ghosts
    for (zd_OBJRef* r : shownGhosts_)
        if (zd_OBJ* o = resolve(r)) {
            o->zd_ControlRenderSet(false);
            zd_MinimapLog(4, o, 0);  // (tools)
        }
    shownGhosts_.clear();
    for (const zd_MinimapFloor& f : floors_) {
        // ([I] a floor whose ghost's object is gone is skipped: its instance went with it)
        zd_OBJ* o = resolve(f.ghost);
        if (f.floor != floor || !o || !f.instance || !f.instance->visible()) continue;
        shownGhosts_.push_back(f.ghost);
        o->zd_ControlRenderSet(true);
        zd_MinimapLog(4, o, 1);  // (tools)
    }

    if (blink) {
        revealTime_ = 0;
        revealWaiting_ = true;
    }

    return u32(shownGhosts_.size());
}

void PlayerManager::zd_Update(f32 dt) {
    // 0x102DD4E0
    if (slotActive(0)) minimapUpdate(dt);
}

void PlayerManager::minimapUpdate(f32 dt) {
    // 0x102DBD20
    minimapTime_ += dt;
    if (minimapTime_ <= 1.0f) return;
    if (slotActive(0) && player_.actor) {
        const core::Vec3 p = player_.actor->object->zd_PosGet();  // (0x1019A150)
        u32 index = 0;
        minimapFloorOf(p, &index);
        if (index < floors_.size()) {
            const zd_MinimapFloor& f = floors_[index];
            zd_OBJ* ghost = resolve(f.ghost);

            // ([I] a floor whose ghost's object is gone: its instance went with it, nothing read)
            if (ghost && resolve(currentGhost_) != ghost) {
                const bool otherFloor = minimapFloor_ != f.floor;
                currentGhost_ = f.ghost;  // 0x1001DD40
                minimapFloorIndex_ = index;
                minimapFloor_ = f.floor;
                zd_MinimapLog(3, ghost, f.floor, i32(index));  // (tools)
                bool keep = true;
                if (otherFloor) {
                    minimapFloorShow(f.floor, false);
                    keep = !f.instance->visible();
                } else if (ghost) {
                    ghost->zd_ControlRenderSet(f.instance->visible());
                    zd_MinimapLog(4, ghost, f.instance->visible() ? 1 : 0);  // (tools)
                }

                if (keep) shownGhosts_.push_back(f.ghost);  // 0x10042350
            }
        }
    }

    // m_crvMiniMapRevealBlink: the blink waits for the scanner to be off, then the shown ghosts
    // whose mb_Visible is set are rendered as the curve says until its end
    zd_MTH_tt_Curve* curve = revealBlinkCurve_ ? g_ai_EngineInterface->zd_CurveGet(revealBlinkCurve_) : nullptr;
    if (!curve) return;
    if (revealWaiting_) {
        const DRCManager* drc = DRCManager::instance();
        const DRCApplication* scanner = drc ? drc->applicationAt(DRCManager::kAim) : nullptr;
        if (scanner && !scanner->on()) {
            revealWaiting_ = false;  // (+0x119C as the word 0x100: +0x119D set)
            revealBlinking_ = true;
        }
    }

    if (!revealBlinking_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i32 on = i32(std::lrint(ai.MTH_FloatCurve(curve, revealTime_)));  // (the x87's rounding, to nearest)
    for (zd_OBJRef* r : shownGhosts_)
        if (zd_OBJ* o = resolve(r))
            if (const NavGeometryGhost* g = instanceOf<NavGeometryGhost>(o); g && g->visible())
                o->zd_ControlRenderSet(on != 0);
    revealTime_ += dt;
    if (ai.MTH_FloatCurveMaxXGet(curve) <= revealTime_) revealBlinking_ = false;
}

}  // namespace rabbids
