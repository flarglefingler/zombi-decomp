// rabbids::APPWorkbench's kits and the upgrade: the four kits held (setAvailablePerkInInventoryEvent),
// the current weapon's statistics (setWeaponStatsEvent), the pick of a kit by the keys, the stick or
// the touch (the mouse), the popup's confirmation and the fit. docs/gameplay/workbench.md 4, 5.
// The kits are the quest items 0x1C3 (fire power), 0x1C4 (firing speed), 0x1C8 (precision) and 0x1C7 (clip capacity);
// a weapon's perk is in one of four states (1 available, 2 can't, 3 on, 4 being fitted). This file holds the text and
// picture tables of the screen (a kit's and a weapon's name and icon), the kits' set-up and lines, the statistics'
// line, the fitting's refresh and the fit itself, the popup's yes and no, and the input of the kits and the popup
// (0x102217C0). The class itself, its carousel and its screen are in APPWorkbench.cpp.
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"

#include <bit>
#include <cmath>

#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids {

namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION

// The numbers' text buffer for formatW (size, count: DAT_10319260 into 0x40)
constexpr size_t kNumberBufferSize = 0x40;
constexpr size_t kNumberBufferCount = 0x3F;

// The players list's menu bank files of the names (0x10010D10 with the file's entry): the weapons' (file 0) and the
// kits' (file 7)
constexpr i32 kWeaponNameFile = 0;
constexpr i32 kKitNameFile = 7;

// The kits (the quest items' types: 0x1021E6E0 maps a kit to its perk)
constexpr i32 kKitFirePower = 0x1C3;
constexpr i32 kKitFiringSpeed = 0x1C4;
constexpr i32 kKitScope = 0x1C5;  // no workbench offers it; its icon is in the table
constexpr i32 kKitCapacity = 0x1C7;
constexpr i32 kKitPrecision = 0x1C8;

// The perks' indexes in the weapon's statistics (WeaponStats::statText / perkText / perkSet); the weapon's states are
// in the order fire power, firing speed, precision, capacity: the perks 0, 1, 3, 2
constexpr i32 kPerkFirePower = 0;
constexpr i32 kPerkFiringSpeed = 1;
constexpr i32 kPerkCapacity = 2;
constexpr i32 kPerkPrecision = 3;
constexpr i32 kPerkScope = 4;
constexpr i32 kPerkSilencer = 5;

// The states of a weapon's perk (Weapon::states): 1 available, 2 the weapon can't have it, 3 on, 4 being fitted
constexpr i32 kStateAvailable = 1;
constexpr i32 kStateOn = 3;
constexpr i32 kStateFitting = 4;

// The state of a kit's line (setAvailablePerkInInventoryEvent): the selected one, an available one, an unavailable one
constexpr i32 kKitLineSelected = 2;
constexpr i32 kKitLineAvailable = 1;
constexpr i32 kKitLineUnavailable = 0;

// How many kits the screen has (0x1021F2F0): fire power, firing speed, precision, clip capacity
constexpr i32 kKitCount = 4;

// The kits' icons (0x1021E840: the movie's frames); the default is for the other types
constexpr i32 kKitIconFirePower = 1;
constexpr i32 kKitIconFiringSpeed = 4;
constexpr i32 kKitIconScope = 7;
constexpr i32 kKitIconCapacity = 0xD;
constexpr i32 kKitIconPrecision = 0x10;
constexpr i32 kKitIconOther = 10;

// The menu bank's file 7 entries of the kits' names (0x1021E750)
constexpr i32 kKitNameFirePower = 0xD;
constexpr i32 kKitNameFiringSpeed = 0xE;
constexpr i32 kKitNameCapacity = 0x10;
constexpr i32 kKitNamePrecision = 0xF;

