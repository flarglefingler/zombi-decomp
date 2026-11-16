// rabbids::APPMacroMap's life: its reset, its on and off, its update (the input, the travel's level
// change, the inertia, the screen, the quick view) and its key guide (docs/gameplay/flow/macro_map.md 3).
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map_tables.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
// The HUD's GamePad part's health bar (its +0x14), which the travel hides
HudElement* healthBar() {
    Hud* hud = gameHud();
    HudDrc* part = hud ? hud->drcPart() : nullptr;
    return part ? part->healthBar() : nullptr;
}
}  // namespace

void APPMacroMap::reset() {
    // 0x10218230
    DRCApplication::reset();  // 0x101CF890
    readyKept_ = false;
    scrollX_ = scrollY_ = 0;
    contentWidth_ = contentHeight_ = 0;
    shown_ = false;
    zonePressed_ = false;
    for (Level& l : levels_) {
        l.visited = false;
        l.current = false;
        l.sewer = false;
        l.shelter = false;
        l.pin = false;
    }

    for (Link& k : links_) k.open = false;
    for (Region& r : regions_) r.on = false;
    currentPlace_ = kLevels;
    zombiePlace_ = kLevels;
    objectivePlace_ = kLevels;
    lostItemsPlace_ = kLevels;
    travel_ = quickView_ = false;  // (+0x8B4, +0x8B5: one word)
    popup_ = false;
    destination_ = -1;
    popupOpened_ = false;
    quickViewLevel_ = kLevels;
    bottomPress_ = false;
    zone_ = 0x80;
    placePending_ = false;
    placeNotice_ = kLevels;
    linkPending_ = false;
    linkNotice_ = kLinks;
    popupChoice_ = 0;
    popupTimer_ = 0;
}

void APPMacroMap::activeSet(bool on) {
    // 0x10215500
    DRCApplication::activeSet(on);  // 0x101CF350
    travelling_ = false;
    popup_ = false;
    if (!on) {
        if (manager_) manager_->macroMapAsksClear();  // (+0x6C1, +0x6C2)
        if (travel_) {
            if (HudElement* bar = healthBar()) bar->visibleSet(true);  // 0x10098A80(1)
            if (zone_ != 0x80) {
                if (controller_) controller_->zoneRemove(zone_);  // 0x10196BE0
                zone_ = 0x80;
            }
        }

        travel_ = quickView_ = false;
        return;
    }

    selection_ = currentPlace_;  // +0x8BC
    moving_ = false;
    stickDir_ = -1;
    flag1450_ = false;
    if (manager_) manager_->elementsShow(this);  // 0x102AF880
    sampleCount_ = 0;
    inertia_ = false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!travel_) {
        if (quickView_) quickViewTime_ = ai.TIME_Get();  // +0x144C
    } else {
        if (HudElement* bar = healthBar()) bar->visibleSet(false);
        lastTap_ = ai.TIME_Get();  // +0x79C
        auto frame1 = [](HudElement* e, i32 f) {
            if (e && (e->frame() != f || (e->flags() & 4))) {
                e->frameSet(f);
                e->flagsSet((e->flags() & ~4u) | 8u);
            }
        };

        frame1(text_.get(), 1);
        frame1(yes_.get(), 1);
        frame1(no_.get(), 1);
        frame1(content_.get(), 2);
        frame1(popupEl_.get(), 1);
        if (popupEl_) popupEl_->visibleSet(false);

        // The full screen's touch zone (0x10196AF0(0, 0, 1, 1)), the old one freed first
        if (controller_) {
            if (zone_ != 0x80) controller_->zoneRemove(zone_);
            zone_ = controller_->zoneAdd(0.0f, 0.0f, 1.0f, 1.0f);
        }

        // The sewer buttons' places (0x101253C0: +0x18, +0x1C)
        for (i32 i = 0; i < kLevels; i++) {
            Level& l = levels_[size_t(i)];
            if (!l.button) continue;
            l.button->placeKnow();
            buttonAt_[size_t(i)] = {l.button->x(), l.button->y(), 0};
        }
    }

    // The scroll: the current place's position, or the quick view's level's
    i32 at = currentPlace_;
    if (at != kLevels && 0 <= at) {
        scrollX_ = macro_map::kScrolls[size_t(at)][0];
        scrollY_ = macro_map::kScrolls[size_t(at)][1];
    }

    velocity_ = {};
    sampleCount_ = 0;
    if (at < kLevels) {
        if (quickView_) at = quickViewLevel_;

        // ([I] a negative or past-20 level: the DLL reads past the table; none in the data)
        if (0 <= at && at < kLevels) {
            scrollX_ = macro_map::kScrolls[size_t(at)][0];
            scrollY_ = macro_map::kScrolls[size_t(at)][1];
        }
    }
}

