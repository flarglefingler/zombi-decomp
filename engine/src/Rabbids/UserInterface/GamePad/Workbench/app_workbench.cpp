// rabbids::APPWorkbench: the GamePad's workbench application, its life (the readiness, the on and
// off, the update) and its weapons. The kits and the upgrade: app_workbench_perks.cpp; the
// weapons' carousel: app_workbench_carousel.cpp. docs/gameplay/workbench.md 4.
#include "Rabbids/UserInterface/GamePad/Workbench/app_workbench.h"

#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/tuning.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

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

}  // namespace rabbids
