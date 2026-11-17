#include <cstdio>

#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"

// AppInventoryScreen (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AppInventoryScreen.cpp           (no class of its own)

namespace Rabbids {

// rabbids::AppInventory's screen: HUD_COMMANDER (FIRe's player 2), its elements, their places and
// what they show, the dragged item and the trash among them. docs/gameplay/inventory.md 9.4. The
// drag and drop itself is AppInventoryDrag.cpp's.
namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

void event(const char* name, std::initializer_list<std::string> args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

// The element's frame without playing (0x10096440(frame, 0), the DLL's inline form)
void frameSet(HudElement& e, i32 frame) {
    if (e.frame() != frame || (e.flags() & 4)) {
        e.frameSet(frame);
        e.flagsSet((e.flags() & ~4u) | 8u);
    }
}

// 0x10098A80(0) / (1), the DLL's inline forms: hidden, shown
void hide(HudElement& e) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const bool visible = fire && fire->isMovieElementVisible(e.player(), e.element());
    if (visible || (e.flags() & 3)) e.flagsSet((e.flags() & ~1u) | 2u);
}

// 0x101F46D0: the types whose count is shown whatever their maximum: the ammunition (100..110),
// the guns (1..4, 0xB..0x14, 0x54) and the torches (0x1F6, 0x1F7)
bool countAlwaysShown(i32 type) {
    if (u32(type - 100) <= 10) return true;

    if ((0 <= type && type <= 0x55) || type == 0x12E || type == 0x12F) {
        switch (type) {
            case 1:
            case 2:
            case 3:
            case 4:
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
            case 0x54:
                return true;
            default:
                return false;
        }
    }

    return type == 0x1F7 || type == 0x1F6;
}

bool isWeapon(i32 type) { return (0 <= type && type < 0x56) || type == 0x12E || type == 0x12F; }  // 0x100E0630

}  // namespace

bool AppInventory::screenElementsMake() {
    // 0x101F7F80's part after its tests
    if (!elementsMade_) {
        char name[16];
        for (i32 i = 0; i < kSlots; i++) {
            std::snprintf(name, sizeof name, "%d", i);

            // 0x10129C90: AddBagItemEvent(bag_<n>, bagContent_<n>, bagCount_<n>, bagMax_<n>,
            // bagSelection_<n>, "0"), then the bag item
            const std::string n(name);
            event("AddBagItemEvent",
                  {"bag_" + n, "bagContent_" + n, "bagCount_" + n, "bagMax_" + n, "bagSelection_" + n, "0"});
            slotScreen_[size_t(i)].element = std::make_unique<HudBagItem>(
                "bag_" + n, "bagContent_" + n, "bagCount_" + n, "bagMax_" + n, "bagSelection_" + n, kPlayer);
            slotScreen_[size_t(i)].element->elementCreate();
            frameSet(*slotScreen_[size_t(i)].element, 2);
        }

        for (i32 i = 0; i < 32; i++) {
            std::snprintf(name, sizeof name, "Loot%d", i);
            const std::string n(name);
            event("AddBagItemEvent",
                  {"bag_" + n, "bagContent_" + n, "bagCount_" + n, "bagMax_" + n, "bagSelection_" + n, "0"});
            SlotScreen& l = lootScreen_[size_t(i)];
            l.element = std::make_unique<HudBagItem>("bag_" + n, "bagContent_" + n, "bagCount_" + n, "bagMax_" + n,
                                                     "bagSelection_" + n, kPlayer);
            l.element->elementCreate();
            frameSet(*l.element, 2);
            hide(*l.element);
        }

        dragged_ = -1;
        selection_ = 0;
        lootSelection_ = 0;
        lootColumnLast_ = columnLast_ = 6;   // +0x864, +0x874
        lootColumnFirst_ = columnFirst_ = 0; // +0x860, +0x870
        drag_ = std::make_unique<HudBagItem>("dps_dragNdrop", "dps_dragNdrop_Icon", "dps_dragNdrop_Count",
                                             "dps_dragNdrop_Max", "dps_dragNdrop_Selection", kPlayer);
        drag_->elementCreate();
        elementsMade_ = true;
        elementsWait_ = 10;

        return false;
    }

    if (0 < elementsWait_) {
        elementsWait_--;
        return false;
    }

    for (SlotScreen& s : slotScreen_)
        if (s.element) s.element->partsVisibleSet(false);
    for (SlotScreen& l : lootScreen_)
        if (l.element) l.element->visibleSet(false);
    dragged_ = -1;
    dragEndTime_ = g_AIFunctionTable->TIME_Get();  // +0x9AC
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire) {
        background_ = fire->movieElementCreate(kPlayer, "dps_background_inventory");
        trash_ = fire->movieElementCreate(kPlayer, "dps_trash");
        emptySlotsText_ = fire->movieElementCreate(kPlayer, "dps_inventory_empty_slots_number");
        lootableText_ = fire->movieElementCreate(kPlayer, "dps_inventory_lootable_obj_txt");
        lootableTitle_ = fire->movieElementCreate(kPlayer, "dps_lootable_backpack_title");
    }

    auto made = [](std::unique_ptr<HudElement>& e, const char* id) {
        if (!e) e = std::make_unique<HudElement>(id, kPlayer);
        e->elementCreate();
    };

    made(lootType_, "dps_inv_loot_type");
    made(backpackType_, "dps_inventory_backpack_type");
    made(scrollbar_, "dps_scrollbar");
    made(bottomTab_, "dps_loot_bottom_tab");
    made(topTab_, "dps_loot_top_tab");

    // The trash's place and size (FIRe vt+0x9C, vt+0x94: its _x, _y, _width, _height; +0x990..+0x99C)
    if (fire) {
        fire->movieElementPosGet(kPlayer, trash_, &trashX_, &trashY_);
        fire->movieElementSizeGet(kPlayer, trash_, &trashW_, &trashH_);
    }

    // (In the versus modes, 0x1010A540: [I] the campaign's)
    frameSet(*scrollbar_, 1);

    // (0x10201320: true)
    letterTimer_ = 0;
    return true;
}

