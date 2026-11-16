#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Save/SaveManager/SaveRecordNodes.h"

#include <string>
#include "Gear/Logging/Log.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Save/Records/Records.h"

namespace Rabbids {

using namespace save_detail;

SaveManager::SaveManager(const reflx::View& values) {
    // 0x101B9030 / 0x101C2460: the universe's reflected defaults, copied on a new game.
    defaultProfile_ = values.structField("m_DefaultProfile").resolvedNode();
    rebirthState_ = values.structField("m_RebirthState").resolvedNode();
    global_ = values.structField("m_GlobalSave").resolvedNode();
    if (!defaultProfile_.hash) defaultProfile_ = makeNode("rabbids_save::Profile", 0x20, 8);
    profile_ = defaultProfile_;
    versus_ = values.structField("m_VersusSave").resolvedNode();
    if (!versus_.hash) versus_ = makeNode("rabbids_save::Versus", 0x20, 4);
    machineBuild();
}

bool SaveManager::listing() const { return (requests_[2] && active()) || machine_.currentIs(0xB); }
bool SaveManager::erasing() const { return (requests_[3] && active()) || machine_.currentIs(0xC); }
bool SaveManager::loadingProfile() const { return (requests_[5] && active()) || machine_.currentIs(0xE); }
bool SaveManager::savingProfile() const { return (requests_[4] && active()) || machine_.currentIs(0xD); }

void SaveManager::eraseRequest(u32 slot) {
    if (slot >= 2) return;
    ++requests_[3];
    slot_ = slot;
}

void SaveManager::loadRequest(u32 slot) {
    if (slot >= 2) return;
    ++requests_[5];
    slot_ = slot;
}

void SaveManager::newGame(u32 slot) {
    // 0x101BB750: the default profile is copied, and the slot becomes writable.
    if (slot >= 2) return;
    slot_ = slot;
    profile_ = defaultProfile_;
    worlds_.clear();
    worldNodes_.clear();
    hasProfile_ = true;
    continued_ = false;
    treeRead();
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
        Node& state = field(player, "state", 0x20);

        state.children = {rebirthState_};
        field(state.children.front(), "character", 0x20).children = {currentDna};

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
    SequencerRecord& r = recordForWrite(recordForWrite(worlds_, map).sequencers, key);
    if (index == kSequencerComplete) {
        r.complete = true;  // the record of a sequencer all complete (0x10248D30: complete, no details)
        return;
    }

    if (r.details.size() <= index) r.details.resize(index + 1);
    r.details[index] |= 1;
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
    if (slot >= 2 || !g_savegame_SaveInterface) return false;
    const std::string name = "ZombiU_data_" + std::to_string(slot);
    std::vector<u8> payload;
    if (!g_savegame_SaveInterface->read(name.c_str(), payload, 2)) return false;
    try {
        Node p = rabbids_save::recordRead(payload, "rabbids_save::Profile");
        if (p.hash != reflx::hashName("rabbids_save::Profile")) return false;
        profile_ = std::move(p);
    } catch (const std::exception& e) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9003, "save: %s: %s", name.c_str(), e.what());
        return false;
    }

    slot_ = slot;
    hasProfile_ = true;
    continued_ = true;
    treeRead();

    return true;
}

SaveManager::SlotInfo SaveManager::slotInfo(u32 slot) const {
    return slot < slotInfos_.size() ? slotInfos_[slot] : SlotInfo{};
}

void SaveManager::slotRead(u32 slot, const std::vector<u8>& payload) {
    if (slot >= slotInfos_.size()) return;
    SlotInfo out;
    const Node info = rabbids_save::recordRead(payload, "rabbids_save::ProfileInfo");
    const reflx::View v = viewOf(info);

    out.present = true;
    out.gameover = v.boolField("gameover").value_or(false);
    out.dead = v.boolField("dead").value_or(false);
    out.easyMode = v.boolField("easyMode").value_or(false);
    out.survivorMode = v.boolField("survivorMode").value_or(false);
    out.playTime = v.f32Field("playTime").value_or(0);
    out.deaths = v.u32Field("deaths").value_or(0);
    out.score = v.u32Field("score").value_or(0);
    const reflx::View date = v.structField("dateAndTime");
    out.year = date.i32Field("year").value_or(0);
    out.month = date.i32Field("month").value_or(0);
    out.day = date.i32Field("day").value_or(0);
    out.hour = date.i32Field("hour").value_or(0);
    out.minute = date.i32Field("min").value_or(0);
    out.second = date.i32Field("sec").value_or(0);
    slotInfos_[slot] = out;
}

}  // namespace Rabbids
