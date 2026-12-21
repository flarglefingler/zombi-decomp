#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Coop/CoopLink.h"

#include <string>
#include <algorithm>

#include "Rabbids/Save/SaveManager/SaveRecordNodes.h"
#include "Gear/Logging/Log.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Save/Records/Records.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"

// SaveManager (source): the core of rabbids::SaveManager. The constructor takes the reflected default profile, the
// rebirth state and the global and versus saves from the universe's values. The test setters (the tools' --profile
// and menu overrides) and the profile reads (a new game, a continue, a slot's info) follow. The rest is the save
// state machine (states 4..17, built as 0x101BBC70 does) and its file jobs: each operation (listing the files,
// erasing, reading or writing a slot's profile, the global and versus saves) queues named-file jobs on enter
// (operationEnter), reads their results (jobSuccess, jobFailure) and ends in operationExit; jobsUpdate runs them
// one at a time through the host's savegame::SaveInterface (0x101C02E0).
// Was: save_manager.cpp, save_manager_operations.cpp.
// The options and the per-map records are in SaveManagerOptions.cpp.

namespace Rabbids {

using namespace save_detail;

namespace {
// The reflected node's type word and flag bits (reflx::Node::type and ::flags, Abi/Reflection.h)
constexpr u8 kReflTypeStruct = 0x20;
constexpr u8 kReflFlagField = 4;      // a field of its parent
constexpr u8 kReflFlagRootClass = 8;  // a root class

// The slot files' resource type version (the "data" and "info" files, 0xBC3570), which read() takes
constexpr u32 kDataFileVersion = 2;

// The field mask that write() takes: all the reflected fields (the serializer, 0x101B7820)
constexpr u8 kWriteAllFields = 0xFF;

// The file interface's result codes (0xBC3B50; Abi/SaveGame.h result(): 0 is success)
constexpr u32 kResultMalformed = 2;    // the file's data are malformed
constexpr u32 kResultMissingFile = 3;  // a zero length or a missing file

// Log codes (Gear::logCoded) of the save manager's read failures
constexpr int kLogProfileReadFailed = 9003;
constexpr int kLogReflectionMalformed = 9004;

// The ids the jobs are queued with: the completion handler of each state finds out which job ended by its id.
// Every operation numbers its file jobs from 0 (the begin-work job); -1 marks the jobs nobody inspects.
constexpr i32 kNoJobId = -1;
constexpr i32 kBeginWorkJob = 0;
constexpr i32 kNeverQueuedJob = -2;  // [I] an id the listing's handler excludes (0x101BD410) but nothing queues

// The global save's first read (state 7)
constexpr i32 kGlobalSelectJob = 0;     // 0x101BEF80
constexpr i32 kGlobalEnumerateJob = 1;  // the listing that tells whether the global and versus files are there
constexpr i32 kGlobalReadJob = 2;       // the global file's read

// The global save's write (queueGlobalWrite): four jobs numbered from the first id
constexpr i32 kGlobalWriteFirstJob = 3;
constexpr i32 kStepBegin = 1;  // the delay is the first id itself
constexpr i32 kStepWrite = 2;
constexpr i32 kStepCommit = 3;
constexpr i32 kGlobalWriteBeginJob = kGlobalWriteFirstJob + kStepBegin;
constexpr i32 kGlobalWriteDataJob = kGlobalWriteFirstJob + kStepWrite;
constexpr i32 kGlobalWriteCommitJob = kGlobalWriteFirstJob + kStepCommit;

void saving(bool on) {
    if (Universe* universe = Universe::instance()) universe->gameFlow().savingTextSet(on);
}

// Ours: the job id of a co-op guest's player file write, beside the profile's (1), the info's (2) and the commit's (3)
constexpr i32 kCoopPlayerJob = 4;
constexpr i32 kCoopChurchJob = 5;

// The private copy of a host's campaign is never a third single-player slot.
bool campaignSlot(u32 slot) {
    return slot < SaveManager::kSlotCount || (slot == coop::kGuestSaveSlot && CoopLink::guest());
}

std::string slotFile(const char* type, u32 slot) { return std::string("ZombiU_") + type + "_" + std::to_string(slot); }
}  // namespace

SaveManager::SaveManager(const reflx::View& values) {
    // 0x101B9030 / 0x101C2460: the universe's reflected defaults, copied on a new game.
    defaultProfile_ = values.structField("m_DefaultProfile").resolvedNode();
    rebirthState_ = values.structField("m_RebirthState").resolvedNode();
    global_ = values.structField("m_GlobalSave").resolvedNode();
    if (!defaultProfile_.hash) defaultProfile_ = makeNode("rabbids_save::Profile", kReflTypeStruct, kReflFlagRootClass);
    profile_ = defaultProfile_;
    versus_ = values.structField("m_VersusSave").resolvedNode();
    if (!versus_.hash) versus_ = makeNode("rabbids_save::Versus", kReflTypeStruct, kReflFlagField);
    machineBuild();
}

bool SaveManager::listing() const { return (requests_[kRequestList] && active()) || machine_.currentIs(kStateList); }

bool SaveManager::erasing() const { return (requests_[kRequestErase] && active()) || machine_.currentIs(kStateErase); }

bool SaveManager::loadingProfile() const {
    return (requests_[kRequestProfileLoad] && active()) || machine_.currentIs(kStateProfileRead);
}

bool SaveManager::savingProfile() const {
    return (requests_[kRequestProfileSave] && active()) || machine_.currentIs(kStateProfileWrite);
}

void SaveManager::eraseRequest(u32 slot) {
    if (slot >= kSlotCount) return;
    ++requests_[kRequestErase];
    slot_ = slot;
}

void SaveManager::loadRequest(u32 slot) {
    if (slot >= kSlotCount) return;
    ++requests_[kRequestProfileLoad];
    slot_ = slot;
}

void SaveManager::newGame(u32 slot) {
    // 0x101BB750: the default profile is copied, and the slot becomes writable.
    // (ours: a co-op guest's new game of the host's campaign has a slot past the front end's two, T548)
    if (!campaignSlot(slot)) return;
    slot_ = slot;
    profile_ = defaultProfile_;

    // 0x101BB750 ends with 0x101BDDF0 (the call at 0x101BB77F): the copy's torch (the shipped default profile's
    // item 503 has count 0) gets count and countMax 99, so a new game's first level starts with a full battery
    rebirthTorchesFill(
        objectField(objectField(profile_, "player", "rabbids_save::Player"), "state", "rabbids_save::PlayerState"));
    worlds_.clear();
    worldNodes_.clear();
    hasProfile_ = true;
    continued_ = false;
    treeRead();
    if (GameManager* game = GameManager::instance()) game->shortcutsRestore(shortcuts_);

    // The survivors an earlier campaign of this process used would stay marked in the player manager (the
    // shipped default profile's list is empty, so nothing is restored, 0x101BE360); retail starts a new game
    // from the data's flags: docs/deviations.md 19
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->survivorUsedReset();
}

bool SaveManager::testProfileSelect(bool rebirth) {
    // The tools' --profile override must change the SaveManager's state before 0x101BE4F0
    // restores it. Setting only PlayerManager's inventory was overwritten at loading-end.
    newGame(0);
    if (rebirth) {
        if (rebirthState_.hash != reflx::hashName("rabbids_save::PlayerState")) return false;

        // [I] T101: this direct-start fixture selects the rebirth equipment without a death.
        // Retail 0x101BB790 follows the state replacement with 0x102D8FB0, which fills in
        // the next survivor's DNA. Keep the current first survivor for the fixture so the
        // otherwise blank template cannot select mismatched arms, body, head and voice.
        const Node* dna =
            viewOf(profile_).structField("player").structField("state").structField("character").rawNode();
        if (!dna || !dna->hash) return false;
        const Node currentDna = *dna;
        Node& player = objectField(profile_, "player", "rabbids_save::Player");
        Node& state = field(player, "state", kReflTypeStruct);

        state.children = {rebirthState_};
        field(state.children.front(), "character", kReflTypeStruct).children = {currentDna};

        // 0x101BB790 runs 0x101BDDF0 right after the state's copy: the fixture's torch is the
        // reborn survivor's, full (99 of 99), not the template's 1
        rebirthTorchesFill(state.children.front());
        treeRead();
    }

    return true;
}

void SaveManager::testSurvivalSet(bool on) {
    if (!hasProfile_) newGame(0);
    survivorMode_ = on;
    setBool(profile_, "survivorMode", on);
}

void SaveManager::testSequenceDone(i32 map, u32 key, u32 index) {
    if (!hasProfile_) newGame(0);

    // A save made in that map names it as the player state's loadedMapId, which the level's objects
    // read their records under before the state's MapOverwriter publishes the map (currentMap)
    if (!resumeMapId_) resumeMapId_ = map;
    SequencerRecord& record = recordForWrite(recordForWrite(worlds_, map).sequencers, key);
    if (index == kSequencerComplete) {
        record.complete = true;  // the record of a sequencer all complete (0x10248D30: complete, no details)
        return;
    }

    if (record.details.size() <= index) record.details.resize(index + 1);
    record.details[index] |= 1;
}

void SaveManager::testActivatorDone(i32 map, u32 key) {
    if (!hasProfile_) newGame(0);
    if (!resumeMapId_) resumeMapId_ = map;
    recordForWrite(recordForWrite(worlds_, map).activators, key) = true;
}

void SaveManager::testChickenSet(bool on) {
    if (!hasProfile_) newGame(0);
    easyModeSet(on);
}

void SaveManager::easyModeSet(bool on) {
    // 0x101BE870 writes Profile+5. The default profile is copied before
    // the menu applies this choice (0x101A79A0).
    if (!hasProfile_) return;
    casual_ = on;
    setBool(profile_, "easyMode", on);
}

void SaveManager::allowFriendZombiesSet() {
    // 0x101BB520 writes Profile+7 (SM+0xAFF) with no other work. [I] Without a profile yet (the
    // embedded one is always there in the DLL) nothing is written.
    if (!hasProfile_) return;
    setBool(profile_, "allowFriendZombies", true);
}

bool SaveManager::allowFriendZombies() const {
    return hasProfile_ && viewOf(profile_).boolField("allowFriendZombies").value_or(false);
}

void SaveManager::profileRead(const std::vector<u8>& payload) {
    // 0x101BDCF0 / 0x101B7D30.
    profile_ = rabbids_save::recordRead(payload, "rabbids_save::Profile");
    hasProfile_ = true;
    continued_ = true;
    treeRead();
}

void SaveManager::profileReadFailure() {
    // 0x101BDCA0: the default profile, then 0x101BDDF0's torch refill.
    profile_ = defaultProfile_;
    Node& state =
        objectField(objectField(profile_, "player", "rabbids_save::Player"), "state", "rabbids_save::PlayerState");
    rebirthTorchesFill(state);
    hasProfile_ = true;
    treeRead();
}

bool SaveManager::continueLoad(u32 slot) {
    // (ours: a co-op guest's copy of the host's save has a slot past the front end's two)
    if (!campaignSlot(slot) || !g_savegame_SaveInterface) return false;
    const std::string name = "ZombiU_data_" + std::to_string(slot);
    std::vector<u8> payload;
    if (!g_savegame_SaveInterface->read(name.c_str(), payload, kDataFileVersion)) return false;
    try {
        Node loaded = rabbids_save::recordRead(payload, "rabbids_save::Profile");
        if (loaded.hash != reflx::hashName("rabbids_save::Profile")) return false;
        profile_ = std::move(loaded);
    } catch (const std::exception& error) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, kLogProfileReadFailed, "save: %s: %s", name.c_str(),
                       error.what());
        return false;
    }

    slot_ = slot;
    hasProfile_ = true;
    continued_ = true;
    treeRead();
    if (slot == coop::kGuestSaveSlot && CoopLink::guest()) coopGuestPlayerApply();

    return true;
}

