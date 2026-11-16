// rabbids::AppInventory: the reset, and what the inventory reads and counts of the slots
// (docs/gameplay/inventory.md 2.2, 4, 5). The game flags' bit 6 (the versus modes) is taken as 0,
// the campaign's, everywhere (docs/deviations.md T18).
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"

#include <algorithm>

#include "Rabbids/Behaviours/Player/behaviour_weapon_switch.h"
#include "Rabbids/UserInterface/GamePad/app_quest_items.h"
#include "Rabbids/UserInterface/GamePad/Notebook/app_notebook.h"
#include "Rabbids/Gameplay/Loot/loot_trace.h"
#include "Rabbids/UserInterface/Hud/hud_bag_item.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
bool melee(i32 t) { return t == 6 || t == 0x16 || t == 0x15; }

// 0x100E0630's range: 0..0x55, 0x12E, 0x12F; the searches' own tests use 0..0x56
bool weaponSlot(i32 t) { return (-1 < t && t < 0x57) || t == 0x12E || t == 0x12F; }
}  // namespace

AppInventory::AppInventory(const reflx::View& values) : DRCApplication(values) {
    // The registration's backpack sizes (m_NbSlotLittleBackpack +0xE0 14, Medium +0xE4 16, Big +0xE8
    // 20: 0x101F9E80 reads them). (m_NbSlot and m_NbHolster are reflected too, 0 in the data, and the
    // reset overwrites them; the touch fields are the GamePad's)
    m_NbSlotLittleBackpack[0] = values.i32Field("m_NbSlotLittleBackpack").value_or(0);
    m_NbSlotLittleBackpack[1] = values.i32Field("m_NbSlotMediumBackpack").value_or(0);
    m_NbSlotLittleBackpack[2] = values.i32Field("m_NbSlotBigBackpack").value_or(0);
    m_OasisEmptySlot = values.i32Field("m_OasisEmptySlot").value_or(0);  // (+0x128)

    // m_OasisItemInfos (+0x11C): the items' texts for the screen's information (84 in the data)
    for (size_t i = 0, n = values.arraySize("m_OasisItemInfos"); i < n; i++) {
        const reflx::View e = values.element("m_OasisItemInfos", i);
        oasis_.push_back({e.i32Field("m_Item").value_or(-1), e.i32Field("m_Title").value_or(-1),
                          e.i32Field("m_Description").value_or(-1)});
    }
}

void AppInventory::init() {
    // 0x101FF8C0 (the screen's fields aside): +0x90C 0, +0x8EC −1, nbSlot 30, nbHolster 0, the 30
    // slots and 32 holsters emptied, the hotkeys −1, +0x8F0 / +0x8F4 −1, +0x8F8 1, +0x138 −1, not
    // naked; the touch's: the zones none without being freed (+0x82C, +0x924, +0x9D4, +0x9D8, and
    // the slots' and loot entries' bag items' through 0x101262A0), not made (+0x96C, +0x96D), the
    // scroll bar not grabbed (+0x9A0), the drag's source none (+0x840)
    inventory_ = nullptr;
    equipped_ = -1;
    m_NbSlot = kSlots;
    m_NbHolster = 0;
    for (Slot& s : slots_) s = Slot{};
    for (Slot& s : holsters_) s = Slot{};
    for (Slot& s : loot_) s = Slot{};  // (+0x490: the holsters' place)
    for (SlotScreen& ss : slotScreen_) {
        ss.sounded = false;
        if (ss.element) ss.element->reset();  // 0x101262A0
    }

    for (SlotScreen& ss : lootScreen_) {
        ss.sounded = false;
        if (ss.element) ss.element->reset();
    }

    draggedItem_ = Slot{};  // (+0x810)
    if (drag_) drag_->reset();  // (+0x824)
    stack_ = -1;  // (+0x8E8: the constructor's 0x101F2C60, param_1[0x23A])
    currentType_ = -1;
    currentSlot_ = -1;
    forward_ = true;
    naked_ = false;
    on_ = false;     // (+0xA4)
    ready_ = false;  // (+0x910)
    emptySlots_ = -1;  // (+0x138)
    for (i32 i = 0; i < 4; i++) {
        hotkeys_[i] = hotkeyTypes_[i] = -1;
        hotkeyCounts_[i] = 0;
    }

    quickBlink_ = -1;                       // (+0x8C4)
    screenZoneMade_ = slotZonesMade_ = false;  // (+0x96C, +0x96D)
    trashZone_ = screenZone_ = bagZoneTop_ = bagZoneBottom_ = 0x80;

    // The drop targets' pulses (+0x95C 1, +0x960 1.2, +0x964 1, +0x968 1.2)
    bagPulse_ = chestPulse_ = 1.0f;
    bagPulseTarget_ = chestPulseTarget_ = 1.2f;
    scrollGrab_[0] = scrollGrab_[1] = false;   // (+0x9A0)
    dragSource_.type = -1;                     // (+0x840)
    scrollRatio_ = lootScrollRatio_ = 0;    // (+0x978, +0x97C)
}

