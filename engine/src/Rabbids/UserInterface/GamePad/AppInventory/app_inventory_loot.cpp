// rabbids::AppInventory: the looting of a container, its start and end and its entries
// (docs/gameplay/loot.md 4). The screen's loot parts (the keys' take, the side's switch, the loot
// entries' bag items) come with the loot screen.
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"

#include <algorithm>
#include <cstdlib>
#include <string>

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Loot/loot_trace.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/Inventory/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Rabbids {

namespace {
// 0x100E0630's range: a weapon
bool weaponType(i32 t) { return (0 <= t && t <= 0x55) || t == 0x12E || t == 0x12F; }
}  // namespace

void AppInventory::lootStart(AI_InteractiveObjectCallback* container) {
    // 0x101FA320 (with one)
    if (!container) {
        lootEnd();
        return;
    }

    loot_trace::line("inventory looting STARTS: container %08X (serial %u) app on %d", container->object->saveKeyGet(),
                     container->object->debugSerialGet(), on_ ? 1 : 0);
    lootRight_ = true;       // +0x9C5
    lootSelection_ = 0;      // +0x868
    lootColumnLast_ = 6;     // +0x864
    lootColumnFirst_ = 0;    // +0x860
    lootRef_ = container->object ? g_AIFunctionTable->OBJ_ObjRefGet(container->object) : nullptr;
    looting_ = true;         // +0x9C4
    for (Slot& s : loot_) s = Slot{-1, 0, 0};
}

bool AppInventory::lootStallGuard() {
    static const bool on = [] {
        const char* v = Gear::switchGet("ZD_LOOT_STALL_GUARD");
        return v && *v && std::string(v) != "0";
    }();

    return on;
}

void AppInventory::lootEnd() { lootEndAs(on_); }

void AppInventory::lootEndAs(bool appOn) {
    // 0x101FA320(0)
    loot_trace::line("inventory looting ENDS: reference %d app on %d -> %s", lootRef_ ? 1 : 0, appOn ? 1 : 0,
                     lootRef_ && appOn ? "the container is closed by the game player (the exit follows)"
                                       : "NO close of the container: the exit callback never starts");
    if (lootRef_ && appOn) {
        // 0x101F4690: with +0x9C6, the zones of the loot entries' bag items (+0x4A4, 0x1C apart, m_NbSlot
        // of them) freed (0x10125D20) and +0x9C6 cleared
        if (lootZonesMade_) {
            for (i32 i = 0; i < m_NbSlot; i++) lootScreen_[size_t(i)].element->zoneRemove();
            lootZonesMade_ = false;
        }

        if (AI_InteractiveObjectCallback* c = lootContainer()) c->closeByApp(player_);  // 0x10177710
    }

    lootRef_ = nullptr;
    looting_ = false;
}

AI_InteractiveObjectCallback* AppInventory::lootContainer() const {
    OBJ* o = lootRef_ ? g_AIFunctionTable->SCR_ObjRefResolve(lootRef_) : nullptr;
    return o ? instanceOf<AI_InteractiveObjectCallback>(o) : nullptr;  // 0x10093150
}

void AppInventory::lootList() {
    // 0x101FD4B0
    if (!looting_) return;
    DRCManager* drc = DRCManager::instance();
    AI_InteractiveObjectCallback* c = lootContainer();
    static bool announced = false;  // (ZD_LOOT_TRACE: once per looting)

    if (!c) {
        if (!announced)
            loot_trace::line("loot list: the container is GONE (reference unresolved or no loot callback): close");
        announced = true;
        if (drc) drc->lootClose(nullptr, false);  // 0x102ACC70(0, 0)

        return;
    }

    if (player_ && player_->actor && (player_->actor->grabber() || player_->actor->puncher())) {
        if (!announced) {
            loot_trace::line("loot list: the player is %s: close (the screen goes, the kneel stays until the attack "
                             "lands: no exit is started)",
                             player_->actor->grabber() ? "GRABBED" : "PUNCHED");
            if (drc) drc->lootTrace("the zombie that holds the attack slot");
        }

        announced = true;
        if (drc) drc->lootClose(nullptr, false);
        return;
    }

    announced = false;
    lootCount_ = c->slotCount();     // vt+0x60
    lootEntries_ = c->entryCount();  // vt+0x58

    // ([I] past 32 the DLL writes on past +0x490's entries; a chest has at most 30 typed: kept to 32)
    const i32 n = std::min(lootCount_, 32);
    for (i32 i = 0; i < n; i++) {
        Slot& s = loot_[size_t(i)];
        if (i >= lootEntries_ || c->item(i).type == -1) {
            s = Slot{-1, -1, -1};
            continue;
        }

        const AI_InteractiveObjectCallback::Item& it = c->item(i);
        s.type = it.type;
        s.count = it.count;
        s.countMax = 1;

        // The type's template's pickup (0x1024A530, 0x100D9000): a weapon its item instance's clip
        // capacity (0x10169600, 0x100D9140, +0x4B0), another its m_Pickable_CapacityMax (+0x438)
        i32 max = 0, capacity = -1;
        bool hasWeapon = false;
        if (inventory_ && inventory_->templatePickable(s.type, nullptr, &max, &hasWeapon, &capacity)) {
            if (!weaponType(s.type))
                s.countMax = max;
            else if (hasWeapon)
                s.countMax = capacity;
        }
    }
}

}  // namespace Rabbids
