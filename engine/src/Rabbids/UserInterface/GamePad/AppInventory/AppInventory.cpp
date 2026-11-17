#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"

#include <algorithm>

#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/APPNotebook.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"

// AppInventory (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AppInventory.cpp                  (no class of its own)
//   AppInventory.cpp          (no class of its own)
//   AppInventory.cpp             (no class of its own)
//   AppInventory.cpp            (no class of its own)
//   AppInventory.cpp           (no class of its own)
//   AppInventory.cpp       (no class of its own)

namespace Rabbids {

// rabbids::AppInventory: the reset, and what the inventory reads and counts of the slots
// (docs/gameplay/inventory.md 2.2, 4, 5). The game flags' bit 6 (the versus modes) is taken as 0,
// the campaign's, everywhere (docs/deviations.md T18).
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

// rabbids::AppInventory's script methods (0x101FFF00 registers them after the class): what the
// level scripts ask of the inventory through DRC_AppInventory. docs/gameplay/inventory.md 13.
namespace {

// Each one is `function(instance, params)` (0x101F2B70...: the instance's body whatever the instance;
// [I] none: 0, the DLL's body would read through a null instance). Its parameters are the trigger's
// struct, decoded once (+0x78); the view stands in (Rabbids/Triggers/Trigger.h)

i32 isItemInInventory(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x101F2B70 → 0x101FA800 {ItemToCheck +0, QuantityAbove +4, inverse +8}
    // (rabbids::AppInventory::OneParamItemID, 0xD8912FA8, 0x10200670): the count (0x101F6E30) above
    // 0 when QuantityAbove is −1, else above QuantityAbove; inverse flips it. (The data's 48BDD0FE
    // isn't one of the struct's fields.)
    auto* a = dynamic_cast<AppInventory*>(instance);
    const reflx::View* v = methodParams(p);
    if (!a || !v) return 0;
    const i32 item = v->i32Field("ItemToCheck").value_or(0);
    const i32 above = v->i32Field("QuantityAbove").value_or(0);
    const bool inverse = v->boolField("inverse").value_or(false);
    const i32 n = a->countOf(item);
    bool r = above == -1 ? 0 < n : above < n;

    if (inverse) r = !r;
    return r ? 1 : 0;
}

i32 letterOfDeeJustPicked(ai::Model* instance, const reflx::MethodParams*) {
    // 0x101F2BA0 → 0x101FA910: +0x9FC > 0
    auto* a = dynamic_cast<AppInventory*>(instance);
    return a && 0.0f < a->letterTimer() ? 1 : 0;
}

i32 hasWeaponInHand(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x101F2B40 → 0x101FA7A0 {m_Weapon} (0x647302A8, decoded by 0x101F2A60): the equipped slot's
    // type is m_Weapon. (The DLL reads the slots' array at the equipped index whatever it is; [I] an
    // index past the 30 slots, a holster's, is false here.)
    auto* a = dynamic_cast<AppInventory*>(instance);
    const reflx::View* v = methodParams(p);
    if (!a || !v) return 0;
    const i32 weapon = v->i32Field("m_Weapon").value_or(0);
    const i32 e = a->equipped();

    return e != -1 && e < AppInventory::kSlots && a->slot(e).type == weapon ? 1 : 0;
}

i32 hasObjectInHolsters(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x101F2B10 → 0x101FA730 {m_Object} (0x07B5EABD, decoded by 0x101F29E0): a holster holds
    // m_Object (none without holsters)
    auto* a = dynamic_cast<AppInventory*>(instance);
    const reflx::View* v = methodParams(p);
    if (!a || !v) return 0;
    const i32 object = v->i32Field("m_Object").value_or(0);
    for (i32 i = 0; i < a->holsterCount(); i++)
        if (a->holster(i).type == object) return 1;

    return 0;
}

i32 inventorySetNaked(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x101F2AE0 -> 0x101F6480; NakedParam (0x22239986), or SCR's raw stock.
    auto* app = dynamic_cast<AppInventory*>(instance);
    if (!app) return 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        app->setNaked(stockWord(stock, 0) != 0, stockObject(stock, 0x28));
    } else {
        const reflx::View* view = methodParams(p);
        if (!view) return 0;
        app->setNaked(view->boolField("isNaked").value_or(false), paramObject(*view, "loot"));
    }

    return 1;
}

reflx::Method g_methods[] = {
    {"Exec_InventorySetNaked", 0, 0, &inventorySetNaked},          {"Test_IsItemInInventory", 0, 0, &isItemInInventory},
    {"Test_LetterOfDee_JustPicked", 0, 0, &letterOfDeeJustPicked}, {"Test_HasWeaponInHand", 0, 0, &hasWeaponInHand},
    {"Test_HasObjectInHolsters", 0, 0, &hasObjectInHolsters},
};

}  // namespace

void AppInventory::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