void AppInventory::screenLayout(f32 dt) {
    // 0x101FCC40
    auto place = [&](std::array<SlotScreen, 32>::value_type* entries, i32 n) {
        for (i32 i = 0; i < n; i++) {
            const i32 column = i % 2;
            f32 y = slotSize_ * 0.825f * 2.0f * f32(column);
            if (n < 0xF) y += 0.065f;
            entries[i].x = slotSize_ * 0.92f * f32(i / 2);
            entries[i].y = y;
            alphaTarget_ = dragged_ == -1 ? 1.0f : 0.5f;
            if (g_AIFunctionTable->MTH_FloatNullEpsilon(alpha_ - alphaTarget_) == 0)
                alpha_ = g_AIFunctionTable->MTH_FloatBlend(alpha_, alphaTarget_, dt);
        }
    };

    place(slotScreen_.data(), m_NbSlot);
    place(lootScreen_.data(), lootCount_);

    // Dragging: the dragged item's scale toward 1.2 (blended by 8 dt) and its place (+0x81C,
    // +0x820), the last move's on the GamePad's 854 x 480 within (126, 227)..(731, 332)
    if (dragged_ != -1) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (ai.MTH_FloatNullEpsilon(dragScale_ - 1.2f) == 0)
            dragScale_ = ai.MTH_FloatBlend(dragScale_, 1.2f, ai.TIME_GetDT() * 8.0f);
        const f32 x = lastAt_.x * 854.0f;
        dragX_ = 731.0f - x < 0.0f ? 731.0f : (0.0f <= x - 126.0f ? x : 126.0f);
        const f32 y = lastAt_.y * 480.0f;
        dragY_ = 332.0f - y < 0.0f ? 332.0f : (0.0f <= y - 227.0f ? y : 227.0f);
    }
}

