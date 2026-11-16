// rabbids::APPMacroMap's screen: its elements on FIRe's player 2 (HUD_COMMANDER's dps_macro_map_content),
// made at its readiness and sent each update, and the scroll kept within the map (docs/gameplay/flow/
// macro_map.md 3).
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"

#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map_tables.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Flow/Missions/mission_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 2;

// An element made once (0x1000C300(0x3C), 0x101252B0 on player 2, vt+0x14) when its name exists
void make(std::unique_ptr<HudElement>& e, const char* name) {
    if (e || !name) return;
    e = std::make_unique<HudElement>(name, kPlayer);
    e->elementCreate();
}

// The DLL's inline show / hide (0x10098A80's body)
void show(HudElement* e, bool on) {
    if (e) e->visibleSet(on);
}

}  // namespace

bool APPMacroMap::ready() {
    // 0x10214280
    if (!DRCApplication::ready()) return false;  // 0x101CF0B0
    const PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor || !actor->inventory()) return false;  // (vt+0x12C's +0xDB0)
    Hud* hud = gameHud();                        // 0x100241F0
    if (!hud) return false;

    // (0x102DB5C0: the first game player of state 1 with an actor, unused)
    hudDrc_ = hud->drcPart();  // (its +0xD8, +0x758)
    if (!hudDrc_) return false;
    DRCManager* drc = DRCManager::instance();  // (the AI manager's +0x5C, kept at +0x94)
    if (!drc || drc->macroMapElement() == -1) return false;

    // The game player 0's controller (+0x34, +0xA0: the player manager stands in, T10); the map's size
    // (dps_macro_map, FIRe vt+0x94)
    controller_ = PlayerManager::instance();
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
        fire->movieElementSizeGet(kPlayer, drc->macroMapElement(), &contentWidth_, &contentHeight_);
    for (i32 i = 0; i < kLevels; i++) {
        Level& l = levels_[size_t(i)];
        make(l.objective, macro_map::kObjectives[i]);
        make(l.zombie, macro_map::kZombies[i]);
        make(l.part, macro_map::kParts[i]);
        make(l.glow, macro_map::kGlows[i]);
        make(l.sewerEl, macro_map::kSewers[i]);
        if (!l.button && macro_map::kSewerButtons[i]) {
            make(l.button, macro_map::kSewerButtons[i]);
            l.button->update(g_AIFunctionTable->TIME_GetDT());  // (vt+0x10)
        }

        make(l.shelterEl, macro_map::kShelters[i]);
        make(l.flag, macro_map::kShelterFlags[i]);
        make(l.pinEl, macro_map::kPins[i]);
    }

    for (i32 i = 0; i < kLinks; i++) make(links_[size_t(i)].element, macro_map::kLinks[i]);
    for (i32 i = 0; i < kRegions; i++) {
        Region& r = regions_[size_t(i)];
        if (!r.name) {
            make(r.name, macro_map::kRegions[i]);
            r.on = false;
        }
    }

    make(frame_, "dps_macromap_screenframe");
    make(mask_, "dps_macromap_mask");
    make(black_, "dps_macromap_blackbackground");
    make(popupEl_, "dps_macromap_popup");
    make(content_, "dps_macromap_popup_content");
    make(text_, "dps_macromap_text");
    make(yes_, "dps_macromap_popup_yes");
    make(no_, "dps_macromap_popup_no");
    popup_ = false;
    make(back_, "dps_macro_map_back_button");
    popupChoice_ = 0;
    popupTimer_ = 0;

    return true;
}

void APPMacroMap::scrollKeep(f32 dt) {
    // 0x10213B00
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    (void)dt;
    if (171.0f < scrollX_) scrollX_ = 171.0f;
    const f32 left = -((contentWidth_ - 684.0f) + 171.0f);
    if (scrollX_ <= left) scrollX_ = left;
    if (ai.MTH_FloatNullEpsilon(scrollX_) == 0 && 0.0f < scrollX_ && !dragging_) {
        scrollX_ = ai.MTH_FloatBlend(scrollX_, 0.0f, ai.TIME_GetDT() * 10.0f);
        velocity_.x = 0;
    }

    if (scrollX_ <= -(contentWidth_ - 684.0f) && !dragging_) {
        scrollX_ = ai.MTH_FloatBlend(scrollX_, -(contentWidth_ - 684.0f), ai.TIME_GetDT() * 10.0f);
        velocity_.x = 0;
    }

    if (96.0f < scrollY_) {
        scrollY_ = 96.0f;
        velocity_.y = 0;
    }

    const f32 top = -((contentHeight_ - 384.0f) + 96.0f);
    if (scrollY_ <= top) {
        scrollY_ = top;
        velocity_.y = 0;
    }

    if (0.0f < scrollY_ && !dragging_) scrollY_ = ai.MTH_FloatBlend(scrollY_, 0.0f, ai.TIME_GetDT() * 10.0f);
    if (scrollY_ <= -(contentHeight_ - 384.0f) && !dragging_)
        scrollY_ = ai.MTH_FloatBlend(scrollY_, -(contentHeight_ - 384.0f), ai.TIME_GetDT() * 10.0f);
}