void APPMacroMap::update(f32 dt) {
    // 0x10217C30
    iconsUpdate();  // (vt+0x64)
    popupClosed_ = false;
    if (!readyKept_) {
        readyKept_ = ready();  // (vt+0x80)
        if (!readyKept_) return;
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    DRCManager* drc = manager_;
    const bool asked = drc && drc->askedIs(type_);  // 0x102ABF60

    shown_ = on_ || asked;

    // (Its first frame shown outside the travel: the texts of +0x14F8 and +0x14FC formatted and unused,
    // the constructor's −1: nothing)
    if (!quickView_ && on_ && !asked) {
        if (!travelling_) {
            input(dt);  // 0x10216770
        } else if (1.0f < ai.TIME_Get() - travelTime_) {
            // The destination's map's shortcut item (0x101B32E0 on the game manager's list)
            const i32 map = 0 <= destination_ && destination_ < kLevels ? m_LevelToMapId[size_t(destination_)] : 0;
            const GameManager* gm = GameManager::instance();
            const GameManager::ShortcutItem* item = gm ? gm->shortcutOfMap(map) : nullptr;

            if (item) {
                // (The telemetry counters' notices, TrackingGlobalManager 0x102E10C0(0x18) and 0x102E1280(0x24, …): [I] not mirrored)
                if (drc) drc->macroMapTravelClose();  // 0x102ACCF0
                const u32 state = item->targetMap.key();  // 0x101B1F40 ("GameManager shortcut list")
                if (Universe* u = Universe::instance()) {
                    u->saves().snapshot();                                // 0x101C0020
                    u->gameFlow().levelChange(state, map, 3, true);  // 0x101A0C00
                }
            }
        }

        if (inertia_) {
            // The inertia: the scroll moved by the velocity, which blends to 0 at 4 a second, stopped below 9
            scrollX_ = ai.TIME_GetDT() * velocity_.x + scrollX_;
            scrollY_ = ai.TIME_GetDT() * velocity_.y + scrollY_;
            velocity_.x = ai.MTH_FloatBlend(velocity_.x, 0.0f, ai.TIME_GetDT() * 4.0f);
            velocity_.y = ai.MTH_FloatBlend(velocity_.y, 0.0f, ai.TIME_GetDT() * 4.0f);
            if (ai.MTH_VecNorm(&velocity_) < 9.0f) {
                velocity_.y = 0;
                velocity_.x = 0;
                inertia_ = false;
            }
        }
    }

    if (shown_) {
        screenUpdate(dt);  // 0x10215B00
        if (quickView_ && m_QuickViewModeDuration < ai.TIME_Get() - quickViewTime_) {
            flags_ |= 1;
            quickView_ = false;
            if (drc) drc->macroMapQuickViewClose();  // 0x102ACCA0
        }
    }
}

void APPMacroMap::iconsUpdate() {
    // 0x102166A0
    if (!on_) return;
    if (quickView_) {
        iconsShow(false);  // 0x101CF510(0)
        return;
    }

    const GameManager* gm = GameManager::instance();
    const bool other = gm && 0 <= selection_ && selection_ < kLevels &&
                       gm->shortcutDiscovered(m_LevelToMapId[size_t(selection_)]) && currentPlace_ != selection_;

    iconSet(0, travel_ && other ? 2 : 0);  // 0x101CF4D0
    iconSet(3, 1);
    iconSet(5, travel_ ? 0 : 0xB);
    iconSet(6, travel_ ? 0 : 0xC);
    iconsShow(true);
}

}  // namespace rabbids
