#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <string>
#include <bit>

#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/APPNotebook.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/MsvcRuntime.h"

// AppInventoryItems (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AppInventoryItems.cpp              (no class of its own)
//   AppInventoryItems.cpp             (no class of its own)
//   AppInventoryItems.cpp              (no class of its own)

namespace Rabbids {

// rabbids::AppInventory's add: an item come in (0x101F31E0), the slots it fills (0x101F77A0 and its
// stacks and new slots) and the fit (0x101F8620). docs/gameplay/inventory.md 6.2, 6.3. The game
// flags' bit 6 (the versus modes) is taken as 0, the campaign's (docs/deviations.md T18).
namespace {

// The game player's actor (the application's +0x98 → +0x44, vt+0x12C)
PlayableActor* playerActor() {
    PlayerManager* m = PlayerManager::instance();
    return m ? m->actor() : nullptr;
}

// 0x101FFDE0: the gear's types, whose add gives the score's event 6
bool gearType(i32 type) {
    switch (type) {
        case 0x1F8:
        case 0x1FB:
        case 0x1FF:
        case 0x200:
        case 0x208:
        case 0x209:
        case 0x20A:
        case 0x20B:
        case 0x214:
        case 0x215:
        case 0x216:
        case 0x218:
            return true;
        default:
            return false;
    }
}

}  // namespace

i32 AppInventory::add(i32 type, const Gear::Mat4& matrix, i32 count, i32 countMax) {
    // 0x101F31E0
    if (type == -1 || type == 0x259) return 0;
    const i32 asked = count;
    bool kept = false;  // local_5: a throwable's or an over-full item's count kept for the return
    if (countMax < count) {
        if (type != 0x200 && (0x56 < type || type == 0x51 || type == 0x52 || type == 0x55)) {
            if (0 < countMax) count = countMax;
            kept = true;
        }
    }

    // 0x20B (the badge): the DRC manager's GamePad tutorial of slot 4 (+0x6D4) goes to the TV (5) unless
    // it already is or was (5, 6)
    if (type == 0x20B && manager_ && !manager_->tutorialShown(4)) manager_->tutorialStateSet(4, 5);
    const bool quest = questItem(type);
    const bool mapPiece = type == 0x218 || (600 < type && type < 0x267);  // bVar1 (campaign)
    if (naked_ && quest && (type == 0x214 || type == 0x215 || type == 0x216)) {
        // A backpack while naked: dressed again, with the bat and the torch (0x101F76A0, the
        // identity), and the specific rebirth rule cancelled (0x1019CB80)
        naked_ = false;
        const Gear::Mat4 identity = Gear::Mat4::identity();
        place(6, 1, -1, true, false, identity);
        place(0x1F6, 1, 99, true, false, identity);
        if (GameFlow* flow = GameFlow::instance()) flow->specificRebirthCancel();
    }

    // A letter of Dee (0x218): the timer Test_LetterOfDee_JustPicked reads (+0x9FC = 1)
    if (type == 0x218) letterTimer_ = 1;

    // The loot log's line (the game manager's HUD, +0x508:
    // 0x1012D4C0 with no text, the kind 2, or 4 for a quest item, the type and the count as
    // clamped) unless a map piece (docs/gameplay/inventory.md 8)
    if (!mapPiece && type != 0x218)
        if (Hud* hud = gameHud()) hud->lootAdd(std::string(), quest ? 4 : 2, type, count);

    // A letter of Dee or a piece of the Queen's letters, not naked: its notebook page acquired (the
    // DRC manager's +0x310, 0x102AAF10: the notebook; 0x1021A0E0, 0x10219560; docs/gameplay/notebook.md)
    // and rabbids::TrackingGlobalManager's counter 0x1C (0x102E1280: the rendezvous tracking's,
    // [I] not mirrored, docs/gameplay/score.md 4); one of 0x260..0x266
    // (0x101F84C0) also goes to the quest items' application
    bool questPath = quest;
    if (mapPiece && !naked_) {
        const DRCManager* drc = DRCManager::instance();
        if (auto* notebook = drc ? dynamic_cast<APPNotebook*>(drc->applicationAt(25)) : nullptr) {
            i32 page = 0;
            u32 key = 0;
            APPNotebook::pageOfItem(type, &page, &key);
            notebook->pageAcquire(page, key);
        }

        if (u32(type - 0x260) < 7) questPath = true;
    }

    i32 placed = count;  // (what's returned: the count, as clamped, unless the slots say otherwise)
    if (!questPath) {
        if (!mapPiece) {
            placed = place(type, count, countMax, false, true, matrix);
            if (0 < placed) notice(1);  // 0x101CF150 (the campaign's)

            // A weapon with nothing equipped: behaviour 0x25 (mode 2, the type) started resumably,
            // unless the puppet's signal list 0x177C is live (0x100D8920, 0x10253DA0)
            if (((-1 < type && type < 0x56) || type == 0x12E || type == 0x12F) && equipped_ == -1) {  // 0x100E0630
                if (PlayableActor* a = playerActor(); a && a->puppet() && !a->puppet()->signalNow(0x177C)) {
                    BehaviourHandle h;
                    a->startResumable(h, std::make_unique<BehaviourWeaponSwitch>(2, type));
                }
            }
        }
    } else if (!naked_) {
        // A quest item, not naked: the quest items' application's (0x102AAF70), when it fits
        // (0x10210D10), its add (0x10210870: 0x204 with the count asked at most, a map piece as
        // 0x218 with it, any other with the count); none or full: 0
        const DRCManager* drc = DRCManager::instance();

        APPQuestItems* q = drc ? drc->questItems() : nullptr;
        if (!q || !q->fits()) {
            placed = 0;
        } else {
            i32 t = type;
            i32 n = countMax;
            if (type != 0x204) {
                n = count;
                if (u32(type - 0x260) < 7) {
                    t = 0x218;
                    n = countMax;
                }
            }

            const bool added = q->add(t, n);  // 0x10210870
            notice(1);  // 0x101CF150 (the campaign's)

            // Added and gear (0x101FFDE0: 0x1F8, 0x1FB, 0x1FF, 0x200, 0x208, 0x209, 0x20A, 0x20B, the
            // backpacks, 0x218; the type as given, a letter's 0x260.. none): the score's event 6 for
            // the game player (+0x98's +0x1C, 0x10024280 -> 0x102A80E0). (On (+0xA4): FIRe vt+0x84(2,
            // +0x938, 1, 1), the screen's)
            if (added && gearType(type))
                if (ScoreManager* s = ScoreManager::instance(); s && player_)
                    s->award(player_->index, ScoreManager::kGear);
        }
    }

    // A backpack, not naked: the players list's 0x102DCA50(0) ([I] its stats, not mirrored) and
    // the DRC manager's "has a backpack" (0x102AE950)
    if (!naked_ && (type == 0x214 || type == 0x215 || type == 0x216))
        if (DRCManager* drc = DRCManager::instance()) drc->backpackUpdate();
    emptyCount();  // 0x101F91E0

    // Ammunition of the weapon in hand's type: its HUD state (0x10053DB0)
    if (u32(type - 100) < 0xC) {
        if (PlayableActor* a = playerActor())
            if (Weapon_Entity* w = a->weaponInHand(); w && w->ammunitionType() == type) w->hudStateUpdate();
    }

    // A weapon perk (0x1C3..0x1C8) outside the versus modes (the game flags' bit 6, [I] 0: T18),
    // whatever was placed: the score's event 5 for the game player (+0x98's +0x1C; the AI manager's
    // +0x64 inlined, 0x102A80E0)
    if (u32(type - 0x1C3) < 6)
        if (ScoreManager* s = ScoreManager::instance(); s && player_) s->award(player_->index, ScoreManager::kUpgrade);

    return kept ? asked : placed;
}

bool AppInventory::holsterStack(i32 type, i32* n) {
    // 0x101F4210
    i32 found = -1;
    for (i32 i = 0; i < m_NbHolster && found == -1; i++)
        if (holsters_[size_t(i)].type == type && holsters_[size_t(i)].count != holsters_[size_t(i)].countMax) found = i;
    if (found == -1) return false;
    Slot& h = holsters_[size_t(found)];
    const i32 room = h.countMax - h.count;
    if (room < *n) {
        *n -= room;
        h.count += room;
        return true;
    }

    h.count += *n;
    *n = 0;
    return true;
}

bool AppInventory::slotStack(i32 type, i32* n) {
    // 0x101F42B0
    i32 found = -1;
    for (i32 i = 0; i < m_NbSlot && found == -1; i++)
        if (slots_[size_t(i)].type == type && slots_[size_t(i)].count != slots_[size_t(i)].countMax) found = i;
    if (found == -1) return false;
    Slot& s = slots_[size_t(found)];
    const i32 room = s.countMax - s.count;
    if (room <= *n) {
        *n -= room;
        s.count += room;
        return true;
    }

    s.count += *n;
    *n = 0;
    return true;
}

bool AppInventory::newHolster(i32 type, i32* n, i32 countMax) {
    // 0x101F6030: without holsters, the first free slot among the first 12 (whatever nbSlot is)
    if (m_NbHolster < 1) {
        for (i32 i = 0; i < 12; i++) {
            if (slots_[size_t(i)].type != -1) continue;
            slots_[size_t(i)] = {type, *n, countMax};
            *n = 0;
            return true;
        }

        return false;
    }

    for (i32 i = 0; i < m_NbHolster; i++) {
        if (holsters_[size_t(i)].type != -1) continue;
        holsters_[size_t(i)] = {type, *n, countMax};
        *n = 0;
        return true;
    }

    return false;
}

bool AppInventory::newSlot(i32 type, i32* n, i32 countMax) {
    // 0x101F6140
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type != -1) continue;
        slots_[size_t(i)] = {type, *n, countMax};
        *n = 0;
        return true;
    }

    return false;
}

