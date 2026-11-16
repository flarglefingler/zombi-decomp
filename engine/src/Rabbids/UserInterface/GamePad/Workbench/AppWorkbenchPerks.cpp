// rabbids::APPWorkbench's kits and the upgrade: the four kits held (setAvailablePerkInInventoryEvent),
// the current weapon's statistics (setWeaponStatsEvent), the pick of a kit by the keys, the stick or
// the touch (the mouse), the popup's confirmation and the fit. docs/gameplay/workbench.md 4, 5.
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"

#include <bit>
#include <cmath>

#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids {

namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION

std::string number(i32 v) { return formatW(0x40, 0x3F, "%d", v); }  // (DAT_10319260 into 0x40)

// The players list's menu bank (DAT_103952F4 +0x1000's first), a file's entry, sub-entry 0
// (0x10010D10)
std::string menuText(i32 file, i32 rank) {
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = file;
    s.txdRank = rank;
    s.subRank = 0;

    return s.text();
}

// 0x1021E840: a kit's icon (the movie's frame)
i32 kitIcon(i32 type) {
    switch (type) {
        case 0x1C3:
            return 1;
        case 0x1C4:
            return 4;
        case 0x1C5:
            return 7;
        case 0x1C7:
            return 0xD;
        case 0x1C8:
            return 0x10;
        default:
            return 10;
    }
}

// 0x1021E750: a kit's name, the menu bank's file 7 entry 0xD (0x1C3), 0xE (0x1C4), 0x10 (0x1C7),
// 0xF (0x1C8), else "Weapon not localized"
std::string kitName(i32 type) {
    switch (type) {
        case 0x1C3:
            return menuText(7, 0xD);
        case 0x1C4:
            return menuText(7, 0xE);
        case 0x1C7:
            return menuText(7, 0x10);
        case 0x1C8:
            return menuText(7, 0xF);
        default:
            return "Weapon not localized";
    }
}

// 0x1021EA60: a weapon type's name, the menu bank's file 0 entry, else "Weapon not localized"
std::string weaponName(i32 type) {
    i32 rank;
    switch (type) {
        case 1:
            rank = 0x3B;
            break;
        case 2:
            rank = 0x41;
            break;
        case 4:
            rank = 2;
            break;
        case 0xB:
            rank = 0x45;
            break;
        case 0xC:
            rank = 0x44;
            break;
        case 0xD:
            rank = 0x3A;
            break;
        case 0xE:
            rank = 0x3C;
            break;
        case 0xF:
            rank = 0x42;
            break;
        case 0x10:
            rank = 0x43;
            break;
        case 0x11:
            rank = 0x40;
            break;
        case 0x12:
            rank = 0x3F;
            break;
        case 0x13:
            rank = 0x3D;
            break;
        case 0x14:
            rank = 0x3E;
            break;
        default:
            return "Weapon not localized";
    }

    return menuText(0, rank);
}

// 0x1021E8B0: a weapon type's picture (the movie's frame; + 0xD when not held, 0x10220200)
i32 weaponIcon(i32 type) {
    switch (type) {
        case 1:
            return 3;
        case 2:
            return 4;
        case 4:
            return 8;
        case 0xB:
            return 0xC;
        case 0xC:
            return 9;
        case 0xD:
            return 1;
        case 0xE:
            return 2;
        case 0xF:
            return 7;
        case 0x10:
            return 5;
        case 0x11:
            return 6;
        case 0x12:
            return 0xD;
        case 0x13:
            return 10;
        default:
            return 0xB;
    }
}

f32 hexf(u32 v) { return std::bit_cast<f32>(v); }

}  // namespace

bool APPWorkbench::kitAvailable(const Kit& k) const {
    // 0x1021F2F0's and 0x102217C0's: the current weapon's state of the kit's perk available (1) or
    // being fitted (4), and the weapon held (0x101F7B80)
    if (size_t(current_) >= weapons_.size()) return false;
    const Weapon& w = weapons_[size_t(current_)];
    const i32 s = stateOf(w, perkOfKit(k.type));

    return (s == 1 || s == 4) && inventory_ && inventory_->holds(w.type);
}

void APPWorkbench::kitZonesRemove() {
    // 0x1021E270: the kits taken off from the last, each one's zone freed
    PlayerManager* in = controller_;
    while (!kits_.empty()) {
        if (kits_.back().zone != 0x80 && in) in->zoneRemove(kits_.back().zone);  // 0x10196BE0
        kits_.pop_back();
    }
}