SaveManager::SlotInfo SaveManager::slotInfo(u32 slot) const {
    return slot < slotInfos_.size() ? slotInfos_[slot] : SlotInfo{};
}

void SaveManager::slotRead(u32 slot, const std::vector<u8>& payload) {
    if (slot >= slotInfos_.size()) return;
    SlotInfo parsed;
    const Node infoNode = rabbids_save::recordRead(payload, "rabbids_save::ProfileInfo");
    const reflx::View info = viewOf(infoNode);

    parsed.present = true;
    parsed.gameover = info.boolField("gameover").value_or(false);
    parsed.dead = info.boolField("dead").value_or(false);
    parsed.easyMode = info.boolField("easyMode").value_or(false);
    parsed.survivorMode = info.boolField("survivorMode").value_or(false);
    parsed.playTime = info.f32Field("playTime").value_or(0);
    parsed.deaths = info.u32Field("deaths").value_or(0);
    parsed.score = info.u32Field("score").value_or(0);
    const reflx::View date = info.structField("dateAndTime");
    parsed.year = date.i32Field("year").value_or(0);
    parsed.month = date.i32Field("month").value_or(0);
    parsed.day = date.i32Field("day").value_or(0);
    parsed.hour = date.i32Field("hour").value_or(0);
    parsed.minute = date.i32Field("min").value_or(0);
    parsed.second = date.i32Field("sec").value_or(0);
    slotInfos_[slot] = parsed;
}