void AppInventory::torchCounts(Slot& s, i32* countMode, i32* maxMode) const {
    // 0x101FCFD0
    const PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor) return;
    f32 low = actor->batteryMinToBlink();     // +0xA70
    low = low <= 0.0f ? low - 0.5f : low + 0.5f;
    f32 empty = actor->batteryMinToOrange();  // +0xA74
    empty = empty <= 0.0f ? empty - 0.5f : empty + 0.5f;
    s.countMax = 99;
    const f32 battery = actor->flashLightBattery();  // +0xEC0
    f32 up = f32(i32(battery));
    if (up != battery && 0.0f <= battery) up += 1.0f;
    s.count = i32(up);
    const bool on = actor->flashLightOn();  // +0x950
    if (s.type == 0x1F7 && !on)
        s.type = 0x1F6;
    else if (s.type == 0x1F6 && on)
        s.type = 0x1F7;
    *maxMode = 3;
    if (s.countMax != s.count) {
        if (i32(low) < s.count)
            *countMode = s.count <= i32(empty) ? 4 : 0;
        else
            *countMode = 2;

        return;
    }

    *countMode = 1;
}

void AppInventory::slotFrameSet(i32 slot) {
    // 0x101FA190 (nothing dragged: 1 the equipped slot, 2 another)
    HudBagItem* e = slot < kSlots ? slotScreen_[size_t(slot)].element.get() : nullptr;
    if (!e) return;
    frameSet(*e, slot != equipped_ ? 2 : 1);
}

