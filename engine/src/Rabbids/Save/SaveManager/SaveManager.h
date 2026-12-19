#pragma once

#include <deque>
#include <array>
#include <map>
#include <optional>
#include <vector>

#include "Rabbids/Library/StateMachine.h"
#include "Gear/Types.h"
#include "Gear/Math/Math.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Reflection/Reflection.h"

// SaveManager (header): the game's save manager, rabbids::SaveManager (the universe's +0xA4). It owns the
// profile, the rebirth state and the global (options) save as reflected node trees, the per-map world records of the
// level objects (doors, sequencers, loot...), and the state machine (states 4..17) that reads and writes the save
// files through queued file jobs. Below the class, profileEasy() and profileSurvivor() are the two difficulty
// readers (0x101BD080, 0x101BD280).
// Was: save_manager.h (SaveManager), profile_difficulty.h (profileEasy, profileSurvivor).
// The members are implemented in SaveManager.cpp (the state machine and the file jobs), SaveManagerOptions.cpp (the
// options and the world records), SaveManagerPlayer.cpp and SaveManagerRecords.cpp.
// Docs: docs/gameplay/loot.md 8, docs/gameplay/notebook.md, docs/gameplay/game_manual.md.

namespace Rabbids {

struct SurvivorRestrict;  // PlayerManager.h

// rabbids::SaveManager (hash 0x81459685, universe +0xA4). The shipped profile and rebirth
// state are sparse reflected values; keep their node trees so fields not yet interpreted by a
// mirrored class survive a save and load. The operations are served in the exe's counter order.
class SaveManager {
public:
    struct QuestItem {
        i32 type = -1, count = 0;
    };

    // A death's lost mission items (rabbids_save::QuestItemLost, hash 0x4C23AD8F, registration
    // 0x101B6E10, 0x28 bytes: items +0, world +0x10, position +0x18, id +0x24, a u32)
    struct QuestItemLost {
        std::vector<QuestItem> items;
        i32 world = 0;  // the map (a data::EnumRef's value)
        Gear::Vec3 position{};
        u32 id = 0;
    };

    // rabbids_save::QuestItemsState (0x629142CE, registration 0x101B6F20, the save manager's +0xBD0):
    // items +0, missionItems +0x10, lostItems +0x20, backPackItem +0x30
    struct QuestState {
        std::vector<QuestItem> items, missionItems;
        std::vector<QuestItemLost> lostItems;
        QuestItem backpack;
    };

    explicit SaveManager(const reflx::View& values);

    void init();                          // 0x101BCE60
    void update();                        // 0x101C0280
    bool busy() const;                     // 0x101BD0E0
    void activate() { machine_.post(kEventActivate); }  // 0x101BCAC0, GF 0x1019D2F0
    bool active() const { return machine_.active(kStateActive); }  // 0x101BD090
    bool starting() const { return machine_.active(kStateStarting); }
    bool listed() const { return listed_; }  // +0xF27
    bool listing() const;                  // 0x101BD1B0: a listing asked (+0xEC0) or running (0xB)
    bool erasing() const;                  // 0x101BD0A0: an erase asked (+0xEC4) or running (0xC)
    bool loadingProfile() const;           // 0x101BD160: a profile's read asked (+0xECC) or running (0xE)
    bool savingProfile() const;            // 0x101BD1F0: a profile's save asked (+0xEC8) or running (0xD)
    void listRequest() { ++requests_[kRequestList]; }  // 0x101BDDD0
    void eraseRequest(u32 slot);           // 0x101BCAD0: the slot's files erased by state 0xC
    void loadRequest(u32 slot);            // 0x101BD290: the slot's profile read by state 0xE

    // The display and languages the game runs with: the live options' +0x53..+0x64 (universe
    // +0x1123..+0x1134), the save's command-line block (+0x08..+0x1C) as the launch read it
    struct Running {
        i32 width = 1280, height = 720;
        bool fullscreen = true, vsync = false;
        i32 languageText = 0, languageAudio = 0;
    };