void APPWorkbench::kitsMake() {
    // 0x1021F2F0: the four kits (fire power, firing speed, precision, clip capacity) with their icon,
    // the quest items' count (0x10210B30 on +0xE8), whether available and their zone (0x1021E5D0,
    // 0x10196AF0); ([I] without the quest items' application, the DLL reads a null one: 0 here)
    kitZonesRemove();
    PlayerManager* in = controller_;

    // 0x1021E5D0's rectangles: x from 0x3F080000 / 0x3F14CCCD / 0x3F21CAC1 / 0x3F2E978D to
    // 0x3F1232F4 / 0x3F1EFFC1 / 0x3F2C0831 / 0x3F38CE70, y 0.65 to 0x3F382A99
    struct Def {
        i32 type;
        u32 x0, x1;
    };

    static constexpr Def kDefs[4] = {{0x1C3, 0x3F080000, 0x3F1232F4},
                                     {0x1C4, 0x3F14CCCD, 0x3F1EFFC1},
                                     {0x1C8, 0x3F21CAC1, 0x3F2C0831},
                                     {0x1C7, 0x3F2E978D, 0x3F38CE70}};

    for (i32 i = 0; i < 4; i++) {
        Kit k;
        k.index = i + 1;
        k.type = kDefs[i].type;
        k.icon = kitIcon(k.type);
        k.count = questItems_ ? questItems_->count(k.type) : 0;
        k.available = kitAvailable(k);
        if (in) k.zone = in->zoneAdd(hexf(kDefs[i].x0), 0.65f, hexf(kDefs[i].x1), hexf(0x3F382A99));
        kits_.push_back(k);
    }
}

void APPWorkbench::kitSend(const Kit& k) const {
    // 0x1021F7D0: setAvailablePerkInInventoryEvent(its index, icon, state: 2 the selected one (+0x1F8
    // + 1), else 1 available or 0, count, name), the numbers "%d"
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    const i32 state = k.index == kitSelected_ + 1 ? 2 : k.available ? 1 : 0;
    const std::string a[5] = {number(k.index), number(k.icon), number(state), number(k.count), kitName(k.type)};
    const char* argv[5] = {a[0].c_str(), a[1].c_str(), a[2].c_str(), a[3].c_str(), a[4].c_str()};

    fire->eventCall(kPlayer, "setAvailablePerkInInventoryEvent", 5, argv);  // vt+0xC
}

void APPWorkbench::statsSend() const {
    // 0x10220200: setWeaponStatsEvent: the current weapon's name (0x1021EA60), its picture (+ 0xD
    // when not held), then for the fire power, the firing speed, the precision and the capacity its
    // state ("%d"), the figure now (0x10054AC0) and with the perk (0x10059530) ("%ls" into 0x40
    // characters each), and the scope's and the silencer's yes / no
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || size_t(current_) >= weapons_.size()) return;
    const Weapon& w = weapons_[size_t(current_)];
    const WeaponStats& s = w.weapon;
    auto cut = [](std::string t) {
        if (t.size() > 0x3F) t.resize(0x3F);
        return t;
    };

    const i32 icon = (inventory_ && inventory_->holds(w.type) ? 0 : 0xD) + weaponIcon(w.type);
    const std::string a[16] = {weaponName(w.type),  number(icon),        number(w.states[0]), cut(s.statText(0)),
                               cut(s.perkText(0)),  number(w.states[1]), cut(s.statText(1)),  cut(s.perkText(1)),
                               number(w.states[2]), cut(s.statText(3)),  cut(s.perkText(3)),  number(w.states[3]),
                               cut(s.statText(2)),  cut(s.perkText(2)),  cut(s.statText(4)),  cut(s.statText(5))};
    const char* argv[16];

    for (size_t i = 0; i < 16; i++) argv[i] = a[i].c_str();
    fire->eventCall(kPlayer, "setWeaponStatsEvent", 16, argv);
}

void APPWorkbench::fittingRefresh() {
    // 0x10222420: every available kit's perk on the current weapon back to 1; the selected kit's
    // (+0x1F8) to 4 (being fitted: its figure shown) when it has a count or the popup is up, and
    // it's available
    if (size_t(current_) >= weapons_.size()) return;
    Weapon& w = weapons_[size_t(current_)];
    for (const Kit& k : kits_)
        if (k.available)
            if (i32* s = stateOf(w, perkOfKit(k.type))) *s = 1;
    if (size_t(kitSelected_) >= kits_.size()) return;
    const Kit& sel = kits_[size_t(kitSelected_)];
    if ((sel.count != 0 || popup_) && sel.available)
        if (i32* s = stateOf(w, perkOfKit(sel.type))) *s = 4;
}