void AppInventory::screenUpdate(f32 dt) {
    // 0x101F4790
    yOffset_ = 0.4f;  // (+0x904 0)
    dragSize_ = 68.0f;
    lootSize_ = 0.1f;
    slotSize_ = 0.0995f;  // (0x3DCB9A33)
    if (!controller_) return;

    // The slots' position: "0", looting "1" on the loot side and "2" on the slots' side with a chest
    // (0x101F89A0); with them the empty slots' text (+0x93C): "%ls %i", the application's object's
    // file 0 entry m_OasisEmptySlot (+0x128) and on the loot side the bag's empty slots (counted
    // again, 0x101F91E0; +0x138), on the slots' side the chest's free entries (+0x130 − +0x134);
    // none for −1
    const char* position = "0";
    if (looting_) {
        const AI_InteractiveObjectCallback* c = lootContainer();
        i32 free = -1;
        bool count = true;

        if (lootRight_) {
            position = "1";
            emptyCount();  // 0x101F91E0
            free = emptySlots_;
        } else if (c && c->lootType() == 6) {
            position = "2";
            free = lootCount_ - lootEntries_;
        } else {
            count = false;
        }

        if (count && free != -1) {
            char text[0x80];
            std::snprintf(text, sizeof text, "%s %i", StringStruct::textOf(object, 0, m_OasisEmptySlot, 0).c_str(),
                          free);
            if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
                fire->movieElementSetText(kPlayer, emptySlotsText_, text);  // vt+0x80
        }
    }

    event("setSlotPositionEvent", {position});

    // The drop notices' latches cleared once their zones aren't held (the second tests the bag's
    // zone's 0x80 with the chest's held, as the DLL does)
    // +0xA00
    if (bagZoneTop_ == 0x80 || !(controller_ && controller_->zoneHeld(bagZoneTop_))) bagDropNoticed_ = false;

    // +0xA04
    if (bagZoneTop_ == 0x80 || !(controller_ && controller_->zoneHeld(bagZoneBottom_))) chestDropNoticed_ = false;

    // The holsters' (m_NbHolster: 0 in the data, so none)
    DRCManager* drc = manager_;
    const bool asked = drc && drc->askedIs(type_);  // 0x102ABF60(+0xC8)
    const bool showSlots = (on_ || asked) && !(looting_ && lootRight_);
    const f32 size = slotSize_ * 684.0f;

    for (i32 i = 0; i < m_NbSlot; i++) {
        Slot& s = slots_[size_t(i)];
        SlotScreen& ss = slotScreen_[size_t(i)];
        HudBagItem* e = ss.element.get();

        if (!e) continue;
        if (!showSlots) {
            hide(*e);
            e->contentFrameSet(-1);
            frameSet(*e, 2);
            e->update(dt);

            continue;
        }

        e->visibleSet(true);
        e->typeSet(s.type);

        // (An unknown icon, 2: the debug text "/S0.7/UNKNOWN" at its place, STR_DisplayViewport_W: [I]
        // not drawn)
        e->partsVisibleSet(s.type != -1);
        frameSet(*e, dragged_ == equipped_ && equipped_ != -1 ? 3 : 2);

        // Selected: the selection's slot, or while dragging the slot the touch is held in (0x10196F30;
        // 0x101254E0's size read, the size set already) (the notice 8 once)
        const bool held = dragged_ != -1 && controller_->zoneHeld(e->zone());
        bool selected = false;
        if (held || i == selection_) {
            if (!ss.sounded) {
                notice(8);  // 0x101CF150
                ss.sounded = true;
            }

            selected = true;
        } else {
            ss.sounded = false;
        }

        e->positionSet((((ss.x + 0.32894737f) - xOffset_) - 0.00877193f) * 684.0f,
                       ((yOffset_ + ss.y) - 0.00877193f) * 384.0f);
        e->sizeSet(size, size);
        e->selectionSet(selected);
        const i32 countMax = s.countMax;
        if (!countAlwaysShown(s.type) && countMax < 2) {
            e->countShownSet(false);
            e->countsSet(0, 0, 3, 3);
        } else {
            e->countShownSet(true);
            i32 count = s.count, max = countMax, countMode = 0, maxMode = 0;
            if (isWeapon(s.type)) {
                max = ammunition(Inventory::ammunitionTypeOf(s.type));  // 0x10053670, 0x101F6CD0
                countMode = s.count < 1 ? 2 : (s.count == s.countMax ? 1 : 0);
            } else if (u32(s.type - 100) < 0xB) {
                max = 0;
                maxMode = 3;
                countMode = s.countMax == s.count ? 1 : 0;
            } else if (s.type == 0x1F7 || s.type == 0x1F6) {
                torchCounts(s, &countMode, &maxMode);
                count = s.count;
                max = 99;
            }

            e->countsSet(count, max, countMode, maxMode);
        }

        // The alpha (flag 0x80): 1, while dragging the blended one (+0x900) unless the dragged item
        // goes onto it (0x101F3870)
        e->alphaSetIfChanged(dragged_ == -1 || goesOnto(draggedItem_.type, s.type) ? 1.0f : alpha_);
        e->update(dt);
    }

    for (i32 i = m_NbSlot; i < kSlots; i++) {
        HudBagItem* e = slotScreen_[size_t(i)].element.get();
        if (!e) continue;
        hide(*e);
        e->update(dt);
    }

    // The quick slots: the hotkeys' slots sent when they change (setQuickSlotEvent: the slot's old
    // icon cleared with "10" unless another hotkey still holds it or it blinks, its new icon 24, 25,
    // 35 or 36)
    if (showSlots) {
        for (i32 i = 0; i < 4; i++) {
            if (hotkeys_[i] == quickSent_[i]) continue;
            const i32 old = quickSent_[i];
            if (old != -1 && old != quickBlink_) {
                bool held = false;
                for (i32 k = 0; k < 4; k++) held = held || hotkeys_[k] == old;
                if (!held) event("setQuickSlotEvent", {"bag_" + std::to_string(old), "10"});
            }

            if (hotkeys_[i] != -1) {
                const i32 icon = i == 0 ? 24 : i == 1 ? 25 : i == 2 ? 35 : 36;
                event("setQuickSlotEvent", {"bag_" + std::to_string(hotkeys_[i]), std::to_string(icon)});
            }

            quickSent_[i] = hotkeys_[i];
        }
    }

    // The loot entries: while looting on the loot side and on or asked, those within the loot's
    // entries (+0x130) shown: an empty one at frame 2 with no content, a held one at frame 2 (3
    // while dragging) with its type; placed as the slots (the selected one with the notice 8 once),
    // the slot size; the count shown for the counted types (0x101F46D0) or a maximum of 2 or more:
    // a weapon's count alone (mode 2 at 0, 1 full), ammunition's alone (1 full), a torch's battery
    // (0x101FCFD0), another's count and maximum; the others hidden at frame 2
    const bool showLoot = looting_ && (on_ || asked) && lootRight_;
    for (i32 i = 0; i < i32(lootScreen_.size()); i++) {
        SlotScreen& l = lootScreen_[size_t(i)];
        HudBagItem* e = l.element.get();
        if (!e) continue;
        if (!showLoot || lootCount_ <= i) {
            hide(*e);
            frameSet(*e, 2);
            e->update(dt);
            continue;
        }

        Slot& s = loot_[size_t(i)];
        e->visibleSet(true);
        if (s.type == -1) {
            frameSet(*e, 2);
            e->contentFrameSet(-1);  // 0x101262E0(-1)
            e->partsVisibleSet(false);
        } else {
            frameSet(*e, dragged_ != -1 ? 3 : 2);
            e->typeSet(s.type);  // 0x10126350
            e->partsVisibleSet(true);
        }

        const bool held = dragged_ != -1 && controller_->zoneHeld(e->zone());
        bool selected = false;
        if (held || i == lootSelection_) {
            if (!l.sounded) {
                notice(8);
                l.sounded = true;
            }

            selected = true;
        } else {
            l.sounded = false;
        }

        e->positionSet((((l.x + 0.32894737f) - xOffset_) - 0.00877193f) * 684.0f,
                       ((l.y + yOffset_) - 0.00877193f) * 384.0f);
        e->sizeSet(size, size);
        e->selectionSet(selected);  // 0x10126710
        if (!countAlwaysShown(s.type) && s.countMax < 2) {
            e->countShownSet(false);
            e->countsSet(0, 0, 3, 3);
        } else {
            e->countShownSet(true);
            i32 max = s.countMax, countMode = 0, maxMode = 0;
            if (isWeapon(s.type)) {
                max = 0;
                maxMode = 3;
                countMode = s.count < 1 ? 2 : (s.countMax == s.count ? 1 : 0);
            } else if (u32(s.type - 100) < 0xB) {
                max = 0;
                maxMode = 3;
                countMode = s.countMax == s.count ? 1 : 0;
            } else if (s.type == 0x1F7 || s.type == 0x1F6) {
                torchCounts(s, &countMode, &maxMode);
                max = 99;
            }

            e->countsSet(s.count, max, countMode, maxMode);  // 0x10126450
        }

        e->alphaSetIfChanged(dragged_ == -1 ? 1.0f : alpha_);
        e->update(dt);
    }

    // The dragged item (dps_dragNdrop, +0x824): nothing dragged, its content none and hidden; else at
    // the drag's place (+0x81C, +0x820) less half its scaled size and (3, 1.68) scaled, its scale
    // (+0x8DC), frame 1 for the equipped slot's (2 else), its type and counts as a slot's (the count
    // hidden when its entry's maximum is under 2, but for the types 2 and 4), shown from its second
    // frame (+0x858)
    if (drag_) {
        if (dragged_ == -1) {
            drag_->contentFrameSet(-1);
            hide(*drag_);
        } else {
            const Slot& from = draggedLoot_ ? loot_[size_t(dragged_)] : slots_[size_t(dragged_)];
            const f32 s = dragScale_, half = s * dragSize_ * 0.5f;
            drag_->positionSet((dragX_ - half) - s * 6.0f * 0.5f, (dragY_ - half) - s * 3.368421f * 0.5f);
            drag_->scaleSet(dragScale_, dragScale_);
            frameSet(*drag_, (dragged_ != equipped_) + 1);
            drag_->typeSet(draggedItem_.type);
            if (from.countMax < 2 && from.type != 4 && from.type != 2) {
                drag_->countShownSet(false);
                drag_->countsSet(0, 0, 3, 3);
            } else {
                drag_->countShownSet(true);
                const i32 t = draggedItem_.type;
                i32 max = draggedItem_.countMax, countMode = 0, maxMode = 0;
                if (isWeapon(t)) {
                    if (!draggedLoot_) {
                        max = ammunition(Inventory::ammunitionTypeOf(t));  // 0x10053670, 0x101F6CD0
                    } else {
                        max = 0;
                        maxMode = 3;
                    }

                    countMode = draggedItem_.count < 1 ? 2 : (draggedItem_.countMax == draggedItem_.count ? 1 : 0);
                } else if (u32(t - 100) < 0xB) {
                    max = 0;
                    maxMode = 3;
                    countMode = draggedItem_.countMax == draggedItem_.count ? 1 : 0;
                } else if (t == 0x1F7 || t == 0x1F6) {
                    torchCounts(draggedItem_, &countMode, &maxMode);
                }

                drag_->countsSet(draggedItem_.count, max, countMode, maxMode);
            }

            if (0 < dragFrames_) drag_->visibleSet(true);
            dragFrames_++;
        }

        drag_->update(dt);
    }

    // The trash (+0x920): shown while on or asked, dragging from another slot than the equipped one
    // an item that may go (not 0x101F8A80's) for more than 0.2 s (+0x9A4); held in its zone, 1.18 its
    // size (DAT_1035A028; the notice 0xE as it grows), else its own
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    trashShown_ = false;
    if ((on_ || asked) && dragged_ != -1 && pressedSlot_ != equipped_) {
        trashShown_ = !trashRefused(draggedItem_.type) && 0.2f < g_AIFunctionTable->TIME_Get() - dragStartTime_;
    }

    if (fire) {
        fire->movieElementSetVisible(kPlayer, trash_, trashShown_);  // vt+0x74
        if (trashShown_) {
            f32 w = trashW_, h = trashH_;
            if (controller_->zoneHeld(trashZone_)) {
                f32 nowW = 0, nowH = 0;
                fire->movieElementSizeGet(kPlayer, trash_, &nowW, &nowH);  // vt+0x94
                const ai::AIFunctionTable& ai = *g_AIFunctionTable;
                if (ai.MTH_FloatNullEpsilon(nowW - trashW_) != 0 && ai.MTH_FloatNullEpsilon(nowH - trashH_) != 0)
                    notice(0xE);
                w = trashW_ * 1.18f;
                h = trashH_ * 1.18f;
            }

            fire->movieElementSetSize(kPlayer, trash_, w, h);  // vt+0x6C
        }
    }

    // The application's backpack element shown while on or asked (+0x92C stays 0)
    if ((on_ || asked) && drc)
        if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
            fire->movieElementSetVisible(kPlayer, drc->backpackElement(), true);
    screenBackpackUpdate();  // 0x10200800
    if (!fire) return;
    if (!asked && !on_) {
        if (fire->isMovieElementValid(kPlayer, background_)) fire->movieElementSetVisible(kPlayer, background_, false);
        return;
    }

    if (drc && fire->isMovieElementValid(kPlayer, drc->backpackElement())) {
        fire->movieElementSetVisible(kPlayer, background_, true);

        // (0x102AAF80: 1, so y 1 × 384 − 384)
        fire->movieElementSetPosXY(kPlayer, drc->backpackElement(), 0.0f, 0.0f);
    }
}