    const Running& running() const { return running_; }

    // The live options as 0x1018E1A0 compares them (the menu's snapshot, 0x101AAA30)
    std::vector<i32> optionsSnapshot() const;
    u32 survivorHighScore() const;         // Global +0x310 (universe +0x3B4)
    bool hasProfile() const { return hasProfile_; }  // 0x101BCE10
    bool continued() const { return continued_; }
    bool continuedRebirth() const { return continued_ && newCharacter_; }

    // 0x101BD1A0: the player state's newCharacter (+0xB00), set by the rebirth
    bool newCharacter() const { return newCharacter_; }

    // 0x102DD1E0 -> 0x102D9470 -> 0x10278FD0 -> 0x1027B930 -> 0x101BFCC0:
    // the new survivor's preview resolves the outfit, skin and accessory before the actor is made.
    void newCharacterLookSet(const Shape_Manager::SpawnData& look);

    // 0x101BFCC0's flag (the player manager's start, 0x102DD1E0): newCharacter cleared
    void newCharacterClear();

    // 0x101BFCC0's identity: profileName emptied and CharacterIdInfos' m_FirstName, m_LastName,
    // m_Job, m_Age and m_IsWoman (+0xB0C..+0xB1C) written
    void newCharacterIdentitySet(i32 firstName, i32 lastName, i32 job, i32 age, bool woman);

    // 0x101BCCE0: the saved quest items' backpack (+0xC00, QuestItemsState +0x30 at +0xBD0) type
    // when its count (+0xC04) isn't 0, else -1
    i32 backpackItem() const { return quest_.backpack.count != 0 ? quest_.backpack.type : -1; }
    void newGame(u32 slot);                // 0x101BB750
    bool testProfileSelect(bool rebirth); // tools: use the universe's new/rebirth template
    void testSurvivalSet(bool on);       // tools: menu's Survival choice before the first set-up
    void testChickenSet(bool on);        // tools: menu's Chicken choice (0x101BE870) before the first set-up

    // tools: the new profile (0x101BB750 when none yet) with map `map`'s world record of the
    // sequencer whose save key is `key` holding sequence `index` as done (its `details` byte's bit
    // 1, as 0x101C0190 writes it and 0x10248CA0 reads it back at the sequencer's init), and that
    // map as the profile's loadedMapId when it has none
    // (an `index` of kSequencerComplete: the whole sequencer's record, `complete` set, which the
    // init replays with 0x10248A70(0), the whole-sequencer bypass 0x1024E330 and 0x1014D960)
    static constexpr u32 kSequencerComplete = 0xFFFFFFFFu;
    void testSequenceDone(i32 map, u32 key, u32 index);

    // tools: likewise an ActivatorEvent's record (rabbids_save::ActivatorEvent `done`, 0x101BFA80),
    // which 0x101BDEC0 reads at the event's init (0x1014E500: the event over and bypassed)
    void testActivatorDone(i32 map, u32 key);
    void easyModeSet(bool on);               // 0x101BE870: normal slot's Chicken choice

    // 0x101BB520 (Exec_AllowFriendZombies): the profile's allowFriendZombies (Profile+7, SM+0xAFF) set.
    // Nothing in the offline port reads it (the friend zombies are the network's, T93)
    void allowFriendZombiesSet();
    bool allowFriendZombies() const;         // the profile's allowFriendZombies
    bool continueLoad(u32 slot);           // profile read, before the front end's continue