void SaveManager::machineBuild() {
    // 0x101BBC70: the same hierarchical states and transition registration order.
    // stateAdd(id, parent, enter, exit): a parent of -1 makes the root. transitionAdd(from, to, event, guard,
    // action).
    machine_.stateAdd(kStateRoot, -1);
    machine_.stateAdd(kStateStarting, kStateRoot);
    machine_.stateAdd(kStateActive, kStateRoot);
    machine_.transitionAdd(kStateStarting, kStateActive, kEventActivate);
    machine_.stateAdd(
        kStateGlobalLoad, kStateActive, [this](f32) { operationEnter(kStateGlobalLoad); },
        [this](f32) { operationExit(kStateGlobalLoad); });
    machine_.transitionAdd(kStateGlobalLoad, kStateOperations, kEventQueueEmpty,
                           [this] { return globalLoaded_; });  // 0x101BCE50
    machine_.transitionAdd(kStateGlobalLoad, kStateStarting, kEventQueueEmpty);
    machine_.transitionAdd(kStateGlobalLoad, kStateGlobalLoad, kEventJobSuccess, {}, [this](f32) { jobSuccess(); });
    machine_.transitionAdd(kStateGlobalLoad, kStateGlobalLoad, kEventJobFailure, {}, [this](f32) { jobFailure(); });
    machine_.stateAdd(kStateOperations, kStateActive);
    machine_.stateAdd(kStateIdle, kStateOperations);

    // The idle state starts the operation whose request is pending, in the order of requests_
    for (size_t i = 0; i < std::size(kOperationStates); ++i) {
        machine_.transitionAdd(kStateIdle, kOperationStates[i], StateMachine::kTick,
                               [this, i] { return requests_[i] != 0; });
    }

    for (i32 state = kStateGlobalWrite; state <= kStateReset; ++state) {
        machine_.stateAdd(
            state, kStateOperations, [this, state](f32) { operationEnter(state); },
            [this, state](f32) { operationExit(state); });

        // The reset state's jobs have no handler
        if (state != kStateReset) {
            machine_.transitionAdd(state, state, kEventJobSuccess, {}, [this](f32) { jobSuccess(); });
            machine_.transitionAdd(state, state, kEventJobFailure, {}, [this](f32) { jobFailure(); });
        }

        machine_.transitionAdd(state, state == kStateReset ? kStateStarting : kStateIdle, kEventQueueEmpty);
    }
}