// The weapon types (the inventory's item types of the guns, docs/gameplay/inventory.md): the type 3, the sniper's,
// has no name or picture in the tables, and the SA80A2 (0x14) has a name but no picture
constexpr i32 kWeaponHandgun = 1;
constexpr i32 kWeaponShotgun = 2;
constexpr i32 kWeaponCrossbow = 4;
constexpr i32 kWeaponUmp45 = 0xB;
constexpr i32 kWeaponMp5 = 0xC;
constexpr i32 kWeaponDesertEagle = 0xD;
constexpr i32 kWeaponP226 = 0xE;
constexpr i32 kWeaponDoubleBarrelled = 0xF;
constexpr i32 kWeaponBenelliM4 = 0x10;
constexpr i32 kWeaponLeeEnfield = 0x11;
constexpr i32 kWeaponRemington770 = 0x12;
constexpr i32 kWeaponAk47 = 0x13;
constexpr i32 kWeaponSa80a2 = 0x14;

// The menu bank's file 0 entries of the weapons' names (0x1021EA60)
constexpr i32 kNameHandgun = 0x3B;
constexpr i32 kNameShotgun = 0x41;
constexpr i32 kNameCrossbow = 2;
constexpr i32 kNameUmp45 = 0x45;
constexpr i32 kNameMp5 = 0x44;
constexpr i32 kNameDesertEagle = 0x3A;
constexpr i32 kNameP226 = 0x3C;
constexpr i32 kNameDoubleBarrelled = 0x42;
constexpr i32 kNameBenelliM4 = 0x43;
constexpr i32 kNameLeeEnfield = 0x40;
constexpr i32 kNameRemington770 = 0x3F;
constexpr i32 kNameAk47 = 0x3D;
constexpr i32 kNameSa80a2 = 0x3E;

// The weapons' pictures (0x1021E8B0: the movie's frames), and what a weapon not held adds (0x10220200)
constexpr i32 kFrameHandgun = 3;
constexpr i32 kFrameShotgun = 4;
constexpr i32 kFrameCrossbow = 8;
constexpr i32 kFrameUmp45 = 0xC;
constexpr i32 kFrameMp5 = 9;
constexpr i32 kFrameDesertEagle = 1;
constexpr i32 kFrameP226 = 2;
constexpr i32 kFrameDoubleBarrelled = 7;
constexpr i32 kFrameBenelliM4 = 5;
constexpr i32 kFrameLeeEnfield = 6;
constexpr i32 kFrameRemington770 = 0xD;
constexpr i32 kFrameAk47 = 10;
constexpr i32 kFrameOther = 0xB;
constexpr i32 kFrameNotHeldOffset = 0xD;

// setWeaponStatsEvent's and setAvailablePerkInInventoryEvent's argument counts, and the length a figure's text is cut
// to (0x40 characters each, "%ls")
constexpr size_t kStatsArguments = 16;
constexpr size_t kKitArguments = 5;
constexpr size_t kFigureTextLength = 0x3F;

// The kits' touch zones (0x1021E5D0): y from 0.65 to the float with these bits (the kits' x are in the table below)
constexpr f32 kKitZoneTop = 0.65f;
constexpr u32 kKitZoneBottomBits = 0x3F382A99;

// The controller's touch flag of a touch pressed this frame (+0x33A8's 8: on PC the left mouse button)
constexpr u32 kTouchPressed = 8;

// The menus' action ids of Q (close) and E (pick or confirm) and Escape's virtual-key code (0x102217C0)
constexpr u32 kMenuActionClose = 0x119;
constexpr u32 kMenuActionPick = 0x103;
constexpr i64 kKeyEscape = 0x1B;

// The manager's sounds of the popup closing and opening, and the notice of a move (0x1021F250, 0x102217C0, 0x101CF150)
constexpr i32 kSoundPopupClose = 0x1C;
constexpr i32 kSoundPopupOpen = 0x1D;
constexpr i32 kNoticeMove = 0xE;

// The popup's frames (framePlaySet): up (0x10096440(2, 1)) and closed (8)
constexpr i32 kPopupFrameUp = 2;
constexpr i32 kPopupFrameClosed = 8;

// The popup's choices: yes and no
constexpr i32 kChoiceYes = 0;
constexpr i32 kChoiceNo = 1;
constexpr i32 kChoiceCount = 2;