    // Ours (co-op, SaveManagerCoop.cpp; docs/after-finishing/coop.md 5.3): a guest plays the host's campaign from its own
    // copy of the host's save (the slot coop::kGuestSaveSlot, which `continueLoad` accepts), but the player block of the
    // profile is its own: its last one for this host (a file of its own, written with each profile save) or, the first
    // time, a new survivor picked at random among the unused ones, from the rebirth state.
    void coopGuestPlayerApply();
    void coopReset(i32 entry = -1, i32 model = -1, i32 job = -1);
    i32 coopInitialJob(i32 drawn);
    bool coopCheckpoint();
    std::vector<u8> coopJoinProfile(u32 wog, i32 map);
    void
    coopSurvivorMake();  // the new survivor, once the player manager is there to pick it (the session's kits, or its start)
    void
    coopLoadoutMake();  // the new survivor's gear (a rebirth's state) once the player manager starts, with the DNA picked before
    SurvivorRestrict coopRestrict() const;  // the restriction of a pick now (SaveManagerCoop.cpp)
    // The entry the session knows this machine's survivor by (the picked one before the profile has it)
    i32 coopSurvivorEntry() const { return coopDnaHeld_ ? coopIndex_ : i32(survivorIndex()); }
    void coopHostSurvivorSet(i32 index) {
        coopHostSurvivor_ = index;
    }  // the host's survivor's entry, which a guest leaves out
    std::vector<u8> coopChurchBuffer_;
    static std::string coopChurchFileName();
    static std::vector<u8>& coopPlayerBuffer();  // the player block's bytes a profile save writes
    static std::string coopPlayerFileName();  // its file, named by the host
    void coopPlayerFilePrepare();  // the buffer filled from the profile's player block

    // The front end's save slots (the slot arguments below are 0 or 1; ZombiU_data_N / ZombiU_info_N files)
    static constexpr u32 kSlotCount = 2;

    struct SlotInfo {
        bool present = false;
        bool gameover = false, dead = false, easyMode = false, survivorMode = false;
        f32 playTime = 0;
        u32 deaths = 0, score = 0;
        i32 year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    };

    SlotInfo slotInfo(u32 slot) const;  // 0x101BCD90: ProfileInfo for the front-end slot list
    bool survivorMode() const { return survivorMode_; }  // 0x101BD280
    bool casual() const { return casual_; }  // 0x101BD080

    u32 progressionMask(u32 mode) const { return mode < kProgressionModes ? progressionMasks_[mode] : 0; }
    void progressionMaskSet(u32 mode, u32 mask);
    void changed();  // 0x101BCDE0, global counter +0xEBC

    // The PC options block at universe +0x10D0 is rabbids_save::Global.options.
    // Keep the reflected tree, including unrecognised fields, through writes.
    bool optionBool(const char* name, bool fallback) const;
    i32 optionInt(const char* name, i32 fallback) const;
    void optionBoolSet(const char* name, bool value);
    void optionIntSet(const char* name, i32 value);
    std::vector<i32> keyBindings() const;
    void keyBindingsSet(const std::vector<i32>& slots);
    void optionsApply();
    void tutorialsCapture();  // 0x101C0200 -> 0x102F1E40
    void tutorialsRestore();  // 0x101BE730 -> 0x102F18E0
    void snapshot();  // 0x101C0020
    void restore();  // 0x101BE4F0
    void missionsCapture();  // 0x101BFC40
    void missionsRestore();  // 0x101BE270, at MissionManager's init after WOR_Reinit
    void playerApply();  // the player made at set-up after restore
    void questCapture();  // 0x101C00E0 -> 0x10211320
    const QuestState& questState() const { return quest_; }  // 0x101BE550 -> 0x102111E0

    // 0x101BD2C0(position, keep), the death's (APPQuestItems 0x10210D20): with a map (GF+0xA8) and
    // mission items (+0xBE0, the first's type not −1): with `keep`, a record of them at `position` in
    // the map, its id the last record's + 1 (0 for the first), appended (0x101C1F50); the mission items
    // emptied; true. False otherwise
    bool missionItemsLose(Gear::Vec3 position, bool keep);

    // 0x101BB610: the records of map `map` (none for map 0)
    std::vector<QuestItemLost> lostItemsOfMap(i32 map) const;

    // 0x101BCB10: the record `id`: its items after the mission items (0x101B8B10), the record out
    // (0x101C0DD0); false without one
    bool lostItemsFound(u32 id);