void SaveManager::init() {
    // 0x101BCE60. A user activation (event 6) starts the global read/list sequence.
    machine_.reset();
    requests_.fill(0);
    jobsClear();
    infoBuffer_.clear();
    profileBuffer_.clear();
    listedFiles_.clear();
    slotInfos_ = {};
    slot_ = 0;
    globalLoaded_ = false;
    versusPresent_ = false;
    listed_ = false;
    hasProfile_ = false;
    saving(false);
    machine_.start();
}

bool SaveManager::busy() const {
    // 0x101BD0E0: EC4 is not included; ECC is added twice in the original.
    const u32 pending = requests_[kRequestReset] + requests_[kRequestGlobalWrite] + requests_[kRequestList] +
                        requests_[kRequestProfileSave] + requests_[kRequestProfileLoad] * 2 +
                        requests_[kRequestVersusWrite] + requests_[kRequestVersusRead];

    return (active() && (pending != 0 || !machine_.currentIs(kStateIdle))) ||
           (g_savegame_SaveInterface && g_savegame_SaveInterface->busy());
}

void SaveManager::queue(Job::Kind kind, i32 id, const char* name, std::vector<u8>* buffer) {
    Job job{kind};
    job.id = id;
    job.name = name;
    job.destination = buffer;
    if (kind == Job::kWrite && buffer) job.payload = *buffer;
    jobs_.push_back(std::move(job));
}

