// rabbids::AppInventory's add: an item come in (0x101F31E0), the slots it fills (0x101F77A0 and its
// stacks and new slots) and the fit (0x101F8620). docs/gameplay/inventory.md 6.2, 6.3. The game
// flags' bit 6 (the versus modes) is taken as 0, the campaign's (docs/deviations.md T18).
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"

#include <cmath>

#include "Rabbids/Behaviours/Player/behaviour_weapon_switch.h"
#include "Rabbids/UserInterface/GamePad/app_quest_items.h"
#include "Rabbids/UserInterface/GamePad/Notebook/app_notebook.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Managers/score_manager.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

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

i32 AppInventory::add(i32 type, const core::Mat4& matrix, i32 count, i32 countMax) {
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
        const core::Mat4 identity = core::Mat4::identity();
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

i32 AppInventory::place(i32 type, i32 count, i32 countMax, bool holsterFirst, bool flag, const core::Mat4& matrix) {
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
        core::Mat4 m = matrix;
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

}  // namespace rabbids