    // 0x101BCE00: any record (+0xBF8)
    bool hasLostItems() const { return !quest_.lostItems.empty(); }
    void requestProfileSave();  // 0x101BE7D0, counter +0xEC8
    void resumeSet(u32 wog, i32 mapId);  // 0x101BFC20, the bed's resume state

    // +0xD50: the unlocked shortcuts (the profile's shortcuts.unlockedShortcuts, rabbids_save::Shortcuts
    // 0x101C7980): the game manager's discovered items' ids, which the snapshot (0x101C0020) and a
    // change (0x101C01B0) take (0x101B34A0) and the restore and the world's init give back (0x101B3430)
    const std::vector<i32>& shortcuts() const { return shortcuts_; }
    void shortcutsSet(std::vector<i32> ids) { shortcuts_ = std::move(ids); }

    // 0x101BFE90, 0x101BB790 and 0x101BFB60: one dead survivor's inventory and identity,
    // replacement from the universe's rebirth template, or Survival's finished profile.
    struct ZombieItem {
        i32 type = -1, count = 0;
    };

    struct LastZombie {
        i32 map = 0, backpackLevel = 0;
        Gear::Vec3 position{};
        u32 score = 0;
        bool fake = false, infected = false;
        std::vector<ZombieItem> inventory;
        reflx::Node dna;
    };

    // `infected`: the death's (0x101A03E0's second argument, the record's m_IsInfected +0xCB8)
    void lastZombieRecord(i32 map, Gear::Vec3 position, bool infected);
    const LastZombie* lastZombieForMap(i32 map) const;
    // Ours (co-op, coop.md 12.39): the session's previous survivor is one record for everyone, the host's: a guest's death's record
    // goes to the host and the host's to the guests, each taking it as its own (kept and written into the profile as a death's is)
    const LastZombie& lastZombie() const { return lastZombie_; }
    void lastZombieTake(const LastZombie& record);
    void lastZombieClear();  // 0x101BDE40: clear location, inventory, score and zombified map/state
    void lastZombieFamilySet(i32 family, u32 enumKey);  // 0x101BE8A0
    void rebirth(bool useRebirthState);
    void survivorPick(
        reflx::Node& state, i32 currentSurvivor,
        bool
            store);  // the next survivor into `state`'s DNA (rebirth's, and a session's new survivor's; `store`: its used mark kept in the profile)
    void gameOver();  // 0x101BFB60(1): the death's end of the profile
    void gameOverMark();  // 0x101BFB60(0): the profile finished with no death counted
    void deathRecap();
    u32 resumeWog() const { return resumeWog_; }
    i32 resumeMapId() const { return resumeMapId_; }

    i32 family() const { return family_; }
    i32 shape() const { return shape_; }

    // The player state's DNA's m_SpawnData (rabbids::Entity_ChoosenSpawnData_Extended); invalid
    // without a profile
    reflx::View spawnData() const;
    reflx::View characterDna() const;
    u32 deathBestScore() const;

    // The profile's player stats.highScore (the save manager's +0xBCC, the universe's +0xC70), which
    // the identity card reads (0x1021D4E0)
    u32 profileHighScore() const;
    void familySet(i32 newFamily) { family_ = newFamily; }  // 0x101BE890
    i32 kind() const { return kind_; }
    i32 voice() const { return voice_; }
    u32 survivorIndex() const;
    void voiceSet(i32 newVoice) { voice_ = newVoice; }  // 0x101BE880

    struct SequencerRecord {
        bool complete = false;
        std::vector<u8> details;
    };

    struct DoorRecord {
        i32 state = 0;
        u32 unlockedBlockers = 0;
        i32 digicodeUnlockNumber = -1;
    };