i32 AppInventory::place(i32 type, i32 count, i32 countMax, bool holsterFirst, bool flag, const Gear::Mat4& matrix) {
    // 0x101F77A0
    if (count < 0) count = 1;
    if (type == 0x1F7 || type == 0x1F6) {
        countMax = 99;
        holsterFirst = true;
    }

    i32 n = count;

    // Holster first unless a backpack and dressed (0x102AC010)
    if (naked_ || !backpack()) holsterFirst = true;

    // Campaign ammunition (100..110): the pickup's stack size (0x1024A450)
    if (u32(type - 100) < 0xB && inventory_) inventory_->pickableCapacity(type, nullptr, &countMax);
    bool taken = false;  // param_5's high byte: a new slot or holster taken
    bool any;            // cVar4 at the end
    auto weapon = [](i32 t) { return u32(t - 1) < 0x55; };

    if (!holsterFirst) {
        // The holsters' stacks; dressed, the slots' stacks and a new slot (a weapon's even with
        // nothing left); then what's left (or a weapon's empty clip with no slot taken) a new holster
        while (0 < n && holsterStack(type, &n)) {}
        if (!naked_) {
            while (0 < n && slotStack(type, &n)) {}
            if (0 < n || weapon(type)) taken = newSlot(type, &n, countMax);
        }

        if (n != 0)
            any = newHolster(type, &n, countMax);
        else if (taken)
            any = true;
        else if (weapon(type))
            any = newHolster(type, &n, countMax);
        else
            any = false;
    } else {
        while (0 < n && holsterStack(type, &n)) {}
        if (0 < n || (count == 0 && weapon(type))) taken = newHolster(type, &n, countMax);
        if (!naked_) {
            while (0 < n && slotStack(type, &n)) {}
            if (n < 1 && (n != 0 || taken || !weapon(type)))
                any = taken;
            else
                any = newSlot(type, &n, countMax);
        } else {
            any = taken;
        }
    }

    // The item's instance when anything was placed or a slot taken (0x10249EC0(type, flag))
    if ((n < count || any) && inventory_) inventory_->itemInstance(type, flag);

    // Left over: the matrix's three axes turned 30° about the world's Z (the double 0.5235987901687622's
    // cosine and sine as floats, __libm_sse2_cos / _sin) and the actor's 0x100DEC20(type, left,
    // countMax, matrix): its pickup there (docs/gameplay/inventory.md 7.3)
    if (0 < n) {
#pragma clang fp contract(off)
        const f32 c = f32(std::cos(0.5235987901687622)), s = f32(std::sin(0.5235987901687622));
        Gear::Mat4 m = matrix;
        for (i32 r = 0; r < 3; r++) {
            const f32 x = m.m[r * 4], y = m.m[r * 4 + 1];
            m.m[r * 4 + 1] = y * c + x * s;
            m.m[r * 4] = x * c - y * s;
        }

        if (PlayableActor* a = player_ ? player_->actor : nullptr) a->itemLeftover(type, n, countMax, m);
    }

    return count - n;
}