// The stick's move of the selection (0x102217C0): pushed past this length, the wait (blended to its maximum at this
// rate a second) past this, the x past this to either side
constexpr f32 kStickLength = 0.8f;
constexpr f32 kStickWaitMaximum = 50.0f;
constexpr f32 kStickWaitRate = 3.0f;
constexpr f32 kStickWaitReady = 20.0f;
constexpr f32 kStickSide = 0.7f;

// The popup's buttons on the GamePad's 854 x 480 screen, in pixels (0x102217C0): yes 285..395, no 460..570, both
// 254..288 high
constexpr f32 kPadWidth = 854.0f;
constexpr f32 kPadHeight = 480.0f;
constexpr f32 kYesLeft = 285.0f;
constexpr f32 kYesRight = 395.0f;
constexpr f32 kNoLeft = 460.0f;
constexpr f32 kNoRight = 570.0f;
constexpr f32 kButtonTop = 254.0f;
constexpr f32 kButtonBottom = 288.0f;

std::string number(i32 value) { return formatW(kNumberBufferSize, kNumberBufferCount, "%d", value); }

// The players list's menu bank (DAT_103952F4 +0x1000's first), a file's entry, sub-entry 0
// (0x10010D10)
std::string menuText(i32 file, i32 rank) {
    const PlayerManager* playerManager = PlayerManager::instance();
    StringStruct text;
    text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    text.txtRank = file;
    text.txdRank = rank;
    text.subRank = 0;

    return text.text();
}

// 0x1021E840: a kit's icon (the movie's frame)
i32 kitIcon(i32 type) {
    switch (type) {
        case kKitFirePower:
            return kKitIconFirePower;
        case kKitFiringSpeed:
            return kKitIconFiringSpeed;
        case kKitScope:
            return kKitIconScope;
        case kKitCapacity:
            return kKitIconCapacity;
        case kKitPrecision:
            return kKitIconPrecision;
        default:
            return kKitIconOther;
    }
}

// 0x1021E750: a kit's name, the menu bank's file 7 entry 0xD (0x1C3), 0xE (0x1C4), 0x10 (0x1C7),
// 0xF (0x1C8), else "Weapon not localized"
std::string kitName(i32 type) {
    switch (type) {
        case kKitFirePower:
            return menuText(kKitNameFile, kKitNameFirePower);
        case kKitFiringSpeed:
            return menuText(kKitNameFile, kKitNameFiringSpeed);
        case kKitCapacity:
            return menuText(kKitNameFile, kKitNameCapacity);
        case kKitPrecision:
            return menuText(kKitNameFile, kKitNamePrecision);
        default:
            return "Weapon not localized";
    }
}

// 0x1021EA60: a weapon type's name, the menu bank's file 0 entry, else "Weapon not localized"
std::string weaponName(i32 type) {
    i32 rank;
    switch (type) {
        case kWeaponHandgun:
            rank = kNameHandgun;
            break;
        case kWeaponShotgun:
            rank = kNameShotgun;
            break;
        case kWeaponCrossbow:
            rank = kNameCrossbow;
            break;
        case kWeaponUmp45:
            rank = kNameUmp45;
            break;
        case kWeaponMp5:
            rank = kNameMp5;
            break;
        case kWeaponDesertEagle:
            rank = kNameDesertEagle;
            break;
        case kWeaponP226:
            rank = kNameP226;
            break;
        case kWeaponDoubleBarrelled:
            rank = kNameDoubleBarrelled;
            break;
        case kWeaponBenelliM4:
            rank = kNameBenelliM4;
            break;
        case kWeaponLeeEnfield:
            rank = kNameLeeEnfield;
            break;
        case kWeaponRemington770:
            rank = kNameRemington770;
            break;
        case kWeaponAk47:
            rank = kNameAk47;
            break;
        case kWeaponSa80a2:
            rank = kNameSa80a2;
            break;
        default:
            return "Weapon not localized";
    }

    return menuText(kWeaponNameFile, rank);
}

