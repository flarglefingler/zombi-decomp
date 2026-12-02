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

}  // namespace

std::vector<u8>& SaveManager::coopPlayerBuffer() {
    static std::vector<u8> buffer;

    return buffer;
}

std::string SaveManager::coopPlayerFileName() {
    // [I] The host's name stands for the campaign (a stable id of the host's campaign is a later step's): a hash of it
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

void SaveManager::coopPlayerFilePrepare() {
    Gear::trace(Gear::Channel::Coop, "coop guest player file %s: written\n", coopPlayerFileName().c_str());
    const Node& player = *viewOf(profile_).structField("player").rawNode();
    coopPlayerBuffer() =
        g_reflx_IdentifiableServicesInterface->write(player, player.hash, kSaveStreamKind, kSaveStreamAllFields);
}

void SaveManager::coopGuestPlayerApply() {
    coopSurvivorDone_ = true;
    // The host's profile is in `profile_`; the player block is this machine's own
    const u32 hostSurvivor = characterDna().u32Field("name").value_or(0);
    coopHostSurvivor_ = i32(hostSurvivor);
    std::vector<u8> payload;
    const bool found = g_savegame_SaveInterface->read(coopPlayerFileName().c_str(), payload, kPlayerFileVersion);
    Gear::trace(Gear::Channel::Coop, "coop guest player file %s: %s\n", coopPlayerFileName().c_str(),
                found ? "read" : "none");
    if (found) {
        try {
            Node own = rabbids_save::recordRead(payload, "rabbids_save::Player");
            if (own.hash == reflx::hashName("rabbids_save::Player")) {
                field(profile_, "player", NodeType::kStruct).children = {std::move(own)};
                treeRead();
                note("co-op: the guest's own player block, from its last session with this host");
                Gear::trace(Gear::Channel::Coop, "coop guest player survivor host=%u own=%u new=0\n", hostSurvivor,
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
    treeRead();
    coopSurvivorPending_ = true;
    note("co-op: a new survivor for this guest, picked at the player manager's start");
    Gear::trace(Gear::Channel::Coop, "coop guest player survivor host=%u own=%u new=1\n", hostSurvivor,
                characterDna().u32Field("name").value_or(0));
}

void SaveManager::coopSurvivorMake() {
    // A guest that started at a level directly (no host save, so no guest player block to read) is a new survivor too,
    // and so is a host whose campaign is new (not continued from a save: it has no survivor of its own yet)
    if (!coopSurvivorPending_ && !coopSurvivorDone_ &&
        (CoopLink::guest() || (CoopLink::host() && hasProfile_ && !continued_)))
        coopSurvivorPending_ = true;
    if (!coopSurvivorPending_) return;
    coopSurvivorPending_ = false;
    coopSurvivorDone_ = true;

    // The pick is held to the slice of the name database of this player's id (so no two players get the same entry) and
    // leaves out the host's survivor a guest read from the host's save
    coopPartition_ = i32(CoopLink::session().localPlayerId());
    coopPartitionCount_ = coop::kMaxPlayers;
    coopExcluded_ = CoopLink::guest() ? coopHostSurvivor_ : -1;

    // The generator of the game is the same in every fresh process, and most survivors' looks are drawn from it later (the
    // entries' tables are mostly empty, the body's set-up fills them), so a session's machines would all look alike: it is
    // seeded from the system's entropy here, and goes on from there
    std::random_device entropy;
    g_zd_Random.state = entropy() & kRandomStateMask;

    // The rebirth's replacement of the state, with a survivor picked from a random start (the walk skips the used ones,
    // the host's own among them)
    Node& state = objectField(objectField(profile_, "player", SaveClass::kPlayer), "state", SaveClass::kPlayerState);
    setU32(objectField(state, "character", SaveClass::kPlayerDna), "name", g_zd_Random.step() % kRandomStartRange);
    treeRead();
    newCharacter_ = false;  // (rebirth does nothing for a profile whose survivor is still to be made)
    rebirth(true);
    coopPartition_ = -1;
    coopPartitionCount_ = 1;
    coopExcluded_ = -1;

    // The rebirth counted a death for the survivor that never lived
    Node& stats =
        objectField(objectField(profile_, "player", SaveClass::kPlayer), "stats", "rabbids_save::PlayerStats");
    setU32(stats, "deaths", 0);
    treeRead();
    Gear::trace(Gear::Channel::Coop, "coop %s survivor picked: %u\n", CoopLink::guest() ? "guest" : "host",
                characterDna().u32Field("name").value_or(0));
}

}  // namespace Rabbids