bool AppInventory::fits(i32 type, i32 count) const {
    // 0x101F8620 (the campaign's: a map piece is refused by its first test, which only the versus
    // modes pass). Full: the application's notice 0x1A (0x101CF150) and false
    (void)count;
    auto full = [this] {
        notice(0x1A);  // 0x101CF150
        return false;
    };

    if (type == 0x218 || (0x258 < type && type < 0x267)) return true;
    if (questItem(type)) {
        // Not naked, or not a little or medium backpack: the quest items' application's fit
        // (0x10210D10: its count under 18); without the application, full
        if (!naked_ || (type != 0x214 && type != 0x215)) {
            const DRCManager* drc = DRCManager::instance();
            const APPQuestItems* q = drc ? drc->questItems() : nullptr;
            return q && q->fits();
        }

        return true;
    }

    if (type == -1) return true;
    if (u32(type - 0x65) < 10) {
        // Ammunition: a free entry, or a stack of the type with room left (the pickup's stack size,
        // 0x1024A450, less what it holds, summed over the stacks met)
        i32 room = 0;
        auto stackRoom = [&](const Slot& s) {
            i32 max = 0;
            if (inventory_) inventory_->pickableCapacity(type, nullptr, &max);
            room += max - s.count;
            return 0 < room;
        };

        if (!naked_) {
            for (i32 i = 0; i < m_NbSlot + m_NbHolster; i++) {
                const Slot& s = entry(i);
                if (s.type == -1) return true;
                if (s.type == type && stackRoom(s)) return true;
            }

            return full();
        }

        if (m_NbHolster < 1) {
            for (i32 i = 0; i < 12; i++) {
                const Slot& s = slots_[size_t(i)];
                if (s.type == -1) return true;
                if (s.type == type && stackRoom(s)) return true;
            }

            return full();
        }

        for (i32 i = 0; i < m_NbHolster; i++) {
            const Slot& s = holsters_[size_t(i)];
            if (s.type == -1) return true;
            if (s.type == type && stackRoom(s)) return true;
        }

        return full();
    }

    // Anything else: a free entry (dressed: among the slots in use and the holsters; naked: the
    // first 12 slots, or the holsters)
    if (!naked_) {
        for (i32 i = 0; i < m_NbSlot + m_NbHolster; i++)
            if (entry(i).type == -1) return true;
        return full();
    }

    if (m_NbHolster < 1) {
        for (i32 i = 0; i < 12; i++)
            if (slots_[size_t(i)].type == -1) return true;
        return full();
    }

    for (i32 i = 0; i < m_NbHolster; i++)
        if (holsters_[size_t(i)].type == -1) return true;
    return full();
}