// 0x1021E8B0: a weapon type's picture (the movie's frame; + 0xD when not held, 0x10220200)
i32 weaponIcon(i32 type) {
    switch (type) {
        case kWeaponHandgun:
            return kFrameHandgun;
        case kWeaponShotgun:
            return kFrameShotgun;
        case kWeaponCrossbow:
            return kFrameCrossbow;
        case kWeaponUmp45:
            return kFrameUmp45;
        case kWeaponMp5:
            return kFrameMp5;
        case kWeaponDesertEagle:
            return kFrameDesertEagle;
        case kWeaponP226:
            return kFrameP226;
        case kWeaponDoubleBarrelled:
            return kFrameDoubleBarrelled;
        case kWeaponBenelliM4:
            return kFrameBenelliM4;
        case kWeaponLeeEnfield:
            return kFrameLeeEnfield;
        case kWeaponRemington770:
            return kFrameRemington770;
        case kWeaponAk47:
            return kFrameAk47;
        default:
            return kFrameOther;
    }
}

f32 floatFromBits(u32 bits) { return std::bit_cast<f32>(bits); }

}  // namespace

bool APPWorkbench::kitAvailable(const Kit& kit) const {
    // 0x1021F2F0's and 0x102217C0's: the current weapon's state of the kit's perk available (1) or
    // being fitted (4), and the weapon held (0x101F7B80)
    if (size_t(current_) >= weapons_.size()) return false;

    const Weapon& weapon = weapons_[size_t(current_)];
    const i32 state = stateOf(weapon, perkOfKit(kit.type));

    return (state == kStateAvailable || state == kStateFitting) && inventory_ && inventory_->holds(weapon.type);
}

void APPWorkbench::kitZonesRemove() {
    // 0x1021E270: the kits taken off from the last, each one's zone freed
    PlayerManager* controller = controller_;
    while (!kits_.empty()) {
        // 0x10196BE0
        if (kits_.back().zone != PlayerManager::kZones && controller) controller->zoneRemove(kits_.back().zone);
        kits_.pop_back();
    }
}

void APPWorkbench::kitsMake() {
    // 0x1021F2F0: the four kits (fire power, firing speed, precision, clip capacity) with their icon,
    // the quest items' count (0x10210B30 on +0xE8), whether available and their zone (0x1021E5D0,
    // 0x10196AF0); ([I] without the quest items' application, the DLL reads a null one: 0 here)
    kitZonesRemove();
    PlayerManager* controller = controller_;

    // 0x1021E5D0's rectangles: x from 0x3F080000 / 0x3F14CCCD / 0x3F21CAC1 / 0x3F2E978D to
    // 0x3F1232F4 / 0x3F1EFFC1 / 0x3F2C0831 / 0x3F38CE70, y 0.65 to 0x3F382A99
    struct KitDefinition {
        i32 type;
        u32 leftBits, rightBits;  // the zone's x range, as the floats' bits
    };

    // rows: type, left, right (the kits in the order of the screen)
    static constexpr KitDefinition kDefinitions[kKitCount] = {{kKitFirePower, 0x3F080000, 0x3F1232F4},
                                                              {kKitFiringSpeed, 0x3F14CCCD, 0x3F1EFFC1},
                                                              {kKitPrecision, 0x3F21CAC1, 0x3F2C0831},
                                                              {kKitCapacity, 0x3F2E978D, 0x3F38CE70}};

    for (i32 i = 0; i < kKitCount; i++) {
        Kit kit;
        kit.index = i + 1;
        kit.type = kDefinitions[i].type;
        kit.icon = kitIcon(kit.type);
        kit.count = questItems_ ? questItems_->count(kit.type) : 0;
        kit.available = kitAvailable(kit);
        if (controller)
            kit.zone = controller->zoneAdd(floatFromBits(kDefinitions[i].leftBits), kKitZoneTop,
                                           floatFromBits(kDefinitions[i].rightBits), floatFromBits(kKitZoneBottomBits));
        kits_.push_back(kit);
    }
}