void AppInventory::update(f32 dt) {
    // 0x101FFB30
    if (!ready_) {
        ready_ = ready();
        if (!ready_) return;
    }

    iconsUpdate();  // vt+0x64 (0x101FD160)
    if (!inventory_ && player_ && player_->actor) inventory_ = player_->actor->inventory();
    tutorialStates();
    screenLayout(dt);  // 0x101FCC40
    if (controller_) {
        drag();        // 0x101FD700
        screenKeys();  // 0x101FA990
        if (scrollbar_) scrollbar_->update(g_AIFunctionTable->TIME_GetDT());
    }

    lootList();    // 0x101FD4B0
    touchZones();  // 0x101F39A0
    screenUpdate(dt);  // 0x101F4790
    letterTimer_ = std::max(letterTimer_ - dt, 0.0f);

    // 0x101FF6A0: without a backpack, medicines in the first twelve slots are used automatically.
    if (naked_) {
        for (i32 i = 0; i < 12; ++i) {
            const i32 type = slots_[size_t(i)].type;
            if ((0xC9 <= type && type <= 0xD0) || (0xD3 <= type && type <= 0xD5)) use(i, false);
        }
    }
}

void AppInventory::tutorialStates() {
    // 0x101FFB30's tutorial part (before the layout): the DRC manager's GamePad tutorials of the
    // inventory (slot 1, TV tutorial 11) and of the badge (slot 4, TV tutorial 14, +0x6D4)
    if (!manager_) return;
    DRCManager& m = *manager_;
    const bool touching = controller_ && (controller_->touchFlags() & 0x10) != 0;  // +0xA0's +0x33A8
    bool skip = false;

    if (on_) {
        if (!m.requestPending()) {  // 0x102ABF40
            if (!looting_) {
                // Open and not looting: the inventory's own tutorial active (2) unless shown or active
                if (!m.tutorialShown(1) && !m.tutorialActive(1)) m.tutorialStateSet(1, 2);
            } else if (!m.tutorialShown(4) && !m.tutorialActive(4) && loot_[0].type == 0x20B && !touching &&
                       lootRight_) {
                // Looting a container whose first entry is the badge (523), on the loot's side
                m.tutorialStateSet(4, 2);
            }
        }

        skip = !m.requestPending();
    }

    if (!skip) {
        // Closed or a request pending: an active tutorial goes on to 4
        if (m.tutorialActive(1)) m.tutorialStateSet(1, 4);
        if (m.tutorialActive(4)) m.tutorialStateSet(4, 4);
    }

    // (LAB_101ffc97) Not on the loot's side, or the touch held: the badge's goes on to 4
    if (!lootRight_ || touching) {
        if (m.tutorialActive(4)) m.tutorialStateSet(4, 4);
    }
}

bool AppInventory::ready() {
    // 0x101F7F80
    if (!DRCApplication::ready()) return false;
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor || !actor->puppet() || !actor->inventory()) return false;  // (+0xBC's vt+0x94(0))
    Hud* hud = gameHud();
    if (!hud) return false;

    // (0x102DB5C0: the first game player of state 1 with an actor, unused)
    hudDrc_ = hud->drcPart();
    if (!hudDrc_) return false;
    inventory_ = actor->inventory();

    return screenElementsMake();
}