// rabbids::AppInventory: the looting of a container, its start and end and its entries
// (docs/gameplay/loot.md 4). The screen's loot parts (the keys' take, the side's switch, the loot
// entries' bag items) come with the loot screen.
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

// rabbids::AppInventory's use of a slot (0x101F8B30): what E on the screen's selection and the
// game's quick-slot keys do (docs/gameplay/inventory.md 9.4). The game flags' bit 6 (the versus
// modes) is taken as 0, the campaign's (docs/deviations.md T18).
namespace {

// 0x101F8960: the medicines (0xC9..0xD0, 0xD3..0xD5)
bool medicine(i32 t) { return (0xC9 <= t && t <= 0xD0) || (0xD3 <= t && t <= 0xD5); }

// 0x100537A0: the weapon type of an ammunition (101..104, 106..110), a melee weapon or a throwable
// its own; -1 others
i32 weaponOfAmmunition(i32 t) {
    switch (t) {
        case 6:
        case 8:
        case 0x15:
        case 0x16:
        case 0x51:
        case 0x52:
        case 0x53:
        case 0x55:
            return t;
        case 0x65:
            return 1;
        case 0x66:
            return 2;
        case 0x67:
            return 3;
        case 0x68:
            return 4;
        case 0x6A:
            return 0xB;
        case 0x6B:
            return 0x13;
        case 0x6C:
            return 0xD;
        case 0x6D:
            return 0x12;
        case 0x6E:
            return 10;
        default:
            return -1;
    }
}

}  // namespace