// rabbids::AppInventory's load (0x101F9610): the save's inventory layout into the slots, the
// torch's state from its item, the current item taken out (docs/gameplay/inventory.md 3.2). The game
// flags' bit 6 (the versus modes) is taken as 0, the campaign's (docs/deviations.md T18).
namespace {
bool weapon(i32 t) { return (-1 < t && t < 0x56) || t == 0x12E || t == 0x12F; }

// Behaviour 0x25 (mode 2, `type`) started resumably on the player, unless its puppet's signal list
// 0x177C is live (0x100D8920 or the table's 0x1025D300, 0x10253DA0); false when not started
bool takeOut(PlayableActor* a, i32 type) {
    if (!a || !a->puppet() || a->puppet()->signalNow(0x177C)) return false;
    BehaviourHandle h;
    a->startResumable(h, std::make_unique<BehaviourWeaponSwitch>(2, type));
    return true;
}
}  // namespace

void AppInventory::load(const InventoryLayout& layout) {
    // 0x101F9610. (+0x98, +0xA0, +0x90C: the game player, its pad and the Inventory, set once: the
    // Inventory's here, Inventory::playerSet)
    PlayerManager* manager = PlayerManager::instance();
    PlayableActor* actor = manager ? manager->actor() : nullptr;
    slotsLoad(layout);

    // The current item: currentItem when it's a weapon slot, else the first weapon slot (0x101F6910)
    i32 current = layout.currentItem;
    if (current < 0 || !weapon(slots_[size_t(current)].type)) current = firstWeaponSlot();
    if (u32(current) < u32(kSlots)) {
        takeOut(actor, slots_[size_t(current)].type);
    } else {
        // (none, or a holster's): the first weapon slot's (0..0x56), once
        for (i32 i = 0; i < kSlots; i++) {
            const i32 t = slots_[size_t(i)].type;
            if (-1 < t && t < 0x57) {
                takeOut(actor, t);
                break;
            }
        }
    }

    emptyCount();  // 0x101F91E0
}

void AppInventory::slotsLoad(const InventoryLayout& layout) {
    PlayerManager* manager = PlayerManager::instance();
    PlayableActor* actor = manager ? manager->actor() : nullptr;
    if (layout.items.empty()) {
        // 0x101F7BF0: the Inventory's instances' counts back into the slots. [I] Not mirrored: a
        // level's start has none (the Inventory is new)
    } else {
        m_NbSlot = layout.nbSlot < kSlots ? layout.nbSlot : kSlots;  // MTH_IntMin(nb_slot, 30)
        for (i32 k = 0; k < 4; k++) {
            const i32 h = i32(layout.hotkeys >> (5 * k)) & 0x1F;
            hotkeys_[k] = h == 0x1F ? -1 : h;
        }

        for (size_t i = 0; i < layout.items.size() && i < size_t(kSlots); i++) slotLoad(i32(i), layout.items[i], actor);
    }
}

void AppInventory::slotLoad(i32 i, const InventoryLayout::Item& item, PlayableActor* actor) {
    // 0x101F9610's loop, slot i
    Slot& s = slots_[size_t(i)];
    s.type = item.type;
    if (item.type == 0x1F7 || item.type == 0x1F6) {
        // The torch: countMax 99, the count at most 99; the actor's torch on (503) or off (502,
        // 0x100E2470 without the drain), its battery the count; (the GamePad's battery item,
        // 0x100E2650: the screen's)
        s.countMax = 99;
        s.count = item.count < 99 ? item.count : 99;
        if (actor) actor->flashLightLoad(item.type == 0x1F7, f32(s.count));
    } else {
        // The type's template's PickableObject (0x1024A530, 0x100D9000): without one, the count
        // at most the slot's countMax; with one, a weapon (0..0x55, 0x12E, 0x12F) takes its
        // template's item instance's clip capacity (0x10169600, 0x100D9140, WE+0x4B0) when it
        // has one, anything else the pickup's m_Pickable_CapacityMax
        s.count = item.count;
        const i32 t = s.type;
        i32 max = 0, capacity = -1;
        bool hasWeapon = false;

        if (!inventory_ || !inventory_->templatePickable(t, nullptr, &max, &hasWeapon, &capacity)) {
            s.count = s.count < s.countMax ? s.count : s.countMax;
        } else if (!weapon(t)) {
            if (u32(t - 100) < 0xB || s.countMax < 1 || max < s.countMax) s.countMax = max;
            if (s.count < 0 || s.countMax < s.count) s.count = max;
        } else if (hasWeapon) {
            s.countMax = capacity;
            if (s.count < 0 || capacity < s.count) s.count = capacity;
        }
    }

    if (inventory_) inventory_->itemInstance(s.type, false);  // 0x10249EC0(type, 0)
}

bool AppInventory::slotPut(i32 type, i32 count) {
    // Tools only (docs/deviations.md 7): the first free slot in use loaded with {type, count} as the
    // load loads a slot
    PlayerManager* manager = PlayerManager::instance();
    PlayableActor* actor = manager ? manager->actor() : nullptr;
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type != -1) continue;
        slotLoad(i, {type, count, 0}, actor);
        emptyCount();
        return true;
    }

    return false;
}