void APPWorkbench::kitSend(const Kit& kit) const {
    // 0x1021F7D0: setAvailablePerkInInventoryEvent(its index, icon, state: 2 the selected one (+0x1F8
    // + 1), else 1 available or 0, count, name), the numbers "%d"
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;

    i32 state = kKitLineUnavailable;
    if (kit.index == kitSelected_ + 1)
        state = kKitLineSelected;
    else if (kit.available)
        state = kKitLineAvailable;

    const std::string arguments[kKitArguments] = {number(kit.index), number(kit.icon), number(state), number(kit.count),
                                                  kitName(kit.type)};
    const char* argumentPointers[kKitArguments] = {arguments[0].c_str(), arguments[1].c_str(), arguments[2].c_str(),
                                                   arguments[3].c_str(), arguments[4].c_str()};

    fire->eventCall(kPlayer, "setAvailablePerkInInventoryEvent", kKitArguments, argumentPointers);  // vt+0xC
}

void APPWorkbench::statsSend() const {
    // 0x10220200: setWeaponStatsEvent: the current weapon's name (0x1021EA60), its picture (+ 0xD
    // when not held), then for the fire power, the firing speed, the precision and the capacity its
    // state ("%d"), the figure now (0x10054AC0) and with the perk (0x10059530) ("%ls" into 0x40
    // characters each), and the scope's and the silencer's yes / no
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || size_t(current_) >= weapons_.size()) return;

    const Weapon& weapon = weapons_[size_t(current_)];
    const WeaponStats& stats = weapon.weapon;
    auto cut = [](std::string text) {
        if (text.size() > kFigureTextLength) text.resize(kFigureTextLength);
        return text;
    };

    const i32 icon = (inventory_ && inventory_->holds(weapon.type) ? 0 : kFrameNotHeldOffset) + weaponIcon(weapon.type);

    // The arguments: the name and the picture; then, for each of the fire power, the firing speed, the precision and
    // the capacity, its state, the figure now and the figure with the perk (the weapon's states 0..3 and the perks
    // 0, 1, 3, 2); then the scope's and the silencer's yes / no
    const std::string arguments[kStatsArguments] = {weaponName(weapon.type),
                                                    number(icon),
                                                    number(weapon.states[0]),
                                                    cut(stats.statText(kPerkFirePower)),
                                                    cut(stats.perkText(kPerkFirePower)),
                                                    number(weapon.states[1]),
                                                    cut(stats.statText(kPerkFiringSpeed)),
                                                    cut(stats.perkText(kPerkFiringSpeed)),
                                                    number(weapon.states[2]),
                                                    cut(stats.statText(kPerkPrecision)),
                                                    cut(stats.perkText(kPerkPrecision)),
                                                    number(weapon.states[3]),
                                                    cut(stats.statText(kPerkCapacity)),
                                                    cut(stats.perkText(kPerkCapacity)),
                                                    cut(stats.statText(kPerkScope)),
                                                    cut(stats.statText(kPerkSilencer))};
    const char* argumentPointers[kStatsArguments];

    for (size_t i = 0; i < kStatsArguments; i++) argumentPointers[i] = arguments[i].c_str();
    fire->eventCall(kPlayer, "setWeaponStatsEvent", kStatsArguments, argumentPointers);
}

