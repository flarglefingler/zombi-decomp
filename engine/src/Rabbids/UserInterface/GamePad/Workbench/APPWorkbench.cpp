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

// APPWorkbench (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   APPWorkbench.cpp                  (no class of its own)
//   APPWorkbench.cpp         (no class of its own)

namespace Rabbids {

// rabbids::APPWorkbench: the GamePad's workbench application, its life (the readiness, the on and
// off, the update) and its weapons. The kits and the upgrade: app_workbench_perks.cpp; the
// weapons' carousel: APPWorkbench.cpp. docs/gameplay/workbench.md 4.
namespace {

constexpr u32 kPlayer = 1;  // FIRe's player 1: HUD_DRC_APPLICATION

// A weapon object's Weapon_Entity values (0x100D9140 on a model of _kit_PC_weapons: [I] the model's
// instance isn't made, T71 (3); its values are read off the model, the perks the player's bits)
bool weaponValues(u32 key, WeaponStats* out) {
    OBJ* model = key && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(key) : nullptr;
    if (!model) return false;
    for (i64 i = 0;; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(model, 0x45, i);
        if (!m) return false;
        const char* c = g_ai_EngineInterface->modelClassNameGet(m);
        if (!c || std::string_view(c) != "rabbids::Weapon_Entity") continue;

        return g_ai_EngineInterface->modelValuesRead(
            m,
            [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                const reflx::Reflected r(*instance, defaults);
                *static_cast<WeaponStats*>(context) = WeaponStats::read(r.view());
            },
            out);
    }
}

// The carousel's icons' texts (0x1021E0D0: DAT_10318D00 .. DAT_10341724)
constexpr const char* kIconTexts[13] = {"3", "2", "1", "7", "4", "5", "6", "13", "8", "9", "12", "10", "11"};

}  // namespace

APPWorkbench::APPWorkbench(const reflx::View& values) : DRCApplication(values) {
    // 0x1021D930: the base (0x101CE120), the lists empty, the five buttons' and the popup's zones none,
    // +0x2D0.. the carousel's, the table's 13 entries cleared, the frame's and the four remove
    // buttons' elements on FIRe's player 1 (0x101252B0), +0x19C 0x80
    for (size_t i = 0, n = values.arraySize("m_weaponObjectList"); i < n; i++)  // (+0xD8, 0x10222B70)
        m_weaponObjectList.push_back(values.keyElement("m_weaponObjectList", i).value_or(0));
    static const char* const kButtons[5] = {"dps_workbench_frame", "dps_workbench_remove_button_1",
                                            "dps_workbench_remove_button_2", "dps_workbench_remove_button_3",
                                            "dps_workbench_remove_button_4"};

    for (size_t i = 0; i < buttons_.size(); i++)
        buttons_[i].element = std::make_unique<HudElement>(kButtons[i], kPlayer);
}

APPWorkbench::~APPWorkbench() = default;

void APPWorkbench::reset() {
    // 0x10222A70
    DRCApplication::reset();  // 0x101CF890
    for (Button& b : buttons_) b.zone = 0x80;
    asked_ = -1;
    carouselZone_ = ~0u;  // (−1: its own "none", which the on and the off test)
    slide_ = 0;
    iconsSend_ = true;
    slideDone_ = false;
    field2DE_ = false;
    switchSkip_ = sliding_ = false;
    switching_ = 0;
    titleNext_ = titleFar_ = false;
    carouselFrame_ = -1;
    carousel_ = 0;
    movedLeft_ = movedRight_ = false;
    kitSelected_ = 0;
    kitStick_ = 0;
    popupZone_ = 0x80;
    popupChoice_ = 0;
    popupStick_ = 0;
}

bool APPWorkbench::ready() {
    // 0x1021EEE0
    if (!DRCApplication::ready()) return false;  // 0x101CF0B0
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (!actor || !actor->inventory()) return false;               // (its +0xDB0)
    Hud* hud = gameHud();                                     // 0x100241F0
    if (!hud) return false;

    // (0x102DB5C0's first active player's actor, read into a local nothing uses)
    hudDrc_ = hud->drcPart();  // (+0xD8)
    if (!hudDrc_) return false;

    // The popup's five elements, made once (0x101252B0 and vt+0x14)
    auto made = [](std::unique_ptr<HudElement>& e, const char* name) {
        if (e) return;
        e = std::make_unique<HudElement>(name, kPlayer);
        e->elementCreate();
    };

    made(popupEl_, "dps_workbench_popup");
    made(popupContentEl_, "dps_workbench_popup_content");
    made(textEl_, "dps_workbench_text");
    made(yesEl_, "dps_workbench_popup_yes");
    made(noEl_, "dps_workbench_popup_no");
    popup_ = false;
    DRCManager* drc = DRCManager::instance();
    inventory_ = drc ? drc->inventory() : nullptr;  // 0x102AABF0(0xC)
    for (Button& b : buttons_) b.element->elementCreate();  // vt+0x14

    // (Its object's sound kits, 0x10039B30, and an untracked list, 0x10039B10: [I] nothing plays
    // them, not kept)
    current_ = 0;

    // Each listed weapon (m_weaponObjectList's object's Weapon_Entity, 0x100D9140): seen by the game
    // player (0x1019A210) or held (0x101F7B80), made anew (0x10053FF0) and listed (+0x118); every
    // one listed in +0x128 too. ([I] The DLL reads a missing Weapon_Entity's fields: none here, skipped)
    for (u32 key : m_weaponObjectList) {
        Weapon w;
        if (!weaponValues(key, &w.weapon)) continue;
        w.type = w.weapon.weaponType;
        if (player_->itemIsSeen(w.type) || (inventory_ && inventory_->holds(w.type))) weapons_.push_back(w);
        all_.push_back(w);
    }

    for (i32 i = 0; i < 13; i++) carouselIconSet(i);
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

void APPWorkbench::carouselIconSet(i32 i) {
    // 0x1021E0D0
    Icon& c = icons_[size_t(i)];
    c.number = i + 1;
    c.index = i;
    c.set = true;
    c.text = kIconTexts[i];
}

void APPWorkbench::buttonZone(Button& b, bool small) {
    // 0x1021ECA0: the old zone freed; the element's place read (0x101258C0, 0x101253C0) and its
    // rectangle on the 1280 × 720 screen, the layout of 684 × 384 (`small` 0: offsets 298, 168) or
    // of 854 × 480 (1: 213, 120) centred on it (0x101CF2A0 / 0x101CF2E0 with layout 2)
    PlayerManager* in = controller_;
    if (b.zone != 0x80) {
        if (in) in->zoneRemove(b.zone);  // 0x10196BE0
        b.zone = 0x80;
    }

    HudElement& e = *b.element;
    e.placeRead();
    e.placeKnow();
    const f32 ox = (1280.0f - (small ? 854.0f : 684.0f)) * 0.5f, oy = (720.0f - (small ? 480.0f : 384.0f)) * 0.5f;
    const f32 bottom = e.height() + e.y(), right = e.width() + e.x();
    if (in)
        b.zone =
            in->zoneAdd((e.x() + ox) / 1280.0f, (e.y() + oy) / 720.0f, (right + ox) / 1280.0f, (bottom + oy) / 720.0f);
}

void APPWorkbench::activeSet(bool on) {
    // 0x1021FA00
    DRCApplication::activeSet(on);  // 0x101CF350
    popup_ = false;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    DRCManager* drc = manager_;
    PlayerManager* in = controller_;
    HudElement* health = hudDrc_ ? hudDrc_->healthBar() : nullptr;  // (+0xF0's +0x14)

    if (!on) {
        kitZonesRemove();  // 0x1021E270
        for (Button& b : buttons_)
            if (b.zone != 0x80) {
                if (in) in->zoneRemove(b.zone);
                b.zone = 0x80;
            }
        closeAsked_ = true;
        if (health) health->visibleSet(true);

        // FIRe's player 1, the manager's +0x630 (player 2's dps_call), shown (vt+0x74)
        if (fire && drc) fire->movieElementSetVisible(kPlayer, drc->callElement(), true);
        if (carouselZone_ != ~0u) {
            if (in) in->zoneRemove(carouselZone_);
            carouselZone_ = ~0u;
        }

        if (popupZone_ != 0x80) {
            if (in) in->zoneRemove(popupZone_);
            popupZone_ = 0x80;
        }

        return;
    }

    if (health) health->visibleSet(false);
    if (fire && drc) fire->movieElementSetVisible(kPlayer, drc->callElement(), false);
    kitsRefresh_ = closeAsked_ = false;  // (+0x179's word)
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
        Weapon w;
        if (!weaponValues(key, &w.weapon)) continue;
        w.type = w.weapon.weaponType;
        if (!(player_ && player_->itemIsSeen(w.type)) && !(inventory_ && inventory_->holds(w.type))) continue;
        for (i32 perk : {0, 1, 3, 2}) {
            i32& s = *stateOf(w, perk);
            s = player_ && player_->perkIs(w.type, u32(perk)) ? 3 : w.weapon.canHave(u32(perk)) ? 1 : 2;
            if (s == 3)
                w.weapon.perkSet(u32(perk), true);
            else if (s == 1)
                w.weapon.perkSet(u32(perk), false);
        }

        weapons_.push_back(w);
    }

    if (weapons_.empty()) {
        closeAsked_ = true;
        return;
    }

    buttonZone(buttons_[0], false);
    for (size_t i = 1; i < buttons_.size(); i++) buttonZone(buttons_[i], true);
    kitsMake();  // 0x1021F2F0
    for (const Kit& k : kits_) kitSend(k);
    fittingRefresh();  // 0x10222420
    statsSend();       // 0x10220200
    field17B_ = false;
    buttons_[0].element->visibleSet(true);
    if (drc) drc->elementsShow(this);  // 0x102AF880
    if (fire && drc) fire->movieElementGotoFrame(kPlayer, drc->workbenchElement(), 1, false);  // vt+0x84
    kitsRefresh_ = true;
    if (carouselZone_ == ~0u && in) carouselZone_ = in->zoneAdd(0.3f, 0.18f, 0.7f, 0.27f);
    textEl_->framePlaySet(1, false);
    yesEl_->framePlaySet(1, false);
    noEl_->framePlaySet(1, false);
    popupContentEl_->framePlaySet(2, false);
    popupEl_->framePlaySet(1, false);
    popupEl_->visibleSet(false);
    if (in) {
        if (popupZone_ != 0x80) in->zoneRemove(popupZone_);
        popupZone_ = in->zoneAdd(0.0f, 0.0f, 1.0f, 1.0f);
    }
}

void APPWorkbench::update(f32 dt) {
    // 0x102225A0
    DRCApplication::update(dt);  // 0x101CF6E0
    iconsUpdate();                   // vt+0x64
    popupClosed_ = false;
    for (Button& b : buttons_) b.element->update(dt);
    if (!on_ || closeAsked_) return;
    for (size_t i = 1; i < buttons_.size(); i++) buttons_[i].element->visibleSet(false);
    kitsInput(dt);      // 0x102217C0
    carouselUpdate();   // 0x10220960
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
        yesEl_->framePlaySet(popupChoice_ == 0 ? 2 : 1, false);
        noEl_->framePlaySet(popupChoice_ == 0 ? 1 : 2, false);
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
    i32 use = 0;
    if (size_t(kitSelected_) < kits_.size()) {
        const Kit& k = kits_[size_t(kitSelected_)];
        if (k.count != 0 && k.available) use = 6;
    }

    DRCApplication::iconSet(0, use);  // 0x101CF4D0
    DRCApplication::iconSet(3, 1);
    if (1 < weapons_.size()) {
        DRCApplication::iconSet(5, 0xB);
        DRCApplication::iconSet(6, 0xC);
    }

    iconsShow(true);  // 0x101CF510
}

i32 APPWorkbench::perkOfKit(i32 type) {
    // 0x1021E6E0
    switch (type) {
        case 0x1C3:
            return 0;
        case 0x1C4:
            return 1;
        case 0x1C5:
            return 4;
        case 0x1C6:
            return 5;
        case 0x1C7:
            return 2;
        case 0x1C8:
            return 3;
        default:
            return -1;
    }
}

i32* APPWorkbench::stateOf(Weapon& w, i32 perk) {
    // 0x102201B0's offsets: 0 +8, 1 +0xC, 2 +0x14, 3 +0x10; any other none
    switch (perk) {
        case 0:
            return &w.states[0];
        case 1:
            return &w.states[1];
        case 2:
            return &w.states[3];
        case 3:
            return &w.states[2];
        default:
            return nullptr;
    }
}

i32 APPWorkbench::stateOf(const Weapon& w, i32 perk) {
    i32* s = stateOf(const_cast<Weapon&>(w), perk);
    return s ? *s : 0;
}

Weapon_Entity* APPWorkbench::weaponInHandOfCurrent() const {
    // 0x1021E310's first part: the game player's actor's weapon in hand (vt+0x1D4) when its type is
    // the current weapon's
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    Weapon_Entity* w = actor ? actor->weaponInHand() : nullptr;
    if (!w || size_t(current_) >= weapons_.size()) return nullptr;

    return w->weaponType() == weapons_[size_t(current_)].type ? w : nullptr;
}

std::vector<APPWorkbench::WeaponLine> APPWorkbench::weapons() const {
    std::vector<WeaponLine> out;
    for (const Weapon& w : weapons_) out.push_back({w.type, w.states});
    return out;
}

std::vector<APPWorkbench::KitLine> APPWorkbench::kits() const {
    std::vector<KitLine> out;
    for (const Kit& k : kits_) out.push_back({k.index, k.icon, k.count, k.type, k.available});
    return out;
}

// rabbids::APPWorkbench's weapons' carousel: the strip at the top of the workbench's screen (FIRe's
// player 1, dps_carousel_weapon) with the weapons around the current one, its title, its switch by C
// and V or a tap on its sides (the mouse on PC) and its slide. As the DRC manager's carousel of the
// backpack's applications (Rabbids/UserInterface/GamePad/DrcManager/DrcManagerCarousel.cpp), for the weapons. The current
// weapon (+0xF4) moves at the switch's start, the strip's (+0x318) at its end.
// docs/gameplay/workbench.md 4.
namespace {

// (int) of a float: CVTTSS2SI, toward zero
i32 truncated(f32 v) { return i32(v); }

// 0x1021E990: the carousel's names by the table's index (English, in the DLL)
const char* carouselName(i32 index) {
    static const char* const kNames[13] = {"LgA1 Pistol",           "P226 Pistol",
                                           "Magnum Pistol",         "Double-Barrled Shotgun",
                                           "Model 870 Shotgun",     "My Tactical Shotgun",
                                           "Model 4 MK1 Carbine",   "Model 770 Carbine",
                                           "Hunting Crossbow",      "MP5 SD Sub-Machine Gun",
                                           "UMP45 Sub-Machine Gun", "AK-47 Assualt Rifle",
                                           "SA80a2 Assualt Rifle"};

    return 0 <= index && index < 13 ? kNames[index] : "";
}

// 0x1021EBC0: a weapon type's entry of the carousel's table (its icon)
i32 carouselIndex(i32 type) {
    switch (type) {
        case 2:
            return 4;
        case 4:
            return 8;
        case 0xB:
            return 10;
        case 0xC:
            return 9;
        case 0xD:
            return 2;
        case 0xE:
            return 1;
        case 0xF:
            return 3;
        case 0x10:
            return 5;
        case 0x11:
            return 6;
        case 0x12:
            return 7;
        case 0x13:
            return 0xB;
        case 0x14:
            return 0xC;
        default:
            return 0;
    }
}

}  // namespace

void APPWorkbench::weaponPrevious() {
    // 0x10220910: the current weapon one back (wrapping), both refreshes
    current_ -= 1;
    statsRefresh_ = kitsRefresh_ = true;
    if (current_ < 0) current_ = i32(weapons_.size()) - 1;
}

void APPWorkbench::weaponNext() {
    // 0x10220930
    current_ += 1;
    if (current_ == i32(weapons_.size())) current_ = 0;
    statsRefresh_ = kitsRefresh_ = true;
}

i32 APPWorkbench::carouselRight(i32 steps) {
    // 0x1021F6F0: with two weapons or more, the strip's weapon (+0x318) `steps` to the right
    // (wrapping), the asked one (+0x2D0) with it when they were the same
    const bool same = asked_ == carousel_;
    const i32 n = i32(weapons_.size());
    if (n < 2) return asked_;
    i32 i = 0;
    while (--steps > 0)
        if (n <= ++i) return i;
    const i32 v = (i + carousel_ + 1) % n;
    carousel_ = v;
    if (same) asked_ = v;

    return i;
}

void APPWorkbench::carouselLeft(i32 steps) {
    // 0x1021F760: `steps` to the left (each wrapping once)
    const i32 c = carousel_, n = i32(weapons_.size());
    if (n < 2) return;
    i32 k = 0, v = 0;
    while (true) {
        v = (carousel_ - k) - 1;
        if (v < 0) v += n;
        if (--steps < 1) break;
        if (n <= ++k) return;
    }

    carousel_ = v;
    if (asked_ == c) asked_ = v;
}

std::string APPWorkbench::carouselTitle(i32 i) const {
    // "%d - %ls" (0x102FDC20 into 0x104) of the table's entry i: its number (+0x20C) and the name of
    // its index (+0x208, 0x1021E990). The entry is the weapons' list's position, not its weapon's
    // (known-bugs.md #210)
    if (i < 0 || i >= 13) return " - ";
    const Icon& c = icons_[size_t(i)];

    return formatW(0x104, 0x103, "%d - %s", c.number, carouselName(c.index));
}

void APPWorkbench::carouselIconsSend(const std::array<i32, 7>& weapons, const std::string& title) const {
    // 0x1021F8B0: CarouselSetIconEvent on FIRe's player 1, each of the seven weapons' table text by its
    // type (0x1021EBC0, +0x202) and the title; with fewer than two weapons only the middle one, the
    // others "0"
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    const size_t n = weapons_.size();
    std::array<std::string, 8> texts;
    for (size_t u = 0; u < 8; u++) {
        const i32 w = weapons[u < 7 ? u : 6];
        const i32 type = 0 <= w && size_t(w) < n ? weapons_[size_t(w)].type : -1;
        const std::string& icon = icons_[size_t(carouselIndex(type))].text;

        if (u == 7)
            texts[u] = title;
        else if (n < 2)
            texts[u] = u == 3 ? icon : "0";
        else
            texts[u] = icon;
    }

    const char* argv[8];
    for (size_t i = 0; i < 8; i++) argv[i] = texts[i].c_str();
    fire->eventCall(kPlayer, "CarouselSetIconEvent", 8, argv);
}

void APPWorkbench::carouselStart() {
    // 0x10220720: a switch's start: the seven around the strip's weapon for the slide (to the left
    // four before it and two after, to the right two before and four after), sent with the asked
    // one's title, the slide 0; then the switch's first update skipped and the slide running (+0x2E4,
    // +0x2E5)
    const i32 n = i32(weapons_.size());
    const std::string title = carouselTitle(asked_);
    auto back = [n](i32 v) { return v < 0 ? v + n : v; };
    auto ahead = [n](i32 v) { return i32(u32(v + 1) % u32(n)); };
    const i32 c = carousel_;

    if (switching_ == 1 || switching_ == 2) {
        const i32 p1 = back(c - 1), p2 = back(p1 - 1), p3 = back(p2 - 1), p4 = back(p3 - 1);
        const i32 n1 = ahead(c), n2 = ahead(n1);
        neighbours_ = {p4, p3, p2, p1, c, n1, n2};
        carouselIconsSend(neighbours_, title);
        slide_ = 0;
    } else if (switching_ == -1 || switching_ == -2) {
        const i32 p1 = back(c - 1), p2 = back(p1 - 1);
        const i32 n1 = ahead(c), n2 = ahead(n1), n3 = ahead(n2), n4 = ahead(n3);
        neighbours_ = {p2, p1, c, n1, n2, n3, n4};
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
        fire->movieElementSetPosXY(kPlayer, carouselEl_, 854.0f * 0.5f, 0.0f);  // vt+0x64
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
        if (0.5f < slide_) {
            slide_ = ai.MTH_FloatBlend(slide_, 1.1f, dt * 40.0f);
            done = -0.01f < slide_ - 1.0f;
        } else if (slide_ < -0.5f) {
            slide_ = ai.MTH_FloatBlend(slide_, -1.0f, dt * 20.0f);
            done = slide_ + 1.0f < 0.01f;
        } else {
            slide_ = ai.MTH_FloatBlend(slide_, 0.0f, dt * 20.0f);
            done = slide_ < 0.01f;
        }

        if (done) {
            field2DE_ = false;
            sliding_ = false;
            if (0.9f < slide_) {
                iconsSend_ = true;
                carouselLeft(1);
                movedLeft_ = true;
            } else if (slide_ < -0.9f) {
                iconsSend_ = true;
                carouselRight(1);
                movedRight_ = true;
            }

            slideDone_ = true;
        }
    }

    // The strip's frame (slide × 50 + 51, toward zero) and the title of the weapon it's nearest
    const i32 n = i32(weapons_.size());
    if (n == 0) return;  // (never: the on with no weapon asks the close, and the update stops)
    const i32 frame = truncated(slide_ * 50.0f + 51.0f);
    i32 titled;
    if (76 <= frame) {
        titled = carousel_ - 1;
        if (titled < 0) titled += n;
    } else if (frame < 26) {
        titled = i32(u32(carousel_ + 1) % u32(n));
    } else {
        titled = carousel_;
    }

    iconsSend_ = true;
    if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, frame, false);  // vt+0x84
    if (iconsSend_) {
        auto back = [n](i32 v) { return v < 0 ? v + n : v; };
        const i32 p1 = back(carousel_ - 1), p2 = back(p1 - 1), p3 = back(p2 - 1);
        const i32 n1 = i32(u32(carousel_ + 1) % u32(n)), n2 = i32(u32(n1 + 1) % u32(n)), n3 = i32(u32(n2 + 1) % u32(n));

        carouselIconsSend({p3, p2, p1, carousel_, n1, n2, n3}, carouselTitle(titled));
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

    const bool two = switching_ == 2 || switching_ == -2;
    slide_ = ai.MTH_FloatBlend(slide_, 1.1f, ai.TIME_GetDT() * (two ? 2.5f : 5.0f));
    slide_ = ai.MTH_FloatMax(slide_, 0.0f);
    if (slide_ <= 1.0f) {
        i32 frame = 0;
        auto title = [&](i32 neighbour) {
            carouselIconsSend(neighbours_, carouselTitle(neighbours_[size_t(neighbour)]));
            switchSkip_ = true;
        };

        switch (switching_) {
            case -2:
                frame = truncated(101.0f - slide_ * 100.0f);
                if (frame <= 0x4C && titleFar_) {
                    title(3);  // (+0x300)
                    titleFar_ = false;
                }

                if (frame <= 0x1A && titleNext_) {
                    title(4);  // (+0x304)
                    titleNext_ = false;
                }

                break;
            case -1:
                frame = truncated(101.0f - slide_ * 50.0f);
                if (frame <= 0x4C && titleNext_) {
                    title(3);
                    titleNext_ = false;
                }

                break;
            case 1:
                frame = truncated(slide_ * 50.0f + 1.0f);
                if (0x1A <= frame && titleNext_) {
                    title(3);
                    titleNext_ = false;
                }

                break;
            case 2:
                frame = truncated(slide_ * 100.0f + 1.0f);
                if (0x1A <= frame && titleFar_) {
                    title(3);
                    titleNext_ = false;  // (as the DLL: the far one's test, the next one's flag)
                }

                if (0x4C <= frame && titleFar_) {
                    title(2);  // (+0x2FC)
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
        case -2:
            carouselRight(2);
            break;
        case -1:
            carouselRight(1);
            break;
        case 1:
            carouselLeft(1);
            break;
        case 2:
            carouselLeft(2);
            break;
        default:
            break;
    }

    switching_ = 0;
    slide_ = 0;
    const i32 n = i32(weapons_.size());
    auto back = [n](i32 v) { return v < 0 ? v + n : v; };
    const i32 p1 = back(carousel_ - 1), p2 = back(p1 - 1), p3 = back(p2 - 1);
    const i32 n1 = i32(u32(carousel_ + 1) % u32(n)), n2 = i32(u32(n1 + 1) % u32(n)), n3 = i32(u32(n2 + 1) % u32(n));

    carouselIconsSend({p3, p2, p1, carousel_, n1, n2, n3}, carouselTitle(carousel_));
    carouselFrame_ = 0x33;
}

void APPWorkbench::carouselInput(f32 dt) {
    // 0x102212B0: nothing with the popup up or fewer than two weapons
    (void)dt;
    PlayerManager* in = controller_;
    if (popup_ || weapons_.size() < 2 || !in || !player_) return;
    if (!(in->touchFlags() & 0x20) || switching_ != 0) {
        // C (0x11B) or V (0x11C) in the menus' set, with the pad's slot (+4), no switch nor slide: the
        // current weapon one back (C, the strip to the left) or on (V)
        if (player_->pad == -1) return;
        if (in->menuPressed(0x11B) && switching_ == 0 && !sliding_) {
            weaponPrevious();  // 0x10220910
            switching_ = 1;
        } else if (in->menuPressed(0x11C) && switching_ == 0 && !sliding_) {
            weaponNext();  // 0x10220930
            switching_ = -1;
        } else {
            return;
        }

        notice(0x11);  // 0x101CF150
        carouselStart();
        titleNext_ = true;
        return;
    }

    // A tap released on the strip's zone (+0x2D4) and pressed in it (0x101D3560, 0x10196CC0), no
    // slide: by its x on the GamePad's screen (0x10196D20) 0.54..0.62 one on, 0.62..0.7 two,
    // 0.38..0.46 one back, 0.3..0.38 two. (The press's distance, MTH_VecDistance, is read and not used)
    if (in->zoneReleased(carouselZone_) && in->zoneStartInside(carouselZone_) && !sliding_) {
        const f32 x = in->touchScreen().x;
        if (0.54f < x && x < 0.62f) {
            weaponNext();
            switching_ = -1;
        } else if (0.62f < x && x < 0.7f) {
            weaponNext();
            weaponNext();
            switching_ = -2;
            titleFar_ = true;
        } else if (0.38f < x && x < 0.46f) {
            weaponPrevious();
            switching_ = 1;
        } else if (0.3f < x && x < 0.38f) {
            weaponPrevious();
            weaponPrevious();
            switching_ = 2;
            titleFar_ = true;
        }

        if (switching_ != 0) {
            notice(0x11);
            carouselStart();
            titleNext_ = true;
        }
    }

    field2DE_ = false;
}

}  // namespace Rabbids