void APPWorkbench::fit() {
    // 0x1021E310: for each perk being fitted (4) on the current weapon, in the order fire power,
    // firing speed, precision, clip capacity: the game player's bit (0x10199E40), the listed weapon's
    // and the weapon in hand's (of its type) perk on (0x10054460(perk, 1)), the kit taken from the
    // inventory (0x101F4450(type, 1): the quest items'), the state 3 and both refreshes (+0x178 0x101);
    // the capacity's also gives the type's slots the new capacity (0x101FF700); then the pass on both
    // (0x10054F80)
    if (size_t(current_) >= weapons_.size()) return;
    Weapon_Entity* hand = weaponInHandOfCurrent();
    Weapon& w = weapons_[size_t(current_)];
    static constexpr struct {
        i32 perk, kit;
    } kOrder[4] = {{0, 0x1C3}, {1, 0x1C4}, {3, 0x1C8}, {2, 0x1C7}};
    for (const auto& o : kOrder) {
        i32* s = stateOf(w, o.perk);
        if (*s != 4) continue;
        if (player_) player_->perkSet(w.type, u32(o.perk));  // 0x10199E40
        w.weapon.perkSet(u32(o.perk), true);
        if (hand) hand->perkSet(u32(o.perk), true);
        if (inventory_) inventory_->take(o.kit, 1);  // 0x101F4450
        if (o.perk == 2 && inventory_) inventory_->capacityRefresh(w.type);  // 0x101FF700
        *s = 3;
        statsRefresh_ = kitsRefresh_ = true;
    }

    // (0x10054F80 on the listed weapon: its texts read the bits; on the weapon in hand)
    if (hand) hand->perksPass();
}

void APPWorkbench::popupNo() {
    // 0x1021F250: the popup at frame 8, played; closed (+0x190 0, +0x191 1); the manager's sound 0x1C;
    // the selected kit's count back (+1); both refreshes
    popupEl_->framePlaySet(8, true);
    popup_ = false;
    popupClosed_ = true;
    if (manager_) manager_->soundPlay(0x1C);  // 0x102ABF90
    if (size_t(kitSelected_) < kits_.size()) kits_[size_t(kitSelected_)].count += 1;
    statsRefresh_ = kitsRefresh_ = true;
}

void APPWorkbench::popupYes() {
    // 0x1021F2B0: the popup at frame 8, played; closed; the sound 0x1C; the fit (0x1021E310)
    popupEl_->framePlaySet(8, true);
    popup_ = false;
    popupClosed_ = true;
    if (manager_) manager_->soundPlay(0x1C);
    fit();
}

void APPWorkbench::kitPick(size_t i) {
    // 0x102217C0's pick of kit i (the touch's and E's): the current weapon's state of its perk 4
    // (0x102201B0), its count one less, its line sent, both refreshes, the popup up at frame 2 played
    // (0x10096440(2, 1)), the manager's sound 0x1D, the choice yes
    Kit& k = kits_[i];
    if (i32* s = stateOf(weapons_[size_t(current_)], perkOfKit(k.type))) *s = 4;
    k.count -= 1;
    kitSend(k);
    statsRefresh_ = kitsRefresh_ = true;
    popup_ = true;
    popupEl_->framePlaySet(2, true);
    if (manager_) manager_->soundPlay(0x1D);
    popupChoice_ = 0;
}