void SaveManager::jobsClear() {
    // 0x101BB5A0: delete both the pending list and the current job.
    jobs_.clear();
    currentJob_.reset();
}

void SaveManager::queueGlobalWrite(i32 firstId) {
    profileBuffer_ = g_reflx_IdentifiableServicesInterface->write(global_, global_.hash, 1, kWriteAllFields);
    queue(Job::kDelay, firstId);
    queue(Job::kBegin, firstId + kStepBegin);
    queue(Job::kWrite, firstId + kStepWrite, "ZombiU_global", &profileBuffer_);
    queue(Job::kCommit, firstId + kStepCommit);
    saving(true);
}

void SaveManager::operationEnter(i32 state) {
    switch (state) {
        case kStateGlobalLoad:  // 0x101BEF80
            queue(Job::kSelect, kGlobalSelectJob);
            listed_ = false;
            break;
        case kStateGlobalWrite:  // 0x101BED50
            profileBuffer_ = g_reflx_IdentifiableServicesInterface->write(global_, global_.hash, 1, kWriteAllFields);
            queue(Job::kDelay, kNoJobId);
            queue(Job::kConfigure, kNoJobId);  // 0x101BB890: this PC job's three virtual bodies are no-ops/success
            queue(Job::kBegin, kBeginWorkJob);
            queue(Job::kWrite, 1, "ZombiU_global", &profileBuffer_);
            queue(Job::kCommit, 2);
            requests_[kRequestGlobalWrite] = 0;
            saving(true);

            break;
        case kStateList:  // 0x101BEA60
            queue(Job::kEnumerate, kNoJobId);
            break;
        case kStateErase:  // 0x101BEAE0
            queue(Job::kDelay, kNoJobId);
            queue(Job::kConfigure, kNoJobId);
            queue(Job::kBegin, kBeginWorkJob);
            queue(Job::kDelete, 1, slotFile("info", slot_).c_str());
            queue(Job::kDelete, 2, slotFile("data", slot_).c_str());
            queue(Job::kCommit, 3);
            saving(true);

            break;
        case kStateProfileWrite:  // 0x101BF100: serialize at entry, before the delay or any file job.
            profileFilesPrepare();
            queue(Job::kDelay, kNoJobId);
            queue(Job::kConfigure, kNoJobId);
            queue(Job::kBegin, kBeginWorkJob);
            queue(Job::kWrite, 1, slotFile("data", slot_).c_str(), &profileBuffer_);
            queue(Job::kWrite, 2, slotFile("info", slot_).c_str(), &infoBuffer_);
            if (CoopLink::guest()) {  // ours: a guest's own player block too
                coopPlayerFilePrepare();
                queue(Job::kWrite, kCoopPlayerJob, coopPlayerFileName().c_str(), &coopPlayerBuffer());
                if (!coopChurchBuffer_.empty())
                    queue(Job::kWrite, kCoopChurchJob, coopChurchFileName().c_str(), &coopChurchBuffer_);
            }
            queue(Job::kCommit, 3);
            requests_[kRequestProfileSave] = 0;
            saving(true);

            break;
        case kStateProfileRead:  // 0x101BF010
            queue(Job::kConfigure, kNoJobId);
            queue(Job::kRead, 0, slotFile("data", slot_).c_str(), &profileBuffer_);
            break;
        case kStateVersusWrite:  // 0x101BF5B0
            profileBuffer_ = g_reflx_IdentifiableServicesInterface->write(versus_, versus_.hash, 1, kWriteAllFields);
            queue(Job::kDelay, kNoJobId);
            queue(Job::kBegin, kBeginWorkJob);
            queue(Job::kWrite, 1, "ZombiU_versus", &profileBuffer_);
            queue(Job::kCommit, 2);
            versusPresent_ = true;
            requests_[kRequestVersusWrite] = 0;
            saving(true);

            break;
        case kStateVersusRead:  // 0x101BF500
            queue(Job::kRead, 0, "ZombiU_versus", &profileBuffer_);
            versusLoaded_ = true;
            requests_[kRequestVersusRead] = 0;
            break;
        case kStateReset:  // 0x101BF480
            queue(Job::kReset, 0);
            listed_ = false;
            requests_[kRequestReset] = 0;
            break;
    }
}