bool AppInventory::use(i32 slot, bool forced) {
    // 0x101F8B30
    Slot& s = slots_[size_t(slot)];
    const i32 type = s.type;
    PlayableActor* a = player_ ? player_->actor : nullptr;

    if (!a) return false;
    const Weapon_Entity* inHand = a->weaponInHand();  // vt+0x12C, vt+0x1D4

    // A weapon or a throwable taken out: the tests (a weapon already in hand, the crouch area
    // vt+0x134, the ladder vt+0x138, deep water through the puppet's vt+0x94(0) and 0x10273F60),
    // then CanDo(0x25), forced unless behaviour 0x2B runs (0x1025DA10), skipped when `forced`;
    // handled from there; the puppet's (vt+0xA8(0)) signal list 0x177C live stops it; behaviour 0x25
    // (0x100D8920, mode 2 with the type) started resumably and its handle let go (0x10253DA0,
    // 0x10024360); the current slot and type (+0x8F4, +0x8F0) set
    auto takeOut = [&](bool throwable) {
        if (!throwable && inHand && inHand->weaponType() == type) return false;
        const bool running2B = a->isRunning(0x2B);
        if (a->inCrouchArea() || a->ladder()) return false;
        HumanPuppet* p = a->puppet();
        if (p && p->inDeepWater()) return false;
        if (throwable && (slot == equipped_ || slot == currentSlot_)) return false;
        if (!forced && !a->canDo(0x25, !running2B)) return false;
        if (p && p->signalNow(0x177C)) return true;

        // The equipped slot's type: [I] with nothing equipped (−1) the DLL reads the word before the
        // slots (+0x128), taken as no match
        if (!throwable && 0 <= equipped_ && slots_[size_t(equipped_)].type == type) return true;
        BehaviourHandle h;
        a->startResumable(h, std::make_unique<BehaviourWeaponSwitch>(2, type));
        currentSlot_ = slot;
        currentType_ = type;

        return true;
    };

    switch (type) {
        case 1:
        case 2:
        case 3:
        case 4:
        case 6:
        case 7:
        case 8:
        case 0xB:
        case 0xC:
        case 0xD:
        case 0xE:
        case 0xF:
        case 0x10:
        case 0x11:
        case 0x12:
        case 0x13:
        case 0x14:
        case 0x15:
        case 0x16:
        case 0x53:
        case 0x54:
        case 0x12E:
            return takeOut(false);
        case 0x51:
        case 0x52:
        case 0x55:
        case 0x12F:
            return takeOut(true);
        case 0x130: {
            // Application 10 (0x102ABD10, 0x102AC5F0) unless it's current; one taken (the use isn't
            // counted as handled)
            DRCManager* drc = DRCManager::instance();
            if (drc && drc->current() == 10) return false;
            if (drc) drc->tenOpen();
            consume(s, 1);

            return false;
        }
        case 0x1F6:
        case 0x1F7:
            // The torch switched (0x100E2470(on, 0, 0)) and its type with it; not handled
            a->flashLightSetOn(type == 0x1F6, false);
            s.type = type == 0x1F6 ? 0x1F7 : 0x1F6;
            return false;
        case 0x65:
        case 0x66:
        case 0x67:
        case 0x68:
        case 0x6A:
        case 0x6B:
        case 0x6C:
        case 0x6D:
            // Off only, with the weapon in hand of this ammunition (0x100537A0): the stack the
            // transfer takes from (+0x8E8), and the actor's inventory's reload pick set (+0x584 = 1,
            // 0x101F8D25: the weapon controller's reload request reads it)
            if (!inHand || on_) return false;
            if (inHand->weaponType() != weaponOfAmmunition(type)) return false;
            stack_ = slot;
            if (Inventory* inventory = a->inventory()) inventory->reloadPickSet(true);

            return true;
        case 0xC9:
        case 0xCA:
        case 0xCB:
        case 0xCC:
        case 0xCD:
        case 0xCE:
        case 0xCF:
        case 0xD0:
        case 0xD3:
        case 0xD4:
        case 0xD5: {
            if (!medicineUse(type)) return false;
            consume(s, 1);

            // The hotkey moved to the next medicine without one: by the slot (0x101F69A0 returns the
            // slot, which the DLL then takes for the hotkey's index: docs/known-bugs.md #107)
            const i32 held = hotkeyHolding(slot);
            if (held == -1) return true;
            hotkeyClear(slot);
            for (i32 i = 0; i < m_NbSlot; i++) {
                if (hotkeyHolding(i) != -1 || !medicine(slots_[size_t(i)].type)) continue;
                hotkeyWordSet(held, i);
                break;
            }

            return true;
        }
        case 0xD1:
        case 0xD2:
        case 0xD6:
            // The power ups: with a game player whose state is 1 and has an actor (0x102DB5C0), its
            // 0x10108EF0 / 0x10108B30 / 0x10108C30, handled; else not. One taken either way. [I] The
            // power ups aren't mirrored: taken as no such player
            consume(s, 1);

            return false;
        default:
            return false;
    }
}

