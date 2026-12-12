#include <algorithm>

#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickableKinds.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"

// PlayerManagerMiniMap: the minimap's part of the PlayerManager (the players list, DLL 0x101E0630..0x102DD4E0).
// It holds the four lists the minimap draws from (the objectives, dangers, area texts and sonar entries: add and
// remove by object), the floors of the rabbids::NavGeometryGhosts (add, remove, the floor of a point, the lowest,
// highest and counted IDs, the floor list the indicator shows, the ghosts of a floor shown), and the per-frame
// update that follows the player's floor and plays the reveal's blink (m_crvMiniMapRevealBlink).
// Specified in docs/gameplay/minimap.md 2.
// Was: PlayerManagerMiniMap.cpp (renamed only, it was player_manager_minimap.cpp; the file had no generated comment).

namespace Rabbids {

// The players list's minimap lists: the objectives, dangers, area texts and sonar entries the
// minimap draws, and the floors of the rabbids::NavGeometryGhosts (docs/gameplay/minimap.md 2).
namespace {

// The kinds of the tools' minimap event log (FlowEvent::kMinimap, Abi/Inspection.h): the game has no such log
constexpr i32 kLogFloorAdded = 1;     // object's floor added (b its ID)
constexpr i32 kLogFloorRemoved = 2;   // object's floor out (b its ID)
constexpr i32 kLogPlayerFloor = 3;    // the player's floor is now object's (b its ID, c its index)
constexpr i32 kLogGhostRendered = 4;  // object rendered (b 1) or not (b 0)
constexpr i32 kLogListChanged = 5;    // object on a list (b the list, c 1 on, 0 off)

// The lists of kLogListChanged (b)
constexpr i32 kListObjectives = 0;
constexpr i32 kListDangers = 1;
constexpr i32 kListAreaTexts = 2;
constexpr i32 kListSonar = 3;

// A floor ID the code starts the lowest and the highest from (666: 0x102DA990, 0x102DA900, 0x102DAB00), and what the
// floor list is filled with up to its six IDs (0x102DABC0)
constexpr i32 kFloorIdBound = 0x29A;

// The floor list's length (0x102DABC0): the IDs, then kFloorIdBound up to six
constexpr u32 kFloorListLength = 6;

// The AI manager's update counter without an AI manager: -1 (+0x11A0, the floors' frame)
constexpr u32 kNoUpdateFrame = 0xFFFFFFFFu;

// OBJ_MDFGet's modifier classes (0x102DAE30): a BV modifier (0x35) and a ZDE zone (0x13)
constexpr i64 kModifierBoundingVolume = 0x35;
constexpr i64 kModifierZone = 0x13;

OBJ* resolve(OBJRef* reference) { return reference ? g_AIFunctionTable->SCR_ObjRefResolve(reference) : nullptr; }

// What a removal compares the entries with (0x10006150: a reference to the object, through its
// vt+0x14): the object its reference resolves to, none once it's destroyed. So an instance's
// destructor at an area's flush, its object gone, takes out the first entry whose object is gone
// too (0x101E11E0, 0x101F0AD0, 0x101F1CD0, 0x102DCAD0 compare the resolved objects, none with none)
OBJ* refKey(OBJ* object) { return object ? resolve(g_AIFunctionTable->OBJ_ObjRefGet(object)) : nullptr; }

// A list's entry of an object (the lists compare their references' objects)
template <class E>
auto entryOf(std::vector<E>& list, OBJ* object) {
    return std::find_if(list.begin(), list.end(), [object](const E& entry) { return resolve(entry.object) == object; });
}

}  // namespace

void PlayerManager::minimapObjectiveAdd(OBJ* object, MiniMap_Objective* objective) {
    // 0x101E0630
    if (entryOf(objectives_, object) != objectives_.end()) return;

    objectives_.push_back({object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr, objective});  // 0x101E1810
    minimapLog(kLogListChanged, object, kListObjectives, 1);  // (tools)
}

void PlayerManager::minimapObjectiveRemove(OBJ* object) {
    // 0x101E11E0
    OBJ* key = refKey(object);
    if (auto it = entryOf(objectives_, key); it != objectives_.end()) {
        objectives_.erase(it);  // 0x101E15B0
        minimapLog(kLogListChanged, key, kListObjectives, 0);  // (tools: "-" for a gone object)
    }
}

void PlayerManager::minimapDangerAdd(OBJ* object, MiniMap_Danger* danger) {
    // 0x101F09F0
    if (entryOf(dangers_, object) != dangers_.end()) return;

    dangers_.push_back({object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr, danger});  // 0x10024890
    minimapLog(kLogListChanged, object, kListDangers, 1);  // (tools)
}

void PlayerManager::minimapDangerRemove(OBJ* object) {
    // 0x101F0AD0
    OBJ* key = refKey(object);
    if (auto it = entryOf(dangers_, key); it != dangers_.end()) {
        dangers_.erase(it);  // 0x100930D0
        minimapLog(kLogListChanged, key, kListDangers, 0);  // (tools: "-" for a gone object)
    }
}

void PlayerManager::minimapAreaTextAdd(OBJ* object, MiniMap_AreaText* text) {
    // 0x101F1BD0
    if (entryOf(areaTexts_, object) != areaTexts_.end()) return;

    areaTexts_.push_back({object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr, text});
    minimapLog(kLogListChanged, object, kListAreaTexts, 1);  // (tools)
}

void PlayerManager::minimapAreaTextRemove(OBJ* object) {
    // 0x101F1CD0
    OBJ* key = refKey(object);
    if (auto it = entryOf(areaTexts_, key); it != areaTexts_.end()) {
        areaTexts_.erase(it);
        minimapLog(kLogListChanged, key, kListAreaTexts, 0);  // (tools: "-" for a gone object)
    }
}

bool PlayerManager::sonarActorAdd(SonarActor* actor) {
    // 0x101F0F60: an entry whose object resolves and is the same as the new one's: not added
    if (!actor) return false;

    OBJ* object = resolve(actor->object);
    for (const SonarActor* listed : sonarActors_) {
        if (OBJ* listedObject = resolve(listed->object); listedObject && listedObject == object) return false;
    }

    sonarActors_.push_back(actor);
    minimapLog(kLogListChanged, object, kListSonar, 1);  // (tools)

    return true;
}

void PlayerManager::sonarActorForget(const SonarActor* actor) { std::erase(sonarActors_, actor); }

void PlayerManager::sonarActorRemove(const SonarActor* actor) {
    // 0x101F1150: the first entry whose object resolves and is the entry's
    if (!actor) return;

    OBJ* object = resolve(actor->object);
    for (auto it = sonarActors_.begin(); it != sonarActors_.end(); ++it) {
        OBJ* listedObject = resolve((*it)->object);
        if (listedObject && listedObject == object) {
            if (*it == actor) actor->listedIn = nullptr;

            sonarActors_.erase(it);
            minimapLog(kLogListChanged, object, kListSonar, 0);  // (tools)
            return;
        }
    }
}

void PlayerManager::minimapGhostAdd(OBJ* object, NavGeometryGhost* ghost) {
    // 0x102DC3B0: unless the first floor of the ghost's ID and hub (0x102DACF0) still has its ghost
    // (its reference resolving: a floor whose ghost went with an area doesn't hold the new one
    // back), its entry before the first of a higher ID (0x102DD840)
    if (!ghost) return;

    OBJ* hub = ghost->hub();
    for (const MinimapFloor& existing : floors_) {
        if (existing.floor == ghost->floor() && resolve(existing.hub) == hub) {
            if (resolve(existing.ghost)) return;

            break;
        }
    }

    MinimapFloor newFloor;
    newFloor.ghost = object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr;
    newFloor.layer = ghost->layer();
    newFloor.floor = ghost->floor();
    newFloor.hub = hub ? g_AIFunctionTable->OBJ_ObjRefGet(hub) : nullptr;
    newFloor.instance = ghost;

    auto insertAt = std::find_if(floors_.begin(), floors_.end(),
                                 [&](const MinimapFloor& existing) { return existing.floor > newFloor.floor; });
    floors_.insert(insertAt, newFloor);
    minimapLog(kLogFloorAdded, object, newFloor.floor);  // (tools)

    floorsChanged_ = true;

    const AIManager* aiManager = AIManager::instance();
    floorsFrame_ =
        aiManager ? aiManager->updates() : kNoUpdateFrame;  // +0x11A0 (the AI manager's +0x34; −1 without it)
}

void PlayerManager::minimapGhostRemove(OBJ* object) {
    // 0x102DCAD0: by the object the ghost's reference resolves to (refKey: none once it's destroyed,
    // so its destructor at an area's flush takes out the first floor, shown ghost and current whose
    // ghost is gone)
    OBJ* key = refKey(object);
    for (auto it = floors_.begin(); it != floors_.end(); ++it) {
        if (resolve(it->ghost) == key) {
            minimapLog(kLogFloorRemoved, key, it->floor);  // (tools: "-" for a gone object)
            floors_.erase(it);  // 0x102DD5E0
            break;
        }
    }

    for (auto it = shownGhosts_.begin(); it != shownGhosts_.end(); ++it) {
        if (resolve(*it) == key) {
            shownGhosts_.erase(it);  // 0x100E7740
            break;
        }
    }

    if (resolve(currentGhost_) == key) currentGhost_ = nullptr;

    floorsChanged_ = true;

    const AIManager* aiManager = AIManager::instance();
    floorsFrame_ = aiManager ? aiManager->updates() : kNoUpdateFrame;
}

bool PlayerManager::minimapFloorOf(const Gear::Vec3& point, u32* index, OBJ* hub) const {
    // 0x102DAE30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    *index = 0;

    u32 counted = 0;
    for (const MinimapFloor& floorEntry : floors_) {
        if (hub && resolve(floorEntry.hub) != hub) continue;  // (an entry of another hub is skipped, not counted)

        OBJ* ghostObject = resolve(floorEntry.ghost);
        bool inside = false;
        if (ghostObject) {
            const Gear::Vec3 position = ghostObject->posGet();
            if (ai.OBJ_MDFGet(ghostObject, kModifierBoundingVolume, 0)) {
                Gear::Vec3 boxMin{};
                Gear::Vec3 boxMax{};
                ai.OBJ_BVMinGet(ghostObject, &boxMin);
                ai.OBJ_BVMaxGet(ghostObject, &boxMax);
                boxMin = position + boxMin;
                boxMax = position + boxMax;
                inside = boxMin.x < point.x && point.x < boxMax.x && boxMin.y < point.y && point.y < boxMax.y &&
                         boxMin.z < point.z && point.z < boxMax.z;
            } else if (MDF* zone = ai.OBJ_MDFGet(ghostObject, kModifierZone, 0)) {
                inside = ai.ZDE_OverlapBvPos(zone, &point) != 0;
            }
        }

        if (inside) {
            *index = counted;
            return true;
        }

        counted++;
    }

    return false;
}

i32 PlayerManager::minimapFloorMin(OBJ* hub) const {
    // 0x102DA990
    i32 lowest = kFloorIdBound;
    for (const MinimapFloor& floorEntry : floors_) {
        if (!hub || resolve(floorEntry.hub) == hub) lowest = std::min(lowest, floorEntry.floor);
    }

    return lowest;
}

i32 PlayerManager::minimapFloorMax(OBJ* hub) const {
    // 0x102DA900
    i32 highest = -kFloorIdBound;
    for (const MinimapFloor& floorEntry : floors_) {
        if (!hub || resolve(floorEntry.hub) == hub) highest = std::max(highest, floorEntry.floor);
    }

    return highest;
}

i32 PlayerManager::minimapFloorCount(OBJ* hub) const {
    // 0x102DAA20: 1, and one more for each ID that differs from the one before (the lowest first)
    i32 count = 1;
    if (floors_.empty()) return count;

    i32 previousFloor = minimapFloorMin(hub);
    for (const MinimapFloor& floorEntry : floors_) {
        if (hub && resolve(floorEntry.hub) != hub) continue;

        if (floorEntry.floor != previousFloor) {
            count++;
            previousFloor = floorEntry.floor;
        }
    }

    return count;
}

i32 PlayerManager::minimapFloorRange(OBJ* hub) const {
    // 0x102DAB00
    if (floors_.empty()) return 1;

    i32 lowest = kFloorIdBound;
    i32 highest = -kFloorIdBound;
    for (const MinimapFloor& floorEntry : floors_) {
        if (hub && resolve(floorEntry.hub) != hub) continue;

        highest = std::max(highest, floorEntry.floor);
        lowest = std::min(lowest, floorEntry.floor);
    }

    return std::abs(highest - lowest) + 1;
}

i32 PlayerManager::minimapFloorRank(i32 floor) const {
    // 0x102D9040
    if (floors_.empty()) return 0;

    i32 rank = 0;
    i32 previousFloor = minimapFloorMin(nullptr);
    for (const MinimapFloor& floorEntry : floors_) {
        if (floorEntry.floor != previousFloor) rank++;
        if (floorEntry.floor == floor) return rank;

        previousFloor = floorEntry.floor;
    }

    return 0;
}

std::vector<i32> PlayerManager::minimapFloorList() const {
    // 0x102DABC0: (with floors) 666 first, overwritten by the first ID; each ID differing from the
    // one before; then 666 up to six
    std::vector<i32> out;
    if (floors_.empty()) return out;

    out.push_back(i32(kFloorIdBound));

    u32 count = 0;
    for (const MinimapFloor& floorEntry : floors_) {
        if (count == 0) {
            out[0] = floorEntry.floor;
            count = 1;
        } else if (floorEntry.floor != out[count - 1]) {
            out.push_back(floorEntry.floor);
            count++;
        }
    }

    while (count < kFloorListLength) {
        out.push_back(i32(kFloorIdBound));
        count++;
    }

    return out;
}

u32 PlayerManager::minimapFloorShow(i32 floor, bool blink) {
    // 0x102DC050: the shown ones hidden and forgotten (0x102DC140), then the floor's visible ghosts
    for (OBJRef* reference : shownGhosts_) {
        if (OBJ* ghostObject = resolve(reference)) {
            ghostObject->controlRenderSet(false);
            minimapLog(kLogGhostRendered, ghostObject, 0);  // (tools)
        }
    }

    shownGhosts_.clear();
    for (const MinimapFloor& floorEntry : floors_) {
        // ([I] a floor whose ghost's object is gone is skipped: its instance went with it)
        OBJ* ghostObject = resolve(floorEntry.ghost);
        if (floorEntry.floor != floor || !ghostObject || !floorEntry.instance || !floorEntry.instance->visible())
            continue;

        shownGhosts_.push_back(floorEntry.ghost);
        ghostObject->controlRenderSet(true);
        minimapLog(kLogGhostRendered, ghostObject, 1);  // (tools)
    }

    if (blink) {
        revealTime_ = 0;
        revealWaiting_ = true;
    }

    return u32(shownGhosts_.size());
}

void PlayerManager::update(f32 dt) {
    // 0x102DD4E0
    CoopLink::update(dt);  // ours: a co-op session's frame (Rabbids/Coop/CoopLink.h); nothing without one
    if (slotActive(0)) minimapUpdate(dt);
}

void PlayerManager::minimapUpdate(f32 dt) {
    // 0x102DBD20
    minimapTime_ += dt;
    if (minimapTime_ <= 1.0f) return;

    if (slotActive(0) && players_[kLocalSlot].actor) {
        const Gear::Vec3 playerPosition = players_[kLocalSlot].actor->object->posGet();  // (0x1019A150)
        u32 index = 0;
        minimapFloorOf(playerPosition, &index);
        if (index < floors_.size()) {
            const MinimapFloor& floorEntry = floors_[index];
            OBJ* ghost = resolve(floorEntry.ghost);

            // ([I] a floor whose ghost's object is gone: its instance went with it, nothing read)
            if (ghost && resolve(currentGhost_) != ghost) {
                const bool otherFloor = minimapFloor_ != floorEntry.floor;
                currentGhost_ = floorEntry.ghost;  // 0x1001DD40
                minimapFloorIndex_ = index;
                minimapFloor_ = floorEntry.floor;
                minimapLog(kLogPlayerFloor, ghost, floorEntry.floor, i32(index));  // (tools)

                bool keep = true;
                if (otherFloor) {
                    minimapFloorShow(floorEntry.floor, false);
                    keep = !floorEntry.instance->visible();
                } else if (ghost) {
                    ghost->controlRenderSet(floorEntry.instance->visible());
                    minimapLog(kLogGhostRendered, ghost, floorEntry.instance->visible() ? 1 : 0);  // (tools)
                }

                if (keep) shownGhosts_.push_back(floorEntry.ghost);  // 0x10042350
            }
        }
    }

    // m_crvMiniMapRevealBlink: the blink waits for the scanner to be off, then the shown ghosts
    // whose mb_Visible is set are rendered as the curve says until its end
    MathCurve* curve = m_crvMiniMapRevealBlink ? g_ai_EngineInterface->curveGet(m_crvMiniMapRevealBlink) : nullptr;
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
    const i32 curveOn = i32(std::lrint(ai.MTH_FloatCurve(curve, revealTime_)));  // (the x87's rounding, to nearest)
    for (OBJRef* reference : shownGhosts_) {
        if (OBJ* ghostObject = resolve(reference)) {
            if (const NavGeometryGhost* ghostInstance = instanceOf<NavGeometryGhost>(ghostObject);
                ghostInstance && ghostInstance->visible()) {
                ghostObject->controlRenderSet(curveOn != 0);
            }
        }
    }

    revealTime_ += dt;
    if (ai.MTH_FloatCurveMaxXGet(curve) <= revealTime_) revealBlinking_ = false;
}

}  // namespace Rabbids
