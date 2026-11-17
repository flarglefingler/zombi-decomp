#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"

#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// APPWorkbench (source): the GamePad's "My Workbench" application (rabbids::APPWorkbench, the DRC manager's
// application 26). This file holds its life (the constructor, the reset, the readiness, the on and the off, the
// update, the key guide's icons) and its weapons' carousel (the strip at the top of the screen: the switch by C and V
// or by a tap, the slide, the titles). The kits, the popup and the upgrade itself are AppWorkbenchPerks.cpp.
// Was: app_workbench.cpp, app_workbench_carousel.cpp.
// Docs: docs/gameplay/workbench.md 4.

namespace Rabbids {

// rabbids::APPWorkbench: the GamePad's workbench application, its life (the readiness, the on and
// off, the update) and its weapons. The kits and the upgrade: AppWorkbenchPerks.cpp; the
// weapons' carousel: below, in this file. docs/gameplay/workbench.md 4.
namespace {

constexpr u32 kPlayer = 1;  // FIRe's player 1: HUD_DRC_APPLICATION

// OBJ_MDFGet's component class of a weapon object's AI modifier, the one that holds rabbids::Weapon_Entity (0x100D9140)
constexpr i64 kAiModifierClass = 0x45;

// The perks' states of a listed weapon (Weapon::states, 0x102201B0's offsets)
constexpr i32 kStateAvailable = 1;  // the weapon can have the perk
constexpr i32 kStateCannot = 2;  // the weapon can't have it
constexpr i32 kStateOn = 3;  // the game player's bit is set (and the weapon's)

// The kits' item types (0x1021E6E0 maps them to the perks); the scope's and the silencer's have no kit in the
// workbench's four
constexpr i32 kKitFirePower = 0x1C3;
constexpr i32 kKitFiringSpeed = 0x1C4;
constexpr i32 kKitScope = 0x1C5;
constexpr i32 kKitSilencer = 0x1C6;
constexpr i32 kKitClipCapacity = 0x1C7;
constexpr i32 kKitPrecision = 0x1C8;

// The key guide's slots this application sets (DRCApplication::iconSet; the actions shared by the applications are
// DRCApplication's kKeyGuideAction*), and its own action 6 (E, "Use", 0x10221740)
constexpr i32 kKeyGuideSlotUse = 0;
constexpr i32 kKeyGuideSlotClose = 3;
constexpr i32 kKeyGuideSlotCarouselC = 5;
constexpr i32 kKeyGuideSlotCarouselV = 6;
constexpr i32 kKeyGuideActionUse = 6;

// The popup's choice (popupChoice_): 0 yes, 1 no
constexpr i32 kPopupChoiceYes = 0;

// The screen the zones are given on (1280 × 720) and the two layouts centred on it (0x101CF2A0 / 0x101CF2E0 with
// layout 2): the frame's, 684 × 384 (`small` false), and the GamePad's own 854 × 480 (`small` true)
constexpr f32 kScreenWidth = 1280.0f;
constexpr f32 kScreenHeight = 720.0f;
constexpr f32 kFrameLayoutWidth = 684.0f;
constexpr f32 kFrameLayoutHeight = 384.0f;
constexpr f32 kGamePadWidth = 854.0f;
constexpr f32 kGamePadHeight = 480.0f;

// The carousel's zone on the GamePad's screen (+0x2D4): (0.3, 0.18)-(0.7, 0.27)
constexpr f32 kCarouselZoneLeft = 0.3f;
constexpr f32 kCarouselZoneTop = 0.18f;
constexpr f32 kCarouselZoneRight = 0.7f;
constexpr f32 kCarouselZoneBottom = 0.27f;

// A weapon object's Weapon_Entity values (0x100D9140 on a model of _kit_PC_weapons: [I] the model's
// instance isn't made, T71 (3); its values are read off the model, the perks the player's bits)
bool weaponValues(u32 key, WeaponStats* out) {
    OBJ* model = key && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(key) : nullptr;
    if (!model) return false;

    for (i64 i = 0;; i++) {
        MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(model, kAiModifierClass, i);
        if (!modifier) return false;

        const char* className = g_ai_EngineInterface->modelClassNameGet(modifier);
        if (!className || std::string_view(className) != "rabbids::Weapon_Entity") continue;

        return g_ai_EngineInterface->modelValuesRead(
            modifier,
            [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                const reflx::Reflected reflected(*instance, defaults);
                *static_cast<WeaponStats*>(context) = WeaponStats::read(reflected.view());
            },
            out);
    }
}

// The carousel's icons' texts (0x1021E0D0: DAT_10318D00 .. DAT_10341724), by the table's index
constexpr const char* kIconTexts[APPWorkbench::kCarouselIcons] = {"3",  "2", "1", "7",  "4",  "5", "6",
                                                                  "13", "8", "9", "12", "10", "11"};

}  // namespace

APPWorkbench::APPWorkbench(const reflx::View& values) : DRCApplication(values) {
    // 0x1021D930: the base (0x101CE120), the lists empty, the five buttons' and the popup's zones none,
    // +0x2D0.. the carousel's, the table's 13 entries cleared, the frame's and the four remove
    // buttons' elements on FIRe's player 1 (0x101252B0), +0x19C 0x80
    for (size_t i = 0, count = values.arraySize("m_weaponObjectList"); i < count; i++)  // (+0xD8, 0x10222B70)
        m_weaponObjectList.push_back(values.keyElement("m_weaponObjectList", i).value_or(0));

    static const char* const kButtonElements[kButtonCount] = {
        "dps_workbench_frame",           "dps_workbench_remove_button_1", "dps_workbench_remove_button_2",
        "dps_workbench_remove_button_3", "dps_workbench_remove_button_4",
    };

    for (size_t i = 0; i < buttons_.size(); i++)
        buttons_[i].element = std::make_unique<HudElement>(kButtonElements[i], kPlayer);
}

APPWorkbench::~APPWorkbench() = default;

void APPWorkbench::reset() {
    // 0x10222A70
    DRCApplication::reset();  // 0x101CF890

    for (Button& button : buttons_) button.zone = kZoneNone;

    asked_ = -1;
    carouselZone_ = kCarouselZoneNone;  // (−1: its own "none", which the on and the off test)
    slide_ = 0;
    iconsSend_ = true;
    slideDone_ = false;
    field2DE_ = false;
    sliding_ = false;
    switchSkip_ = false;
    switching_ = 0;
    titleFar_ = false;
    titleNext_ = false;
    carouselFrame_ = -1;
    carousel_ = 0;
    movedLeft_ = false;
    movedRight_ = false;
    kitSelected_ = 0;
    kitStick_ = 0;
    popupZone_ = kZoneNone;
    popupChoice_ = 0;
    popupStick_ = 0;
}

bool APPWorkbench::ready() {
    // 0x1021EEE0
    if (!DRCApplication::ready()) return false;  // 0x101CF0B0

    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (!actor || !actor->inventory()) return false;  // (its +0xDB0)

    Hud* hud = gameHud();  // 0x100241F0
    if (!hud) return false;

    // (0x102DB5C0's first active player's actor, read into a local nothing uses)
    hudDrc_ = hud->drcPart();  // (+0xD8)
    if (!hudDrc_) return false;

    // The popup's five elements, made once (0x101252B0 and vt+0x14)
    auto made = [](std::unique_ptr<HudElement>& element, const char* name) {
        if (element) return;

        element = std::make_unique<HudElement>(name, kPlayer);
        element->elementCreate();
    };

    made(popupEl_, "dps_workbench_popup");
    made(popupContentEl_, "dps_workbench_popup_content");
    made(textEl_, "dps_workbench_text");
    made(yesEl_, "dps_workbench_popup_yes");
    made(noEl_, "dps_workbench_popup_no");

    popup_ = false;
    DRCManager* drc = DRCManager::instance();
    inventory_ = drc ? drc->inventory() : nullptr;  // 0x102AABF0(0xC)
    for (Button& button : buttons_) button.element->elementCreate();  // vt+0x14

    // (Its object's sound kits, 0x10039B30, and an untracked list, 0x10039B10: [I] nothing plays
    // them, not kept)
    current_ = 0;

    // Each listed weapon (m_weaponObjectList's object's Weapon_Entity, 0x100D9140): seen by the game
    // player (0x1019A210) or held (0x101F7B80), made anew (0x10053FF0) and listed (+0x118); every
    // one listed in +0x128 too. ([I] The DLL reads a missing Weapon_Entity's fields: none here, skipped)
    for (u32 key : m_weaponObjectList) {
        Weapon entry;
        if (!weaponValues(key, &entry.weapon)) continue;

        entry.type = entry.weapon.weaponType;
        if (player_->itemIsSeen(entry.type) || (inventory_ && inventory_->holds(entry.type))) weapons_.push_back(entry);
        all_.push_back(entry);
    }

    for (i32 slot = 0; slot < kCarouselIcons; slot++) carouselIconSet(slot);

    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        carouselEl_ = fire->movieElementCreate(kPlayer, "dps_carousel_weapon");  // vt+0x58
        fadeEl_ = fire->movieElementCreate(kPlayer, "dps_fade_screen");
    }