void APPMacroMap::screenUpdate(f32 dt) {
    // 0x10215B00
    scrollKeep(dt);
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    DRCManager* drc = manager_;
    f32 x = scrollX_, y = scrollY_;

    // Outside the travel and the quick view the carousel's ratio (0x102AAF80: 1) × 384 + the scroll − 384
    if (!travel_ && !quickView_) y = 1.0f * 384.0f + (scrollY_ - 384.0f);
    if (fire && drc) fire->movieElementSetPosXY(kPlayer, drc->macroMapContentElement(), x + 85.0f, y + 48.0f);
    if (frame_) frame_->positionSet(85.0f, 48.0f);  // (vt+4)
    if (black_) black_->positionSet(85.0f, 48.0f);
    const GameManager* gm = GameManager::instance();
    const MissionManager* mm = MissionManager::instance();  // (DAT_1039602C)
    for (i32 i = 0; i < kLevels; i++) {
        Level& l = levels_[size_t(i)];
        show(l.part.get(), l.visited);
        if (lostItemsPlace_ == kLevels) {
            // The mission manager's objective at the level (0x102E6E20)
            if (l.objective) show(l.objective.get(), mm ? mm->macroMapObjective(i) : false);
        } else {
            show(l.objective.get(), lostItemsPlace_ == i);
        }

        show(l.zombie.get(), zombiePlace_ == i);
        show(l.glow.get(), l.current);
        const bool sewer = l.sewer && l.visited;
        show(l.sewerEl.get(), sewer);
        if (l.button) {
            const bool button = travel_ && sewer;
            show(l.button.get(), button);
            if (button) {
                const bool open = gm && gm->shortcutDiscovered(m_LevelToMapId[size_t(i)]);  // 0x101B3520
                if (i == currentPlace_ || !open) {
                    if (l.button->frame() != 1 || (l.button->flags() & 4)) {
                        l.button->frameSet(1);
                        l.button->flagsSet((l.button->flags() & ~4u) | 8u);
                    }
                } else if (i == selection_) {
                    if (destination_ == -1) l.button->framePlaySet(2, false);  // 0x10096440
                } else if (i == destination_) {
                    l.button->framePlaySet(2, false);
                } else {
                    l.button->framePlaySet(3, false);
                }
            }
        }

        show(l.shelterEl.get(), l.shelter);
        show(l.flag.get(), i == shelter_);
        show(l.pinEl.get(), l.pin);
    }

    for (Level& l : levels_) {
        for (HudElement* e : {l.zombie.get(), l.objective.get(), l.part.get(), l.glow.get(), l.sewerEl.get(),
                              l.button.get(), l.shelterEl.get(), l.flag.get(), l.pinEl.get()})
            if (e) e->update(dt);  // (vt+0x10)
    }

    for (Link& k : links_)
        if (k.element) {
            show(k.element.get(), k.open);
            k.element->update(dt);
        }
    for (i32 i = 0; i < kRegions; i++) {
        Region& r = regions_[size_t(i)];
        if (!r.name) continue;
        show(r.name.get(), regionVisited(i));
        r.name->update(dt);
    }

    if (frame_) {
        show(frame_.get(), true);
        frame_->update(dt);
    }

    if (popupEl_) {
        if (!popup_ || !travel_) {
            show(popupEl_.get(), false);
        } else {
            show(popupEl_.get(), true);
            show(content_.get(), true);

            // Its content's frame the destination + 2
            if (content_->frame() != destination_ + 2 || (content_->flags() & 4)) {
                content_->frameSet(destination_ + 2);
                content_->flagsSet((content_->flags() & ~4u) | 8u);
            }

            show(text_.get(), true);
            show(yes_.get(), true);
            show(no_.get(), true);

            // Yes at frame 2 and no at 1 while yes is chosen, else the other way
            auto frameAt = [](HudElement* e, i32 f) {
                if (e->frame() != f || (e->flags() & 4)) {
                    e->frameSet(f);
                    e->flagsSet((e->flags() & ~4u) | 8u);
                }
            };

            frameAt(yes_.get(), popupChoice_ == 0 ? 2 : 1);
            frameAt(no_.get(), popupChoice_ == 0 ? 1 : 2);
        }

        popupEl_->update(dt);
        content_->update(dt);
        text_->update(dt);
        yes_->update(dt);
        no_->update(dt);
    }

    if (mask_) {
        show(mask_.get(), true);
        mask_->update(dt);
    }

    if (black_) {
        show(black_.get(), true);
        black_->update(dt);
    }

    if (back_) {
        show(back_.get(), travel_);
        back_->update(dt);
    }
}

}  // namespace rabbids
