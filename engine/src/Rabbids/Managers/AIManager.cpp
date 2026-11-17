#include "Rabbids/Managers/AIManager.h"

#include <cstdio>

#include "Rabbids/Weapons/AimingHelper.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Bunnies/Horde/AI_Horde.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/Audio/Music.h"
#include "Rabbids/Player/PadRumble.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/key_by_mission.h"

// The managers' block and the achievements, in two parts:
//   rabbids::AIManager (constructor 0x10284B80, init 0x10284DB0, update 0x10284E80): the global block of manager
//     slots. Its init and its update run the managers' own in the DLL's order (listed in AIManager.h); only the
//     managers the port holds are called.
//   rabbids::AchievementManager (constructor 0x102B1090, attach 0x102B1660): the achievement definitions read from
//     the data and the mask of the earned ones. Awarding is logged as a flow note on a native build (T128).
// Each part keeps its own comments, addresses and markers. Was:
//   ai_manager.cpp           AIManager
//   AchievementManager.cpp   AchievementManager

namespace Rabbids {

namespace {
AIManager* g_aiManager = nullptr;  // DAT_1038D7B4
}

AIManager::AIManager(const reflx::View&) {
    // 0x10284B80 (its reflected fields aren't read: nothing here uses them)
    g_aiManager = this;
}

AIManager::~AIManager() {
    if (g_aiManager == this) g_aiManager = nullptr;
}

AIManager* AIManager::instance() { return g_aiManager; }

void AIManager::reset() {
    // 0x10285070: the universe's (DAT_10379E8C) 0x1018F7E0
    if (Universe* universe = Universe::instance()) universe->managerReset();
}

void AIManager::init() {
    // 0x10284DB0: the managers' vt+0x48, in the DLL's order (AIManager.h): the game manager's (+0x44,
    // 0x10289080: its lists emptied, the shortcuts restored), the SFX manager's (+0x4C, 0x1028E7F0:
    // the fades), the AI director's (+0x60, 0x1029F3C0: the seeded generator's reseed) and the DRC
    // manager's (+0x5C, 0x102AB360); the others' run at their own init or reset, or change nothing
    // the port holds
    if (game_) game_->worldInit();
    if (sfx_) sfx_->managerReset();
    if (director_) director_->directorStart();
    if (drc_) drc_->appsInit();
    if (achievements_) achievements_->worldInit();
    if (aimingHelp_) aimingHelp_->managerReset();  // +0x78, 0x102B4660: its list emptied
    PadRumble::reset();  // +0x90, 0x102BE470 (the last of the ones that hold state here, after the music's)
}

void AIManager::update(f32 dt) {
    // 0x10284E80
    updates_++;
    if (entities_) entities_->managerUpdate(dt);  // +0x58
    if (game_) game_->managerUpdate(dt);          // +0x44
    if (enemies_) enemies_->managerUpdate(dt);    // +0x54 (0x10292D70)
    if (interest_) interest_->managerUpdate(dt);  // +0x50 (0x10296070)
    if (sound_) sound_->managerUpdate(dt);        // +0x40 (after 0x1029FF80)
    if (drc_) drc_->managerUpdate(dt);            // +0x5C (0x102ACE00)
    if (achievements_) achievements_->managerUpdate(dt);  // +0x6C
    if (interactiveObjects_) interactiveObjects_->managerUpdate(dt);
    if (weather_) weather_->managerUpdate(dt);  // +0x84, 0x102B9220
    if (music_) music_->managerUpdate(dt);      // +0x88, 0x102BBB50
    PadRumble::update(dt);                      // +0x90, 0x102BE720 (T64 (3): it ran from the player's input before)
}

namespace {
// The achievements' numbers in the profile's earned mask (bit n is achievement n). [I] Named by what awards them:
// the DLL's checks (0x102B13D0, 0x102B1310) pass these indexes; the achievements' own names are not traced.
constexpr u32 kAwardKills50 = 0;         // 50 kills (0x102B13D0)
constexpr u32 kAwardKills100 = 1;        // 100 kills
constexpr u32 kAwardKills200 = 2;        // 200 kills
constexpr u32 kAwardLittleBackpack = 7;  // the little backpack picked up (0x102B1310)
constexpr u32 kAwardMediumBackpack = 13;  // the medium backpack
constexpr u32 kAwardBigBackpack = 14;     // the big backpack

// The same awards as bits of the earned mask
constexpr u32 kEarnedKills50 = 1u << kAwardKills50;
constexpr u32 kEarnedKills100 = 1u << kAwardKills100;
constexpr u32 kEarnedKills200 = 1u << kAwardKills200;

// The kill counts that award them (0x102B13D0)
constexpr u32 kKillsForFirstAward = 50;
constexpr u32 kKillsForSecondAward = 100;
constexpr u32 kKillsForThirdAward = 200;

// The quest items' backpack types (docs/gameplay/inventory.md 9.1): the item types that award on pickup
constexpr i32 kItemLittleBackpack = 0x214;
constexpr i32 kItemMediumBackpack = 0x215;
constexpr i32 kItemBigBackpack = 0x216;

// The earned mask holds 32 bits; an index wraps to them (0x102B12E0)
constexpr u32 kEarnedBitsMask = 31;

// The saved mask's bits replayed at a restore: the first twenty (0x102B1610)
constexpr u32 kRestoredBitCount = 20;
}  // namespace

AchievementManager::AchievementManager(const reflx::View& values) {
    // 0x102B1090, attach 0x102B1660.
    structSet(values.structField("m_AchievementMngStruct"));
    displayDuration_ = values.f32Field("m_AchievementDisplayDuration").value_or(0);
    if (AIManager* manager = AIManager::instance()) manager->achievementsSet(this);
}

AchievementManager::~AchievementManager() {
    // 0x102B1170.
    if (AIManager* manager = AIManager::instance(); manager && manager->achievements() == this)
        manager->achievementsSet(nullptr);
}

AchievementManager* AchievementManager::instance() {
    // 0x100F6510.
    const AIManager* manager = AIManager::instance();
    return manager ? manager->achievements() : nullptr;
}

void AchievementManager::structSet(const reflx::View& values) {
    // 0x102428B0 / 0x10243520, field registration 0x102455C0.
    entries_.clear();
    for (size_t i = 0; i < values.arraySize("m_AchievementList"); ++i) {
        const auto value = values.element("m_AchievementList", i);
        Entry entry;
        entry.active = value.boolField("m_IsActivate").value_or(false);
        entry.name = value.keyField("m_AchievementName").value_or(0);
        entry.type = enumValue(value, "m_Type");
        entry.pounds = value.u32Field("m_PoundToGet").value_or(0);
        entry.fever = value.f32Field("m_FeverTimer").value_or(0);
        entry.lastFever = value.f32Field("m_LastFeverTimer").value_or(0);
        entry.currentCombos = value.u32Field("m_CurrentNbComboToGet").value_or(0);
        entry.combos = value.u32Field("m_NbComboToGet").value_or(0);
        entry.comboMultiplier = value.u32Field("m_ComboXToGet").value_or(0);
        entry.kills = value.i32Field("m_KillsToGet").value_or(0);
        for (size_t j = 0; j < value.arraySize("m_DestructibleToDestroy"); ++j) {
            const auto object = value.element("m_DestructibleToDestroy", j);
            entry.objects.push_back(
                {object.boolField("m_IsActivate").value_or(false), object.keyField("m_AchievementObj").value_or(0)});
        }

        entries_.push_back(std::move(entry));
    }
}

void AchievementManager::worldInit() {
    // 0x102B1260: reset the map's old achievement definitions; earned bits survive.
    current_ = 0;
    for (Entry& entry : entries_) {
        entry.active = false;
        entry.currentCombos = entry.combos;
        entry.lastFever = 0;
        for (Object& object : entry.objects) object.active = false;
    }
}

void AchievementManager::managerUpdate(f32 dt) {
    // 0x102B14C0. The PC's notification endpoint 0x1012E370 is empty.
    // Its display queue has no producer in this DLL's AchievementManager.
    if (displayTimer_ >= 0) displayTimer_ -= dt;
}

void AchievementManager::award(u32 index) {
    // 0x102B12E0: set the profile bit after requesting the platform unlock.
    const u32 mask = 1u << (index & kEarnedBitsMask);
    if (earned_ & mask) return;

    // [I] T128: native builds have no Steam/Uplay award transport. The DLL's
    // saved mask remains independent of success (exe 0x464D00 -> 0x462F30).
    FlowEvent event{FlowEvent::kNote};
    std::snprintf(event.text, sizeof(event.text), "achievement: %u", index);
    flowLogAdd(event);
    earned_ |= mask;
}

void AchievementManager::killsCheck(u32 kills) {
    // 0x102B13D0: at most one new threshold per call, in this order.
    if (kills < kKillsForFirstAward) return;

    if (!(earned_ & kEarnedKills50))
        award(kAwardKills50);
    else if (kills >= kKillsForSecondAward && !(earned_ & kEarnedKills100))
        award(kAwardKills100);
    else if (kills >= kKillsForThirdAward && !(earned_ & kEarnedKills200))
        award(kAwardKills200);
}

void AchievementManager::itemCheck(i32 type) {
    // 0x102B1310; the companion 0x1019F8A0 calls are empty in the PC DLL.
    if (type == kItemLittleBackpack)
        award(kAwardLittleBackpack);
    else if (type == kItemMediumBackpack)
        award(kAwardMediumBackpack);
    else if (type == kItemBigBackpack)
        award(kAwardBigBackpack);
}

void AchievementManager::restore(u32 savedBits) {
    // 0x101BE4F0 clears +0x5C; 0x102B1610 replays the first twenty saved bits.
    earned_ = 0;
    for (u32 index = 0; index < kRestoredBitCount; ++index)
        if (savedBits & (1u << index)) award(index);
}

}  // namespace Rabbids