    carousel_ = 0;
    asked_ = 0;
    popupChoice_ = 0;
    popupStick_ = 0;

    return true;
}

void APPWorkbench::carouselIconSet(i32 slot) {
    // 0x1021E0D0
    Icon& icon = icons_[size_t(slot)];
    icon.number = slot + 1;
    icon.index = slot;
    icon.set = true;
    icon.text = kIconTexts[slot];
}

void APPWorkbench::buttonZone(Button& button, bool small) {
    // 0x1021ECA0: the old zone freed; the element's place read (0x101258C0, 0x101253C0) and its
    // rectangle on the 1280 × 720 screen, the layout of 684 × 384 (`small` 0: offsets 298, 168) or
    // of 854 × 480 (1: 213, 120) centred on it (0x101CF2A0 / 0x101CF2E0 with layout 2)
    PlayerManager* controller = controller_;
    if (button.zone != kZoneNone) {
        if (controller) controller->zoneRemove(button.zone);  // 0x10196BE0
        button.zone = kZoneNone;
    }

    HudElement& element = *button.element;
    element.placeRead();
    element.placeKnow();

    const f32 offsetX = (kScreenWidth - (small ? kGamePadWidth : kFrameLayoutWidth)) * 0.5f;
    const f32 offsetY = (kScreenHeight - (small ? kGamePadHeight : kFrameLayoutHeight)) * 0.5f;
    const f32 bottom = element.height() + element.y();
    const f32 right = element.width() + element.x();

    if (controller)
        button.zone =
            controller->zoneAdd((element.x() + offsetX) / kScreenWidth, (element.y() + offsetY) / kScreenHeight,
                                (right + offsetX) / kScreenWidth, (bottom + offsetY) / kScreenHeight);
}