void APPWorkbench::fittingRefresh() {
    // 0x10222420: every available kit's perk on the current weapon back to 1; the selected kit's
    // (+0x1F8) to 4 (being fitted: its figure shown) when it has a count or the popup is up, and
    // it's available
    if (size_t(current_) >= weapons_.size()) return;

    Weapon& weapon = weapons_[size_t(current_)];
    for (const Kit& kit : kits_)
        if (kit.available)
            if (i32* state = stateOf(weapon, perkOfKit(kit.type))) *state = kStateAvailable;
    if (size_t(kitSelected_) >= kits_.size()) return;

    const Kit& selected = kits_[size_t(kitSelected_)];
    if ((selected.count != 0 || popup_) && selected.available)
        if (i32* state = stateOf(weapon, perkOfKit(selected.type))) *state = kStateFitting;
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
    Weapon& weapon = weapons_[size_t(current_)];

    // rows: perk, kit (the fitting's order)
    static constexpr struct {
        i32 perk, kit;
    } kFitOrder[kKitCount] = {{kPerkFirePower, kKitFirePower},
                              {kPerkFiringSpeed, kKitFiringSpeed},
                              {kPerkPrecision, kKitPrecision},
                              {kPerkCapacity, kKitCapacity}};

    for (const auto& entry : kFitOrder) {
        i32* state = stateOf(weapon, entry.perk);
        if (*state != kStateFitting) continue;

        if (player_) player_->perkSet(weapon.type, u32(entry.perk));  // 0x10199E40
        weapon.weapon.perkSet(u32(entry.perk), true);
        if (hand) hand->perkSet(u32(entry.perk), true);
        if (inventory_) inventory_->take(entry.kit, 1);  // 0x101F4450
        if (entry.perk == kPerkCapacity && inventory_) inventory_->capacityRefresh(weapon.type);  // 0x101FF700
        *state = kStateOn;
        statsRefresh_ = kitsRefresh_ = true;
    }

    // (0x10054F80 on the listed weapon: its texts read the bits; on the weapon in hand)
    if (hand) hand->perksPass();
}

void APPWorkbench::popupNo() {
    // 0x1021F250: the popup at frame 8, played; closed (+0x190 0, +0x191 1); the manager's sound 0x1C;
    // the selected kit's count back (+1); both refreshes
    popupEl_->framePlaySet(kPopupFrameClosed, true);
    popup_ = false;
    popupClosed_ = true;
    if (manager_) manager_->soundPlay(kSoundPopupClose);  // 0x102ABF90
    if (size_t(kitSelected_) < kits_.size()) kits_[size_t(kitSelected_)].count += 1;
    statsRefresh_ = kitsRefresh_ = true;
}

void APPWorkbench::popupYes() {
    // 0x1021F2B0: the popup at frame 8, played; closed; the sound 0x1C; the fit (0x1021E310)
    popupEl_->framePlaySet(kPopupFrameClosed, true);
    popup_ = false;
    popupClosed_ = true;
    if (manager_) manager_->soundPlay(kSoundPopupClose);
    fit();
}

void APPWorkbench::kitPick(size_t index) {
    // 0x102217C0's pick of kit i (the touch's and E's): the current weapon's state of its perk 4
    // (0x102201B0), its count one less, its line sent, both refreshes, the popup up at frame 2 played
    // (0x10096440(2, 1)), the manager's sound 0x1D, the choice yes
    Kit& kit = kits_[index];
    if (i32* state = stateOf(weapons_[size_t(current_)], perkOfKit(kit.type))) *state = kStateFitting;
    kit.count -= 1;
    kitSend(kit);
    statsRefresh_ = kitsRefresh_ = true;
    popup_ = true;
    popupEl_->framePlaySet(kPopupFrameUp, true);
    if (manager_) manager_->soundPlay(kSoundPopupOpen);
    popupChoice_ = kChoiceYes;
}