    void sequencerWrite(u32 key, const SequencerRecord& record);  // 0x101C0190
    std::optional<SequencerRecord> sequencerRead(u32 key) const;  // 0x101BE640
    void doorWrite(u32 key, const DoorRecord& record);  // 0x101BFB20
    std::optional<DoorRecord> doorRead(u32 key) const;  // 0x101BDFA0
    void spawnerWrite(u32 key, bool dontRespawn);
    bool spawnerDontRespawn(u32 key) const;
    void activatorWrite(u32 key, bool done);  // 0x101BFA80
    bool activatorDone(u32 key) const;  // 0x101BDEC0
    void ladderWrite(u32 key, bool unfold);  // 0x101BFBB0
    bool ladderUnfolded(u32 key) const;  // 0x101BE130
    void pickupWrite(u32 key, bool taken);  // 0x101BFCA0
    bool pickupTaken(u32 key) const;  // 0x101BE310
    // Ours (co-op, coop.md 12.28): the keys of the current world's pickups taken, for a guest that comes into it
    std::vector<u32> pickupsTaken() const;

    // A loot container's items (rabbids_save::LootInventory, the world's lootInventories at
    // +0x8: {aiRef, inventory} with InventoryContent's {type, count} items) and its dialogues'
    // index (rabbids_save::DialogByMission, dialogsByMission at +0xC8: {aiRef, index})
    struct LootItem {
        i32 type = -1, count = 0;
    };

    // 0x101BFBD0: the record of `key` (0x101B74A0(+8): made on first use) replaced by the items
    // (0x10178310: every entry's {type, count}, type -1 too)
    void lootWrite(u32 key, const std::vector<LootItem>& items);

    // 0x101BE180's first part: the record of `key` in the current map's world, null without one
    const std::vector<LootItem>* lootRead(u32 key) const;

    // 0x101BFAF0: the index of `key` (0x101B73F0(+0xC8): made on first use; 0x101782F0)
    void dialogWrite(u32 key, u32 index);

    // 0x101BE180's second part (0x10178150)
    std::optional<u32> dialogRead(u32 key) const;

    // 0x101C0E70(map, key): the record of `key` in map `map`'s world (the profile's worlds in order;
    // the Safe House chest's for the resources manager), null without one
    const std::vector<LootItem>* lootReadMap(i32 map, u32 key) const;

    // 0x101CAD00: World +0x98 is reflected as "hub", records {aiRef, scanned} (0x101CA6A0).
    void hubWrite(u32 key, bool scanned);  // 0x101C0220 (0x101B7550(key, 0x98): made on first use)
    bool hubScanned(u32 key) const;  // 0x101BE770
    void c4Write(u32 key, bool exploded);  // 0x101BFAA0
    bool c4Exploded(u32 key) const;  // 0x101BDF10
    void mountedWeaponWrite(u32 key, i32 ammunition);  // 0x101BFC60
    void mountedWeaponRead(u32 key, i32& ammunition) const;  // 0x101BE290: leave unchanged without a record
    void scannerWrite(u32 key, u32 state);  // 0x101C0160
    std::optional<u32> scannerRead(u32 key) const;  // 0x101BE5D0
    void hordeWrite(u32 key, u32 waves);  // 0x101BFB90
    bool hordeRead(u32 key) const;  // 0x101BE0D0 (boolean, not the mask)

    // The resources manager's part of the profile (docs/gameplay/loot.md 8), each with the manager
    // (the AI manager's +0x9C): +0xD90 rabbids_save::RessourceDistribution (Profile +0x298:
    // ressourceDistribution, rabbids_save::Ressource {qty, ressourceType, mapId, areaId} as u32s;
    // deeLettersUnlocked +0x10, the notebook's, kept as read) and +0xDA4 rabbids_save::ScannedHUB
    // (HUBStatus, Profile +0x2AC: scannedHub, packed i32s)
    // The notebook's acquired pages (+0xE04, Profile's notebook: rabbids_save::Notebook, registration
    // 0x101C6C00, six lists of rabbids_save::PageNotebook {m_PageId, m_Pageacquired}): written at each
    // page acquired (0x101BFC80 -> 0x1021A540), restored at the notebook's readiness (0x101BE2F0 ->
    // 0x1021A420). docs/gameplay/notebook.md
    using PageLists = std::vector<std::vector<std::pair<i32, u32>>>;
    void notebookCapture(const class APPNotebook* app);
    void notebookRestore(class APPNotebook* app) const;