void APPWorkbench::activeSet(bool on) {
    // 0x1021FA00
    DRCApplication::activeSet(on);  // 0x101CF350
    popup_ = false;

    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    DRCManager* drc = manager_;
    PlayerManager* controller = controller_;
    HudElement* health = hudDrc_ ? hudDrc_->healthBar() : nullptr;  // (+0xF0's +0x14)

    if (!on) {
        kitZonesRemove();  // 0x1021E270

        for (Button& button : buttons_) {
            if (button.zone != kZoneNone) {
                if (controller) controller->zoneRemove(button.zone);
                button.zone = kZoneNone;
            }
        }

        closeAsked_ = true;
        if (health) health->visibleSet(true);

        // FIRe's player 1, the manager's +0x630 (player 2's dps_call), shown (vt+0x74)
        if (fire && drc) fire->movieElementSetVisible(kPlayer, drc->callElement(), true);

        if (carouselZone_ != kCarouselZoneNone) {
            if (controller) controller->zoneRemove(carouselZone_);
            carouselZone_ = kCarouselZoneNone;
        }

        if (popupZone_ != kZoneNone) {
            if (controller) controller->zoneRemove(popupZone_);
            popupZone_ = kZoneNone;
        }

        return;
    }

    if (health) health->visibleSet(false);
    if (fire && drc) fire->movieElementSetVisible(kPlayer, drc->callElement(), false);

    closeAsked_ = false;
    kitsRefresh_ = false;  // (+0x179's word)
    statsRefresh_ = false;
    field174_ = -1;
    current_ = 0;
    carousel_ = 0;
    asked_ = 0;
    weapons_.clear();

    // Each listed weapon seen or held: made anew (0x10053FF0) and listed with its perks' states: 3
    // the game player's bit (and the weapon's on, 0x10054460(perk, 1)), else 1 it can have it
    // (0x100545C0; the weapon's off) or 2; perks 0, 1, 3, 2 in that order
    for (u32 key : m_weaponObjectList) {
        Weapon entry;
        if (!weaponValues(key, &entry.weapon)) continue;

        entry.type = entry.weapon.weaponType;
        if (!(player_ && player_->itemIsSeen(entry.type)) && !(inventory_ && inventory_->holds(entry.type))) continue;

        for (i32 perk : {i32(WeaponPerkForUpdagrade::kFirePower), i32(WeaponPerkForUpdagrade::kFiringSpeed),
                         i32(WeaponPerkForUpdagrade::kPrecision), i32(WeaponPerkForUpdagrade::kClipCapacity)}) {
            i32& state = *stateOf(entry, perk);
            if (player_ && player_->perkIs(entry.type, u32(perk)))
                state = kStateOn;
            else if (entry.weapon.canHave(u32(perk)))
                state = kStateAvailable;
            else
                state = kStateCannot;

            if (state == kStateOn)
                entry.weapon.perkSet(u32(perk), true);
            else if (state == kStateAvailable)
                entry.weapon.perkSet(u32(perk), false);
        }

        weapons_.push_back(entry);
    }

    if (weapons_.empty()) {
        closeAsked_ = true;
        return;
    }

    buttonZone(buttons_[0], false);
    for (size_t i = 1; i < buttons_.size(); i++) buttonZone(buttons_[i], true);

    kitsMake();  // 0x1021F2F0
    for (const Kit& kit : kits_) kitSend(kit);

    fittingRefresh();  // 0x10222420
    statsSend();  // 0x10220200
    field17B_ = false;
    buttons_[0].element->visibleSet(true);
    if (drc) drc->elementsShow(this);  // 0x102AF880
    if (fire && drc) fire->movieElementGotoFrame(kPlayer, drc->workbenchElement(), 1, false);  // vt+0x84

    kitsRefresh_ = true;
    if (carouselZone_ == kCarouselZoneNone && controller)
        carouselZone_ =
            controller->zoneAdd(kCarouselZoneLeft, kCarouselZoneTop, kCarouselZoneRight, kCarouselZoneBottom);

    textEl_->framePlaySet(1, false);
    yesEl_->framePlaySet(1, false);
    noEl_->framePlaySet(1, false);
    popupContentEl_->framePlaySet(2, false);
    popupEl_->framePlaySet(1, false);
    popupEl_->visibleSet(false);

    if (controller) {
        if (popupZone_ != kZoneNone) controller->zoneRemove(popupZone_);
        popupZone_ = controller->zoneAdd(0.0f, 0.0f, 1.0f, 1.0f);
    }
}

void APPWorkbench::update(f32 dt) {
    // 0x102225A0
    DRCApplication::update(dt);  // 0x101CF6E0
    iconsUpdate();  // vt+0x64
    popupClosed_ = false;

    for (Button& button : buttons_) button.element->update(dt);

    if (!on_ || closeAsked_) return;

    for (size_t i = 1; i < buttons_.size(); i++) buttons_[i].element->visibleSet(false);

    kitsInput(dt);  // 0x102217C0
    carouselUpdate();  // 0x10220960
    carouselInput(dt);  // 0x102212B0
    if (!popupEl_) return;

    if (popup_) {
        popupEl_->visibleSet(true);
        popupContentEl_->visibleSet(true);
        popupContentEl_->framePlaySet(2, false);
        textEl_->visibleSet(true);
        yesEl_->visibleSet(true);
        noEl_->visibleSet(true);

        // The choice's button at frame 2, the other at 1
        yesEl_->framePlaySet(popupChoice_ == kPopupChoiceYes ? 2 : 1, false);
        noEl_->framePlaySet(popupChoice_ == kPopupChoiceYes ? 1 : 2, false);
    } else {
        popupEl_->visibleSet(false);
    }

    popupEl_->update(dt);
    popupContentEl_->update(dt);
    textEl_->update(dt);
    yesEl_->update(dt);
    noEl_->update(dt);
}