void AppInventory::activeSet(bool on) {
    // 0x101F9ED0
    DRCApplication::activeSet(on);  // 0x101CF350
    if (!player_) {
        PlayerManager* pm = PlayerManager::instance();
        player_ = pm ? pm->slot(0) : nullptr;
        controller_ = player_ ? player_->controller : nullptr;
    }

    const bool changed = on_ != on;  // +0x974
    if (manager_) manager_->eventSet(on ? DRCManager::kInventoryEntering : DRCManager::kInventoryExiting);
    if (on && manager_) manager_->elementsShow(this);  // 0x102AF880
    on_ = on;
    if (!changed || !player_ || !player_->actor) return;
    PlayableActor* actor = player_->actor;
    if (!on) {
        if (equipped_ == -1 || slots_[size_t(equipped_)].type == -1) {
            if (actor->puppet() && !actor->puppet()->signalNow(0x177C)) {
                BehaviourHandle h;
                actor->startResumable(h, std::make_unique<BehaviourWeaponSwitch>());  // 0x100D8920, 0x10253DA0
            }
        }

        // 0x101F9ED0 clears the looting here and nothing else: a screen that goes off while it is looting (a
        // zombie's attack slot, 0x101FD4B0 -> 0x102ACC70(0, 0)) never closes its container, so the exit callback
        // never starts and the player's use (behaviour 0x34) waits for it. ZD_LOOT_STALL_GUARD closes it now, as
        // 0x101FA320(0) does with the application on (docs/gameplay/loot.md 10)
        if (looting_ && lootRef_) {
            loot_trace::line("inventory goes off while looting: %s",
                             lootStallGuard()
                                 ? "ZD_LOOT_STALL_GUARD closes the container"
                                 : "the container stays "
                                   "open, the player's use waits for a close nobody makes (known bug 257)");
            if (lootStallGuard()) lootEndAs(true);
        }

        looting_ = false;
        actor->weaponFlagsClear(2);
    } else {
        actor->weaponFlagsSet(2);
    }
}

void AppInventory::slotsInUseSet(i32 type) {
    // 0x101F9E80
    if (type == 0x214)
        m_NbSlot = m_NbSlotLittleBackpack[0];
    else if (type == 0x215)
        m_NbSlot = m_NbSlotLittleBackpack[1];
    else if (type == 0x216)
        m_NbSlot = m_NbSlotLittleBackpack[2];
}

bool AppInventory::backpack() {
    // 0x102AC010: the game flags' bit 6 ([I] 0), or the DRC manager's +0x6D9
    const DRCManager* d = DRCManager::instance();
    return d && d->hasBackpack();
}

i32 AppInventory::ammunition(i32 type) const {
    // 0x101F6CD0
    if (u32(type - 0x65) >= 10) return -1;
    i32 n = 0;
    if (!naked_ && backpack()) {
        for (i32 i = 0; i < m_NbSlot; i++)
            if (slots_[size_t(i)].type == type) n += slots_[size_t(i)].count;
        for (i32 i = 0; i < m_NbHolster; i++)
            if (holsters_[size_t(i)].type == type) n += holsters_[size_t(i)].count;

        return n;
    }

    if (m_NbHolster < 1) {
        for (i32 i = 0; i < 12; i++)
            if (slots_[size_t(i)].type == type) n += slots_[size_t(i)].count;
        return n;
    }

    for (i32 i = 0; i < m_NbHolster; i++)
        if (holsters_[size_t(i)].type == type) n += holsters_[size_t(i)].count;
    return n;
}

i32 AppInventory::ammunitionTotal(i32 type) const {
    // 0x101F68B0
    if (u32(type - 100) >= 0xC) return 0;
    i32 n = 0;
    for (i32 i = 0; i < m_NbSlot; i++)
        if (slots_[size_t(i)].type == type) n += slots_[size_t(i)].count;
    for (i32 i = 0; i < m_NbHolster; i++)
        if (holsters_[size_t(i)].type == type) n += holsters_[size_t(i)].count;

    return n;
}

i32 AppInventory::weaponRounds(i32 type) const {
    // 0x101F6DD0
    if (u32(type - 1) >= 0x55) return -1;
    i32 n = 0;
    for (i32 i = 0; i < m_NbSlot; i++)
        if (slots_[size_t(i)].type == type) n += slots_[size_t(i)].count;
    for (i32 i = 0; i < m_NbHolster; i++)
        if (holsters_[size_t(i)].type == type) n += holsters_[size_t(i)].count;

    return n;
}