    // The game manual's acquired pages (+0xDB4, Profile's gamemanual: rabbids_save::GameManual,
    // registration 0x101C6930, five lists of rabbids_save::PageGameManual {m_PageId, m_Pageacquired}):
    // written at a page acquired by Exec_AddNewGameManualPage (0x101BFB40 -> 0x102345B0), restored at
    // the manual's readiness (0x101BE080 -> 0x102344D0). docs/gameplay/game_manual.md
    void gameManualCapture(const class APPGameManual* app);
    void gameManualRestore(class APPGameManual* app) const;
    bool deeLettersUnlocked() const { return deeLettersUnlocked_; }  // 0x101BDF70
    void deeLettersUnlock() { deeLettersUnlocked_ = true; }  // 0x101BFAC0
    void ressourcesCapture();  // 0x101C0100 -> 0x102C5C90
    void ressourcesRestore();  // 0x101BE570 -> 0x102C4F70
    void scannedHubsCapture();  // 0x101C0130 -> 0x102C5C10
    void scannedHubsRestore();  // 0x101BE5A0 -> 0x102C4EF0

private:
    void lastZombieWrite();  // lastZombie_ into the profile (0x101BFE90's second part)
    // The state machine's states (ids 4..17 as 0x101BBC70 registers them) and its events. The machine runs the
    // global (options) save's first read, then waits idle for an operation to be requested (requests_) and runs
    // it in the matching operation state.
    static constexpr i32 kStateRoot = 4;
    static constexpr i32 kStateStarting = 5;  // before the user's activation, and after the reset
    static constexpr i32 kStateActive = 6;  // after the activation (event 6)
    static constexpr i32 kStateGlobalLoad = 7;  // 0x101BEF80: the first read of the global save
    static constexpr i32 kStateOperations = 8;  // the parent of the idle and the operation states
    static constexpr i32 kStateIdle = 9;  // waiting for a request
    static constexpr i32 kStateGlobalWrite = 0xA;  // 0x101BED50
    static constexpr i32 kStateList = 0xB;  // 0x101BEA60: lists the files, reads the slots' info
    static constexpr i32 kStateErase = 0xC;  // 0x101BEAE0
    static constexpr i32 kStateProfileWrite = 0xD;  // 0x101BF100
    static constexpr i32 kStateProfileRead = 0xE;  // 0x101BF010
    static constexpr i32 kStateVersusWrite = 0xF;  // 0x101BF5B0
    static constexpr i32 kStateVersusRead = 0x10;  // 0x101BF500
    static constexpr i32 kStateReset = 0x11;  // 0x101BF480

    static constexpr i32 kEventActivate = 6;  // posted by activate()
    static constexpr i32 kEventQueueEmpty = 7;  // no job is running or waiting
    static constexpr i32 kEventJobSuccess = 8;  // the running job finished with result 0
    static constexpr i32 kEventJobFailure = 9;  // the running job finished with another result

    // The indexes of requests_ (+0xEB8..+0xED4): one counter per operation, in the order the idle state tries them
    static constexpr size_t kRequestCount = 8;
    static constexpr size_t kRequestReset = 0;  // state 0x11
    static constexpr size_t kRequestGlobalWrite = 1;  // state 0xA, +0xEBC (changed())
    static constexpr size_t kRequestList = 2;  // state 0xB, +0xEC0
    static constexpr size_t kRequestErase = 3;  // state 0xC, +0xEC4
    static constexpr size_t kRequestProfileSave = 4;  // state 0xD, +0xEC8
    static constexpr size_t kRequestProfileLoad = 5;  // state 0xE, +0xECC
    static constexpr size_t kRequestVersusWrite = 6;  // state 0xF
    static constexpr size_t kRequestVersusRead = 7;  // state 0x10