bool AppInventory::medicineUse(i32 type) {
    // 0x101F61B0
    PlayableActor* a = player_ ? player_->actor : nullptr;
    if (!a) return false;
    const f32 health = a->healthOf(false);  // 0x10255200(0)
    const f32 max = a->maxHealth();          // 0x10255240(0)
    if (health == max || a->isRunning(0x3D)) return false;

    // The template's pickup's values (0x1024A530, 0x100D9000): the heal set through the actor's
    // vt+0xE0 (not the head's, notified)
    bool lower = false;
    f32 ratio = 0;
    MathCurve* proba = nullptr;

    if (inventory_ && inventory_->templateHeal(type, &ratio, &proba)) {
        if (type == 0xD3 || type == 0xD4 || type == 0xD5) {
            // 0x101695C0: m_Pickable_HealProba at the random table's next value (MTH_FloatCurve)
            const f32 r = evalCurve(proba, g_zd_RandomTable.next(), 0.0f);
            lower = r < 0.0f;
            f32 h = health + r;
            if (max - h < 0.0f) h = max;
            a->healthSet(h, false, true);
        } else {
            const f32 h = health + max * ratio;
            a->healthSet(max - h < 0.0f ? max : h, false, true);  // 0x10006C80: the lower
        }
    }

    // Its sounds: the puppet's next item (the actor's vt+0x9C) after the item played (vt+0x90),
    // which the puppet keeps; (0x102E1280(0x19 / 0x1A / 0x1B): the statistics, [I] not mirrored)
    i32 item = 0, next = 0;
    switch (type) {
        case 0xC9:
        case 0xCA:
        case 0xCB:
            item = 0x82;
            next = 0x25;
            break;
        case 0xCC:
        case 0xCE:
            item = 0x83;
            next = 0x3C;
            break;
        case 0xCD:
        case 0xCF:
        case 0xD0:
            item = 0x84;
            next = 0x3C;
            break;
        case 0xD3:
        case 0xD4:
        case 0xD5:
            item = 0x83;
            next = lower ? 0x3B : 0x3C;
            break;
        default:
            return true;
    }

    a->playAfter(next, 1, item);
    a->playItem(item, 0);
    return true;
}