void AppInventory::setNaked(bool naked, OBJ* lootObject) {
    // 0x101F6480: a missing loot callback cancels the request without touching the inventory.
    naked_ = naked;
    if (!naked_) return;
    auto* loot = instanceOf<AI_InteractiveObjectCallback>(lootObject);
    if (!loot) {
        naked_ = false;
        return;
    }

    hotkeysReset();  // 0x101F3E20
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    for (i32 index = 0; index < m_NbSlot + m_NbHolster; ++index) {
        Slot& slot = entry(index);
        const i32 type = slot.type;
        if (type == -1) continue;
        const i32 count = std::max(slot.count, 1);
        if ((type >= 0 && type < 0x56) || type == 0x12E || type == 0x12F) {
            if (actor) actor->weaponRemove(index);
        }

        const bool basic = type == 6 || type == 1 || type == 0x1F6 || type == 0x1F7;
        if (basic || loot->add(type, count)) slot = Slot{};  // 0x101F6450
    }

    // 0x101BFBD0 -> 0x10178310: save the recipient's contents even when m_Save is false.
    if (Universe* universe = Universe::instance()) {
        std::vector<SaveManager::LootItem> saved;
        for (i32 i = 0; i < loot->entryCount(); ++i) {
            const auto& item = loot->item(i);
            saved.push_back({item.type, item.count});
        }

        universe->saves().lootWrite(lootObject->saveKeyGet(), saved);
    }

    equipped_ = -1;
    if (actor) {
        BehaviourHandle handle;
        actor->startResumable(handle, std::make_unique<BehaviourWeaponClear>());
    }
}

// rabbids::AppInventory's removal of an item used up (0x101F94C0): a key card's use; and the take
// of n of a type (0x101F4450): a plank nailed on a barricade (docs/gpe/doors.md 11.1).
void AppInventory::itemRemove(i32 type) {
    // 0x101F94C0: a quest item off the quest items' application's list (0x102AAF70 -> 0x10210F00)
    if (questItem(type)) {
        const DRCManager* drc = DRCManager::instance();
        if (APPQuestItems* q = drc ? drc->questItems() : nullptr) q->remove(type);
        return;
    }

    // Else its slot from the equipped one forward (0x101F6B20(type, 1)) emptied: the count 0 and,
    // with it, the slot {−1, 0, 0} (the slots and the holsters after them, 0x1C each from +0x144)
    const i32 i = findSlot(type, true);
    if (i == -1) return;
    Slot& s = i < kSlots ? slots_[size_t(i)] : holsters_[size_t(i - kSlots)];
    s.count = 0;
    s.type = -1;
    s.countMax = 0;
}

bool AppInventory::take(i32 type, i32 n) {
    // 0x101F4450
    if (questItem(type)) {
        const DRCManager* drc = DRCManager::instance();
        if (APPQuestItems* q = drc ? drc->questItems() : nullptr) {
            if (type == 0x1FB)
                q->countTake(0x1FB, n);  // 0x102AAF70 -> 0x10210A60
            else
                q->remove(type);                       // 0x10210F00
        }

        return true;
    }

    if (type == -1) return false;
    bool done = false;
    auto from = [&](Slot& s) {
        if (done || s.type != type) return;
        if (s.count < n) {
            n -= s.count;
            s = Slot{};
        } else {
            s.count -= n;
            if (s.count <= 0) s = Slot{};
            n = 0;
            done = true;
        }
    };

    for (i32 i = 0; i < m_NbSlot && !done; i++) from(slots_[size_t(i)]);
    for (i32 i = 0; i < m_NbHolster && !done; i++) from(holsters_[size_t(i)]);
    return done;
}

bool AppInventory::replaceSpentThrowable(i32 type, bool forced) {
    // 0x100E5060 first calls 0x101F9350(1): clear the spent equipped stack.
    if (equipped_ >= 0 && equipped_ < kSlots) {
        Slot& s = slots_[size_t(equipped_)];
        if (s.type == 0x51 || s.type == 0x52 || s.type == 0x55 || s.type == 0x12F) {
            s.type = -1;
            s.count = s.countMax = 0;
        }
    }

    // 0x101FA6B0: same type among the bag slots, use(...,0) even when forced.
    for (i32 i = 0; i < m_NbSlot; i++) {
        const Slot& s = slots_[size_t(i)];
        if (s.type == type && (s.count > 0 || ammunition(Inventory::ammunitionTypeOf(type)) > 0)) {
            use(i, false);
            return true;
        }
    }

    selectFallbackWeapon(forced);
    return false;
}

void AppInventory::selectFallbackWeapon(bool forced) {
    // 0x101FA530 / 0x101FA4A0 first search the holsters. m_NbHolster stays 0 in
    // campaign (inventory.md 2.2), so both return false; the versus paths remain
    // outside the campaign implementation (deviations.md T18).
    // 0x101FA630, then 0x101FA670: bat, then Browning, whether loaded or empty.
    for (i32 fallback : {6, 1})
        for (i32 i = 0; i < m_NbSlot; i++)
            if (slots_[size_t(i)].type == fallback) {
                use(i, forced);
                return;
            }
}

}  // namespace Rabbids
