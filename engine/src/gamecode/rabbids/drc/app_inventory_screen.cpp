// rabbids::AppInventory's screen: HUD_COMMANDER (FIRe's player 2), its elements, their places and
// what they show. docs/gameplay/inventory.md 9.4. On PC the controller's touch is never pressed
// (0x10196270 runs for the GamePad's device type only), so nothing is ever dragged (+0x854 −1) and
// the touch zones' tests are false; the looting (+0x9C4) never starts (the containers aren't
// mirrored): those parts are noted, not mirrored.
#include <cstdio>

#include "rabbids/drc/app_inventory.h"
#include "rabbids/drc/app_quest_items.h"
#include "rabbids/gpe/loot/ai_interactive_object_callback.h"
#include "rabbids/hud/hud_bag_item.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

void event(const char* name, std::initializer_list<std::string> args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    fire->zd_EventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

// The element's frame without playing (0x10096440(frame, 0), the DLL's inline form)
void frameSet(zd_HudElement& e, i32 frame) {
    if (e.frame() != frame || (e.flags() & 4)) {
        e.frameSet(frame);
        e.flagsSet((e.flags() & ~4u) | 8u);
    }
}

// 0x10098A80(0) / (1), the DLL's inline forms: hidden, shown
void hide(zd_HudElement& e) {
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
            case 1: case 2: case 3: case 4: case 0xB: case 0xC: case 0xD: case 0xE: case 0xF: case 0x10:
            case 0x11: case 0x12: case 0x13: case 0x14: case 0x54: return true;
            default: return false;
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
            event("AddBagItemEvent", {"bag_" + n, "bagContent_" + n, "bagCount_" + n, "bagMax_" + n, "bagSelection_" + n, "0"});
            slotScreen_[size_t(i)].element = std::make_unique<zd_HudBagItem>("bag_" + n, "bagContent_" + n, "bagCount_" + n,
                                                                              "bagMax_" + n, "bagSelection_" + n, kPlayer);
            slotScreen_[size_t(i)].element->elementCreate();
            frameSet(*slotScreen_[size_t(i)].element, 2);
        }
        for (i32 i = 0; i < 32; i++) {
            std::snprintf(name, sizeof name, "Loot%d", i);
            const std::string n(name);
            event("AddBagItemEvent", {"bag_" + n, "bagContent_" + n, "bagCount_" + n, "bagMax_" + n, "bagSelection_" + n, "0"});
            zd_SlotScreen& l = lootScreen_[size_t(i)];
            l.element = std::make_unique<zd_HudBagItem>("bag_" + n, "bagContent_" + n, "bagCount_" + n, "bagMax_" + n,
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
        drag_ = std::make_unique<zd_HudBagItem>("dps_dragNdrop", "dps_dragNdrop_Icon", "dps_dragNdrop_Count", "dps_dragNdrop_Max",
                                                "dps_dragNdrop_Selection", kPlayer);
        drag_->elementCreate();
        elementsMade_ = true;
        elementsWait_ = 10;
        return false;
    }
    if (0 < elementsWait_) {
        elementsWait_--;
        return false;
    }
    for (zd_SlotScreen& s : slotScreen_)
        if (s.element) s.element->partsVisibleSet(false);
    for (zd_SlotScreen& l : lootScreen_)
        if (l.element) l.element->visibleSet(false);
    dragged_ = -1;
    // (+0x9AC: the time)
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire) {
        background_ = fire->zd_MovieElementCreate(kPlayer, "dps_background_inventory");
        trash_ = fire->zd_MovieElementCreate(kPlayer, "dps_trash");
        emptySlotsText_ = fire->zd_MovieElementCreate(kPlayer, "dps_inventory_empty_slots_number");
        lootableText_ = fire->zd_MovieElementCreate(kPlayer, "dps_inventory_lootable_obj_txt");
        lootableTitle_ = fire->zd_MovieElementCreate(kPlayer, "dps_lootable_backpack_title");
    }
    auto made = [](std::unique_ptr<zd_HudElement>& e, const char* id) {
        if (!e) e = std::make_unique<zd_HudElement>(id, kPlayer);
        e->elementCreate();
    };
    made(lootType_, "dps_inv_loot_type");
    made(backpackType_, "dps_inventory_backpack_type");
    made(scrollbar_, "dps_scrollbar");
    made(bottomTab_, "dps_loot_bottom_tab");
    made(topTab_, "dps_loot_top_tab");
    // The trash's place and size (vt+0x9C, vt+0x94). [I] The engine's interface has no getters for
    // them: they stay 0 (only the drag, never on PC, reads them)
    // (In the versus modes, 0x1010A540: [I] the campaign's)
    frameSet(*scrollbar_, 1);
    // (0x10201320: true)
    letterTimer_ = 0;
    return true;
}

