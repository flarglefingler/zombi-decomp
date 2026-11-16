// The player manager's cinematic list and current event (DLL 0x10289660..0x102898F0).

#include "Rabbids/Player/PlayerManager/player_manager.h"

#include <algorithm>

#include "Rabbids/UserInterface/GamePad/app_quest_items.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/viewport_manager.h"
#include "Rabbids/Triggers/activator_event.h"

namespace rabbids {

bool PlayerManager::cinematicCanStart(const ActivatorEvent* candidate) const {
    // 0x10288E40: a current cinematic blocks a new one of equal or lower
    // priority. A kind-0 event never asks this question (0x1014DBF0).
    return !cinematicCurrent_ || (candidate && candidate->priority() > cinematicCurrent_->priority());
}

void PlayerManager::cinematicAdd(ActivatorEvent* event) {
    // 0x102896C0: no duplicate in the list.
    if (event && std::find(cinematicList_.begin(), cinematicList_.end(), event) == cinematicList_.end())
        cinematicList_.push_back(event);
}

namespace {
// The DRC manager's minimap (0x102AABF0(0xB)) shown or not (0x101E85B0), the cinematics' part
void minimapVisibleSet(bool visible) {
    if (DRCManager* drc = DRCManager::instance())
        if (auto* map = dynamic_cast<MiniMap*>(drc->applicationAt(DRCManager::kMiniMap))) map->visibleSet(visible);
}
}  // namespace

void PlayerManager::cinematicSet(ActivatorEvent* event) {
    // 0x10289660 first clears the skip prompt's armed flag (the old event's cancel hides no button),
    // cancels the old current event (0x10289730: the minimap shown again), then replaces it, the skip
    // timer reset, the minimap hidden
    cinematicSkipArmed_ = false;
    if (cinematicCurrent_ && cinematicCurrent_ != event) {
        ActivatorEvent* old = cinematicCurrent_;
        cinematicCurrent_ = nullptr;
        old->cancel();
        cinematicSkipStart_ = -1.0f;
        minimapVisibleSet(true);
    }

    cinematicCurrent_ = event;
    cinematicSkipStart_ = -1.0f;
    minimapVisibleSet(false);
    cinematicRefresh(event);
}

void PlayerManager::cinematicRemove(ActivatorEvent* event) {
    if (cinematicCurrent_ == event) {
        // 0x10289730: event 6 leaves the whole state-6 branch; the minimap shown again
        cinematicCurrent_ = nullptr;
        event->cancel();

        // The skip prompt's timer reset; an armed prompt disarmed and its button hidden (with the
        // game flow's menu, GF+0xCC)
        cinematicSkipStart_ = -1.0f;
        if (cinematicSkipArmed_) {
            cinematicSkipArmed_ = false;
            if (GameFlow::instance()) skipButtonShow(false);  // 0x101A4950(0)
        }

        minimapVisibleSet(true);
        cinematicRefresh(nullptr);
    }

    // 0x102897D0: erase one kind-0 event, retaining list order.
    std::erase(cinematicList_, event);
}

void PlayerManager::cinematicReset() {
    cinematicList_.clear();
    cinematicCurrent_ = nullptr;
}

void PlayerManager::cinematicForget(const ActivatorEvent* event) {
    std::erase(cinematicList_, event);
    if (cinematicCurrent_ == event) cinematicCurrent_ = nullptr;
}

namespace {
// 0x100013D0: any slot of the keyboard table just pressed
bool anyKeySlotJustPressed() {
    for (i32 slot = 0; slot < 128; slot++)
        if (slotKeyJustPressed(slot, false)) return true;
    return false;
}
}  // namespace

void PlayerManager::cinematicSkipUpdate(f32 promptDuration) {
    // 0x10289910
    ActivatorEvent* event = cinematicCurrent_;
    if (!event || !event->userCanSkip()) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The skip keys (a pad's button 2, the keyboard table's slots 0, 0x65 and 0x63: 0x101A13A0(2),
    // 0x100015C0), or else any of the pads' other buttons or any key
    const bool skipKey = padsJustPressed(2) || slotKeyJustPressed(0, false) || slotKeyJustPressed(0x65, false) ||
                         slotKeyJustPressed(0x63, false);
    bool pressed = skipKey;

    if (!pressed) {
        for (const u32 mask :
             {1u, 4u, 8u, 0x10u, 0x20u, 0x40u, 0x80u, 0x400u, 0x800u, 0x1000u, 0x4000u, 0x8000u, 0x2000u, 0x200u})
            pressed = pressed || padsJustPressed(mask);
        pressed = pressed || anyKeySlotJustPressed();
    }

    if (cinematicSkipArmed_) pressed = skipKey;
    if (pressed) {
        if (cinematicSkipStart_ < 0.0f) {
            cinematicSkipStart_ = ai.TIME_Get();
            cinematicSkipArmed_ = false;
            if (GameFlow::instance()) skipButtonShow(true);  // 0x101A4950(1)
        } else if (ai.TIME_Elapsed(cinematicSkipStart_, 0.2f) != 0) {
            cinematicRemove(event);  // 0x10289730
        }
    } else if (cinematicSkipStart_ >= 0.0f) {
        if (ai.TIME_Elapsed(cinematicSkipStart_, promptDuration) == 0)
            cinematicSkipArmed_ = true;
        else
            cinematicSkipStart_ = -1.0f;
    }
}

void PlayerManager::cinematicRefresh(ActivatorEvent* event) {
    // 0x102898F0 refreshes only the current event. 0x10288AD0 lays out
    // FIRe's players from the current event and the background list.
    if (event && event != cinematicCurrent_) return;

    // 0x10288AD0 relayouts the views before it sends FIRe's player mask;
    // 0x102E0040 reads the same hide-player and hide-NPC queries into display2.
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
    GameFlow* flow = GameFlow::instance();
    if (flow) flow->firePlayersSet(cinematicHidesHUD() ? 0x240u : 0x3F7u);

    // Then, outside multiplayer (the flow's bit 0x40), the cinematic survivor's backpack: hidden
    // (0x102DCDC0(-1)) while the current event has m_DisplayBackpackInCine (+0x30) clear, else at
    // the quest items' backpack size (the DRC manager's +0x284, 0x102AAF70 -> 0x10210AD0)
    if (flow && (flow->flags() & GameFlow::kFlagMultiplayer)) return;
    if (cinematicCurrent_ && !cinematicCurrent_->displayBackpackInCine()) {
        cineBackpackShow(-1);
        return;
    }

    const DRCManager* drc = DRCManager::instance();
    const APPQuestItems* quest = drc ? drc->questItems() : nullptr;
    cineBackpackShow(quest ? quest->backpack() : -1);
}

namespace {
bool cinematicFlag(const ActivatorEvent* current, const std::vector<ActivatorEvent*>& background,
                   bool (ActivatorEvent::*flag)() const, bool requirePlaying) {
    if (current && (!requirePlaying || current->playing()) && (current->*flag)()) return true;
    for (const ActivatorEvent* event : background)
        if (event && (event->*flag)()) return true;
    return false;
}
}  // namespace

bool PlayerManager::cinematicLocksInputs() const {
    // 0x10288D60 alone omits the current event's +0xF5 playing test.
    return cinematicFlag(cinematicCurrent_, cinematicList_, &ActivatorEvent::lockInputs, false);
}

bool PlayerManager::cinematicLocksPlayers() const {
    return cinematicFlag(cinematicCurrent_, cinematicList_, &ActivatorEvent::lockPlayers, true);
}

bool PlayerManager::cinematicAllowsPause() const {
    // 0x10288D00
    const GameFlow* flow = GameFlow::instance();
    if (flow && (flow->flags() & GameFlow::kFlagMultiplayer)) return true;
    return !cinematicLocksPlayers() && !cinematicLocksInputs() && !(cinematicCurrent_ && cinematicCurrent_->playing());
}

bool PlayerManager::cinematicHidesPlayers() const {
    return cinematicFlag(cinematicCurrent_, cinematicList_, &ActivatorEvent::hidePlayers, true);
}

bool PlayerManager::cinematicLocksNPCs() const {
    return cinematicFlag(cinematicCurrent_, cinematicList_, &ActivatorEvent::lockNPCs, true);
}

bool PlayerManager::cinematicHidesNPCs() const {
    return cinematicFlag(cinematicCurrent_, cinematicList_, &ActivatorEvent::hideNPCs, true);
}

bool PlayerManager::cinematicHidesHUD() const {
    return cinematicFlag(cinematicCurrent_, cinematicList_, &ActivatorEvent::hideHUD, true);
}

bool PlayerManager::cinematicHidesCrosshair() const {
    return cinematicFlag(cinematicCurrent_, cinematicList_, &ActivatorEvent::hideCrosshair, true);
}

}  // namespace rabbids