void APPWorkbench::iconsUpdate() {
    // 0x10221740 ([I] the DLL reads the selected kit with no kit made: none here, no use)
    if (!on_) return;

    iconsClear();  // 0x101CE310

    i32 useAction = 0;
    if (size_t(kitSelected_) < kits_.size()) {
        const Kit& kit = kits_[size_t(kitSelected_)];
        if (kit.count != 0 && kit.available) useAction = kKeyGuideActionUse;
    }

    DRCApplication::iconSet(kKeyGuideSlotUse, useAction);  // 0x101CF4D0
    DRCApplication::iconSet(kKeyGuideSlotClose, kKeyGuideActionClose);
    if (1 < weapons_.size()) {
        DRCApplication::iconSet(kKeyGuideSlotCarouselC, kKeyGuideActionCarouselC);
        DRCApplication::iconSet(kKeyGuideSlotCarouselV, kKeyGuideActionCarouselV);
    }

    iconsShow(true);  // 0x101CF510
}

i32 APPWorkbench::perkOfKit(i32 type) {
    // 0x1021E6E0
    switch (type) {
        case kKitFirePower:
            return WeaponPerkForUpdagrade::kFirePower;
        case kKitFiringSpeed:
            return WeaponPerkForUpdagrade::kFiringSpeed;
        case kKitScope:
            return WeaponPerkForUpdagrade::kScope;
        case kKitSilencer:
            return WeaponPerkForUpdagrade::kSilencer;
        case kKitClipCapacity:
            return WeaponPerkForUpdagrade::kClipCapacity;
        case kKitPrecision:
            return WeaponPerkForUpdagrade::kPrecision;
        default:
            return -1;
    }
}

i32* APPWorkbench::stateOf(Weapon& weapon, i32 perk) {
    // 0x102201B0's offsets: 0 +8, 1 +0xC, 2 +0x14, 3 +0x10; any other none
    switch (perk) {
        case WeaponPerkForUpdagrade::kFirePower:
            return &weapon.states[0];
        case WeaponPerkForUpdagrade::kFiringSpeed:
            return &weapon.states[1];
        case WeaponPerkForUpdagrade::kClipCapacity:
            return &weapon.states[3];
        case WeaponPerkForUpdagrade::kPrecision:
            return &weapon.states[2];
        default:
            return nullptr;
    }
}

i32 APPWorkbench::stateOf(const Weapon& weapon, i32 perk) {
    i32* state = stateOf(const_cast<Weapon&>(weapon), perk);
    return state ? *state : 0;
}

Weapon_Entity* APPWorkbench::weaponInHandOfCurrent() const {
    // 0x1021E310's first part: the game player's actor's weapon in hand (vt+0x1D4) when its type is
    // the current weapon's
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    Weapon_Entity* weaponInHand = actor ? actor->weaponInHand() : nullptr;
    if (!weaponInHand || size_t(current_) >= weapons_.size()) return nullptr;

    return weaponInHand->weaponType() == weapons_[size_t(current_)].type ? weaponInHand : nullptr;
}

std::vector<APPWorkbench::WeaponLine> APPWorkbench::weapons() const {
    std::vector<WeaponLine> lines;
    for (const Weapon& weapon : weapons_) lines.push_back({weapon.type, weapon.states});

    return lines;
}

std::vector<APPWorkbench::KitLine> APPWorkbench::kits() const {
    std::vector<KitLine> lines;
    for (const Kit& kit : kits_) lines.push_back({kit.index, kit.icon, kit.count, kit.type, kit.available});

    return lines;
}