void APPWorkbench::kitsInput(f32 dt) {
    // 0x102217C0
    PlayerManager* controller = controller_;
    if (!player_ || !controller) return;

    if (popup_) {
        popupInput();
        return;
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // A touch pressed this frame (+0x33A8's 8: on PC the left mouse button) on an available kit's zone
    // with a count, the current weapon held: that kit picked and selected
    if (controller->touchFlags() & kTouchPressed) {
        for (size_t i = 0; i < kits_.size(); i++) {
            const Kit& kit = kits_[i];
            if (kit.zone < PlayerManager::kZones && controller->zonePressed(kit.zone) && kit.available &&
                0 < kit.count && inventory_ && size_t(current_) < weapons_.size() &&
                inventory_->holds(weapons_[size_t(current_)].type)) {
                kitPick(i);
                kitSelected_ = i32(i);
            }
        }
    }

    buttons_[0].element->framePlaySet(1, false);  // (+0x140)

    // The close: Q (0x119 in the menus' set: its binding held and changed, with the pad's slot and
    // the game manager's 0x10288D60), Escape just pressed (IO_KeyboardKeyJustPressed(0x1B)), the close
    // button (the manager's 0x102ABEA0(0, 0))
    if (controller->menuPressed(kMenuActionClose) || ai.IO_KeyboardKeyJustPressed(kKeyEscape) != 0) closeAsked_ = true;
    if (manager_ && manager_->buttonReleased(0, 0)) closeAsked_ = true;

    // The left stick (action 0x110, with the menus' keys over it: A / D) past 0.8, 20 after the last
    // move (its wait blended to 50 at 3 a second): the selected kit one to the right past x 0.7, to the
    // left below −0.7, 0..3; a change: every kit's line, the sound 0xE (0x101CF150), the statistics'
    // refresh
    kitStick_ = ai.MTH_FloatBlend(kitStick_, kStickWaitMaximum, ai.TIME_GetDT() * kStickWaitRate);
    Gear::Vec3 stick;
    if (player_->pad != -1 && controller->menuStick(&stick)) {
        const f32 length = std::sqrt(stick.x * stick.x + stick.y * stick.y + stick.z * stick.z);  // (SQRTPS)
        if (kStickLength < length && kStickWaitReady < kitStick_) {
            i32 selected = kitSelected_;
            if (kStickSide < stick.x)
                selected++;
            else if (stick.x < -kStickSide)
                selected--;
            if (selected >= kKitCount)
                selected = kKitCount - 1;
            else if (selected < 0)
                selected = 0;

            if (selected != kitSelected_) {
                kitSelected_ = selected;
                kitStick_ = 0;
                for (const Kit& kit : kits_) kitSend(kit);
                notice(kNoticeMove);
                statsRefresh_ = true;
            }
        }
    }

    // E (0x103 in the menus' set): the selected kit picked when it has a count and is available
    if (controller->menuPressed(kMenuActionPick) && size_t(kitSelected_) < kits_.size()) {
        const Kit& kit = kits_[size_t(kitSelected_)];
        if (0 < kit.count && kit.available) kitPick(size_t(kitSelected_));
    }

    (void)dt;
    if (kitsRefresh_) {
        // Each kit's availability again (the current weapon's state 1 or 4, the weapon held), its line
        kitsRefresh_ = false;
        for (Kit& kit : kits_) {
            kit.available = kitAvailable(kit);
            kitSend(kit);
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
    PlayerManager* controller = controller_;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (controller->zonePressed(popupZone_)) {
        const Gear::Vec3 touch = controller->touchScreen();  // 0x10196D20
        const bool row = kButtonTop / kPadHeight < touch.y && touch.y < kButtonBottom / kPadHeight;
        if (kYesLeft / kPadWidth < touch.x && touch.x < kYesRight / kPadWidth && row) {
            popupYes();
            return;
        }

        if (kNoLeft / kPadWidth < touch.x && touch.x < kNoRight / kPadWidth && row) popupNo();
        return;
    }

    popupStick_ = ai.MTH_FloatBlend(popupStick_, kStickWaitMaximum, ai.TIME_GetDT() * kStickWaitRate);
    Gear::Vec3 stick;
    if (player_->pad != -1 && controller->menuStick(&stick)) {
        const f32 length = std::sqrt(stick.x * stick.x + stick.y * stick.y + stick.z * stick.z);
        if (kStickLength < length && kStickWaitReady < popupStick_) {
            i32 choice = popupChoice_;
            if (kStickSide < stick.x)
                choice++;
            else if (stick.x < -kStickSide)
                choice--;
            if (choice >= kChoiceCount)
                choice = kChoiceNo;
            else if (choice < 0)
                choice = kChoiceYes;

            if (choice != popupChoice_) {
                popupStick_ = 0;
                popupChoice_ = choice;
                notice(kNoticeMove);
            }
        }
    }

    if (controller->menuPressed(kMenuActionPick)) {
        if (popupChoice_ == kChoiceYes)
            popupYes();
        else
            popupNo();

        return;
    }

    if (ai.IO_KeyboardKeyJustPressed(kKeyEscape) != 0) popupNo();
}

}  // namespace Rabbids