    // The operation state each request index starts, the order of the idle state's transitions (0x101BBC70)
    static constexpr i32 kOperationStates[kRequestCount] = {kStateReset,       kStateGlobalWrite,  kStateList,
                                                            kStateErase,       kStateProfileWrite, kStateProfileRead,
                                                            kStateVersusWrite, kStateVersusRead};

    static constexpr u32 kProgressionModes = 3;  // Chicken, Normal, Survival (+0x314..+0x31C)
    static constexpr size_t kGameManualLists = 5;
    static constexpr size_t kNotebookLists = 6;

    struct World {
        std::vector<std::pair<u32, SequencerRecord>> sequencers;
        std::vector<std::pair<u32, DoorRecord>> doors;
        std::vector<std::pair<u32, bool>> spawners;
        std::vector<std::pair<u32, bool>> activators;
        std::vector<std::pair<u32, bool>> ladders;
        std::vector<std::pair<u32, bool>> pickups;
        std::vector<std::pair<u32, std::vector<LootItem>>> loots;
        std::vector<std::pair<u32, u32>> dialogs;
        std::vector<std::pair<u32, bool>> c4Walls;
        std::vector<std::pair<u32, i32>> mountedWeapons;
        std::vector<std::pair<u32, bool>> hubs;
        std::vector<std::pair<u32, u32>> scanners;
        std::vector<std::pair<u32, u32>> hordes;
    };

    i32 currentMap() const;  // 0x101BCC80, GF+0xA8
    World* currentWorld();
    const World* currentWorld() const;
    void treeUpdate();
    void treeRead();
    void profileFilesPrepare();
    void machineBuild();
    void operationEnter(i32 state);
    void operationExit(i32 state);
    void jobSuccess();
    void jobFailure();
    void jobsUpdate();
    void jobsClear();
    void globalDefaults();
    void optionsCapture();
    void globalApply();
    void slotRead(u32 slot, const std::vector<u8>& payload);
    void profileRead(const std::vector<u8>& payload);
    void profileReadFailure();
    struct Job {
        static constexpr i32 kDelayUpdates = 7;  // a delay job ends after this many updates (0x101C02C0)

        enum Kind { kDelay, kSelect, kConfigure, kReset, kBegin, kCommit, kRead, kWrite, kEnumerate, kDelete } kind;
        i32 id = 0;
        i32 remaining = kDelayUpdates;
        u32 result = 0;
        std::string name;
        std::vector<u8> payload;
        std::vector<u8>* destination = nullptr;
    };

    void queue(Job::Kind kind, i32 id, const char* name = "", std::vector<u8>* buffer = nullptr);
    void queueGlobalWrite(i32 firstId);

    reflx::Node defaultProfile_, profile_, rebirthState_, global_, versus_;
    std::vector<std::pair<i32, World>> worlds_;  // first-use order, 0x101BCB90
    std::map<i32, reflx::Node> worldNodes_;  // retain reflected metadata while updating each registered world list
    std::vector<MissionManager::SaveMission> missions_;
    PageLists gameManual_ = PageLists(kGameManualLists);  // +0xDB4
    PageLists notebook_ = PageLists(kNotebookLists);  // +0xE04

    // +0xD90's list and +0xDA4's areas (written to the tree by treeUpdate, read by treeRead)
    struct Ressource {
        i32 qty = 0, type = -1, mapId = 0, area = 0;
    };

    std::vector<Ressource> ressources_;
    bool deeLettersUnlocked_ = false;  // RessourceDistribution +0x10
    std::vector<i32> scannedHubs_;
    QuestState quest_;