bool AppInventory::holds(i32 type) const {
    // 0x101F7B80
    if (type == -1) return false;
    for (i32 i = 0; i < m_NbSlot; i++)
        if (slots_[size_t(i)].type == type) return true;
    for (i32 i = 0; i < m_NbHolster; i++)
        if (holsters_[size_t(i)].type == type) return true;

    return false;
}

void AppInventory::capacityRefresh(i32 type) {
    // 0x101FF700: the template's pickup's weapon's capacity ([I] its instance isn't made: read off
    // the model with the game player's perks, Inventory::templatePickable, T71 (3))
    i32 capacity = -1;
    bool weapon = false;
    if (!inventory_ || !inventory_->templatePickable(type, nullptr, nullptr, &weapon, &capacity) || !weapon) return;
    if (capacity < 0) return;
    for (i32 i = 0; i < m_NbSlot; i++)
        if (slots_[size_t(i)].type == type) slots_[size_t(i)].countMax = capacity;
    for (i32 i = 0; i < m_NbHolster; i++)
        if (holsters_[size_t(i)].type == type) holsters_[size_t(i)].countMax = capacity;
}

i32 AppInventory::countOf(i32 type) const {
    // 0x101F6E30: Dee letters (0x260..0x266) use the notebook's acquired page, even while naked.
    // Other quest items use APPQuestItems while dressed (0x102AAF70 -> 0x10210B30), else 0.
    if (u32(type - 0x260) < 7) {
        const DRCManager* drc = DRCManager::instance();
        const auto* notebook = drc ? dynamic_cast<APPNotebook*>(drc->applicationAt(25)) : nullptr;
        return notebook && notebook->letterAcquired(type) ? 1 : 0;
    }

    switch (type) {
        case 0x1C3:
        case 0x1C4:
        case 0x1C5:
        case 0x1C6:
        case 0x1C7:
        case 0x1C8:
        case 0x1F8:
        case 0x1F9:
        case 0x1FA:
        case 0x1FB:
        case 0x1FD:
        case 0x1FF:
        case 0x200:
        case 0x203:
        case 0x204:
        case 0x205:
        case 0x206:
        case 0x208:
        case 0x209:
        case 0x20A:
        case 0x20B:
        case 0x20C:
        case 0x20D:
        case 0x20E:
        case 0x20F:
        case 0x210:
        case 0x211:
        case 0x212:
        case 0x213:
        case 0x214:
        case 0x215:
        case 0x216:
        case 0x217:
        case 0x218: {
            if (naked_) return 0;
            const DRCManager* drc = DRCManager::instance();
            const APPQuestItems* q = drc ? drc->questItems() : nullptr;
            return q ? q->count(type) : 0;
        }
        default:
            break;
    }

    if (type == -1) return 0;
    i32 n = 0;
    for (i32 i = 0; i < m_NbSlot; i++)
        if (slots_[size_t(i)].type == type) n += slots_[size_t(i)].count;
    for (i32 i = 0; i < m_NbHolster; i++)
        if (holsters_[size_t(i)].type == type) n += holsters_[size_t(i)].count;

    return n;
}

i32 AppInventory::currentCount() {
    // 0x101F7030
    if (currentSlot_ != -1 && slots_[size_t(currentSlot_)].type == currentType_)
        return slots_[size_t(currentSlot_)].count;
    if (currentType_ != -1) {
        const i32 s = findSlot(currentType_, forward_);
        if (s != -1) {
            currentSlot_ = s;
            return slots_[size_t(s)].count;
        }
    }

    return -1;
}

void AppInventory::currentSet(i32 type, bool forward) {
    // 0x101FA470
    currentType_ = type;
    currentSlot_ = -1;
    forward_ = forward;
}

void AppInventory::equip(i32 type) {
    // 0x101FA450
    if (currentType_ == type) equipped_ = currentSlot_;
}

bool AppInventory::shotTaken() {
    // 0x1024A2E0's application part
    if (equipped_ == -1) return false;
    Slot& s = slots_[size_t(equipped_)];
    if (s.count == 0) return false;
    s.count--;
    const i32 t = s.type;
    if ((0x4F < t && t < 0x56) || t == 0x12E || t == 0x12F) hotkeyClear(equipped_);  // 0x101F9470

    return true;
}

