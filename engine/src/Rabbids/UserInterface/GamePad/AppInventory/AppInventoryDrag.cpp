#include <algorithm>
#include <cmath>

#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/UserInterface/DialogManager.h"

// AppInventoryDrag (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AppInventoryDrag.cpp             (no class of its own)
//   AppInventoryDrag.cpp            (no class of its own)

namespace Rabbids {

// rabbids::AppInventory's drag and drop (0x101FD700) and its touch zones (0x101F39A0): the GamePad's
// touch, on PC the mouse's left button (the controller's touch, PlayerManagerInput.cpp). An item
// pressed and held is dragged; dropped on a slot it moves there, swaps or stacks (ammunition onto
// its weapon); on the trash it's dropped at the feet; elsewhere its quick slot is cleared; a press
// and a release on the same slot within 0.2 s select it; the scroll bar drags the slots.
// docs/gameplay/inventory.md 9.4. The game flags' bit 6 (the versus modes) is taken as 0 (T18);
// the holsters (m_NbHolster 0 in the campaign) are never pressed nor dropped on.
namespace {

f32 now() { return g_AIFunctionTable->TIME_Get(); }

// MTH_VecDistance's
f32 distance(const Gear::Vec3& a, const Gear::Vec3& b) {
    const f32 dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

bool isWeapon(i32 type) { return (0 <= type && type < 0x56) || type == 0x12E || type == 0x12F; }  // 0x100E0630

constexpr f32 kScrollSpan = 384.51996f;  // DAT_1035A040
constexpr f32 kScrollEnd = 479.51996f;   // DAT_1035A044

}  // namespace

bool AppInventory::trashRefused(i32 t) {
    // 0x101F8A80 (the versus modes' bit 6 taken as 0)
    if (questItem(t)) return true;
    if (t < 7 ? (t == 6 || t == 1) : u32(t - 0x1F6) < 2) return true;
    return t == 0x218 || (0x259 <= t && t <= 0x266);
}

bool AppInventory::goesOnto(i32 item, i32 onto) {
    // 0x101F3870: an ammunition onto a weapon it loads, or the same type (a weapon's only for 0)
    if (ammoOnto(item, onto)) return true;
    if (item != onto) return false;
    if (item == 0) return true;

    return !isWeapon(item);
}

bool AppInventory::ammoOnto(i32 ammo, i32 weapon) {
    // 0x101F3870's and 0x101F3EA0's pairs: 101 the pistols (1, 0xE), 102 the shotguns (2, 0x10,
    // 0xF), 103 the rifles (3, 0x54), 104 4, 106 0xB / 0xC, 107 0x13 / 0x14, 108 0xD, 109 0x11 /
    // 0x12, 110 10
    switch (ammo) {
        case 0x65:
            return weapon == 1 || weapon == 0xE;
        case 0x66:
            return weapon == 2 || weapon == 0x10 || weapon == 0xF;
        case 0x67:
            return weapon == 3 || weapon == 0x54;
        case 0x68:
            return weapon == 4;
        case 0x6A:
            return weapon == 0xB || weapon == 0xC;
        case 0x6B:
            return weapon == 0x13 || weapon == 0x14;
        case 0x6C:
            return weapon == 0xD;
        case 0x6D:
            return weapon == 0x11 || weapon == 0x12;
        case 0x6E:
            return weapon == 10;
        default:
            return false;
    }
}

void AppInventory::dragEnd() {
    // 0x101FA930
    draggedItem_ = Slot{};
    dragged_ = -1;
    dragEndTime_ = now();
    dropEnded_ = true;
    dropEndTime_ = now();
}

void AppInventory::touchZones() {
    // 0x101F39A0, each update, with a controller and ready
    PlayerManager* in = controller_;
    if (!in || !ready_) return;
    const bool slotsNew = on_ && !slotZonesMade_;
    const bool screenMade = screenZoneMade_;
    const bool lootNew = looting_ && on_ && !lootZonesMade_;

    // The scroll moved (+0x880) while on: the made zones made again at the elements' places
    if (scrolling_ && on_) {
        if (slotZonesMade_) {
            for (i32 i = 0; i < m_NbSlot; i++) slotScreen_[size_t(i)].element->zoneRemove();  // 0x10125D20
            for (i32 i = 0; i < m_NbSlot; i++) slotScreen_[size_t(i)].element->zoneAdd(in);   // 0x10125C30
        }

        if (lootZonesMade_) {
            for (i32 i = 0; i < lootCount_; i++) lootScreen_[size_t(i)].element->zoneRemove();
            for (i32 i = 0; i < lootCount_; i++) lootScreen_[size_t(i)].element->zoneAdd(in);
        }
    }

    auto remade = [&](u32& zone, f32 x0, f32 y0, f32 x1, f32 y1) {
        if (zone != 0x80) in->zoneRemove(zone);  // 0x10196BE0
        zone = in->zoneAdd(x0, y0, x1, y1);      // 0x10196AF0
    };

    if (slotsNew) {
        // On: the slots' zones, the backpack's two (+0x9D4, +0x9D8) and the trash's (+0x924: its place
        // less half its size to its place plus its size, over the 684 x 384 stage)
        for (i32 i = 0; i < m_NbSlot; i++) slotScreen_[size_t(i)].element->zoneAdd(in);
        remade(bagZoneTop_, 0.228f, 0.41944444f, 0.3664f, 0.55277777f);
        remade(bagZoneBottom_, 0.228f, 0.56111109f, 0.3664f, 0.69444442f);
        remade(trashZone_, (trashX_ - trashW_ * 0.5f) * 0.0014619883f, (trashY_ - trashH_ * 0.5f) * 0.0026041667f,
               (trashX_ + trashW_) * 0.0014619883f, (trashY_ + trashH_) * 0.0026041667f);
        slotZonesMade_ = true;
    }

    if (!on_ && slotZonesMade_) {
        // Off: the slots' and the trash's freed (the backpack's two kept)
        for (i32 i = 0; i < m_NbSlot; i++) slotScreen_[size_t(i)].element->zoneRemove();
        if (trashZone_ != 0x80) {
            in->zoneRemove(trashZone_);
            trashZone_ = 0x80;
        }

        slotZonesMade_ = false;
    }

    if (lootNew) {
        for (i32 i = 0; i < lootCount_; i++) lootScreen_[size_t(i)].element->zoneAdd(in);
        lootZonesMade_ = true;
    }

    if (!on_ && lootZonesMade_) {
        for (i32 i = 0; i < lootCount_; i++) lootScreen_[size_t(i)].element->zoneRemove();
        lootZonesMade_ = false;
    }

    // The whole window's zone (+0x82C), once: what the drag reads the press and the release from
    if (!screenMade) {
        remade(screenZone_, 0.0f, 0.0f, 1.0f, 1.0f);
        screenZoneMade_ = true;
    }
}

void AppInventory::drag() {
    // 0x101FD700, each update with a controller
    PlayerManager* in = controller_;
    if (!in || screenZone_ == 0x80) return;
    bool ended = false;  // (local_5: a drop ended this update)
    tapped_ = false;     // +0xA08

    // (+0x12C's +0xC set: nothing. [I] What sets it isn't traced; taken as 0)
    const bool asked = manager_ && manager_->askedIs(type_);  // 0x102ABF60(+0xC8)
    if (asked && dragged_ != -1) {
        dragEnd();
        return;
    }

    if (!in->zonePressed(screenZone_)) {
        // The release (or the touch let go while dragging, +0x33A8 without 0x10): where it went
        if (in->zoneReleased(screenZone_) || (dragged_ != -1 && !(in->touchFlags() & 0x10))) {
            dropTime_ = now();  // +0x830
            intoContainer_ = false;
            intoBag_ = intoHolster_ = false;
            dropAt_ = in->touchScreen();  // +0x100 (0x10196D20)
            target_ = -1;

            // (The holsters' zones released first, 30 + i: m_NbHolster 0, none)
            if (!on_) return;
            if (dropAt(asked)) ended = true;
        }
    } else {
        // A press: the slot (+0xEC) or the loot entry (+0xF0) under it, its time (+0x8D8). (Kept
        // within 0.05 s of a release while dragging)
        if (dragged_ == -1 || 0.05f < now() - dropTime_) {
            pressedLoot_ = -1;
            pressedSlot_ = -1;
        }

        touchAt_ = in->touchScreen();  // +0xF4

        // (The holsters' zones held, 30 + i: none)
        if (0.3196721f < touchAt_.x && touchAt_.x < 0.88117087f && pressedSlot_ == -1) {
            if ((!looting_ || !lootRight_) && on_) {
                for (i32 i = 0; i < m_NbSlot && on_; i++) {
                    const u32 zone = slotScreen_[size_t(i)].element->zone();
                    if (zone < 0x80 && in->zoneHeld(zone)) {  // 0x10196F30
                        pressedSlot_ = i;
                        pressTime_ = now();
                    }
                }
            }

            if (pressedSlot_ == -1) {
                // Nothing pressed on the slots: the badge's GamePad tutorial (+0x6D4) active goes to 4
                if (manager_ && manager_->tutorialActive(4)) manager_->tutorialStateSet(4, 4);
                if (looting_ && lootRight_)
                    for (i32 i = 0; on_ && i < lootCount_ && pressedLoot_ == -1; i++)
                        if (lootScreen_[size_t(i)].element->zonePressed()) {  // 0x101F7600
                            pressedLoot_ = i;
                            pressTime_ = now();
                        }
            }
        }
    }

    // (LAB_101fecc6) A drop that ended without a place (+0x838): the dragged item cleared
    if (dropEnded_) {
        draggedItem_ = Slot{};
        dragged_ = -1;
        dragEndTime_ = now();
        dropEndTime_ = now();
        ended = true;
        dropEnded_ = false;
    }

    // Touching (+0x33A8's 0x10000): the last move's place (+0x10C, past 0.002); nothing dragged and
    // no move yet (+0x9B0): moved 0.05 from the press, the scroll's; else held a while (+0x3398 above
    // 0), the drag's start (+0x9A4) from the pressed slot (the notice 3, 0xD past the 30 slots) or
    // loot entry (3)
    if (!on_ || !(in->touchFlags() & 0x10000)) {
        moved_ = false;
    } else {
        const Gear::Vec3 last = in->touchScreenLast();  // 0x10196E00
        if (0.002f < std::fabs(lastAt_.x - last.x) || 0.002f < std::fabs(lastAt_.y - last.y)) lastAt_ = last;
        if (dragged_ == -1 && !moved_) {
            if (0.05f <= distance(lastAt_, touchAt_)) {
                moved_ = true;
            } else if (0.0f < in->touchTime()) {
                dragStartTime_ = now();
                if (pressedSlot_ == -1 || slots_[size_t(pressedSlot_)].type == -1) {
                    if (pressedLoot_ != -1 && loot_[size_t(pressedLoot_)].type != -1) {
                        notice(3);
                        dragStart(pressedLoot_, true);
                    }
                } else {
                    notice(pressedSlot_ < 0x1F ? 3 : 0xD);
                    dragStart(pressedSlot_, false);
                }
            }
        }

        if (dropEnded_) {
            dropEndTime_ = -1.0f;
            dropEnded_ = false;
        }
    }

    if (!on_ && !(manager_ && manager_->askedIs(type_))) return;
    scrollDrag(ended);
}

void AppInventory::dragStart(i32 index, bool loot) {
    // The entry dragged (+0x854, from the loot +0x85C), its frames (+0x858) 0, the dragged item its
    // copy (+0x810), its place the entry's (+0x81C, +0x820), its scale 1 (+0x8DC), the source's copy
    // (+0x840, +0x848, +0x84C), side (+0x844) and index (+0x850)
    const Slot& e = loot ? loot_[size_t(index)] : slots_[size_t(index)];
    const SlotScreen& ss = loot ? lootScreen_[size_t(index)] : slotScreen_[size_t(index)];
    dragged_ = index;
    draggedLoot_ = loot;
    dragFrames_ = 0;
    draggedItem_ = e;
    dragX_ = ss.x;
    dragY_ = ss.y;
    dragScale_ = 1.0f;
    dragSource_ = e;
    dragSourceIndex_ = index;
    dragSourceLoot_ = loot;
}

bool AppInventory::dropAt(bool asked) {
    // 0x101FD700's release while on: the slot (+0x8CC), the backpack's zones (into the chest +0x85D,
    // out of a holster +0x8D5), the loot entry (+0x8D0), the bag from the loot (+0x8D4), the trash;
    // true when a drop ended (local_5)
    PlayerManager* in = controller_;
    if (!looting_ || !lootRight_) {
        for (i32 i = 0; i < m_NbSlot && target_ == -1; i++) {
            if (!slotScreen_[size_t(i)].element->zoneReleased()) continue;  // 0x101F7650
            target_ = i;
            dropAt_ = in->touchScreen();

            // Dragging an entry onto a slot: the inventory's GamePad tutorial (+0x6C8) active goes to
            // the TV (5). (The holsters' zones before the slots', 0x101FDB74 and 0x101FDC37 in the
            // m_NbHolster loop, never run: no holster)
            if (dragged_ != -1 && manager_ && !manager_->tutorialShown(1) && manager_->tutorialActive(1))
                manager_->tutorialStateSet(1, 5);
        }

        if (target_ != -1 && target_ < m_NbSlot && dragged_ != -1 && dragged_ == equipped_) target_ = -1;
    }

    if (looting_) {
        const AI_InteractiveObjectCallback* c = lootContainer();
        if (in->zoneReleased(bagZoneBottom_) && c && c->lootType() == 6 && !draggedLoot_)  // 0x101F89A0
            intoContainer_ = true;
        if (in->zoneReleased(bagZoneTop_) && !draggedLoot_ && m_NbSlot <= dragged_ && dragged_ != equipped_)
            intoHolster_ = true;
    }

    lootTarget_ = -1;
    if (!intoHolster_ && !intoContainer_ && target_ == -1 && looting_ && lootRight_) {
        for (i32 i = 0; i < lootCount_ && lootTarget_ == -1; i++) {
            if (!lootScreen_[size_t(i)].element->zoneReleased()) continue;
            lootTarget_ = i;
            dropAt_ = in->touchScreen();
        }

        if (in->zoneReleased(bagZoneTop_) && dragged_ < lootCount_) intoBag_ = true;
    }

    if (lootTarget_ != -1 && dragged_ != -1 && dragged_ == equipped_) lootTarget_ = -1;

    // The trash (+0x924) while shown (+0x920): anything but the equipped slot
    bool trash = false;
    if (target_ == -1 && trashZone_ < 0x80 && in->zoneReleased(trashZone_) && trashShown_)
        trash = dragged_ == -1 || dragged_ != equipped_;
    if (dragged_ == -1) return false;
    if (trash) {
        dropInTrash();
    } else if (target_ == -1) {
        return dropElsewhere();
    } else {
        dropOnSlot(asked);
    }

    // (LAB_101fe739)
    dragged_ = -1;
    dragEndTime_ = now();  // +0x9AC
    return true;
}

bool AppInventory::dropElsewhere() {
    // No slot under it: the dragged slot's quick slot cleared (0x101F9470); out of a holster
    // (+0x8D5), into the chest (+0x85D), from the loot onto the bag (+0x8D4); then onto a chest's
    // loot entry (+0x8D0), its put-in
    if (!draggedLoot_ && dragged_ != equipped_)
        for (i32 i = 0; i < 4; i++)
            if (hotkeys_[i] == dragged_) {
                hotkeyClear(dragged_);
                break;
            }

    bool cleared = false;  // (LAB_101fea9d: +0x854 -1)
    if (intoBag_) {
        // Taken when it fits (0x101F8620): added (0x101F3720), its instance (0x10249EC0(type, 1)),
        // the container's entry out (0x10178060) with what didn't fit put back (vt+0x54), the notice
        // 0x2A; the loot's selection (+0x868) the entry before it, the last column back by one
        AI_InteractiveObjectCallback* c = lootContainer();  // 0x101F6CA0
        if (!fits(draggedItem_.type, draggedItem_.count)) {
            notice(6);
        } else {
            const i32 placed =
                add(draggedItem_.type, Gear::Mat4::identity(), draggedItem_.count, draggedItem_.countMax);
            if (inventory_) inventory_->itemInstance(draggedItem_.type, true);
            if (c) {
                c->remove(dragged_);
                if (placed < draggedItem_.count) c->add(draggedItem_.type, draggedItem_.count - placed);
                notice(0x2A);
            }

            lootSelection_ = dragged_;
            if (lootCount_ / 2 == lootColumnLast_ && lootCount_ % 2 == 1) {
                lootColumnLast_--;
                if (0 < lootColumnFirst_) lootColumnFirst_--;
            }

            lootSelection_ = dragged_ - 1;
            if (lootSelection_ < 0) lootSelection_ = 0;
        }

        intoBag_ = false;
        cleared = true;
    } else if (intoHolster_) {
        // Out of a holster into the first free slot in use (a torch on, off: 0x100E2470(0)), the
        // notice 0x2A; none free, the notice 6. (m_NbHolster 0: never)
        i32 i = 0;
        while (i < m_NbSlot && slots_[size_t(i)].type != -1) i++;
        if (i < m_NbSlot) {
            slots_[size_t(i)] = entry(dragged_);
            if (slots_[size_t(i)].type == 0x1F7) {
                slots_[size_t(i)].type = 0x1F6;
                if (player_ && player_->actor) player_->actor->flashLightSetOn(false, false);
            }

            entry(dragged_) = Slot{};
            notice(0x2A);
        } else {
            notice(6);
        }

        intoHolster_ = false;
        cleared = true;
    } else if (intoContainer_) {
        // Into the chest (0x101F3960: not the equipped slot, the bat, a torch or the pistol): its
        // put-in (0x10177100); all placed, the slot and the dragged item cleared, the notice 0x2B;
        // else the slot's count and the dragged one's what's left, the notice 6 (nothing placed) or
        // 0x2B
        AI_InteractiveObjectCallback* c = lootContainer();
        const i32 t = draggedItem_.type;
        if (dragged_ == equipped_ || t == 6 || t == 0x1F7 || t == 0x1F6 || t == 1 || !c) {
            notice(6);
            cleared = true;
        } else {
            Slot& s = slots_[size_t(dragged_)];
            bool placed = false;
            const i32 rest = c->putIn(s.type, s.count, s.countMax, &placed);

            if (placed) {
                s = Slot{};
                draggedItem_ = Slot{};
                dragged_ = -1;
                notice(0x2B);
                intoContainer_ = false;
            } else {
                notice(s.count == rest ? 6 : 0x2B);
                s.count = rest;
                draggedItem_.count = rest;
                intoContainer_ = false;
                cleared = true;
            }
        }
    }

    if (cleared) dragged_ = -1;

    // (LAB_101feaa7) Not onto a loot entry: the drop ended (+0x838, its time +0x83C)
    if (lootTarget_ == -1 || !looting_) {
        dropEnded_ = true;
        dropEndTime_ = now();
        return false;
    }

    // Onto a chest's loot entry from the slots: the put-in (0x101F8A30: not the bat, the pistol or a
    // torch; the weapon in hand's slot, the next melee weapon selected first, 0x100E6B20)
    // ([I] With nothing dragged any more the DLL reads before the slots; not done)
    AI_InteractiveObjectCallback* c = lootContainer();
    if (!draggedLoot_ && 0 <= dragged_ && c && c->lootType() == 6) {
        Slot& s = slots_[size_t(dragged_)];
        const i32 t = s.type;
        if (!(t < 7 ? (t == 6 || t == 1) : u32(t - 0x1F6) < 2)) {
            if (isWeapon(t) && dragged_ == equipped_ && player_ && player_->actor) player_->actor->selectNextMelee();
            bool placed = false;
            const i32 rest = c->putIn(s.type, s.count, s.countMax, &placed);
            if (!placed) {
                s.count = rest;
                draggedItem_.count = rest;
            } else {
                s = Slot{};
                draggedItem_ = Slot{};
            }

            dragged_ = -1;
            notice(0x2B);
            intoContainer_ = false;
        }
    }

    // A press and a release less than 0.2 apart within 0.2 s of the press, on and not asked: the
    // loot entry selected (+0x868)
    if (distance(touchAt_, dropAt_) < 0.2f && now() - pressTime_ < 0.2f && on_ &&
        !(manager_ && manager_->askedIs(type_))) {
        tapped_ = true;
        lootSelection_ = dragged_;
    }

    dragEnd();  // 0x101FA930
    if (!tapped_) notice(6);
    dropEnded_ = false;
    dragged_ = -1;

    return true;
}

void AppInventory::dropOnSlot(bool asked) {
    // Onto slot target_ (+0x8CC)
    Slot& t = slots_[size_t(target_)];
    if (t.type == -1) {
        // An empty slot: the quick slots holding the dragged entry follow it, the notice 4 (0xF past
        // the 30 slots)
        for (i32 i = 0; i < 4; i++)
            if (hotkeys_[i] == dragged_) hotkeys_[i] = target_;
        notice(target_ < 0x1F ? 4 : 0xF);
        if (!draggedLoot_) {
            // A torch on, out of a holster into the slots: off (0x100E2470(0))
            if (draggedItem_.type == 0x1F7 && target_ < m_NbSlot && 0x1D < dragged_) {
                if (player_ && player_->actor) player_->actor->flashLightSetOn(false, false);
                draggedItem_.type = 0x1F6;
            }

            // Moved from the pressed slot (+0xEC)
            if (-1 < pressedSlot_) {
                t = draggedItem_;
                slots_[size_t(pressedSlot_)] = Slot{};
            }

            draggedItem_ = Slot{};
        } else {
            // From the loot: a quest item to the quest items' application (0x102AAF70, 0x10210870 with
            // its maximum; on, FIRe vt+0x84(2, +0x938, 1, 1): [I] an element nothing traced sets, not
            // sent), else into the slot; the loot entry emptied, the slot's type's instance
            // (0x10249EC0), the container's entry out (0x10178060)
            if (!questItem(draggedItem_.type)) {
                t = draggedItem_;
            } else if (manager_) {
                if (APPQuestItems* q = manager_->questItems()) q->add(draggedItem_.type, draggedItem_.countMax);
            }

            loot_[size_t(dragged_)] = Slot{};
            if (inventory_) inventory_->itemInstance(t.type, true);
            if (AI_InteractiveObjectCallback* c = lootContainer()) c->remove(dragged_);
        }

        if (dragged_ == equipped_) {
            equipped_ = target_;
            currentSlot_ = target_;
        }

        return;
    }

    i32 n = 6;  // the notice
    if (draggedLoot_) {
        // From the loot onto a stack of it (or its weapon): what fits (0x101F3EA0), the notice 5
        if (goesOnto(draggedItem_.type, t.type)) {
            stackOnto(draggedItem_, t);
            n = 5;
        }

        notice(n);
        lastDropped_ = dragged_;  // +0x9A8
        return;
    }

    bool select = target_ == dragged_;
    if (!select && target_ == equipped_ &&
        !(100 < slots_[size_t(dragged_)].type && slots_[size_t(dragged_)].type < 0x6F))
        select = true;  // onto the weapon in hand: only ammunition (0x101F85D0)
    if (!select && dragged_ != equipped_) {
        if (draggedItem_.type == 0x1F7 && target_ < m_NbSlot && 0x1D < dragged_) {
            if (player_ && player_->actor) player_->actor->flashLightSetOn(false, false);
            draggedItem_.type = 0x1F6;
        }

        if (!goesOnto(draggedItem_.type, t.type)) {
            if (dragged_ != equipped_ && target_ != equipped_) {
                // A swap: the items and the quick slots exchanged (a torch on brought back, off)
                slots_[size_t(dragged_)] = t;
                t = draggedItem_;
                draggedItem_ = Slot{};
                if (slots_[size_t(dragged_)].type == 0x1F7) {
                    if (player_ && player_->actor) player_->actor->flashLightSetOn(false, false);
                    slots_[size_t(dragged_)].type = 0x1F6;
                }

                for (i32 i = 0; i < 4; i++) {
                    if (hotkeys_[i] == target_)
                        hotkeys_[i] = dragged_;
                    else if (hotkeys_[i] == dragged_)
                        hotkeys_[i] = target_;
                }

                n = 4;
            }
        } else {
            // Onto a stack of it, or ammunition onto its weapon: back into its slot (0x101F8AF0), then
            // what fits moved (0x101F3EA0)
            slots_[size_t(dragged_)] = draggedItem_;
            draggedItem_ = Slot{};
            stackOnto(slots_[size_t(dragged_)], t);
            n = 5;
        }

        notice(n);
        lastDropped_ = dragged_;
        return;
    }

    // Onto itself (or not ammunition onto the weapon in hand, or the weapon in hand dragged): a press
    // and a release less than 0.2 apart within 0.2 s of the press, on and not asked (0x101F8A10),
    // select it (+0x878); else the notice 6
    if (distance(touchAt_, dropAt_) < 0.2f && now() - pressTime_ < 0.2f && on_ && !asked) {
        tapped_ = true;
        selection_ = dragged_;
    }

    if (!tapped_) notice(6);
    lastDropped_ = dragged_;
}

void AppInventory::stackOnto(Slot& from, Slot& onto) {
    // 0x101F3EA0
    const i32 type = from.type, ontoType = onto.type;
    if (!ammoOnto(type, ontoType)) {
        // The same type: as much as there's room for (0x101F3810, 0x101F9580); from the loot, the
        // type's instance and the container's entry lessened (0x101F9550) or out
        if (type != ontoType) return;
        const i32 room = onto.countMax - onto.count;
        if (room <= 0) return;
        AI_InteractiveObjectCallback* c = draggedLoot_ ? lootContainer() : nullptr;
        if (room < from.count) {
            onto.count = std::min(onto.count + room, onto.countMax);
            consume(from, room);
            if (draggedLoot_) {
                if (inventory_) inventory_->itemInstance(type, true);
                if (c) c->countTake(dragged_, room);
            }
        } else {
            onto.count = std::min(onto.count + from.count, onto.countMax);
            from = Slot{};
            if (draggedLoot_) {
                if (inventory_) inventory_->itemInstance(type, true);
                if (c) c->remove(dragged_);
            }
        }

        return;
    }

    // Ammunition onto its weapon's slot (its clip's rounds): as much as there's room for
    if (!isWeapon(ontoType)) return;
    const i32 room = onto.countMax - onto.count;
    const i32 had = from.count;
    if (0 < room) {
        AI_InteractiveObjectCallback* c = draggedLoot_ ? lootContainer() : nullptr;
        if (room < had) {
            onto.count = std::min(onto.count + room, onto.countMax);
            from.count = std::max(from.count - room, 0);
            if (from.count == 0) from = Slot{};
            if (draggedLoot_) {
                if (inventory_) inventory_->itemInstance(type, true);
                if (c) c->countTake(dragged_, room);
            }
        } else {
            onto.count = std::min(onto.count + had, onto.countMax);
            from = Slot{};
            if (draggedLoot_) {
                if (inventory_) inventory_->itemInstance(type, true);
                if (c) c->remove(dragged_);
            }
        }
    }

    // None of the ammunition left (0x101F6E30): its instance forgotten (0x1024A6C0); the weapon's
    // instance's entity (0x1024A360, its pickup's 0x100D9000 -> 0x10169600 -> 0x100D9140) loaded with
    // the lesser of the two (MTH_IntMin, 0x10051000)
    if (countOf(type) == 0 && inventory_) inventory_->forget(type);
    if (!inventory_) return;
    const i32 index = inventory_->indexOf(ontoType);
    if (index == -1) return;
    if (Weapon_Entity* w = inventory_->weaponOf(index)) w->roundsAdd(std::min(had, room));
}

void AppInventory::dropInTrash() {
    // Onto the trash. Not looting: unless the pressed slot is the equipped one or the item may not go
    // (0x101F8A80), the playable actor's 0x100DEA90(the dragged type, its count, −1) (its pickup put
    // on the ground, docs/gameplay/inventory.md 7.3), its instance forgotten when none is left
    // (counted before the slot empties, as the DLL), the slot emptied, the notice 2; else the drag
    // ended (0x101FA930) and the notice 6. Looting: the same without the tests, or from the loot the
    // pickup put down too and the container's entry out (0x10178060)
    const i32 type = draggedItem_.type;
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!looting_) {
        if ((pressedSlot_ == -1 || pressedSlot_ != equipped_) && !trashRefused(type)) {
            if (actor) actor->itemDrop(type, draggedItem_.count, -1);
            if (countOf(type) < 1 && inventory_) inventory_->forget(slots_[size_t(dragged_)].type);
            slots_[size_t(dragged_)] = Slot{};
            notice(2);

            return;
        }

        dragEnd();
        notice(6);
        return;
    }