void AppInventory::screenBackpackUpdate() {
    // 0x10200800
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 dt = ai.TIME_GetDT();

    if (looting_) {
        // The application's backpack element at frame 1 on the loot side, 2 on the slots' (on a
        // change, +0x9D0)
        const i32 frame = lootRight_ ? 1 : 2;
        if (backpackFrame_ != frame) {
            if (fire && manager_) fire->movieElementGotoFrame(kPlayer, manager_->backpackElement(), frame, false);
            backpackFrame_ = frame;
        }

        // The loot type (+0x948) shown at the container's m_lootPicto (2 without), and the container's
        // text (+0x940): the players list's menu bank (+0x1000), file 0, by the picto: 1, 10, 11
        // 0x2F; 3 9; 4 0xF; 5 0xD; 6 0xB (0x33 for the previous survivor's, type 9); 8 0xC; 9 10;
        // 0xC..0xF 0x7A..0x7D; else (and without a container) 0x31
        const AI_InteractiveObjectCallback* c = lootContainer();  // 0x101F6CA0
        i32 picto = 2, entry = 0x31;

        if (c) {
            picto = c->lootPicto();
            switch (picto) {
                case 1:
                case 10:
                case 0xB:
                    entry = 0x2F;
                    break;
                case 3:
                    entry = 9;
                    break;
                case 4:
                    entry = 0xF;
                    break;
                case 5:
                    entry = 0xD;
                    break;
                case 6:
                    entry = c->lootType() == 9 ? 0x33 : 0xB;
                    break;
                case 8:
                    entry = 0xC;
                    break;
                case 9:
                    entry = 10;
                    break;
                case 0xC:
                    entry = 0x7A;
                    break;
                case 0xD:
                    entry = 0x7B;
                    break;
                case 0xE:
                    entry = 0x7C;
                    break;
                case 0xF:
                    entry = 0x7D;
                    break;
                default:
                    break;
            }
        }

        lootType_->visibleSet(true);
        frameSet(*lootType_, picto);
        lootType_->update(dt);
        const PlayerManager* pm = PlayerManager::instance();
        const auto bankText = [&](i32 file, i32 rank) {
            StringStruct t;  // (+4: DAT_10382E40, 0)
            t.owner = pm ? pm->localizationMenuBank() : 0;
            t.txtRank = file;
            t.txdRank = rank;
            t.subRank = 0;

            return t.text();
        };

        if (fire) fire->movieElementSetText(kPlayer, lootableText_, bankText(0, entry).c_str());  // vt+0x80

        // The backpack type (+0x94C): a dragged quest item's frame 7 (and the title 0x10C), a letter
        // or map piece's 0x10; else the backpack's size (0xB big, 10 medium, 1); the title (+0x944):
        // the menu bank's file 5 entry 0xE6 (0x10C)
        i32 title = 0xE6;
        const APPQuestItems* q = manager_ ? manager_->questItems() : nullptr;
        if (dragged_ != -1 && questItem(draggedItem_.type)) {  // 0x101F8530 (+0x810)
            frameSet(*backpackType_, 7);
            title = 0x10C;
        } else if (dragged_ != -1 && letterOrMap(draggedItem_.type)) {  // 0x101F84F0
            frameSet(*backpackType_, 0x10);
        } else {
            frameSet(*backpackType_, q && q->has(0x216) ? 0xB : q && q->has(0x215) ? 10 : 1);
        }

        if (fire) fire->movieElementSetText(kPlayer, lootableTitle_, bankText(5, title).c_str());
        HudElement* dim = nullptr;  // the side's other element, at 0.8 when full
        bool full = false;
        if (!lootRight_) {
            // The slots' side: the backpack type at alpha 1, the tabs hidden; a chest with room (fewer
            // than 30 typed) and a dragged slot that may go in (0x101F3960: not the equipped one,
            // the bat, a torch or the pistol): the chest's pulse (+0x964) toward its target at 10 a
            // second while a drag is held over the chest's zone (+0x9D8: the bottom tab shown, the
            // notice 0xF once, +0xA04), else back to 1 at 20 a second; otherwise the loot type at 0.8
            // when the container's typed entries are 30
            backpackType_->alphaSetIfChanged(1.0f);
            hide(*topTab_);
            hide(*bottomTab_);
            const i32 typed = c ? c->typedCount() : 0;  // vt+0x6C
            const bool mayPut = dragged_ != equipped_ && draggedItem_.type != 6 && draggedItem_.type != 0x1F7 &&
                                draggedItem_.type != 0x1F6 && draggedItem_.type != 1;

            if (!c || c->lootType() != 6 || 0x1D < typed || !mayPut) {
                full = typed == 0x1E;
                dim = lootType_.get();
            } else if (dragged_ == -1) {
                if (ai.MTH_FloatNullEpsilon(chestPulse_ - 1.0f) == 0)
                    chestPulse_ = ai.MTH_FloatBlend(chestPulse_, 1.0f, dt * 20.0f);
                else
                    chestPulse_ = 1.0f;
            } else {
                if (controller_ && controller_->zoneHeld(bagZoneBottom_)) {  // 0x10196F30
                    bottomTab_->visibleSet(true);  // 0x10098A80(1)
                    if (!chestDropNoticed_) {
                        chestDropNoticed_ = true;
                        notice(0xF);  // 0x101CF150
                    }
                }

                chestPulse_ = ai.MTH_FloatBlend(chestPulse_, chestPulseTarget_, dt * 10.0f);
            }
        } else {
            // The loot side: the loot type at alpha 1, the tabs hidden; with a drag and an empty slot,
            // the bag's pulse (+0x95C) toward its target at 10 a second (at most it) while held over
            // the bag's zone (+0x9D4: the top tab shown, the notice 0xF once, +0xA00), else back to 1
            // at 20 a second; the backpack type at 0.8 with no empty slot
            lootType_->alphaSetIfChanged(1.0f);
            hide(*topTab_);
            hide(*bottomTab_);
            if (dragged_ == -1 || emptySlots_ == 0) {
                if (ai.MTH_FloatNullEpsilon(bagPulse_ - 1.0f) == 0)
                    bagPulse_ = ai.MTH_FloatBlend(bagPulse_, 1.0f, dt * 20.0f);
                else
                    bagPulse_ = 1.0f;
            } else {
                if (controller_ && controller_->zoneHeld(bagZoneTop_)) {
                    topTab_->visibleSet(true);
                    if (!bagDropNoticed_) {
                        bagDropNoticed_ = true;
                        notice(0xF);
                    }
                }

                if (bagPulse_ <= bagPulseTarget_)
                    bagPulse_ = ai.MTH_FloatBlend(bagPulse_, bagPulseTarget_, dt * 10.0f);
                else
                    bagPulse_ = bagPulseTarget_;
            }

            full = emptySlots_ == 0;
            dim = backpackType_.get();
        }

        if (dim) dim->alphaSetIfChanged(full ? 0.8f : 1.0f);
        backpackType_->visibleSet(true);
        backpackType_->update(dt);

        // The sides' zones: the bag's pressed on the loot side goes to the slots' side, else the
        // chest's (the loot type's) pressed on the slots' side to the loot side (the notice 3 each)
        if (bagZoneTop_ != 0x80 && controller_) {
            if (controller_->zonePressed(bagZoneTop_) && lootRight_) {
                notice(3);
                lootRight_ = false;
            } else if (controller_->zonePressed(bagZoneBottom_) && !lootRight_) {  // 0x101CEFE0
                notice(3);
                lootRight_ = true;
            }
        }

        topTab_->update(dt);
        bottomTab_->update(dt);
        return;
    }

    if (backpackFrame_ != 3) {
        if (fire && manager_) fire->movieElementGotoFrame(kPlayer, manager_->backpackElement(), 3, false);
        backpackFrame_ = 3;
        backpackType_->alphaSetIfChanged(1.0f);
        backpackType_->visibleSet(true);
        hide(*topTab_);
        hide(*bottomTab_);
    }

    const APPQuestItems* q = manager_ ? manager_->questItems() : nullptr;
    if (q && q->has(0x216))
        frameSet(*backpackType_, 0xB);
    else if (q && q->has(0x215))
        frameSet(*backpackType_, 10);
    else
        frameSet(*backpackType_, 1);
    backpackType_->update(g_AIFunctionTable->TIME_GetDT());
    topTab_->update(g_AIFunctionTable->TIME_GetDT());
    bottomTab_->update(g_AIFunctionTable->TIME_GetDT());
}

}  // namespace Rabbids
