#include <algorithm>

#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Triggers/ActivatorEvent.h"

// PlayerManagerLists (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerManagerLists.cpp              (no class of its own)
//   PlayerManagerLists.cpp  (no class of its own)
//   PlayerManagerLists.cpp       (no class of its own)

namespace Rabbids {

// The game player's items seen (+0x50): docs/gameplay/inventory.md 13.
namespace {
constexpr u32 kFlowMultiplayer = 0x40;  // GF+0x84 bit 6
}  // namespace

i32 Player::seenSlot(i32 item) {
    // 0x1019A2E0: the types' ranges packed one after the other
    if (0x267 < item) return -1;
    i32 s = item;
    if (600 < item) s -= 0x3F;
    if (500 < item) s -= 0x2C;
    if (0x1C2 < item) s -= 0x32;
    if (400 < item) s -= 0x60;
    if (300 < item) s -= 0x56;
    if (200 < item) s -= 0x5A;
    if (100 < item) s -= 0xF;
    if (0x50 < item) s -= 0x3A;
    if (0 < item) s -= 1;

    return s;
}

void Player::itemSeen(i32 item, bool notice) {
    // 0x10199D90
    for (;;) {
        const u32 slot = u32(seenSlot(item));
        if (slot < 0x70) {
            // (with `notice`, the save manager's 0x101BB530 on U+0xA4: a read, its result unused)
            const bool first = !seenItems[slot].seen;
            seenItems[slot].seen = true;
            seenItems[slot].item = item;

            // The first time with the notice, outside multiplayer (GF+0x84 bit 6): the players list's line
            // for the item (0x102DC330), which the dialogue manager plays
            if (first && notice) {
                Universe* universe = Universe::instance();
                const bool multiplayer = universe && (universe->gameFlow().flags() & kFlowMultiplayer);
                if (!multiplayer)
                    if (PlayerManager* manager = PlayerManager::instance()) manager->itemDiscoveryPlay(item);
            }
        }

        // A weapon (1..0x16): its ammunition seen too, without the notice
        if (u32(item - 1) > 0x15) return;
        const i32 ammo = Inventory::ammunitionTypeOf(item);  // 0x10053670
        if (ammo == -1 || ammo == item) return;
        notice = false;
        item = ammo;
    }
}

void Player::perkSet(i32 weapon, u32 perk) {
    // 0x10199E40 (the save's 0x101BB530 first: [I] a read, unused)
    if (u32(weapon - 1) >= 0x16 || perk >= 6) return;
    seenItems[size_t(weapon - 1)].perks |= u8(1u << perk);  // +0x4D + 8 × weapon
}

bool Player::perkIs(i32 weapon, u32 perk) const {
    // 0x1019A240
    if (u32(weapon - 1) >= 0x16 || perk >= 6) return false;
    return (seenItems[size_t(weapon - 1)].perks >> perk) & 1;
}

void Player::weaponProgressionRestore(const std::vector<WeaponState>& states) {
    // 0x1019A460
    for (SeenItem& e : seenItems) e = SeenItem{};  // (+0x50 −1, the u16 at +0x54 0)
    for (const WeaponState& w : states) {
        if (w.known) {
            const i32 t = w.type;
            if (t < 0x268) {
                const u32 slot = u32(seenSlot(t));
                if (slot < 0x70) {
                    seenItems[slot].seen = true;
                    seenItems[slot].item = t;
                }
            }

            if (u32(t - 1) < 0x16) {
                const i32 ammo = Inventory::ammunitionTypeOf(t);  // 0x10053670
                if (ammo != -1 && ammo != t) itemSeen(ammo, false);  // 0x10199D90
            }
        }

        if (0 < w.type && w.type < 0x17)
            for (const auto& perk : w.perks)
                if (perk.second) perkSet(w.type, u32(perk.first));  // 0x10199E40
    }
}

std::vector<Player::WeaponState> Player::weaponProgressionCapture() const {
    // 0x1019A5C0
    std::vector<WeaponState> out;
    for (const SeenItem& e : seenItems) {
        WeaponState w;
        w.type = e.item;
        w.known = e.seen;
        if (0 < e.item && e.item < 0x17)
            for (u32 u = 0; u < 6; u++) w.perks.push_back({i32(u), perkIs(e.item, u)});
        out.push_back(std::move(w));
    }

    return out;
}

bool Player::itemIsSeen(i32 item) const {
    // 0x1019A210
    const u32 slot = u32(seenSlot(item));
    return slot < 0x70 && seenItems[slot].seen;
}

// The Prepper's remark when an item is seen for the first time (docs/gameplay/flow/dialogues.md 8).
namespace {
constexpr i32 kTextFile = 0;       // the manager's own text modifier's file 0: PlayerItemDiscovery.txd
constexpr i32 kSubEntry = 0;       // the entry itself, not a variant
constexpr i32 kLinePriority = 1;   // above a line of priority 0, below the scripts' 3
}  // namespace

void PlayerManager::itemDiscoveryPlay(i32 item) {
    // 0x102DC330: the first row with that item type
    for (const ItemDiscoveryDialog& row : m_ItemDiscoveryDialogs) {
        if (row.itemType != item) continue;

        // 0x10298830(object, file, random, rank, sub-entry, priority)
        if (DialogManager* dialogs = DialogManager::instance())
            dialogs->ownerPlay(object, kTextFile, false, row.txdRank, kSubEntry, kLinePriority);
        return;
    }
}

// The player manager's cinematic list and current event (DLL 0x10289660..0x102898F0).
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

}  // namespace Rabbids