void SaveManager::operationExit(i32 state) {
    switch (state) {
        case kStateGlobalLoad:  // 0x101BF930
            saving(false);
            listedFiles_.clear();
            profileBuffer_.clear();
            jobsClear();
            globalApply();
            listed_ = true;
            if (globalLoaded_) ++requests_[kRequestList];

            break;
        case kStateGlobalWrite:
        case kStateVersusWrite:  // 0x101BF900
            saving(false);
            profileBuffer_.clear();
            break;
        case kStateList:  // 0x101BF890
            listedFiles_.clear();
            infoBuffer_.clear();
            jobsClear();
            requests_[kRequestList] = 0;

            break;
        case kStateErase:  // 0x101BF8D0
            saving(false);
            jobsClear();
            requests_[kRequestErase] = 0;
            break;
        case kStateProfileWrite:  // 0x101BFA10
            saving(false);
            infoBuffer_.clear();
            profileBuffer_.clear();
            jobsClear();

            break;
        case kStateProfileRead:  // 0x101BF9E0
            profileBuffer_.clear();
            jobsClear();
            requests_[kRequestProfileLoad] = 0;
            break;
        case kStateVersusRead:  // 0x101BFA60
            profileBuffer_.clear();
            jobsClear();
            break;
    }
}

void SaveManager::jobSuccess() {
    const i32 id = currentJob_->id;
    switch (machine_.leaf()) {
        case kStateGlobalLoad:  // 0x101BD830
            if (id == kGlobalSelectJob) {
                queue(Job::kEnumerate, kGlobalEnumerateJob);
            } else if (id == kGlobalEnumerateJob) {
                auto present = [this](const char* name) {
                    return std::find(listedFiles_.begin(), listedFiles_.end(), name) != listedFiles_.end();
                };

                versusPresent_ = present("ZombiU_versus");
                globalLoaded_ = present("ZombiU_global");
                if (globalLoaded_) {
                    queue(Job::kRead, kGlobalReadJob, "ZombiU_global", &profileBuffer_);
                } else {
                    globalDefaults();
                    queueGlobalWrite(kGlobalWriteFirstJob);
                }
            } else if (id == kGlobalReadJob) {
                global_ = rabbids_save::recordRead(profileBuffer_, "rabbids_save::Global");
                globalLoaded_ = true;
            } else if (id == kGlobalWriteCommitJob) {
                saving(false);
                globalLoaded_ = true;
            }

            break;
        case kStateGlobalWrite:  // 0x101BD660
            if (jobs_.empty()) globalLoaded_ = true;
            break;
        case kStateList:  // 0x101BD410: a slot needs both its data file and its info file.
            if (id == kNoJobId) {  // the enumeration's id: the files are listed
                for (u32 slot = 0; slot < kSlotCount; ++slot) {
                    const auto info = slotFile("info", slot);
                    const auto data = slotFile("data", slot);
                    const bool present =
                        std::find(listedFiles_.begin(), listedFiles_.end(), info) != listedFiles_.end() &&
                        std::find(listedFiles_.begin(), listedFiles_.end(), data) != listedFiles_.end();

                    slotInfos_[slot].present = present;
                    if (present) queue(Job::kRead, i32(slot), info.c_str(), &infoBuffer_);
                }
            } else if (id != kNeverQueuedJob) {  // a slot's info file read: its job id is the slot
                slotRead(u32(id), infoBuffer_);
            }

            break;
        case kStateErase:  // 0x101BD630
            if (id > kBeginWorkJob) slotInfos_[slot_].present = false;
            break;
        case kStateProfileWrite:  // 0x101BDD30
            if (jobs_.empty()) {
                slotRead(slot_, infoBuffer_);
                if (CoopLink::host()) CoopLink::profileSaved();
            }
            break;
        case kStateProfileRead:  // 0x101BDCF0
            if (id != kNoJobId) profileRead(profileBuffer_);
            break;
        case kStateVersusRead:  // 0x101BDD80
            versus_ = rabbids_save::recordRead(profileBuffer_, "rabbids_save::Versus");
            break;
    }
}