void APPWorkbench::kitsInput(f32 dt) {
    // 0x102217C0
    PlayerManager* in = controller_;
    if (!player_ || !in) return;
    if (popup_) {
        popupInput();
        return;
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // A touch pressed this frame (+0x33A8's 8: on PC the left mouse button) on an available kit's zone
    // with a count, the current weapon held: that kit picked and selected
    if (in->touchFlags() & 8) {
        for (size_t i = 0; i < kits_.size(); i++) {
            const Kit& k = kits_[i];
            if (k.zone < 0x80 && in->zonePressed(k.zone) && k.available && 0 < k.count && inventory_ &&
                size_t(current_) < weapons_.size() && inventory_->holds(weapons_[size_t(current_)].type)) {
                kitPick(i);
                kitSelected_ = i32(i);
            }
        }
    }

    buttons_[0].element->framePlaySet(1, false);  // (+0x140)

    // The close: Q (0x119 in the menus' set: its binding held and changed, with the pad's slot and
    // the game manager's 0x10288D60), Escape just pressed (IO_KeyboardKeyJustPressed(0x1B)), the close
    // button (the manager's 0x102ABEA0(0, 0))
    if (in->menuPressed(0x119) || ai.IO_KeyboardKeyJustPressed(0x1B) != 0) closeAsked_ = true;
    if (manager_ && manager_->buttonReleased(0, 0)) closeAsked_ = true;

    // The left stick (action 0x110, with the menus' keys over it: A / D) past 0.8, 20 after the last
    // move (its wait blended to 50 at 3 a second): the selected kit one to the right past x 0.7, to the
    // left below −0.7, 0..3; a change: every kit's line, the sound 0xE (0x101CF150), the statistics'
    // refresh
    kitStick_ = ai.MTH_FloatBlend(kitStick_, 50.0f, ai.TIME_GetDT() * 3.0f);
    Gear::Vec3 v;
    if (player_->pad != -1 && in->menuStick(&v)) {
        const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);  // (SQRTPS)
        if (0.8f < l && 20.0f < kitStick_) {
            i32 k = kitSelected_;
            if (0.7f < v.x)
                k++;
            else if (v.x < -0.7f)
                k--;
            k = k < 4 ? (k < 0 ? 0 : k) : 3;
            if (k != kitSelected_) {
                kitSelected_ = k;
                kitStick_ = 0;
                for (const Kit& kit : kits_) kitSend(kit);
                notice(0xE);
                statsRefresh_ = true;
            }
        }
    }

    // E (0x103 in the menus' set): the selected kit picked when it has a count and is available
    if (in->menuPressed(0x103) && size_t(kitSelected_) < kits_.size()) {
        const Kit& k = kits_[size_t(kitSelected_)];
        if (0 < k.count && k.available) kitPick(size_t(kitSelected_));
    }

    (void)dt;
    if (kitsRefresh_) {
        // Each kit's availability again (the current weapon's state 1 or 4, the weapon held), its line
        kitsRefresh_ = false;
        for (Kit& k : kits_) {
            k.available = kitAvailable(k);
            kitSend(k);
        }
    }

    if (statsRefresh_) {
        statsRefresh_ = false;
        fittingRefresh();  // 0x10222420
        statsSend();       // 0x10220200
    }
}

void APPWorkbench::popupInput() {
    // 0x102217C0's popup part. A touch pressed this frame on the screen's zone (+0x19C): on the yes
    // button (285..395 × 254..288 of the GamePad's 854 × 480) yes, on the no button (460..570 ×
    // 254..288) no. Else: the stick moves the choice (0, 1) as it moves the kits (its own wait,
    // +0x198), E confirms the choice, Escape says no
    PlayerManager* in = controller_;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (in->zonePressed(popupZone_)) {
        const Gear::Vec3 p = in->touchScreen();  // 0x10196D20
        const bool row = 254.0f / 480.0f < p.y && p.y < 288.0f / 480.0f;
        if (285.0f / 854.0f < p.x && p.x < 395.0f / 854.0f && row) {
            popupYes();
            return;
        }

        if (460.0f / 854.0f < p.x && p.x < 570.0f / 854.0f && row) popupNo();
        return;
    }

    popupStick_ = ai.MTH_FloatBlend(popupStick_, 50.0f, ai.TIME_GetDT() * 3.0f);
    Gear::Vec3 v;
    if (player_->pad != -1 && in->menuStick(&v)) {
        const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (0.8f < l && 20.0f < popupStick_) {
            i32 c = popupChoice_;
            if (0.7f < v.x)
                c++;
            else if (v.x < -0.7f)
                c--;
            c = c < 2 ? (c < 0 ? 0 : c) : 1;
            if (c != popupChoice_) {
                popupStick_ = 0;
                popupChoice_ = c;
                notice(0xE);
            }
        }
    }

    if (in->menuPressed(0x103)) {
        if (popupChoice_ == 0)
            popupYes();
        else
            popupNo();

        return;
    }

    if (ai.IO_KeyboardKeyJustPressed(0x1B) != 0) popupNo();
}

}  // namespace Rabbids