    if (!draggedLoot_) {
        if (actor) actor->itemDrop(type, draggedItem_.count, -1);
        if (countOf(type) < 1 && inventory_) inventory_->forget(slots_[size_t(dragged_)].type);
        slots_[size_t(dragged_)] = Slot{};
        notice(2);

        return;
    }

    if (AI_InteractiveObjectCallback* c = lootContainer()) {  // 0x101F6CA0
        if (actor) actor->itemDrop(type, draggedItem_.count, -1);
        c->remove(dragged_);
        notice(2);
    }
}

void AppInventory::scrollDrag(bool ended) {
    // 0x101FD700's end (on or asked): the scroll bar. Its ratio the loot's (+0x97C) looting with 15
    // entries or more on its side (or 15 slots or more on the slots' side), the slots' (+0x978) past
    // 14 slots on their side; none: the scroll bar hidden, no offset (+0x984)
    PlayerManager* in = controller_;
    const bool lootSide = looting_ && lootRight_;
    f32* ratio = nullptr;
    bool lootRatio = false;

    if (looting_ && ((!lootRight_ && 0xF <= m_NbSlot) || (lootRight_ && 0xF <= lootCount_))) {
        lootRatio = true;
        ratio = &lootScrollRatio_;
    }

    if (!lootSide && 0xE < m_NbSlot) {
        ratio = &scrollRatio_;
    } else if (!lootRatio) {
        if (scrollbar_) scrollbar_->visibleSet(false);  // (0x10098A80(0) inline)
        xOffset_ = 0;
        scrolling_ = true;
        return;
    }

    // The span: half the entries (rounded up) a drag size (+0x9E4), less 40; 16 slots + 38.08, 20
    // + 27.2; the loot's + 2.72 x the even part of 30 less its entries
    const i32 n = lootSide ? lootCount_ : m_NbSlot;
    f32 span = f32(n / 2) * dragSize_ + ((n % 2 == 1) ? dragSize_ : 0.0f) - 40.0f;
    if (!lootSide) {
        if (n == 0x10) span += 38.07997f;
        if (n == 0x14) span += 27.199978f;
    } else if (0xE < n && n < 0x1E) {
        span += f32((30 - n) & ~1) * 2.719998f;
    }

    if ((in->touchFlags() & 0x30) || in->zonePressed(screenZone_)) {
        // The thumb pressed (from 273 + the ratio x 384.52 for 95, between y 331 and 368 of the
        // GamePad's 854 x 480): grabbed on its side (+0x9A0 the loot's, +0x9A1 the slots'), its time
        // (+0x9B4), the speeds 0
        const f32 left = *ratio * kScrollSpan + 273.0f;
        const Gear::Vec3 s = in->touchScreenStart();  // 0x10196D90
        const f32 sx = s.x * 854.0f, sy = s.y * 480.0f;

        if (in->zonePressed(screenZone_) && 331.0f < sy && sy < 368.0f && left < sx && sx < left + 95.0f) {
            scrollGrabTime_ = now();
            scrollGrab_[0] = lootSide;
            scrollGrab_[1] = !lootSide;
            scrollSpeed_[0] = scrollSpeed_[1] = 0;
            scrolling_ = true;
        }

        if (dragged_ != -1 || ended) scrollSpeed_[0] = scrollSpeed_[1] = 0;
        if (scrollGrab_[0] || scrollGrab_[1]) {
            // Grabbed: the ratio the press's base (+0x980) plus the move along x over 384.52, 0..1
            lastAt_ = in->touchScreenLast();
            if (in->zonePressed(screenZone_)) {
                scrollBase_ = *ratio;
            } else {
                const f32 r = (lastAt_.x * 854.0f - touchAt_.x * 854.0f) / kScrollSpan + scrollBase_;
                *ratio = std::max(std::min(r, 1.0f), 0.0f);  // MTH_FloatMin, MTH_FloatMax
            }
        }

        if (in->touchFlags() & 0x20) {
            // Released: the move's speed (+0x9BC the slots', +0x9C0 the loot's from +0x9B8: [I] what
            // reads them isn't traced), not grabbed
            const Gear::Vec3 s0 = in->touchScreenStart(), l = in->touchScreenLast();
            if (scrollGrab_[1])
                scrollSpeed_[0] = (l.x - s0.x) / (now() - scrollGrabTime_) * -1.0f;
            else if (scrollGrab_[0])
                scrollSpeed_[1] = (l.x - s0.x) / (now() - scrollLootTime_) * -1.0f;
            scrollGrab_[0] = scrollGrab_[1] = false;
        }
    }

    // (LAB_101ff5b9) The scroll bar shown at the ratio's frame (1..100), the entries' offset
    if (scrollbar_) {
        scrollbar_->visibleSet(true);  // (0x10098A80(1) inline)
        const i32 frame = i32(*ratio * 99.0f + 1.0f);
        if (scrollbar_->frame() != frame || (scrollbar_->flags() & 4)) {
            scrollbar_->frameSet(frame);
            scrollbar_->flagsSet((scrollbar_->flags() & ~4u) | 8u);
        }
    }

    scrolling_ = true;
    xOffset_ = (span - kScrollEnd) * *ratio / 684.0f;
}

// rabbids::AppInventory's key guide (vt+0x64, 0x101FD160): the icons under the backpack's screen
// (E Equip, R Drop, Q Close, the carousel's C and V) by the selected item, and the
// quick slots' helper (HUD_COMMANDER's displayQuickslotsEvent). docs/gameplay/inventory.md 9.4,
// The key guide.
namespace {

bool medicine(i32 t) { return (0xC9 <= t && t <= 0xD0) || (0xD3 <= t && t <= 0xD5); }

void quickslotsShow(const char* show, const std::string& title, bool full) {
    // HUD_COMMANDER's displayQuickslotsEvent on FIRe's player 2: "0" alone, or the shown flag, the
    // menu bank's file 5 entry 0xE2 and the four quick slots' glyph codes (24 twice, 25, 35, 36)
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    if (!full) {
        const char* argv[1] = {show};
        fire->eventCall(2, "displayQuickslotsEvent", 1, argv);
        return;
    }

    const char* argv[7] = {show, title.c_str(), "24", "24", "25", "35", "36"};
    fire->eventCall(2, "displayQuickslotsEvent", 7, argv);
}

}  // namespace

void AppInventory::iconsUpdate() {
    // 0x101FD160
    if (!on_) return;
    iconsClear();  // 0x101CE310
    if (looting_ && lootRight_) {
        // The loot's side: E takes the selected entry (action 3) when there's room for it: an empty
        // slot, or with none a stack of the type below its maximum (+0x148 below +0x14C), or a quest
        // item, letter or map piece (they go elsewhere); quick slots hidden; T switches the side
        // (action 9)
        i32 take = 0;
        const i32 type = loot_[size_t(lootSelection_)].type;  // +0x490 + 0x1C × +0x868
        if (type != -1) {
            if (emptySlots_ < 1) {  // +0x138
                for (i32 i = 0; i < m_NbSlot; i++)
                    if (slots_[size_t(i)].count < slots_[size_t(i)].countMax && slots_[size_t(i)].type == type) {
                        take = 3;
                        break;
                    }
                if (questItem(type) || letterOrMap(type)) take = 3;
            } else {
                take = 3;
            }
        }

        iconSet(0, take);
        quickslotsShow("0", "", false);
        iconSet(1, 9);
    } else {
        const i32 type = slots_[size_t(selection_)].type;  // +0x144 + 0x1C × +0x878
        const bool held = type != -1;

        // The bat (6), the pistol (1) and the torches (0x1F6, 0x1F7): never dropped nor put in (R's
        // refusal, 0x101FA990)
        const bool fixed = type == 6 || type == 1 || type == 0x1F6 || type == 0x1F7;
        const bool weapon = isWeapon(type);
        const bool heals = medicine(type);
        i32 first = 0;

        if (!looting_) {
            // E: a medicine below full health (6, "Use"), else a weapon (8, "Equip")
            const PlayableActor* a = player_ ? player_->actor : nullptr;
            const f32 health = a ? a->healthOf(false) : 0.0f;  // 0x10255200(0)
            const f32 max = a ? a->maxHealth() : 0.0f;         // 0x10255240(0)

            if (heals && health != max)
                first = 6;
            else if (weapon)
                first = 8;
        } else {
            // Looting a chest (0x101F89A0) from the slots' side: E puts the held item in (7) when the
            // chest has room (its entries below its slots, +0x134 / +0x130) or a stack of the type
            // below its maximum
            const AI_InteractiveObjectCallback* c = lootContainer();
            if (c && c->lootType() == 6 && held && !fixed) {
                if (lootEntries_ < lootCount_) {
                    first = 7;
                } else {
                    for (i32 i = 0; i < lootCount_ && i < i32(loot_.size()); i++)
                        if (loot_[size_t(i)].count < loot_[size_t(i)].countMax && loot_[size_t(i)].type == type) {
                            first = 7;
                            break;
                        }
                }
            }
        }

        iconSet(0, first);

        // (The keyboard input's key slot of action 0xB and its name, 0x10001460 / 0x10001780: read,
        // not used)
        const PlayerManager* pm = PlayerManager::instance();
        StringStruct title;
        title.owner = pm ? pm->localizationMenuBank() : 0;
        title.txtRank = 5;
        title.txdRank = 0xE2;
        title.subRank = 0;
        quickslotsShow(weapon || heals ? "1" : "0", title.text(), true);  // (0x101CECC0(0xE2))

        // R, the drop (5), for a held slot that isn't fixed nor the equipped one (+0x8EC)
        iconSet(2, held && !fixed && equipped_ != selection_ ? 5 : 0);
        if (!looting_) {
            iconSet(5, 0xB);
            iconSet(6, 0xC);
        } else {
            iconSet(1, 10);
        }
    }

    iconSet(3, 1);  // Q, "Close"
    iconsShow(true);
}

}  // namespace Rabbids