// rabbids::APPWorkbench's weapons' carousel: the strip at the top of the workbench's screen (FIRe's
// player 1, dps_carousel_weapon) with the weapons around the current one, its title, its switch by C
// and V or a tap on its sides (the mouse on PC) and its slide. As the DRC manager's carousel of the
// backpack's applications (Rabbids/UserInterface/GamePad/DrcManager/DrcManagerCarousel.cpp), for the weapons.
// The current weapon (+0xF4) moves at the switch's start, the strip's (+0x318) at its end.
// docs/gameplay/workbench.md 4.
namespace {

// (int) of a float: CVTTSS2SI, toward zero
i32 truncated(f32 value) { return i32(value); }

// The controller's frame flag of a touch just released (PlayerManager's touchFlags(), +0x33A8 turned into the frame's)
constexpr u32 kTouchReleased = 0x20;

// The menu actions of the keyboard's group 1 that move the carousel: C and V (0x11B, 0x11C), as the key guide shows
// them (DRCApplication::kKeyGuideActionCarouselC / V)
constexpr u32 kMenuActionCarouselC = 0x11B;  // the current weapon one back, the strip to the left
constexpr u32 kMenuActionCarouselV = 0x11C;  // the current weapon one on

// The application's notice sound item for a switch (0x101CF150: "Carroussel_Press", docs/gameplay/workbench.md 4)
constexpr i32 kNoticeCarouselPress = 0x11;

// The title's buffer for formatW (size, count: 0x102FDC20 into 0x104)
constexpr size_t kTitleBufferSize = 0x104;
constexpr size_t kTitleBufferCount = 0x103;

// The switch under way (switching_): 1 and 2 the current weapon one or two back (C, the strip to the left), −1 and −2
// one or two on (V); 0 none
constexpr i32 kSwitchBack = 1;
constexpr i32 kSwitchBackTwo = 2;
constexpr i32 kSwitchOn = -1;
constexpr i32 kSwitchOnTwo = -2;

// The tap on the strip, by its x on the GamePad's screen (0x10196D20): the zone is split into six bands, the middle
// one (0.46..0.54) doing nothing: two back, one back, one on, two on
constexpr f32 kTapTwoBackFrom = kCarouselZoneLeft;
constexpr f32 kTapOneBackFrom = 0.38f;  // also where two back ends
constexpr f32 kTapOneBackTo = 0.46f;
constexpr f32 kTapOneOnFrom = 0.54f;
constexpr f32 kTapTwoOnFrom = 0.62f;  // also where one on ends
constexpr f32 kTapTwoOnTo = kCarouselZoneRight;

// The middle one of the strip's seven weapons (with fewer than two weapons, the only one drawn)
constexpr size_t kStripMiddle = 3;

// The strip's movie (dps_carousel_weapon): its frame by the slide (−1..1: 1 frame per 0.02 of a step), the resting
// frame in the middle, the frames at which the title changes to the nearest weapon (a quarter and three quarters of
// the way), and the switch's frames (counted down for a switch to the left)
constexpr i32 kStripRestFrame = 0x33;
constexpr f32 kStripFramesPerStep = 50.0f;  // a switch by one weapon
constexpr f32 kStripFramesPerTwoSteps = 100.0f;  // a switch by two
constexpr f32 kStripLastFrame = 101.0f;  // the frame a switch to the left starts from
constexpr i32 kTitleFrameNext = 0x1A;  // 26: below it the next weapon is the nearest
constexpr i32 kTitleFramePrevious = 0x4C;  // 76: from it the previous weapon is the nearest

// The slide (slide_): the blend's target and rates (at 20 and 40 a second) of the slide's end, where it is "past
// the middle" (0.5), "settled" (0.01) and "moved the strip" (0.9); and the switch's rate (5 a second, 2.5 for two)
constexpr f32 kSlideHalfway = 0.5f;
constexpr f32 kSlideOvershoot = 1.1f;  // the blend's target toward a side (also the switch's)
constexpr f32 kSlideRateFast = 40.0f;
constexpr f32 kSlideRateSlow = 20.0f;
constexpr f32 kSlideSettled = 0.01f;
constexpr f32 kSlideMoved = 0.9f;
constexpr f32 kSwitchRateOne = 5.0f;
constexpr f32 kSwitchRateTwo = 2.5f;

// The neighbours_ entries whose weapon a switch's title is changed to (+0x2FC, +0x300, +0x304): [I] named by their
// place for the direction of the switch (the entry after the strip's weapon, the one two on, the one two back)
constexpr i32 kNeighbourNearest = 3;
constexpr i32 kNeighbourTwoOn = 4;
constexpr i32 kNeighbourTwoBack = 2;

// The weapon types of the carousel's table (0x1021EBC0); [I] the names by the table's row (carouselName) but the
// four automatics, which docs/gameplay/firearms.md names (types 0xB, 0xC, 0x13, 0x14)
constexpr i32 kTypeModel870 = 2;
constexpr i32 kTypeHuntingCrossbow = 4;
constexpr i32 kTypeUmp45 = 0xB;
constexpr i32 kTypeMp5 = 0xC;
constexpr i32 kTypeMagnum = 0xD;
constexpr i32 kTypeP226 = 0xE;
constexpr i32 kTypeDoubleBarrelled = 0xF;
constexpr i32 kTypeMyTactical = 0x10;
constexpr i32 kTypeModel4Carbine = 0x11;
constexpr i32 kTypeModel770Carbine = 0x12;
constexpr i32 kTypeAk47 = 0x13;
constexpr i32 kTypeSa80a2 = 0x14;

// The rows of the carousel's table (the icon's index): the DLL's order, which carouselName spells out
enum CarouselRow : i32 {
    kRowLgA1Pistol,
    kRowP226Pistol,
    kRowMagnumPistol,
    kRowDoubleBarrelled,
    kRowModel870,
    kRowMyTactical,
    kRowModel4Carbine,
    kRowModel770Carbine,
    kRowHuntingCrossbow,
    kRowMp5,
    kRowUmp45,
    kRowAk47,
    kRowSa80a2,
};

// 0x1021E990: the carousel's names by the table's index (English, in the DLL)
const char* carouselName(i32 index) {
    static const char* const kNames[APPWorkbench::kCarouselIcons] = {
        "LgA1 Pistol",           "P226 Pistol",
        "Magnum Pistol",         "Double-Barrled Shotgun",
        "Model 870 Shotgun",     "My Tactical Shotgun",
        "Model 4 MK1 Carbine",   "Model 770 Carbine",
        "Hunting Crossbow",      "MP5 SD Sub-Machine Gun",
        "UMP45 Sub-Machine Gun", "AK-47 Assualt Rifle",
        "SA80a2 Assualt Rifle",
    };

    return 0 <= index && index < APPWorkbench::kCarouselIcons ? kNames[index] : "";
}

// 0x1021EBC0: a weapon type's entry of the carousel's table (its icon)
i32 carouselIndex(i32 type) {
    switch (type) {
        case kTypeModel870:
            return kRowModel870;
        case kTypeHuntingCrossbow:
            return kRowHuntingCrossbow;
        case kTypeUmp45:
            return kRowUmp45;
        case kTypeMp5:
            return kRowMp5;
        case kTypeMagnum:
            return kRowMagnumPistol;
        case kTypeP226:
            return kRowP226Pistol;
        case kTypeDoubleBarrelled:
            return kRowDoubleBarrelled;
        case kTypeMyTactical:
            return kRowMyTactical;
        case kTypeModel4Carbine:
            return kRowModel4Carbine;
        case kTypeModel770Carbine:
            return kRowModel770Carbine;
        case kTypeAk47:
            return kRowAk47;
        case kTypeSa80a2:
            return kRowSa80a2;
        default:
            return kRowLgA1Pistol;
    }
}

// The weapon one back / one on of a position of the list (wrapping)
i32 wrapBack(i32 position, i32 count) { return position < 0 ? position + count : position; }

i32 wrapAhead(i32 position, i32 count) { return i32(u32(position + 1) % u32(count)); }

}  // namespace