void AppInventory::hotkeyClear(i32 slot) {
    // 0x101F9470
    for (i32 i = 0; i < 4; i++) {
        if (hotkeys_[i] != slot) continue;
        hotkeys_[i] = -1;
        hotkeyTypes_[i] = -1;
        hotkeyCounts_[i] = 0;

        return;
    }
}

void AppInventory::firstStack(i32 type) {
    // 0x101F6710: the first matching entry (its count under 9999, true for the first) into +0x8E8;
    // with a backpack and not naked over the slots in use then the holsters (an index past the slots
    // a holster's, + 30 − nbSlot), else over the first 12 slots (or the holsters, + 30)
    if (stack_ != -1) return;
    if (!naked_ && backpack()) {
        for (i32 i = 0; i < m_NbSlot + m_NbHolster && stack_ == -1; i++)
            if (entry(i).type == type && entry(i).count < 9999) stack_ = i < m_NbSlot ? i : kSlots - m_NbSlot + i;
        return;
    }

    if (m_NbHolster < 1) {
        for (i32 i = 0; i < 12 && stack_ == -1; i++)
            if (slots_[size_t(i)].type == type && slots_[size_t(i)].count < 9999) stack_ = i;
        return;
    }

    for (i32 i = 0; i < m_NbHolster && stack_ == -1; i++)
        if (holsters_[size_t(i)].type == type && holsters_[size_t(i)].count < 9999) stack_ = i + kSlots;
}

void AppInventory::transfer(i32 ammo, i32 n) {
    // 0x101F9240. [I] A holster's stack (an index of 30 or more) would be read past the slots, as the
    // DLL indexes the slots' array with it: none, nbHolster is 0 (inventory.md 2.2)
    while (0 < n) {
        if (-1 < stack_ && slots_[size_t(stack_)].type != ammo) stack_ = -1;
        firstStack(ammo);  // 0x101F6710
        const i32 s = stack_;
        if (s < 0 || s >= kSlots || slots_[size_t(s)].type != ammo) return;
        const i32 c = slots_[size_t(s)].count;
        if (n < c) {
            slots_[size_t(s)].count -= n;
            slots_[size_t(equipped_)].count += n;
            return;
        }

        n -= c;
        slots_[size_t(equipped_)].count += c;
        slots_[size_t(s)] = Slot{};
        stack_ = -1;
    }
}

std::vector<i32> AppInventory::skipped() const {
    // 0x101F69E0: over nbSlot + nbHolster entries of the slots' array, each throwable stack's slot
    // after the first of its type (0x12F, 0x51, 0x52, 0x55)
    std::vector<i32> out;
    bool seen12F = false, seen51 = false, seen52 = false, seen55 = false;
    for (i32 i = 0; i < m_NbSlot + m_NbHolster; i++) {
        bool* seen = nullptr;
        switch (slots_[size_t(i)].type) {
            case 0x12F:
                seen = &seen12F;
                break;
            case 0x51:
                seen = &seen51;
                break;
            case 0x52:
                seen = &seen52;
                break;
            case 0x55:
                seen = &seen55;
                break;
            default:
                break;
        }

        if (!seen) continue;
        if (*seen)
            out.push_back(i);
        else
            *seen = true;
    }

    return out;
}

i32 AppInventory::mountedWeaponReload(i32 current, i32 capacity) {
    // 0x101F4350: stop on an empty matching stack; fully consumed stacks lose their type.
    for (;;) {
        const i32 index = findSlot(110, true);
        if (index == -1) return current;
        Slot& slot = slots_[size_t(index)];
        if (slot.count < 1) return current;

        const i32 needed = capacity - current;
        if (needed < slot.count) {
            slot.count -= needed;
            return current + needed;
        }

        current += slot.count;
        slot = Slot{};
    }
}