void SaveManager::jobFailure() {
    const i32 id = currentJob_->id;
    const u32 result = currentJob_->result;
    switch (machine_.leaf()) {
        case kStateGlobalLoad:  // 0x101BD680
            // No global file, or one that does not parse: write the defaults
            if (id == kGlobalReadJob && (result == kResultMalformed || result == kResultMissingFile)) {
                globalDefaults();
                queueGlobalWrite(kGlobalWriteFirstJob);
                return;
            }

            // The default write's begin, write or commit failed
            if (id == kGlobalWriteBeginJob || id == kGlobalWriteDataJob || id == kGlobalWriteCommitJob) {
                saving(false);
                jobsClear();
            }

            if (id != kNoJobId) globalLoaded_ = false;
            break;
        case kStateGlobalWrite:  // 0x101BD650
            globalLoaded_ = false;
            jobsClear();
            break;
        case kStateList:  // 0x101BD3D0
            if (id == kNoJobId) {
                for (auto& info : slotInfos_) info.present = false;
            } else if (id != kNeverQueuedJob && id >= 0 && id < i32(kSlotCount)) {
                slotInfos_[id].present = false;
            }

            break;
        case kStateErase:  // 0x101BD610: only begin-work failure aborts the remaining jobs.
            if (id == kBeginWorkJob) jobsClear();
            break;
        case kStateProfileWrite:
        case kStateVersusWrite:  // 0x101BDDC0
            jobsClear();
            break;
        case kStateProfileRead:  // 0x101BDCA0: replace a failed profile with the default, refill its torch.
            profileReadFailure();
            slotInfos_[slot_].present = false;
            break;
    }
}

void SaveManager::jobsUpdate() {
    // 0x101C02E0: start at most one job, finish it, dispatch success/error, then
    // dispatch queue-empty. A completion callback may append more jobs.
    auto& files = *g_savegame_SaveInterface;

    if (!currentJob_ && !jobs_.empty()) {
        currentJob_ = std::move(jobs_.front());
        jobs_.pop_front();
        const Job& job = *currentJob_;
        switch (job.kind) {
            case Job::kBegin:
                files.beginWork();
                break;
            case Job::kCommit:
                files.commitWork();
                break;
            case Job::kWrite:
                files.saveStart(job.name.c_str(), job.payload);
                break;
            case Job::kRead:
                files.loadStart(job.name.c_str());
                break;
            case Job::kEnumerate:
                files.enumerate();
                break;
            case Job::kDelete:
                files.deleteFiles({job.name});
                break;
            case Job::kReset:
                files.reset();
                break;
            default:
                break;  // delay, select and configure have no start body in this PC DLL
        }
    }

    if (currentJob_) {
        Job& job = *currentJob_;
        bool finished = false;
        if (job.kind == Job::kDelay) {
            finished = job.remaining-- <= 0;  // 0x101C02C0
        } else if (job.kind == Job::kConfigure) {
            finished = true;  // 0x1000E5E0
        } else if (!files.busy()) {
            finished = true;
            job.result = files.result();  // 0x101C0240
        }

        if (finished) {
            if (job.result == 0) {
                if (job.kind == Job::kRead) {
                    if (job.destination) *job.destination = files.readBuffer();  // 0x101BF830
                    files.readBufferRelease();
                } else if (job.kind == Job::kEnumerate) {
                    listedFiles_ = files.fileList();  // 0x101BF7A0
                }
            }

            try {
                machine_.dispatch(job.result == 0 ? kEventJobSuccess : kEventJobFailure);
            } catch (const Gear::LoadError& error) {
                // Malformed reflection is a failed read on the native host.
                Gear::logCoded("Rabbids", Gear::Severity::Warning, kLogReflectionMalformed, "save: %s", error.what());
                if (currentJob_) {
                    currentJob_->result = kResultMalformed;
                    machine_.dispatch(kEventJobFailure);
                }
            }

            currentJob_.reset();
        }
    }

    if (!currentJob_ && jobs_.empty()) machine_.dispatch(kEventQueueEmpty);
}

void SaveManager::update() {
    // 0x101C0280: state machine first, file jobs second.
    machine_.tick(g_AIFunctionTable->TIME_GetDT());
    jobsUpdate();
}

}  // namespace Rabbids
