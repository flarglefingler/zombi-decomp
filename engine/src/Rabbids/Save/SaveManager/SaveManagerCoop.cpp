// SaveManager's co-op members (SaveManager.h, coopGuestPlayerApply): a guest plays the host's campaign from its own copy of
// the host's save, with a player block of its own. Ours: the original has one player per profile (docs/after-finishing/coop.md
// 5.3 and 7.1, deviation T502).
#include <cstdio>
#include <random>
#include <string>

#include "Gear/Logging/Trace.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Save/Records/Records.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Save/SaveManager/SaveRecordNodes.h"

namespace Rabbids {

using namespace save_detail;

namespace {

// The version the save files' envelope gives a file by its name (LyN/SaveGame, 0xBC3570): a name with neither "info", "data"
// nor "global" is 0; and the stream every record is written with
constexpr u32 kPlayerFileVersion = 0;
constexpr u32 kSaveStreamKind = 1;
constexpr u8 kSaveStreamAllFields = 0xFF;

// The survivor walk starts at a random place of the name database (survivorNext takes it modulo its size)
constexpr u32 kRandomStartRange = 1024;

// The generator's state is 17 bits (Gear::Rand17)
constexpr u32 kRandomStateMask = 0x1FFFF;

std::vector<u8> playerBytes(const Node& profile) {
    const Node& player = *viewOf(profile).structField("player").rawNode();
    return g_reflx_IdentifiableServicesInterface->write(player, player.hash, kSaveStreamKind, kSaveStreamAllFields);
}

// The confiscation box lives in the world section, outside the personal player record.
// Keep the game's LootInventory format and the same campaign suffix as the player file.
std::vector<u8> churchBytes(const Node& profile) {
    const auto root = viewOf(profile);
    for (size_t i = 0; i < root.arraySize("worlds"); ++i) {
        const auto world = root.element("worlds", i);
        for (size_t j = 0; j < world.arraySize("lootInventories"); ++j) {
            const auto loot = world.element("lootInventories", j);
            if (loot.structField("aiRef").u32Field("ownerKey").value_or(0) != CoopLink::kChurchBox) continue;
            const Node& node = *loot.rawNode();
            return g_reflx_IdentifiableServicesInterface->write(node, node.hash, kSaveStreamKind, kSaveStreamAllFields);
        }
    }
    return {};
}

}  // namespace

std::vector<u8>& SaveManager::coopPlayerBuffer() {
    static std::vector<u8> buffer;

    return buffer;
}

std::string SaveManager::coopPlayerFileName() {
    // New campaigns keep a stable id across host renames. Keep reading older name-based saves.
    if (auto* lobby = CoopLink::lobby(); lobby && lobby->campaignId()) {
        char name[48];
        std::snprintf(name, sizeof name, "ZombiU_coopplayer_c%08X", lobby->campaignId());
        return name;
    }
    u32 hash = 2166136261u;
    coop::Peer host;
    coop::Session& session = CoopLink::session();
    for (int i = 0; i < session.peerCount(); i++) {
        if (session.peer(i, host) && host.isHost) break;
    }

    for (const char character : host.name) hash = (hash ^ u8(character)) * 16777619u;
    char name[48];
    std::snprintf(name, sizeof name, "ZombiU_coopplayer_%08X", hash);

    return name;
}

std::string SaveManager::coopChurchFileName() {
    const auto player = coopPlayerFileName();
    return "ZombiU_coopbox_" + player.substr(player.rfind('_') + 1);
}

i32 SaveManager::coopInitialJob(i32 drawn) {
    if (coopJob_ < 0 || !CoopLink::active() || i32(survivorIndex()) != coopEntry_) return drawn;
    const i32 job = coopJob_;
    Gear::trace(Gear::Channel::Coop, "coop appearance settled entry=%d job=%d\n", coopEntry_, job);
    coopEntry_ = coopModel_ = coopJob_ = -1;
    return job;
}

void SaveManager::coopReset(i32 entry, i32 model, i32 job) {
    coopEntry_ = entry;
    coopModel_ = model;
    coopJob_ = job;
    coopSurvivorDone_ = coopSurvivorPending_ = false;
    coopDnaHeld_ = coopKeepDna_ = coopLoadoutDone_ = false;
    coopHostSurvivor_ = coopIndex_ = -1;
}

std::vector<u8> SaveManager::coopJoinProfile(u32 wog, i32 map) {
    if (!hasProfile_ || !wog) return {};
    snapshot();
    // Redirect only the network copy. The host's bed and any queued disk write stay untouched.
    Node copy = profile_;
    Node& state = objectField(objectField(copy, "player", SaveClass::kPlayer), "state", SaveClass::kPlayerState);
    setKey(state, "loadedWog", wog);
    setI32(objectField(state, "loadedMapId", SaveClass::kEnumRef), "m_value", map);
    return g_reflx_IdentifiableServicesInterface->write(copy, copy.hash, kSaveStreamKind, kSaveStreamAllFields);
}

bool SaveManager::coopCheckpoint() {
    if (!hasProfile_ || !g_savegame_SaveInterface || !CoopLink::guest()) return false;
    snapshot();
    const auto box = churchBytes(profile_);
    if (!box.empty() &&
        !g_savegame_SaveInterface->write(coopChurchFileName().c_str(), box.data(), u32(box.size()), kPlayerFileVersion))
        return false;
    const auto bytes = playerBytes(profile_);
    return !bytes.empty() && g_savegame_SaveInterface->write(coopPlayerFileName().c_str(), bytes.data(),
                                                             u32(bytes.size()), kPlayerFileVersion);
}

void SaveManager::coopPlayerFilePrepare() {
    Gear::trace(Gear::Channel::CoopEvent, "coop guest player file %s: queued\n", coopPlayerFileName().c_str());
    coopPlayerBuffer() = playerBytes(profile_);
    coopChurchBuffer_ = churchBytes(profile_);
}

void SaveManager::coopGuestPlayerApply() {
    coopSurvivorDone_ = true;
    // The host's profile is in `profile_`; the player block is this machine's own
    const u32 hostSurvivor = characterDna().u32Field("name").value_or(0);
    coopHostSurvivor_ = i32(hostSurvivor);
    // The level to continue from is the player state's loadedWog / loadedMapId (treeRead, from the bed's 0x101BFC20): the
    // host's, kept over the player block put in its place, so a guest loads where the host's save resumes (the block's own
    // are a former session's, or none: a fresh block's 0 left the guest's load waiting on no level, coop.md 12.70)
    const u32 hostResumeWog = resumeWog_;
    const i32 hostResumeMapId = resumeMapId_;
    // The player block mixes personal gear with campaign state. Keep the host's progression
    // even when the guest checkpoint predates a pickup or the guest has never played here.
    const QuestState hostQuest = quest_;
    const auto hostMap = macromap_;
    const i32 hostPad = drcLevel_;
    const auto campaignRestore = [&] {
        auto personal = [](const QuestItem& item) { return CoopLink::personalKit(item.type); };
        auto ownItems = std::move(quest_.items);
        quest_ = hostQuest;
        std::erase_if(quest_.items, personal);
        // The host unlocks the injector for everyone, but only this survivor's save
        // can supply its dose. A first join after the quarantine box starts empty.
        for (auto& item : quest_.items) {
            if (item.type != CoopLink::kAutoInjector) continue;
            item.count = 0;
            for (const auto& own : ownItems)
                if (own.type == item.type && own.count > 0) item.count = 1;
        }
        for (const auto& item : ownItems)
            if (personal(item)) quest_.items.push_back(item);
        macromap_ = hostMap;
        drcLevel_ = hostPad;
        resumeWog_ = hostResumeWog;
        resumeMapId_ = hostResumeMapId;
        // Only restore the box if the campaign has reached confiscation. A new
        // guest or an older save has no personal contents to recover.
        for (auto& entry : worlds_) {
            for (auto& [key, items] : entry.second.loots) {
                if (key != CoopLink::kChurchBox) continue;
                items.clear();
                std::vector<u8> bytes;
                if (!g_savegame_SaveInterface->read(coopChurchFileName().c_str(), bytes, kPlayerFileVersion)) continue;
                try {
                    const Node box = rabbids_save::recordRead(bytes, "rabbids_save::LootInventory");
                    const auto content = viewOf(box).structField("inventory");
                    for (size_t i = 0; i < content.arraySize("items"); ++i) {
                        const auto item = content.element("items", i);
                        items.push_back({item.i32Field("type").value_or(-1), item.i32Field("count").value_or(0)});
                    }
                } catch (const std::exception& error) {
                    Gear::logCoded("Rabbids", Gear::Severity::Warning, 9016, "co-op: church box: %s", error.what());
                }
            }
        }
        treeUpdate();
    };
    std::vector<u8> payload;
    const bool found = g_savegame_SaveInterface->read(coopPlayerFileName().c_str(), payload, kPlayerFileVersion);
    Gear::trace(Gear::Channel::CoopEvent, "coop guest player file %s: %s\n", coopPlayerFileName().c_str(),
                found ? "read" : "none");
    if (found) {
        try {
            Node own = rabbids_save::recordRead(payload, "rabbids_save::Player");
            if (own.hash == reflx::hashName("rabbids_save::Player")) {
                field(profile_, "player", NodeType::kStruct).children = {std::move(own)};
                treeRead();
                campaignRestore();
                note("co-op: the guest's own player block, from its last session with this host");
                Gear::trace(Gear::Channel::CoopEvent, "coop guest player survivor host=%u own=%u new=0\n", hostSurvivor,
                            characterDna().u32Field("name").value_or(0));

                return;
            }
        } catch (const std::exception& error) {
            Gear::logCoded("Rabbids", Gear::Severity::Warning, 9016, "co-op: the guest's player file: %s",
                           error.what());
        }
    }

    // The first time: the new-game player; its survivor is picked when the player manager starts (it does not exist yet:
    // the continue is read before the level loads), from a random start along the name database
    const Node* fresh = viewOf(defaultProfile_).structField("player").rawNode();
    if (!fresh || !fresh->hash) return;

    field(profile_, "player", NodeType::kStruct).children = {*fresh};
    // restore() copies the layout into PlayerManager before coopLoadoutMake runs.
    // Use the retail rebirth layout (bat and pistol with six rounds) only after the BOB.
    Node& state = objectField(objectField(profile_, "player", SaveClass::kPlayer), "state", SaveClass::kPlayerState);
    if (hostQuest.backpack.type != -1 && hostQuest.backpack.count > 0) {
        const Node* layout = viewOf(rebirthState_).structField("inventoryLayout").rawNode();
        if (layout && layout->hash) field(state, "inventoryLayout", NodeType::kStruct).children = {*layout};
        setI32(objectField(state, "inventoryState", "rabbids_save::PlayerInventoryState"), "currentItem", -1);
    }
    rebirthTorchesFill(state);
    treeRead();
    campaignRestore();
    coopSurvivorPending_ = true;
    note("co-op: a new survivor for this guest, picked at the player manager's start");
    Gear::trace(Gear::Channel::CoopEvent, "coop guest player survivor host=%u own=%u new=1\n", hostSurvivor,
                characterDna().u32Field("name").value_or(0));
}

void SaveManager::coopLoadoutMake() {
    if (!coopDnaHeld_ || coopLoadoutDone_ || !CoopLink::active()) return;

    coopLoadoutDone_ = true;
    // The profile takes ownership of the pick below. Future rebirths must
    // advertise the current profile's entry, not the initial lobby pick.
    coopDnaHeld_ = false;
    if (CoopLink::guest() && continued_) {
        // The join profile already contains the right gear and destination. Only settle the identity.
        Node& state =
            objectField(objectField(profile_, "player", SaveClass::kPlayer), "state", SaveClass::kPlayerState);
        objectField(state, "character", SaveClass::kPlayerDna) = coopDna_;
        setBool(state, "newCharacter", true);
        treeRead();
        return;
    }
    // Direct starts still use rebirth with the chosen DNA, without counting a death.
    newCharacter_ = false;  // (rebirth does nothing for a profile whose survivor is still to be made)
    coopKeepDna_ = true;
    rebirth(true);
    coopKeepDna_ = false;

    Node& stats =
        objectField(objectField(profile_, "player", SaveClass::kPlayer), "stats", "rabbids_save::PlayerStats");
    setU32(stats, "deaths", 0);
    treeRead();
}

void SaveManager::coopSurvivorMake() {
    if (!CoopLink::active()) return;

    // A guest that started at a level directly (no host save, so no guest player block to read) is a new survivor too,
    // and so is a host whose campaign is new (not continued from a save: it has no survivor of its own yet)
    if (!coopSurvivorPending_ && !coopSurvivorDone_ &&
        (CoopLink::guest() || (CoopLink::host() && hasProfile_ && !continued_)))
        coopSurvivorPending_ = true;
    if (!coopSurvivorPending_) return;
    coopSurvivorPending_ = false;
    coopSurvivorDone_ = true;

    // The pick is a draw among all the accepted entries of the name database and leaves out the host's survivor (known to a guest
    // from the host's save or, first, from the host's own word)
    coopUniform_ = true;
    coopExcluded_ = CoopLink::guest() ? coopHostSurvivor_ : -1;

    // The generator of the game is the same in every fresh process, and most survivors' looks are drawn from it later (the
    // entries' tables are mostly empty, the body's set-up fills them), so a session's machines would all look alike: it is
    // seeded from the system's entropy here, and goes on from there
    std::random_device entropy;
    g_zd_Random.state = entropy() & kRandomStateMask;

    // Only the survivor is picked, into a copy of the player's state: the profile keeps the survivor it has until the player manager starts
    // (the game flow reads it between: a profile that changes there leaves the new player without control), and the kits are chosen by
    // the pick (the cached family, template, shape and voice that the session's kit step reads). The pick is put in the profile with
    // the gear by coopLoadoutMake
    Node scratch = objectField(objectField(profile_, "player", SaveClass::kPlayer), "state", SaveClass::kPlayerState);
    const i32 current = i32(characterDna().u32Field("name").value_or(0));
    survivorPick(scratch, current, false);
    coopDna_ = objectField(scratch, "character", SaveClass::kPlayerDna);
    coopDnaHeld_ = true;
    const reflx::View picked = viewOf(coopDna_);
    coopIndex_ = i32(picked.u32Field("name").value_or(0));
    const reflx::View spawn = picked.structField("m_SpawnData");
    family_ = spawn.structField("m_Family").i32Field("m_value").value_or(0);
    kind_ = spawn.structField("m_Template").i32Field("m_value").value_or(0);
    shape_ = spawn.i32Field("m_ShapeIdx").value_or(-1);
    voice_ = spawn.i32Field("m_BankSoundIndex").value_or(-1);
    coopUniform_ = false;
    coopExcluded_ = -1;

    Gear::trace(Gear::Channel::CoopEvent, "coop %s survivor picked: %d\n", CoopLink::guest() ? "guest" : "host",
                coopIndex_);
}

}  // namespace Rabbids

namespace Rabbids {

SurvivorRestrict SaveManager::coopRestrict() const {
    if (!CoopLink::active()) return {};

    SurvivorRestrict restrict;
    restrict.uniform = coopUniform_;
    if (coopUniform_) {
        restrict.chosenEntry = coopEntry_;
        restrict.chosenTemplate = coopModel_;
    }
    restrict.excluded = coopExcluded_;
    // A rebirth in a session takes only the families whose character kits the level loaded (the others' bodies would have no clothes
    // on the other machine): the session's own set, empty before it is known
    if (!coopUniform_) restrict.families = CoopLink::loadedFamilies();

    return restrict;
}

}  // namespace Rabbids