i32 AppInventory::findSlot(i32 type, bool forward) const {
    // 0x101F6B20
    const std::vector<i32> skip = skipped();
    auto skippedSlot = [&](i32 s) { return std::find(skip.begin(), skip.end(), s) != skip.end(); };
    if (equipped_ == -1) {
        for (i32 i = 0; i < m_NbHolster; i++)
            if (holsters_[size_t(i)].type == type) return i + kSlots;
        for (i32 i = 0; i < m_NbSlot; i++)
            if (slots_[size_t(i)].type == type) return i;

        return -1;
    }

    const i32 n = m_NbHolster + m_NbSlot;
    if (!forward) {
        // From the equipped slot backward, one turn (a negative index wraps to n + it)
        for (i32 i = equipped_ - 1; equipped_ - n < i; i--) {
            const i32 s = i < 0 ? n + i : i;
            if (skippedSlot(s)) continue;
            if (slots_[size_t(s)].type == type) return s;
        }

        return -1;
    }

    for (i32 i = equipped_ + 1; i < equipped_ + n; i++) {
        const i32 s = i % n;
        if (skippedSlot(s)) continue;
        if (slots_[size_t(s)].type == type) return s;
    }

    return -1;
}

i32 AppInventory::nextMelee() const {
    // 0x101F70A0
    const i32 n = m_NbHolster + m_NbSlot;
    if (equipped_ == -1) {
        for (i32 i = 0; i < n; i++)
            if (melee(slots_[size_t(i)].type)) return slots_[size_t(i)].type;
        return -1;
    }

    const std::vector<i32> skip = skipped();
    for (i32 i = equipped_ + 1; i < equipped_ + n; i++) {
        const i32 s = i % n;
        if (std::find(skip.begin(), skip.end(), s) != skip.end()) continue;
        if (melee(slots_[size_t(s)].type)) return slots_[size_t(s)].type;
    }

    return -1;
}

i32 AppInventory::previousGun() const {
    // 0x101F74B0
    const i32 n = m_NbHolster + m_NbSlot;
    auto gun = [](i32 t) { return !melee(t) && weaponSlot(t); };
    if (equipped_ == -1) {
        for (i32 i = 0; i < n; i++)
            if (gun(slots_[size_t(i)].type)) return slots_[size_t(i)].type;
        return -1;
    }

    const std::vector<i32> skip = skipped();
    for (i32 i = equipped_ - 1; equipped_ - n < i; i--) {
        const i32 s = i < 0 ? n + i : i;
        if (std::find(skip.begin(), skip.end(), s) != skip.end()) continue;
        if (gun(slots_[size_t(s)].type)) return slots_[size_t(s)].type;
    }

    return -1;
}

i32 AppInventory::firstWeaponSlot() const {
    // 0x101F6910: the holsters' first weapon (+ 30), else the slots' (0..0x55, 0x12E, 0x12F)
    auto weapon = [](i32 t) { return (-1 < t && t < 0x56) || t == 0x12E || t == 0x12F; };
    for (i32 i = 0; i < m_NbHolster; i++)
        if (weapon(holsters_[size_t(i)].type)) return i + kSlots;
    for (i32 i = 0; i < m_NbSlot; i++)
        if (weapon(slots_[size_t(i)].type)) return i;

    return -1;
}

bool AppInventory::questItem(i32 t) {
    // 0x101F8530
    switch (t) {
        case 0x1C3:
        case 0x1C4:
        case 0x1C5:
        case 0x1C6:
        case 0x1C7:
        case 0x1C8:
        case 0x1F8:
        case 0x1F9:
        case 0x1FA:
        case 0x1FB:
        case 0x1FD:
        case 0x1FF:
        case 0x200:
        case 0x203:
        case 0x204:
        case 0x205:
        case 0x206:
        case 0x208:
        case 0x209:
        case 0x20A:
        case 0x20B:
        case 0x20C:
        case 0x20D:
        case 0x20E:
        case 0x20F:
        case 0x210:
        case 0x211:
        case 0x212:
        case 0x213:
        case 0x214:
        case 0x215:
        case 0x216:
        case 0x217:
        case 0x218:
            return true;
        default:
            return false;
    }
}

bool AppInventory::letterOrMap(i32 t) {
    // 0x101F84F0
    return t == 0x218 || (600 < t && t < 0x267);
}

void AppInventory::emptyCount() {
    // 0x101F91E0: the empty slots in use (+0x138)
    emptySlots_ = 0;
    for (i32 i = 0; i < m_NbSlot; i++)
        if (slots_[size_t(i)].type == -1) emptySlots_++;
}

}  // namespace rabbids
