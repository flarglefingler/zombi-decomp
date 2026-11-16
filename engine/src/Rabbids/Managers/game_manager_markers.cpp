// rabbids::GameManager's markers: the objects the minimap shows with an icon (docs/gameplay/minimap.md 5).
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"

namespace rabbids {

namespace {

OBJ* resolve(OBJRef* r) { return r ? g_AIFunctionTable->SCR_ObjRefResolve(r) : nullptr; }

}  // namespace

void GameManager::markerAdd(const Marker& marker) {
    // 0x102889A0: the references compared, not the objects they resolve to
    for (const Marker& m : markers_)
        if (m.object == marker.object && m.target == marker.target) return;
    markers_.push_back(marker);  // 0x1028A0C0
    minimapLog(6, resolve(marker.object), marker.kind, 1);  // (tools)
}

void GameManager::markerRemove(OBJ* object, OBJ* target) {
    // 0x102893A0
    if (!object) return;
    for (auto it = markers_.begin(); it != markers_.end(); ++it)
        if (resolve(it->object) == object && resolve(it->target) == target) {
            minimapLog(6, object, it->kind, 0);  // (tools)
            markers_.erase(it);  // 0x10287D10
            return;
        }
}

void GameManager::markerRemoveTarget(OBJ* hub) {
    // 0x10289280
    if (!hub) return;
    for (auto it = markers_.begin(); it != markers_.end(); ++it)
        if (it->kind == 9 && resolve(it->target) == hub) {
            minimapLog(6, resolve(it->object), it->kind, 0);  // (tools)
            markers_.erase(it);
            return;
        }
}

void GameManager::markersClean() {
    // 0x10289120
    for (auto it = markers_.begin(); it != markers_.end();) {
        OBJ* object = resolve(it->object);
        if (object) {
            // A container's (its AI_InteractiveObjectCallback, 0x10093150) emptied (vt+0x58: its entries)
            const AI_InteractiveObjectCallback* loot = instanceOf<AI_InteractiveObjectCallback>(object);
            if (!loot || loot->entryCount() != 0) {
                ++it;
                continue;
            }

            if (ScannerPickable* p = instanceOf<ScannerPickable>(object)) {  // 0x1001B0F0
                if (p->type() == 0x1D) {
                    ++it;
                    continue;
                }

                p->retiredSet(true);  // (+0xC3)
            }
        }

        minimapLog(6, object, it->kind, 0);  // (tools)
        it = markers_.erase(it);
    }
}

}  // namespace rabbids