void AppInventory::screenLayout(f32 dt) {
    // 0x101FCC40
    auto place = [&](std::array<zd_SlotScreen, 32>::value_type* entries, i32 n) {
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
    place(slotScreen_.data(), nbSlot_);
    place(lootScreen_.data(), lootCount_);
    // (Dragging: the dragged item's scale toward 1.2 and its place, +0x81C / +0x820: never on PC)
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
    zd_HudBagItem* e = slot < kSlots ? slotScreen_[size_t(slot)].element.get() : nullptr;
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
    // (0x101F89A0). ([I] With them, the empty slots' text "%ls %i" (+0x93C: the application's text
    // of +0x128, the chest's free entries or the empty slots, 0x101F91E0) isn't sent: +0x128 isn't
    // traced, T93)
    const char* position = "0";
    if (looting_) {
        const AI_InteractiveObjectCallback* c = lootContainer();
        if (lootRight_) position = "1";
        else if (c && c->lootType() == 6) position = "2";
    }
    event("setSlotPositionEvent", {position});
    // (+0xA00 / +0xA04 cleared without their touch zones: the GamePad's)
    // The holsters' (m_NbHolster: 0 in the data, so none)
    DRCManager* drc = manager_;
    const bool asked = drc && drc->askedIs(type_);  // 0x102ABF60(+0xC8)
    const bool showSlots = (on_ || asked) && !(looting_ && lootRight_);
    const f32 size = slotSize_ * 684.0f;
    for (i32 i = 0; i < nbSlot_; i++) {
        Slot& s = slots_[size_t(i)];
        zd_SlotScreen& ss = slotScreen_[size_t(i)];
        zd_HudBagItem* e = ss.element.get();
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
        e->positionSet((((ss.x + 0.32894737f) - xOffset_) - 0.00877193f) * 684.0f, ((yOffset_ + ss.y) - 0.00877193f) * 384.0f);
        e->sizeSet(size, size);
        bool selected = false;
        if (i == selection_) {
            if (!ss.sounded) {
                notice(8);  // 0x101CF150
                ss.sounded = true;
            }
            selected = true;
        } else {
            ss.sounded = false;
        }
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
        // Nothing dragged: the alpha 1 (flag 0x80)
        e->alphaSetIfChanged(1.0f);
        e->update(dt);
    }
    for (i32 i = nbSlot_; i < kSlots; i++) {
        zd_HudBagItem* e = slotScreen_[size_t(i)].element.get();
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
        zd_SlotScreen& l = lootScreen_[size_t(i)];
        zd_HudBagItem* e = l.element.get();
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
        e->positionSet((((l.x + 0.32894737f) - xOffset_) - 0.00877193f) * 684.0f, ((l.y + yOffset_) - 0.00877193f) * 384.0f);
        e->sizeSet(size, size);
        bool selected = false;
        if (i == lootSelection_) {
            if (!l.sounded) {
                notice(8);
                l.sounded = true;
            }
            selected = true;
        } else {
            l.sounded = false;
        }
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
    // Nothing dragged: the dragged item's content none, the item hidden
    if (drag_) {
        drag_->contentFrameSet(-1);
        hide(*drag_);
        drag_->update(dt);
    }
    // The trash: shown only while dragging (+0x920)
    trashShown_ = false;
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) fire->movieElementSetVisible(kPlayer, trash_, false);
    // The application's backpack element shown while on or asked (+0x92C stays 0)
    if ((on_ || asked) && drc)
        if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) fire->movieElementSetVisible(kPlayer, drc->backpackElement(), true);
    screenBackpackUpdate();  // 0x10200800
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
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
    if (looting_) {
        // Looting: the application's backpack element at frame 1 on the loot side, 2 on the slots'
        // (on a change, +0x9D0); the loot type shown at the container's m_lootPicto (2 without);
        // the backpack type's frame (11 big, 10 medium, 1 else; nothing dragged); the two tabs
        // hidden; on the slots' side the backpack type at alpha 1 and the loot type at 0.8 with a
        // full chest (30 typed), 1 else; on the loot side the loot type at alpha 1 and the backpack
        // type at 0.8 with no empty slot (+0x138), 1 else. [I] The lootable texts (+0x940, +0x944:
        // the players list's +0x1000 texts by the picto), the chest's blink (+0x964) and the touch
        // zones (+0x9D4) aren't mirrored (T93)
        const i32 frame = lootRight_ ? 1 : 2;
        if (backpackFrame_ != frame) {
            if (fire && manager_) fire->movieElementGotoFrame(kPlayer, manager_->backpackElement(), frame, false);
            backpackFrame_ = frame;
        }
        const AI_InteractiveObjectCallback* c = lootContainer();  // 0x101F6CA0
        lootType_->visibleSet(true);
        frameSet(*lootType_, c ? c->lootPicto() : 2);
        lootType_->update(g_AIFunctionTable->TIME_GetDT());
        const APPQuestItems* q = manager_ ? manager_->questItems() : nullptr;
        frameSet(*backpackType_, q && q->has(0x216) ? 0xB : q && q->has(0x215) ? 10 : 1);
        hide(*topTab_);
        hide(*bottomTab_);
        if (!lootRight_) {
            backpackType_->alphaSetIfChanged(1.0f);
            lootType_->alphaSetIfChanged(c && c->typedCount() == 30 ? 0.8f : 1.0f);
        } else {
            lootType_->alphaSetIfChanged(1.0f);
            backpackType_->alphaSetIfChanged(emptySlots_ == 0 ? 0.8f : 1.0f);
        }
        backpackType_->visibleSet(true);
        backpackType_->update(g_AIFunctionTable->TIME_GetDT());
        topTab_->update(g_AIFunctionTable->TIME_GetDT());
        bottomTab_->update(g_AIFunctionTable->TIME_GetDT());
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

}  // namespace rabbids