void APPWorkbench::weaponPrevious() {
    // 0x10220910: the current weapon one back (wrapping), both refreshes
    current_ -= 1;
    kitsRefresh_ = true;
    statsRefresh_ = true;
    if (current_ < 0) current_ = i32(weapons_.size()) - 1;
}

void APPWorkbench::weaponNext() {
    // 0x10220930
    current_ += 1;
    if (current_ == i32(weapons_.size())) current_ = 0;
    kitsRefresh_ = true;
    statsRefresh_ = true;
}

i32 APPWorkbench::carouselRight(i32 steps) {
    // 0x1021F6F0: with two weapons or more, the strip's weapon (+0x318) `steps` to the right
    // (wrapping), the asked one (+0x2D0) with it when they were the same
    const bool same = asked_ == carousel_;
    const i32 count = i32(weapons_.size());
    if (count < 2) return asked_;

    i32 stepsTaken = 0;
    while (--steps > 0) {
        if (count <= ++stepsTaken) return stepsTaken;
    }

    const i32 moved = (stepsTaken + carousel_ + 1) % count;
    carousel_ = moved;
    if (same) asked_ = moved;

    return stepsTaken;
}

void APPWorkbench::carouselLeft(i32 steps) {
    // 0x1021F760: `steps` to the left (each wrapping once)
    const i32 before = carousel_;
    const i32 count = i32(weapons_.size());
    if (count < 2) return;

    i32 stepsTaken = 0;
    i32 moved = 0;
    while (true) {
        moved = (carousel_ - stepsTaken) - 1;
        if (moved < 0) moved += count;
        if (--steps < 1) break;
        if (count <= ++stepsTaken) return;
    }

    carousel_ = moved;
    if (asked_ == before) asked_ = moved;
}

std::string APPWorkbench::carouselTitle(i32 entry) const {
    // "%d - %ls" (0x102FDC20 into 0x104) of the table's entry: its number (+0x20C) and the name of
    // its index (+0x208, 0x1021E990). The entry is the weapons' list's position, not its weapon's
    // (known-bugs.md #210)
    if (entry < 0 || entry >= kCarouselIcons) return " - ";

    const Icon& icon = icons_[size_t(entry)];

    return formatW(kTitleBufferSize, kTitleBufferCount, "%d - %s", icon.number, carouselName(icon.index));
}

void APPWorkbench::carouselIconsSend(const std::array<i32, kStripWeapons>& weapons, const std::string& title) const {
    // 0x1021F8B0: CarouselSetIconEvent on FIRe's player 1, each of the seven weapons' table text by its
    // type (0x1021EBC0, +0x202) and the title; with fewer than two weapons only the middle one, the
    // others "0"
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;

    // The seven weapons' texts, then the title (the movie's eighth argument)
    constexpr size_t kTexts = kStripWeapons + 1;
    const size_t count = weapons_.size();
    std::array<std::string, kTexts> texts;

    for (size_t slot = 0; slot < kTexts; slot++) {
        const i32 position = weapons[slot < kStripWeapons ? slot : kStripWeapons - 1];
        const i32 type = 0 <= position && size_t(position) < count ? weapons_[size_t(position)].type : -1;
        const std::string& icon = icons_[size_t(carouselIndex(type))].text;

        if (slot == kStripWeapons)
            texts[slot] = title;
        else if (count < 2)
            texts[slot] = slot == kStripMiddle ? icon : "0";
        else
            texts[slot] = icon;
    }

    const char* argv[kTexts];
    for (size_t i = 0; i < kTexts; i++) argv[i] = texts[i].c_str();

    fire->eventCall(kPlayer, "CarouselSetIconEvent", kTexts, argv);
}

