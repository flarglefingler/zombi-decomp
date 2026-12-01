#include <algorithm>

#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Triggers/ActivatorEvent.h"

// PlayerManagerLists: the players list's small lists, in three parts.
//   1. The game player's items seen (Player::seenItems, +0x50): the slot of an item type, the "seen" marks, the
//      weapons' perk bits, and the save's weaponProgression restore and capture (docs/gameplay/inventory.md 13).
//   2. The Prepper's remark when an item is seen for the first time: PlayerManager::itemDiscoveryPlay
//      (docs/gameplay/flow/dialogues.md 8).
//   3. The PlayerManager's cinematic list and current event: add, set, remove, the skip prompt and the flags that
//      the events lock or hide (DLL 0x10289660..0x102898F0).
// Was: player_items_seen.cpp, player_manager_item_discovery.cpp, player_manager_cinematic.cpp.
// Each part keeps its own comments, addresses and markers.

namespace Rabbids {

// The game player's items seen (+0x50): docs/gameplay/inventory.md 13.
namespace {

constexpr u32 kFlowMultiplayer = 0x40;  // GF+0x84 bit 6

constexpr u32 kSeenSlotCount = 0x70;    // the table's slots, 8 bytes each (+0x50)
constexpr i32 kItemTypeCount = 0x268;   // the item types 0..0x267 have a slot, none past it (0x1019A2E0)
constexpr u32 kWeaponTypeCount = 0x16;  // the weapon types 1..0x16 (0x10199D90, 0x10199E40)
constexpr i32 kLastWeaponType = 0x16;   // the last of them
constexpr u32 kPerkCount = 6;           // a weapon's perks 0..5 (0x10199E40, 0x1019A240)

// The item types' ranges packed one after the other (0x1019A2E0): above each boundary, the number of type ids
// the packing skips is taken off the slot. Listed from the highest boundary down, as the DLL subtracts them.
constexpr i32 kPackAbove600 = 600;  // boundary: a type above 600 ...
constexpr i32 kPackGap600 = 0x3F;   // ... loses this many slots (and so on for each pair)
constexpr i32 kPackAbove500 = 500;
constexpr i32 kPackGap500 = 0x2C;
constexpr i32 kPackAbove450 = 0x1C2;
constexpr i32 kPackGap450 = 0x32;
constexpr i32 kPackAbove400 = 400;
constexpr i32 kPackGap400 = 0x60;
constexpr i32 kPackAbove300 = 300;
constexpr i32 kPackGap300 = 0x56;
constexpr i32 kPackAbove200 = 200;
constexpr i32 kPackGap200 = 0x5A;
constexpr i32 kPackAbove100 = 100;
constexpr i32 kPackGap100 = 0xF;
constexpr i32 kPackAbove80 = 0x50;
constexpr i32 kPackGap80 = 0x3A;

}  // namespace

i32 Player::seenSlot(i32 item) {
    // 0x1019A2E0: the types' ranges packed one after the other
    if (item >= kItemTypeCount) return -1;

    i32 slot = item;
    if (kPackAbove600 < item) slot -= kPackGap600;
    if (kPackAbove500 < item) slot -= kPackGap500;
    if (kPackAbove450 < item) slot -= kPackGap450;
    if (kPackAbove400 < item) slot -= kPackGap400;
    if (kPackAbove300 < item) slot -= kPackGap300;
    if (kPackAbove200 < item) slot -= kPackGap200;
    if (kPackAbove100 < item) slot -= kPackGap100;
    if (kPackAbove80 < item) slot -= kPackGap80;
    if (0 < item) slot -= 1;

    return slot;
}

void Player::itemSeen(i32 item, bool notice) {
    // 0x10199D90
    for (;;) {
        const u32 slot = u32(seenSlot(item));
        if (slot < kSeenSlotCount) {
            // (with `notice`, the save manager's 0x101BB530 on U+0xA4: a read, its result unused)
            const bool first = !seenItems[slot].seen;
            seenItems[slot].seen = true;
            seenItems[slot].item = item;

            // The first time with the notice, outside multiplayer (GF+0x84 bit 6): the players list's line
            // for the item (0x102DC330), which the dialogue manager plays
            if (first && notice) {
                Universe* universe = Universe::instance();
                const bool multiplayer = universe && (universe->gameFlow().flags() & kFlowMultiplayer);
                if (!multiplayer) {
                    if (PlayerManager* manager = PlayerManager::instance()) manager->itemDiscoveryPlay(item);
                }
            }
        }

        // A weapon (1..0x16): its ammunition seen too, without the notice
        if (u32(item - 1) >= kWeaponTypeCount) return;

        const i32 ammo = Inventory::ammunitionTypeOf(item);  // 0x10053670
        if (ammo == -1 || ammo == item) return;

        notice = false;
        item = ammo;
    }
}

void Player::perkSet(i32 weapon, u32 perk) {
    // 0x10199E40 (the save's 0x101BB530 first: [I] a read, unused)
    if (u32(weapon - 1) >= kWeaponTypeCount || perk >= kPerkCount) return;

    seenItems[size_t(weapon - 1)].perks |= u8(1u << perk);  // +0x4D + 8 × weapon
}

bool Player::perkIs(i32 weapon, u32 perk) const {
    // 0x1019A240
    if (u32(weapon - 1) >= kWeaponTypeCount || perk >= kPerkCount) return false;

    return (seenItems[size_t(weapon - 1)].perks >> perk) & 1;
}

void Player::weaponProgressionRestore(const std::vector<WeaponState>& states) {
    // 0x1019A460
    for (SeenItem& entry : seenItems) entry = SeenItem{};  // (+0x50 −1, the u16 at +0x54 0)

    for (const WeaponState& state : states) {
        if (state.known) {
            const i32 itemType = state.type;
            if (itemType < kItemTypeCount) {
                const u32 slot = u32(seenSlot(itemType));
                if (slot < kSeenSlotCount) {
                    seenItems[slot].seen = true;
                    seenItems[slot].item = itemType;
                }
            }

            if (u32(itemType - 1) < kWeaponTypeCount) {
                const i32 ammo = Inventory::ammunitionTypeOf(itemType);  // 0x10053670
                if (ammo != -1 && ammo != itemType) itemSeen(ammo, false);  // 0x10199D90
            }
        }

        if (0 < state.type && state.type <= kLastWeaponType) {
            for (const auto& perk : state.perks) {
                if (perk.second) perkSet(state.type, u32(perk.first));  // 0x10199E40
            }
        }
    }
}

std::vector<Player::WeaponState> Player::weaponProgressionCapture() const {
    // 0x1019A5C0
    std::vector<WeaponState> out;
    for (const SeenItem& entry : seenItems) {
        WeaponState state;
        state.type = entry.item;
        state.known = entry.seen;

        if (0 < entry.item && entry.item <= kLastWeaponType) {
            for (u32 perk = 0; perk < kPerkCount; perk++) state.perks.push_back({i32(perk), perkIs(entry.item, perk)});
        }

        out.push_back(std::move(state));
    }

    return out;
}

bool Player::itemIsSeen(i32 item) const {
    // 0x1019A210
    const u32 slot = u32(seenSlot(item));

    return slot < kSeenSlotCount && seenItems[slot].seen;
}

// The Prepper's remark when an item is seen for the first time (docs/gameplay/flow/dialogues.md 8).
namespace {
constexpr i32 kTextFile = 0;      // the manager's own text modifier's file 0: PlayerItemDiscovery.txd
constexpr i32 kSubEntry = 0;      // the entry itself, not a variant
constexpr i32 kLinePriority = 1;  // above a line of priority 0, below the scripts' 3
}  // namespace

void PlayerManager::itemDiscoveryPlay(i32 item) {
    // 0x102DC330: the first row with that item type
    for (const ItemDiscoveryDialog& row : m_ItemDiscoveryDialogs) {
        if (row.itemType != item) continue;

        // 0x10298830(object, file, random, rank, sub-entry, priority)
        if (DialogManager* dialogs = DialogManager::instance()) {
            dialogs->ownerPlay(object, kTextFile, false, row.txdRank, kSubEntry, kLinePriority);
        }

        return;
    }
}

// The player manager's cinematic list and current event (DLL 0x10289660..0x102898F0).
namespace {

// The skip prompt's timer while no press has started it
constexpr f32 kSkipTimerIdle = -1.0f;

// How long a press that started the prompt must be held to skip the cinematic (0x10289910)
constexpr f32 kSkipHoldDuration = 0.2f;

// The skip keys: a pad's button 2 (0x101A13A0(2)) and the keyboard table's slots 0, 0x65 and 0x63 (0x100015C0:
// Escape and Enter, docs/gameplay/flow/streaming.md)
constexpr u32 kSkipPadButton = 2;
constexpr i32 kSkipKeySlotFirst = 0;
constexpr i32 kSkipKeySlotSecond = 0x65;
constexpr i32 kSkipKeySlotThird = 0x63;

// The keyboard table's slot count (0x100013D0 looks at every slot)
constexpr i32 kKeySlotCount = 128;

// FIRe's players mask (0x10288AD0): the cinematic's hide-HUD flag set, else the gameplay's. 0x240 is FIRe's
// players 6 and 9 (a video's, docs/gameplay/flow/front_end.md); 0x3F7 is all ten of FIRe's players but 3.
constexpr u32 kFirePlayersHudHidden = 0x240;
constexpr u32 kFirePlayersShown = 0x3F7;

}  // namespace

bool PlayerManager::cinematicCanStart(const ActivatorEvent* candidate) const {
    // 0x10288E40: a current cinematic blocks a new one of equal or lower
    // priority. A kind-0 event never asks this question (0x1014DBF0).
    return !cinematicCurrent_ || (candidate && candidate->priority() > cinematicCurrent_->priority());
}

void PlayerManager::cinematicAdd(ActivatorEvent* event) {
    // 0x102896C0: no duplicate in the list.
    if (event && std::find(cinematicList_.begin(), cinematicList_.end(), event) == cinematicList_.end()) {
        cinematicList_.push_back(event);
    }
}

namespace {
// The DRC manager's minimap (0x102AABF0(0xB)) shown or not (0x101E85B0), the cinematics' part
void minimapVisibleSet(bool visible) {
    if (DRCManager* drc = DRCManager::instance()) {
        if (auto* map = dynamic_cast<MiniMap*>(drc->applicationAt(DRCManager::kMiniMap))) map->visibleSet(visible);
    }
}
}  // namespace

namespace {
constexpr int kFirstPersonPuppet = 0;  // PlayableActor::puppetContextObject: the first-person puppet
constexpr i32 kUpperBodyPart = 4;      // Shape_Manager::partObjectGet: the arms (the upper body)
}  // namespace

// [I] T360 (docs/deviations.md): the first-person arms' SH block is zeroed where a locked cinematic takes
// control of the player. Retail's arms are dark from the first frame of the Nightmare's fall, which a zeroed
// block explains (the exe zeroes a render instance's block when it rebuilds the instance, 0x5AE200 via
// 0x5297C0, and a lookup that misses both probe clouds leaves it zero); the event that makes the exe rebuild it
// there is not found. To revert: remove this call (and Engine::visualShReset with it).
void PlayerManager::cinematicArmsLightReset(const ActivatorEvent* event) {
    if (!event || !(event->lockInputs() || event->lockPlayers()) || !actor_) return;

    OBJ* first = actor_->puppetContextObject(kFirstPersonPuppet);
    const Shape_Manager* shapes = first ? instanceOf<Shape_Manager>(first) : nullptr;
    if (OBJ* arms = shapes ? shapes->partObjectGet(kUpperBodyPart) : nullptr) g_ai_EngineInterface->visualShReset(arms);
}

void PlayerManager::cinematicSet(ActivatorEvent* event) {
    // 0x10289660 first clears the skip prompt's armed flag (the old event's cancel hides no button),
    // cancels the old current event (0x10289730: the minimap shown again), then replaces it, the skip
    // timer reset, the minimap hidden
    cinematicSkipArmed_ = false;
    if (cinematicCurrent_ && cinematicCurrent_ != event) {
        ActivatorEvent* previous = cinematicCurrent_;
        cinematicCurrent_ = nullptr;
        previous->cancel();
        cinematicSkipStart_ = kSkipTimerIdle;
        minimapVisibleSet(true);
    }

    cinematicCurrent_ = event;
    cinematicSkipStart_ = kSkipTimerIdle;
    minimapVisibleSet(false);
    cinematicArmsLightReset(event);
    cinematicRefresh(event);
}

void PlayerManager::cinematicRemove(ActivatorEvent* event) {
    if (cinematicCurrent_ == event) {
        // 0x10289730: event 6 leaves the whole state-6 branch; the minimap shown again
        cinematicCurrent_ = nullptr;
        event->cancel();

        // The skip prompt's timer reset; an armed prompt disarmed and its button hidden (with the
        // game flow's menu, GF+0xCC)
        cinematicSkipStart_ = kSkipTimerIdle;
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
    for (i32 slot = 0; slot < kKeySlotCount; slot++) {
        if (slotKeyJustPressed(slot, false)) return true;
    }

    return false;
}

// The pads' other buttons that also start the skip prompt (0x101A13A0), in the order the DLL asks them
constexpr u32 kOtherPadButtons[] = {
    1u, 4u, 8u, 0x10u, 0x20u, 0x40u, 0x80u, 0x400u, 0x800u, 0x1000u, 0x4000u, 0x8000u, 0x2000u, 0x200u,
};

}  // namespace

void PlayerManager::cinematicSkipUpdate(f32 promptDuration) {
    // 0x10289910
    ActivatorEvent* event = cinematicCurrent_;
    if (!event || !event->userCanSkip()) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The skip keys (a pad's button 2, the keyboard table's slots 0, 0x65 and 0x63: 0x101A13A0(2),
    // 0x100015C0), or else any of the pads' other buttons or any key
    const bool skipKey = padsJustPressed(kSkipPadButton) || slotKeyJustPressed(kSkipKeySlotFirst, false) ||
                         slotKeyJustPressed(kSkipKeySlotSecond, false) || slotKeyJustPressed(kSkipKeySlotThird, false);
    bool pressed = skipKey;

    if (!pressed) {
        for (const u32 mask : kOtherPadButtons) pressed = pressed || padsJustPressed(mask);
        pressed = pressed || anyKeySlotJustPressed();
    }

    if (cinematicSkipArmed_) pressed = skipKey;

    if (pressed) {
        if (cinematicSkipStart_ < 0.0f) {
            cinematicSkipStart_ = ai.TIME_Get();
            cinematicSkipArmed_ = false;
            if (GameFlow::instance()) skipButtonShow(true);  // 0x101A4950(1)
        } else if (ai.TIME_Elapsed(cinematicSkipStart_, kSkipHoldDuration) != 0) {
            cinematicRemove(event);  // 0x10289730
        }
    } else if (cinematicSkipStart_ >= 0.0f) {
        if (ai.TIME_Elapsed(cinematicSkipStart_, promptDuration) == 0) {
            cinematicSkipArmed_ = true;
        } else {
            cinematicSkipStart_ = kSkipTimerIdle;
        }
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
    if (flow) flow->firePlayersSet(cinematicHidesHUD() ? kFirePlayersHudHidden : kFirePlayersShown);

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

    for (const ActivatorEvent* event : background) {
        if (event && (event->*flag)()) return true;
    }

    return false;
}
}  // namespace

bool PlayerManager::cinematicLocksInputs() const {
    // Ours (co-op): the pause menu of a session does not pause the world, so it locks the local player's input as a
    // cinematic does (T500)
    if (CoopLink::active()) {
        const GameFlow* flow = GameFlow::instance();
        if (flow && (flow->flags() & GameFlow::kFlagPaused)) return true;
    }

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