void AppInventory::consume(Slot& s, i32 n) {
    // 0x101F9580 (the entry within the application's arrays: always here)
    s.count -= n;
    if (s.count < 0) s.count = 0;
    if (s.count == 0) s = Slot{};
}

i32 AppInventory::hotkeyHolding(i32 slot) const {
    // 0x101F69A0
    for (i32 i = 0; i < 4; i++)
        if (hotkeys_[i] == slot) return hotkeys_[i];
    return -1;
}

void AppInventory::hotkeyWordSet(i32 i, i32 value) {
    // 0x101F8B30's write at +0x894 + 4 i (docs/known-bugs.md #107). The words past the hotkeys' array
    // are the screen's own members (the offsets above; a float's bits, a flag's low byte)
    if (i < 0) return;
    const auto bits = [](i32 v) { return std::bit_cast<f32>(v); };

    switch (i) {
        case 0:
        case 1:
        case 2:
        case 3:
            hotkeys_[i] = value;
            return;                // +0x894
        case 4:
        case 5:
        case 6:
        case 7:
            hotkeyTypes_[i - 4] = value;
            return;        // +0x8A4
        case 8:
        case 9:
        case 10:
        case 11:
            hotkeyCounts_[i - 8] = value;
            return;     // +0x8B4
        case 12:
            quickBlink_ = value;
            return;                                       // +0x8C4
        case 13:
            quickBlinkTimer_ = bits(value);
            return;                            // +0x8C8
        case 14:
            target_ = value;
            return;                                           // +0x8CC
        case 15:
            lootTarget_ = value;
            return;                                       // +0x8D0
        case 16:                                                                    // +0x8D4
            intoBag_ = (value & 0xFF) != 0;
            intoHolster_ = ((value >> 8) & 0xFF) != 0;
            return;
        case 17:
            pressTime_ = bits(value);
            return;                                  // +0x8D8
        case 18:
            dragScale_ = bits(value);
            return;                                  // +0x8DC
        case 19:
            elementsMade_ = (value & 0xFF) != 0;
            return;                       // +0x8E0
        case 20:
            elementsWait_ = value;
            return;                                     // +0x8E4
        case 21:
            stack_ = value;
            return;                                            // +0x8E8
        case 22:
            equipped_ = value;
            return;                                         // +0x8EC
        case 23:
            currentType_ = value;
            return;                                      // +0x8F0
        case 24:
            currentSlot_ = value;
            return;                                      // +0x8F4
        case 25:
            forward_ = (value & 0xFF) != 0;
            return;                            // +0x8F8
        case 26:
            alphaTarget_ = bits(value);
            return;                                // +0x8FC
        case 27:
            alpha_ = bits(value);
            return;                                      // +0x900
        case 28:
            return;                                                            // +0x904: nothing reads it
        case 29:
            yOffset_ = bits(value);
            return;                                    // +0x908
        default:
            return;
    }
}

void AppInventory::dragCancel() {
    // 0x101F9400
    if (dragged_ == -1) return;
    draggedItem_ = Slot{};
    dragged_ = -1;
    dragEndTime_ = g_AIFunctionTable->TIME_Get();  // +0x9AC
    dropEnded_ = false;                            // +0x838
    dropEndTime_ = g_AIFunctionTable->TIME_Get();  // +0x83C
}

}  // namespace Rabbids