void APPWorkbench::carouselStart() {
    // 0x10220720: a switch's start: the seven around the strip's weapon for the slide (to the left
    // four before it and two after, to the right two before and four after), sent with the asked
    // one's title, the slide 0; then the switch's first update skipped and the slide running (+0x2E4,
    // +0x2E5)
    const i32 count = i32(weapons_.size());
    const std::string title = carouselTitle(asked_);
    const i32 current = carousel_;

    if (switching_ == kSwitchBack || switching_ == kSwitchBackTwo) {
        const i32 back1 = wrapBack(current - 1, count);
        const i32 back2 = wrapBack(back1 - 1, count);
        const i32 back3 = wrapBack(back2 - 1, count);
        const i32 back4 = wrapBack(back3 - 1, count);
        const i32 ahead1 = wrapAhead(current, count);
        const i32 ahead2 = wrapAhead(ahead1, count);

        neighbours_ = {back4, back3, back2, back1, current, ahead1, ahead2};
        carouselIconsSend(neighbours_, title);
        slide_ = 0;
    } else if (switching_ == kSwitchOn || switching_ == kSwitchOnTwo) {
        const i32 back1 = wrapBack(current - 1, count);
        const i32 back2 = wrapBack(back1 - 1, count);
        const i32 ahead1 = wrapAhead(current, count);
        const i32 ahead2 = wrapAhead(ahead1, count);
        const i32 ahead3 = wrapAhead(ahead2, count);
        const i32 ahead4 = wrapAhead(ahead3, count);

        neighbours_ = {back2, back1, current, ahead1, ahead2, ahead3, ahead4};
        carouselIconsSend(neighbours_, title);
        slide_ = 0;
    }

    switchSkip_ = true;
    sliding_ = true;
}

void APPWorkbench::carouselUpdate() {
    // 0x10220960
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire) {
        fire->movieElementSetVisible(kPlayer, carouselEl_, true);  // vt+0x74
        fire->movieElementSetPosXY(kPlayer, carouselEl_, kGamePadWidth * 0.5f, 0.0f);  // vt+0x64
        if (carouselFrame_ != -1) fire->movieElementGotoFrame(kPlayer, carouselEl_, carouselFrame_, false);
    }

    carouselFrame_ = -1;
    if (switching_ != 0) {
        carouselSwitch();  // 0x10220D50
        return;
    }

    if (slideDone_) slide_ = 0;
    slideDone_ = false;

    if (sliding_) {
        // The slide's end: past the middle toward a side (0.5), on to it (1.1 at 40 a second, −1 at
        // 20), else back to the middle (at 20); once there (within 0.01), the strip moved one when
        // past 0.9 or below −0.9 (the touch's drag; on PC the slide stays 0)
        bool done;
        const f32 dt = ai.TIME_GetDT();
        if (kSlideHalfway < slide_) {
            slide_ = ai.MTH_FloatBlend(slide_, kSlideOvershoot, dt * kSlideRateFast);
            done = -kSlideSettled < slide_ - 1.0f;
        } else if (slide_ < -kSlideHalfway) {
            slide_ = ai.MTH_FloatBlend(slide_, -1.0f, dt * kSlideRateSlow);
            done = slide_ + 1.0f < kSlideSettled;
        } else {
            slide_ = ai.MTH_FloatBlend(slide_, 0.0f, dt * kSlideRateSlow);
            done = slide_ < kSlideSettled;
        }

        if (done) {
            field2DE_ = false;
            sliding_ = false;
            if (kSlideMoved < slide_) {
                iconsSend_ = true;
                carouselLeft(1);
                movedLeft_ = true;
            } else if (slide_ < -kSlideMoved) {
                iconsSend_ = true;
                carouselRight(1);
                movedRight_ = true;
            }

            slideDone_ = true;
        }
    }

    // The strip's frame (slide × 50 + 51, toward zero) and the title of the weapon it's nearest
    const i32 count = i32(weapons_.size());
    if (count == 0) return;  // (never: the on with no weapon asks the close, and the update stops)

    const i32 frame = truncated(slide_ * kStripFramesPerStep + f32(kStripRestFrame));
    i32 titled;
    if (kTitleFramePrevious <= frame) {
        titled = carousel_ - 1;
        if (titled < 0) titled += count;
    } else if (frame < kTitleFrameNext) {
        titled = wrapAhead(carousel_, count);
    } else {
        titled = carousel_;
    }

    iconsSend_ = true;
    if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, frame, false);  // vt+0x84
    if (iconsSend_) {
        const i32 back1 = wrapBack(carousel_ - 1, count);
        const i32 back2 = wrapBack(back1 - 1, count);
        const i32 back3 = wrapBack(back2 - 1, count);
        const i32 ahead1 = wrapAhead(carousel_, count);
        const i32 ahead2 = wrapAhead(ahead1, count);
        const i32 ahead3 = wrapAhead(ahead2, count);

        carouselIconsSend({back3, back2, back1, carousel_, ahead1, ahead2, ahead3}, carouselTitle(titled));
        iconsSend_ = false;
    }
}

