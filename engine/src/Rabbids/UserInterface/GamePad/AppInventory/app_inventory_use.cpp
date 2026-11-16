// rabbids::AppInventory's use of a slot (0x101F8B30): what E on the screen's selection and the
// game's quick-slot keys do (docs/gameplay/inventory.md 9.4). The game flags' bit 6 (the versus
// modes) is taken as 0, the campaign's (docs/deviations.md T18).
#include <bit>

#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"

#include "Rabbids/Behaviours/Player/behaviour_weapon_switch.h"
#include "Rabbids/Math/curves.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/random.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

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

}  // namespace rabbids