    // +0xD3C, the player's DRC_Level (rabbids_save::Player +0x23C, an i32): the game player's Prepper
    // pad level (+0x45C), which the snapshot takes (0x101BFD50 -> 0x1019A920) and the actor's set-up
    // gives back (0x101BE380 -> 0x1019A420). Outside the player state, so a rebirth keeps it
    i32 drcLevel_ = 0;
    std::vector<i32> shortcuts_;  // +0xD50
    MacromapState macromap_;  // +0xCC8: the player's macromapState
    LastZombie lastZombie_;
    std::vector<u8> usedCharacters_;
    u32 lastDeathScore_ = 0;
    InventoryLayout inventory_;
    f32 health_ = 0;
    u32 resumeWog_ = 0;
    i32 resumeMapId_ = 0;
    std::array<u32, kRequestCount> requests_{};  // +0xEB8..+0xED4, in machine priority order
    StateMachine machine_;  // +0xE88, states 4..17
    std::deque<Job> jobs_;  // +0xF0C
    std::optional<Job> currentJob_;  // +0xF18
    std::vector<u8> infoBuffer_, profileBuffer_;
    std::vector<std::string> listedFiles_;
    std::array<SlotInfo, kSlotCount> slotInfos_{};
    bool globalLoaded_ = false;  // +0xF24
    bool versusPresent_ = false, versusLoaded_ = false;
    bool listed_ = false;  // +0xF27
    Running running_;
    void soundOutputApply();  // 0x1018E9A0, options +0x40/+0x44/+0x48
    i32 soundSnapshotIndex_ = -1;
    i64 soundSnapshotInstance_ = -1;
    u32 slot_ = 0;  // +0xEB4
    u32 progressionMasks_[kProgressionModes] = {};  // +0x314..+0x31C
    i32 family_ = 0, kind_ = 0, shape_ = -1, voice_ = -1;
    bool hasProfile_ = false;  // +0xAF4
    bool continued_ = false, newCharacter_ = false;
    bool coopSurvivorDone_ =
        false;  // ours (co-op): this guest's survivor has been settled (read from its file or picked)
    bool coopSurvivorPending_ =
        false;  // ours (co-op): a new survivor (a guest's, or a new game's host) is still to be picked
    bool coopUniform_ = false;  // ours (co-op): the pick in progress is a uniform draw (a session's new survivor)
    i32 coopExcluded_ = -1;  // ours (co-op): the entry it leaves out (the host's)
    reflx::Node coopDna_;  // ours (co-op): the DNA picked before the level's kits, which the state's replacement keeps
    bool coopDnaHeld_ = false;
    bool coopKeepDna_ = false;
    bool coopLoadoutDone_ = false;
    i32 coopEntry_ = -1, coopModel_ = -1, coopJob_ = -1;
    i32 coopIndex_ = -1;  // ours (co-op): the picked survivor's entry
    i32 coopHostSurvivor_ = -1;  // ours (co-op): the host's survivor in its save, as a guest read it
    bool hasHealth_ = false;
    bool casual_ = false, survivorMode_ = false;
};

// The difficulty the profile holds, as the gamecode reads it. The DLL has two one-line readers on the
// universe's save manager (U+0xA4): 0x101BD080 returns the byte at SM+0xAFD (the profile's easyMode,
// "Chicken", written by 0x101BE870) and 0x101BD280 the byte at SM+0xAFE (survivorMode, the Survival
// slot). They are the only code that touches those bytes (the DLL has no other access to the two
// offsets); the zombies' health, punch and helmet values (rabbids::BunnyActor 0x100967E0, 0x10096730,
// 0x10260200...) and the player's stamina (rabbids::PlayableActor 0x100E09F0...) choose their numbers
// by them: Easy first, then Survivor, else Normal.
//
// Without a universe (a tool that runs no session) neither is set: Normal.
inline bool profileEasy() {
    const Universe* universe = Universe::instance();
    return universe && universe->saves().casual();  // 0x101BD080
}

inline bool profileSurvivor() {
    const Universe* universe = Universe::instance();
    return universe && universe->saves().survivorMode();  // 0x101BD280
}

}  // namespace Rabbids