void APPWorkbench::carouselSwitch() {
    // 0x10220D50: the slide to 1.1 (at 5 a second, 2.5 for two), at least 0; the strip's frame by it;
    // the title changed at its middle (each change skipping the next update, +0x2E4); past 1 the
    // strip's weapon moved, the switch over, the seven around it with its title, the frame 0x33 next
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (switchSkip_) {
        switchSkip_ = false;
        return;
    }

    const bool two = switching_ == kSwitchBackTwo || switching_ == kSwitchOnTwo;
    slide_ = ai.MTH_FloatBlend(slide_, kSlideOvershoot, ai.TIME_GetDT() * (two ? kSwitchRateTwo : kSwitchRateOne));
    slide_ = ai.MTH_FloatMax(slide_, 0.0f);
    if (slide_ <= 1.0f) {
        i32 frame = 0;
        auto titleSend = [&](i32 neighbour) {
            carouselIconsSend(neighbours_, carouselTitle(neighbours_[size_t(neighbour)]));
            switchSkip_ = true;
        };

        switch (switching_) {
            case kSwitchOnTwo:
                frame = truncated(kStripLastFrame - slide_ * kStripFramesPerTwoSteps);
                if (frame <= kTitleFramePrevious && titleFar_) {
                    titleSend(kNeighbourNearest);  // (+0x300)
                    titleFar_ = false;
                }

                if (frame <= kTitleFrameNext && titleNext_) {
                    titleSend(kNeighbourTwoOn);  // (+0x304)
                    titleNext_ = false;
                }

                break;
            case kSwitchOn:
                frame = truncated(kStripLastFrame - slide_ * kStripFramesPerStep);
                if (frame <= kTitleFramePrevious && titleNext_) {
                    titleSend(kNeighbourNearest);
                    titleNext_ = false;
                }

                break;
            case kSwitchBack:
                frame = truncated(slide_ * kStripFramesPerStep + 1.0f);
                if (kTitleFrameNext <= frame && titleNext_) {
                    titleSend(kNeighbourNearest);
                    titleNext_ = false;
                }

                break;
            case kSwitchBackTwo:
                frame = truncated(slide_ * kStripFramesPerTwoSteps + 1.0f);
                if (kTitleFrameNext <= frame && titleFar_) {
                    titleSend(kNeighbourNearest);
                    titleNext_ = false;  // (as the DLL: the far one's test, the next one's flag)
                }

                if (kTitleFramePrevious <= frame && titleFar_) {
                    titleSend(kNeighbourTwoBack);  // (+0x2FC)
                    titleFar_ = false;
                }

                break;
            default:
                break;
        }

        if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, frame, false);
        return;
    }

    slide_ = ai.MTH_FloatMin(slide_, 1.0f);
    switch (switching_) {
        case kSwitchOnTwo:
            carouselRight(2);
            break;
        case kSwitchOn:
            carouselRight(1);
            break;
        case kSwitchBack:
            carouselLeft(1);
            break;
        case kSwitchBackTwo:
            carouselLeft(2);
            break;
        default:
            break;
    }

    switching_ = 0;
    slide_ = 0;

    const i32 count = i32(weapons_.size());
    const i32 back1 = wrapBack(carousel_ - 1, count);
    const i32 back2 = wrapBack(back1 - 1, count);
    const i32 back3 = wrapBack(back2 - 1, count);
    const i32 ahead1 = wrapAhead(carousel_, count);
    const i32 ahead2 = wrapAhead(ahead1, count);
    const i32 ahead3 = wrapAhead(ahead2, count);

    carouselIconsSend({back3, back2, back1, carousel_, ahead1, ahead2, ahead3}, carouselTitle(carousel_));
    carouselFrame_ = kStripRestFrame;
}

void APPWorkbench::carouselInput(f32 dt) {
    // 0x102212B0: nothing with the popup up or fewer than two weapons
    (void)dt;
    PlayerManager* controller = controller_;
    if (popup_ || weapons_.size() < 2 || !controller || !player_) return;

    if (!(controller->touchFlags() & kTouchReleased) || switching_ != 0) {
        // C (0x11B) or V (0x11C) in the menus' set, with the pad's slot (+4), no switch nor slide: the
        // current weapon one back (C, the strip to the left) or on (V)
        if (player_->pad == -1) return;

        if (controller->menuPressed(kMenuActionCarouselC) && switching_ == 0 && !sliding_) {
            weaponPrevious();  // 0x10220910
            switching_ = kSwitchBack;
        } else if (controller->menuPressed(kMenuActionCarouselV) && switching_ == 0 && !sliding_) {
            weaponNext();  // 0x10220930
            switching_ = kSwitchOn;
        } else {
            return;
        }

        notice(kNoticeCarouselPress);  // 0x101CF150
        carouselStart();
        titleNext_ = true;
        return;
    }

    // A tap released on the strip's zone (+0x2D4) and pressed in it (0x101D3560, 0x10196CC0), no
    // slide: by its x on the GamePad's screen (0x10196D20) 0.54..0.62 one on, 0.62..0.7 two,
    // 0.38..0.46 one back, 0.3..0.38 two. (The press's distance, MTH_VecDistance, is read and not used)
    if (controller->zoneReleased(carouselZone_) && controller->zoneStartInside(carouselZone_) && !sliding_) {
        const f32 x = controller->touchScreen().x;
        if (kTapOneOnFrom < x && x < kTapTwoOnFrom) {
            weaponNext();
            switching_ = kSwitchOn;
        } else if (kTapTwoOnFrom < x && x < kTapTwoOnTo) {
            weaponNext();
            weaponNext();
            switching_ = kSwitchOnTwo;
            titleFar_ = true;
        } else if (kTapOneBackFrom < x && x < kTapOneBackTo) {
            weaponPrevious();
            switching_ = kSwitchBack;
        } else if (kTapTwoBackFrom < x && x < kTapOneBackFrom) {
            weaponPrevious();
            weaponPrevious();
            switching_ = kSwitchBackTwo;
            titleFar_ = true;
        }

        if (switching_ != 0) {
            notice(kNoticeCarouselPress);
            carouselStart();
            titleNext_ = true;
        }
    }

    field2DE_ = false;
}

}  // namespace Rabbids
