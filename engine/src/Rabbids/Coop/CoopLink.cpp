#include "Rabbids/Coop/CoopLink.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <unordered_map>
#include <vector>

#include "Gear/Logging/Trace.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Weapons/DamageInfo.h"

// CoopLink: see CoopLink.h. The wire format is two packet kinds on the State channel, little-endian by the machine
// (both ends are the same macOS build, a protocol version of the session's handshake guards the rest).
namespace Rabbids {

namespace {

constexpr u8 kPacketPlayerPose = 1;
constexpr u8 kPacketZombieStates = 2;
constexpr i64 kAiModifierClass = 0x45;  // the AI modifier's class
constexpr i32 kMaxAiModifiers = 8;
constexpr u32 kLookPeriodPoses = 100;  // a look every 100 poses (5 s)
constexpr u8 kPacketDoor = 13;         // a door's state and its locks', from the host: on the events channel
constexpr u8 kPacketLockRequest = 14;  // a guest's change of a door's lock, to the host: on the events channel
constexpr f32 kDoorResendSeconds = 8.0f;
constexpr u8 kPacketZombieLook = 12;  // the look of a spawner's zombie, from the host: on the events channel
constexpr u8 kPacketArea = 11;  // the host's level change, to the guests: on the events channel
constexpr i32 kLoadModeRebirth = 2;  // the game flow's load mode of a rebirth
constexpr f32 kAreaAnnouncePeriodSeconds = 2.0f;
constexpr u8 kPacketBite = 10;  // a zombie's bite on a guest's player, from the host: on the events channel
constexpr u32 kGrabKillType = 0x1008001;  // the grab's kill (BehaviourGrab's)
constexpr u8 kPacketDamage = 9;  // a paf for a guest's player (a zombie's hit), from the host: on the events channel
constexpr u8 kPacketBodies = 7;  // the host's players' poses, to the guests: on the state channel
constexpr u8 kPacketLookOf = 8;  // a player's survivor look as the host knows it, to the guests: on the events channel
constexpr u64 kBodyGoneMilliseconds = 5000;  // a guest drops a body its host has said nothing of for this long
constexpr u8 kPacketLook = 6;  // a guest's survivor look: on the events channel, to the host, now and then
constexpr u8 kPacketExec = 5;  // a script exec the host ran: on the events channel, to the guests
constexpr u8 kPacketUse = 4;  // a guest's use of an owner's callback: on the events channel, to the host
constexpr u8 kPacketZombieHit = 3;  // a guest's hit on a zombie: on the events channel, to the host

// How often each side sends (the plan's "about 20 a second"), and how far in the past a guest shows the others
constexpr f32 kSendPeriodSeconds = 0.05f;
constexpr f32 kShowDelayMilliseconds = 100.0f;

// A batch holds this many zombies at most (47 bytes each; the rest wait for the next one, in turn)
constexpr size_t kZombiesPerBatch = 40;
constexpr size_t kMaxSamples = 8;
constexpr u32 kZombiesMadePerBatch = 4;  // a guest makes this many of the host's zombies from one batch
constexpr u64 kZombieMakeRetryMilliseconds =
    3000;  // ... and is not asked again for this long (the zombie is ready on a later frame)
constexpr u64 kZombieGoneMilliseconds = 1500;  // a guest's zombie the host has not named for this long is removed
constexpr i32 kNoAction = -1;

struct Pose {
    f32 position[3] = {};
    f32 sight[3] = {0, 1, 0};
    f32 banking[3] = {0, 0, 1};
};

// What a player's body shows besides where it stands (docs/after-finishing/coop.md 12.9): dead or alive, the torch on or off, and the
// pitch of its look (its yaw is the pose's sight)
constexpr f32 kRemoteSpeedMost = 15.0f;  // m/s: faster between two poses is a jump of the body, not a walk
constexpr u8 kBodyDead = 1;
constexpr u8 kBodyTorchOn = 2;
constexpr u8 kBodyAiming = 4;
constexpr u8 kBodyScanning = 8;
constexpr u8 kBodyHighBeam = 16;
constexpr u32 kHeadBoneKey = 0x07C159A2;  // the survivor skeleton's head
constexpr f32 kNameTagAboveHead = 0.22f;  // m: a name tag over the head bone
constexpr u8 kPacketBodySound = 16;  // a sound a player made, to be heard at its body: on the events channel, both ways
constexpr u8 kPacketBodyEvent = 15;  // what a player's body does with its weapon: on the events channel, both ways

struct BodyExtra {
    u8 flags = 0;
    f32 pitch = 0;
    u16 weapon = 0;  // the weapon type in its hand, 0 none
};

struct ZombieSample {
    u32 hostMilliseconds = 0;
    Pose pose;
    i32 action = kNoAction;
};

// A zombie of the other machine's simulation: its id and the states the host sent
struct Replica {
    u32 key = 0;
    u16 ordinal = 0;
    std::vector<ZombieSample> samples;
};

struct ZombieRef {
    AI_Spawner_Template* spawner = nullptr;
    BunnyActor* actor = nullptr;
    u32 key = 0;
    u16 ordinal = 0;
};

coop::NoSession g_noSession;
coop::Session* g_session = &g_noSession;

bool g_replaying = false;
f32 g_sendClock = 0;
u32 g_sequence = 0;

// Host: the look each guest told of itself, and whether its body wears it
struct RemoteLook {
    bool known = false;
    bool applied = false;
    i32 family = 0;
    i32 outfit = 0;
    Shape_Manager::SpawnData look;
};
std::array<RemoteLook, coop::kMaxPlayers> g_remoteLook{};
u32 g_lookClock = 0;
u32 g_bodyTraceClock = 0;

// The level change the host made last (its serial counts them), and on a guest the last one it heard and the last one it
// made itself
struct Area {
    u32 serial = 0;
    u32 state = 0;
    i32 map = 0;
    i32 mode = 0;
};
Area g_hostArea;
Area g_guestArea;
u32 g_areaApplied = 0;
bool g_areaFollowing = false;
f32 g_areaClock = 0;
bool g_stepped = false;  // `update` ran this frame (from the player manager)

// The slot a player's body has on this machine: the host's guests keep their session ids; on a guest the local player
// is slot 0 and the host (id 0) takes the slot of the id this guest has, which no body of its own needs
u8 slotOf(u8 playerId) {
    if (g_session->isHost()) return playerId;
    return playerId == coop::kHostPlayerId ? g_session->localPlayerId() : playerId;
}

// Host: the pose of each guest's body, by session player id
std::array<Pose, coop::kMaxPlayers> g_remotePose{};
std::array<bool, coop::kMaxPlayers> g_remoteSeen{};
std::array<u64, coop::kMaxPlayers> g_remoteHeard{};  // a guest: when the host last sent this body
std::array<BodyExtra, coop::kMaxPlayers> g_remoteExtra{};
std::array<bool, coop::kMaxPlayers>
    g_remoteTurned{};  // the body's facing was set once: after it the puppet's own steering turns it
std::array<f32, coop::kMaxPlayers> g_remoteSpeed{};  // the remote body's horizontal speed (m/s), from its poses
std::array<std::array<f32, 2>, coop::kMaxPlayers> g_remoteVelocity{};  // ... and its velocity (x, y), for the walk
std::array<u32, coop::kMaxPlayers> g_remotePoseTime{};  // the sent time of the pose it came from

// Guest: the replicas by their entity, the host's clock against ours, the zombies shown at the last send tick
std::unordered_map<const Entity*, Replica> g_replicas;
std::unordered_map<u32, u64>
    g_zombieHeard;  // a guest: when the host last named the zombie of the spawner with this key
std::unordered_map<u32, u64> g_zombieMadeAt;  // a guest: when its spawner with this key was last asked for a zombie
std::unordered_map<u32, ZombieLook>
    g_zombieLooks;  // a guest: the look of the host's zombie of the spawner with this key
std::unordered_map<u32, const BunnyActor*>
    g_zombieLookSent;  // the host: the zombie whose look each spawner's was last sent for
struct DoorSent {
    i32 state = -1;
    f32 direction = 0;
    std::vector<u8> locks;  // per lock: on, enable, usedOnce
    std::string prompt;
    bool touched = false;  // it changed after it was first seen: a door worth naming again now and then
};
std::unordered_map<const Door*, DoorSent>
    g_doors;  // each machine: what its doors last were (the host's sends, the traces)
f32 g_doorClock = 0;
bool g_doorResendAll = false;  // this frame the host names every door that ever changed again
bool g_applying = false;
bool g_batchSeen = false;  // a guest: the host's states of this level have come
double g_clockOffset = 0.0;  // local ms minus host ms, the smallest of the last few seconds' batches
bool g_clockOffsetKnown = false;
std::deque<double> g_clockOffsets;  // the last batches' own, one a batch (a window, so a clock that drifts is followed)
constexpr size_t kClockOffsetWindow = 60;  // three seconds of batches
u32 g_traceTick = 0;

// What the link costs a frame (traced every 120 frames: the link's update and the remote bodies' animation, in milliseconds a
// frame, with the whole frame's period): the diagnostic behind "the game is slow with the other player there"
struct PerfClock {
    using Clock = std::chrono::steady_clock;
    f64 updateSeconds = 0;
    f64 bodySeconds = 0;
    u32 frames = 0;
    Clock::time_point last = Clock::now();
};
PerfClock g_perf;

struct PerfSpan {
    f64& total;
    PerfClock::Clock::time_point start = PerfClock::Clock::now();
    explicit PerfSpan(f64& to) : total(to) {}
    ~PerfSpan() { total += std::chrono::duration<f64>(PerfClock::Clock::now() - start).count(); }
};

// ---- the byte writer and reader of the two packets ----

struct Writer {
    std::vector<u8> bytes;

    void u8v(u8 value) { bytes.push_back(value); }
    void raw(const void* data, size_t size) {
        const u8* from = static_cast<const u8*>(data);
        bytes.insert(bytes.end(), from, from + size);
    }
    void u16v(u16 value) { raw(&value, sizeof value); }
    void u32v(u32 value) { raw(&value, sizeof value); }
    void i32v(i32 value) { raw(&value, sizeof value); }
    void pose(const Pose& value) { raw(&value, sizeof value); }
};

struct Reader {
    const std::vector<u8>& bytes;
    size_t at = 0;
    bool bad = false;

    bool read(void* out, size_t size) {
        if (bad || at + size > bytes.size()) {
            bad = true;
            return false;
        }
        std::memcpy(out, bytes.data() + at, size);
        at += size;
        return true;
    }
    u8 u8v() {
        u8 value = 0;
        read(&value, sizeof value);
        return value;
    }
    u16 u16v() {
        u16 value = 0;
        read(&value, sizeof value);
        return value;
    }
    u32 u32v() {
        u32 value = 0;
        read(&value, sizeof value);
        return value;
    }
    i32 i32v() {
        i32 value = 0;
        read(&value, sizeof value);
        return value;
    }
    Pose pose() {
        Pose value;
        read(&value, sizeof value);
        return value;
    }
};

Pose poseOf(OBJ* object) {
    Pose pose;
    const Gear::Vec3 position = object->posGet();
    Gear::Mat4 matrix;
    object->matrixGetM44(&matrix);

    pose.position[0] = position.x;
    pose.position[1] = position.y;
    pose.position[2] = position.z;

    // The columns the follow code reads (Entity::afterPhysics): the sight is the second, the banking the third
    pose.sight[0] = matrix.at(0, 1);
    pose.sight[1] = matrix.at(1, 1);
    pose.sight[2] = matrix.at(2, 1);
    pose.banking[0] = matrix.at(0, 2);
    pose.banking[1] = matrix.at(1, 2);
    pose.banking[2] = matrix.at(2, 2);

    return pose;
}

void poseApply(OBJ* object, const Pose& pose) {
    const Gear::Vec3 position{pose.position[0], pose.position[1], pose.position[2]};
    const Gear::Vec3 sight{pose.sight[0], pose.sight[1], pose.sight[2]};
    const Gear::Vec3 banking{pose.banking[0], pose.banking[1], pose.banking[2]};

    object->posSet(&position);
    object->sightBankingSet(&sight, &banking);
}

Pose poseBlend(const Pose& from, const Pose& to, f32 t) {
    Pose out;
    for (int i = 0; i < 3; i++) {
        out.position[i] = from.position[i] + (to.position[i] - from.position[i]) * t;
        out.sight[i] = from.sight[i] + (to.sight[i] - from.sight[i]) * t;
        out.banking[i] = from.banking[i] + (to.banking[i] - from.banking[i]) * t;
    }

    // The axes are blended as vectors, so they are brought back to unit length
    for (f32* axis : {out.sight, out.banking}) {
        const f32 length = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
        if (length > 0.0f)
            for (int i = 0; i < 3; i++) axis[i] /= length;
    }

    return out;
}

// The zombies of the level's spawners, each named by its spawner's save key (the spawner is a placed object of the
// level, so the key is the same on every machine). A spawner has one zombie at a time (the hordes' are not counted);
// the entity manager's request queue is the id's source for the rest in C5 (docs/after-finishing/coop.md 12).
void zombiesCollect(std::vector<ZombieRef>& out) {
    for (const AI_Spawner_Template* spawner : AI_Spawner_Template::allInstances()) {
        if (!spawner || !spawner->object || !spawner->zombieObject()) continue;

        BunnyActor* bunny = spawner->zombie();
        if (!bunny || !bunny->object) continue;

        out.push_back({const_cast<AI_Spawner_Template*>(spawner), bunny, spawner->object->saveKeyGet(), 0});
    }
}

void extraWrite(Writer& packet, const BodyExtra& extra) {
    packet.u8v(extra.flags);
    packet.raw(&extra.pitch, sizeof extra.pitch);
    packet.u16v(extra.weapon);
}

BodyExtra extraRead(Reader& reader) {
    BodyExtra extra;
    extra.flags = reader.u8v();
    reader.read(&extra.pitch, sizeof extra.pitch);
    extra.weapon = reader.u16v();
    return extra;
}

// What this machine's own player shows of itself to the others
BodyExtra extraOf(const PlayableActor& actor) {
    BodyExtra extra;
    if (!actor.alive()) extra.flags |= kBodyDead;
    if (actor.flashLightOn()) extra.flags |= kBodyTorchOn;
    if (actor.aimingShown()) extra.flags |= kBodyAiming;
    if (actor.scannerRaised()) extra.flags |= kBodyScanning;
    if (actor.flashLightHighBeam()) extra.flags |= kBodyHighBeam;
    extra.weapon = u16(actor.weaponTypeShown());
    if (const HumanPuppet* body = actor.puppet()) extra.pitch = body->pitch();

    return extra;
}

// ---- a look on the wire ----

void lookWrite(Writer& packet, i32 family, i32 outfit, const Shape_Manager::SpawnData& look) {
    packet.i32v(family);
    packet.i32v(outfit);
    for (i32 value : {look.shape, look.head, look.skinSet, look.skinColor, look.upBodyMat, look.upBodyColor,
                      look.lowBodyMat, look.lowBodyColor, look.accessory})
        packet.i32v(value);
    packet.u8v(look.hasHat ? 1 : 0);
}

bool lookRead(Reader& reader, RemoteLook& out) {
    out.family = reader.i32v();
    out.outfit = reader.i32v();
    Shape_Manager::SpawnData& look = out.look;
    look.shape = reader.i32v();
    look.head = reader.i32v();
    look.skinSet = reader.i32v();
    look.skinColor = reader.i32v();
    look.upBodyMat = reader.i32v();
    look.upBodyColor = reader.i32v();
    look.lowBodyMat = reader.i32v();
    look.lowBodyColor = reader.i32v();
    look.accessory = reader.i32v();
    look.hasHat = reader.u8v() != 0;
    out.known = !reader.bad;

    return out.known;
}

void remoteLookApply(u8 slot) {
    PlayerManager* players = PlayerManager::instance();
    Player* remote = players ? players->player(slot) : nullptr;
    RemoteLook& look = g_remoteLook[slot];
    if (!remote || !remote->actor || !look.known || look.applied) return;

    remote->actor->remoteBodySetup(look.family, look.outfit, look.look);
    look.applied = true;
    Gear::trace(
        Gear::Channel::Coop,
        "coop body look applied for slot %u family=%d outfit=%d shape=%d head=%d skin=%d,%d body=%d,%d,%d,%d acc=%d hat=%d\n",
        unsigned(slot), look.family, look.outfit, look.look.shape, look.look.head, look.look.skinSet,
        look.look.skinColor, look.look.upBodyMat, look.look.upBodyColor, look.look.lowBodyMat, look.look.lowBodyColor,
        look.look.accessory, look.look.hasHat ? 1 : 0);
}

// A player's look: the body wears the first it was told, and a new one (the player was reborn as another survivor) makes the body
// again with it
void remoteLookKeep(u8 slot, const RemoteLook& parsed) {
    if (slot >= coop::kMaxPlayers) return;

    RemoteLook& stored = g_remoteLook[slot];
    if (stored.known) {
        const bool same = stored.family == parsed.family && stored.outfit == parsed.outfit &&
                          stored.look.shape == parsed.look.shape && stored.look.head == parsed.look.head &&
                          stored.look.skinSet == parsed.look.skinSet &&
                          stored.look.upBodyMat == parsed.look.upBodyMat &&
                          stored.look.lowBodyMat == parsed.look.lowBodyMat;
        if (same) return;

        // The body is dropped and made again from the next pose, in the new look
        PlayerManager* players = PlayerManager::instance();
        if (players && g_remoteSeen[slot]) {
            players->remotePlayerRemove(slot);
            g_remoteSeen[slot] = false;
            g_remoteTurned[slot] = false;
            Gear::trace(Gear::Channel::Coop, "coop body look changed for slot %u: the body is made again\n",
                        unsigned(slot));
        }
    }

    stored = parsed;
    stored.applied = false;
    remoteLookApply(slot);
}

// The body of the player in a slot, made when it is first heard of (false when it cannot be)
bool remoteBodyEnsure(PlayerManager& players, u8 slot) {
    if (g_remoteSeen[slot]) return true;
    if (!players.remotePlayerMake(slot)) return false;

    g_remoteSeen[slot] = true;
    g_remoteLook[slot].applied = false;
    Gear::trace(Gear::Channel::Coop,
                g_session->isHost() ? "coop host body made for player %u\n" : "coop guest body made for slot %u\n",
                unsigned(slot));

    return true;
}

void remoteSpeedUpdate(u8 slot, const Pose& pose, u32 sentMilliseconds) {
    // Its speed from the last two poses (smoothed a little: poses come every 50 ms)
    if (g_remotePoseTime[slot] != 0 && sentMilliseconds > g_remotePoseTime[slot]) {
        const f32 dx = pose.position[0] - g_remotePose[slot].position[0];
        const f32 dy = pose.position[1] - g_remotePose[slot].position[1];
        const f32 seconds = f32(sentMilliseconds - g_remotePoseTime[slot]) * 0.001f;
        const f32 measured = std::sqrt(dx * dx + dy * dy) / seconds;
        // A jump (a teleport, an area change) is no walk
        const bool jumped = measured > kRemoteSpeedMost;
        g_remoteSpeed[slot] += ((jumped ? 0.0f : measured) - g_remoteSpeed[slot]) * 0.5f;
        g_remoteVelocity[slot][0] += ((jumped ? 0.0f : dx / seconds) - g_remoteVelocity[slot][0]) * 0.5f;
        g_remoteVelocity[slot][1] += ((jumped ? 0.0f : dy / seconds) - g_remoteVelocity[slot][1]) * 0.5f;
    }

    g_remotePoseTime[slot] = sentMilliseconds;
    g_remotePose[slot] = pose;
}

void remoteBodyRemove(PlayerManager& players, u8 slot) {
    players.remotePlayerRemove(slot);
    g_remoteLook[slot] = RemoteLook{};
    g_remoteSpeed[slot] = 0;
    g_remoteVelocity[slot] = {};
    g_remotePoseTime[slot] = 0;
    g_remoteExtra[slot] = BodyExtra{};
    g_remoteTurned[slot] = false;
    g_remoteSeen[slot] = false;
}

// ---- the host's bodies of the guests (a guest that left: its body goes, its slot is free again) ----

void playersGoneRemove() {
    PlayerManager* players = PlayerManager::instance();
    if (!players) return;

    for (u8 id = 1; id < coop::kMaxPlayers; id++) {
        if (!g_remoteSeen[id]) continue;

        bool present = false;
        coop::Peer peer;
        for (int i = 0; i < g_session->peerCount() && !present; i++)
            present = g_session->peer(i, peer) && peer.playerId == id;
        if (present) continue;

        remoteBodyRemove(*players, id);
        Gear::trace(Gear::Channel::Coop, "coop host body removed for player %u\n", unsigned(id));
    }
}

void playerPoseReceive(u8 from, Reader& reader) {
    const u32 sequence = reader.u32v();
    const u32 sentMilliseconds = reader.u32v();
    const Pose pose = reader.pose();
    const BodyExtra extra = extraRead(reader);
    if (reader.bad || from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

    PlayerManager* players = PlayerManager::instance();
    if (!players || !players->actor()) return;  // not in play yet: the next pose finds it
    if (!remoteBodyEnsure(*players, from)) return;

    // The body as it stands now: where the last pose put it (it is placed after each frame's physics)
    const Player* remote = players->player(from);
    const Gear::Vec3 body = remote && remote->actor ? remote->actor->object->posGet() : Gear::Vec3{};

    remoteSpeedUpdate(from, pose, sentMilliseconds);
    g_remoteExtra[from] = extra;
    remoteLookApply(from);  // (the look may have come before the body)
    Gear::trace(
        Gear::Channel::Coop, "coop host pose from=%u seq=%u sent=%u at=%u x=%.3f y=%.3f z=%.3f body=%.3f,%.3f,%.3f\n",
        unsigned(from), sequence, sentMilliseconds, unsigned(g_session->timeMilliseconds()), double(pose.position[0]),
        double(pose.position[1]), double(pose.position[2]), double(body.x), double(body.y), double(body.z));
}

void playerLookReceive(u8 from, Reader& reader) {
    RemoteLook parsed;
    if (!lookRead(reader, parsed) || from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

    remoteLookKeep(from, parsed);
}

// ---- the guest's own pose and look to the host ----

void playerPoseSend() {
    PlayerManager* players = PlayerManager::instance();
    PlayableActor* actor = players ? players->actor() : nullptr;
    if (!actor || !actor->object || !players->spawned()) return;  // not before it stands at its start

    Writer packet;
    packet.u8v(kPacketPlayerPose);
    packet.u32v(g_sequence++);
    packet.u32v(u32(g_session->timeMilliseconds()));
    packet.pose(poseOf(actor->object));
    extraWrite(packet, extraOf(*actor));
    g_session->send(coop::kHostPlayerId, coop::Channel::State, packet.bytes.data(), packet.bytes.size(), false);

    // Its look, at once and then every few seconds (a host that makes its body later still hears it)
    if (g_lookClock++ % kLookPeriodPoses == 0) {
        Writer look;
        look.u8v(kPacketLook);
        lookWrite(look, actor->survivorFamily(), actor->survivorOutfit(), actor->survivorLook());
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, look.bytes.data(), look.bytes.size(), true);
    }
}

// ---- the host's players to the guests ----

// The host's bodies as they stand, its own player's first: one packet a period, each guest filtering its own out
void bodiesSend() {
    PlayerManager* players = PlayerManager::instance();
    PlayableActor* actor = players ? players->actor() : nullptr;

    Writer packet;
    packet.u8v(kPacketBodies);
    packet.u32v(u32(g_session->timeMilliseconds()));
    const size_t countAt = packet.bytes.size();
    packet.u8v(0);
    u8 count = 0;
    if (actor && actor->object && players->spawned()) {
        packet.u8v(coop::kHostPlayerId);
        packet.pose(poseOf(actor->object));
        extraWrite(packet, extraOf(*actor));
        count++;
    }

    for (u8 id = 1; id < coop::kMaxPlayers; id++) {
        if (!g_remoteSeen[id]) continue;

        packet.u8v(id);
        packet.pose(g_remotePose[id]);
        extraWrite(packet, g_remoteExtra[id]);
        count++;
    }

    if (count == 0) return;

    packet.bytes[countAt] = count;
    g_session->sendToAll(coop::Channel::State, packet.bytes.data(), packet.bytes.size(), false);

    // The looks, now and then: the host's own and each guest's it has heard
    if (g_lookClock++ % kLookPeriodPoses != 0) return;

    auto lookSend = [&](u8 id, i32 family, i32 outfit, const Shape_Manager::SpawnData& look) {
        Writer message;
        message.u8v(kPacketLookOf);
        message.u8v(id);
        lookWrite(message, family, outfit, look);
        g_session->sendToAll(coop::Channel::Events, message.bytes.data(), message.bytes.size(), true);
    };
    if (actor) lookSend(coop::kHostPlayerId, actor->survivorFamily(), actor->survivorOutfit(), actor->survivorLook());
    for (u8 id = 1; id < coop::kMaxPlayers; id++)
        if (g_remoteLook[id].known)
            lookSend(id, g_remoteLook[id].family, g_remoteLook[id].outfit, g_remoteLook[id].look);
}

void bodiesReceive(Reader& reader) {
    const u32 sentMilliseconds = reader.u32v();
    const u8 count = reader.u8v();
    PlayerManager* players = PlayerManager::instance();
    const u8 own = g_session->localPlayerId();
    for (u8 i = 0; i < count && !reader.bad; i++) {
        const u8 id = reader.u8v();
        const Pose pose = reader.pose();
        const BodyExtra extra = extraRead(reader);
        if (reader.bad || id == own || id >= coop::kMaxPlayers) continue;
        if (!players || !players->actor() || !players->spawned()) continue;  // not in play yet

        const u8 slot = slotOf(id);
        if (slot == PlayerManager::kLocalSlot || !remoteBodyEnsure(*players, slot)) continue;

        remoteSpeedUpdate(slot, pose, sentMilliseconds);
        g_remoteExtra[slot] = extra;
        g_remoteHeard[slot] = g_session->timeMilliseconds();
        static u32 heardCount = 0;
        if (heardCount++ % 40 == 0)
            Gear::trace(Gear::Channel::Coop, "coop guest pose of=%u x=%.3f y=%.3f z=%.3f sight=%.2f,%.2f\n",
                        unsigned(id), double(pose.position[0]), double(pose.position[1]), double(pose.position[2]),
                        double(pose.sight[0]), double(pose.sight[1]));
        remoteLookApply(slot);
    }
}

void lookOfReceive(Reader& reader) {
    const u8 id = reader.u8v();
    RemoteLook parsed;
    if (!lookRead(reader, parsed) || id == g_session->localPlayerId() || id >= coop::kMaxPlayers) return;

    remoteLookKeep(slotOf(id), parsed);
}

// A guest drops a body the host has stopped sending
void bodiesStaleRemove() {
    PlayerManager* players = PlayerManager::instance();
    if (!players) return;

    for (u8 slot = 1; slot < coop::kMaxPlayers; slot++) {
        if (!g_remoteSeen[slot] || g_session->timeMilliseconds() < g_remoteHeard[slot] + kBodyGoneMilliseconds)
            continue;

        remoteBodyRemove(*players, slot);
        Gear::trace(Gear::Channel::Coop, "coop guest body removed for slot %u\n", unsigned(slot));
    }
}

// ---- what a player's body does with its weapon ----

struct BodyEvent {
    u8 event = 0;
    u16 weapon = 0;
    i32 argument = 0;
};

void bodyEventWrite(Writer& packet, u8 id, const BodyEvent& event) {
    packet.u8v(kPacketBodyEvent);
    packet.u8v(id);
    packet.u8v(event.event);
    packet.u16v(event.weapon);
    packet.i32v(event.argument);
}

// The event of the player `id` (its session id), shown on its body here
void bodyEventShow(u8 id, const BodyEvent& event) {
    PlayerManager* players = PlayerManager::instance();
    if (!players || id == g_session->localPlayerId() || id >= coop::kMaxPlayers) return;

    const u8 slot = slotOf(id);
    if (slot == PlayerManager::kLocalSlot || !g_remoteSeen[slot]) return;

    const Player* remote = players->player(slot);
    PlayableActor* actor = remote ? remote->actor : nullptr;
    if (!actor || !actor->remoteBody()) return;

    // The weapon the event is about is the one in hand (the pose's may be a packet behind)
    if (i32(event.weapon) != actor->remoteWeaponAsked()) actor->remoteWeaponSet(i32(event.weapon));
    Gear::trace(Gear::Channel::Coop, "coop body event of=%u event=%u weapon=%u argument=%d\n", unsigned(id),
                unsigned(event.event), unsigned(event.weapon), event.argument);
    actor->remoteBodyEvent(PlayableActor::RemoteBodyEvent(event.event), event.argument);
}

void bodyEventReceive(u8 from, Reader& reader) {
    const u8 id = reader.u8v();
    BodyEvent event;
    event.event = reader.u8v();
    event.weapon = reader.u16v();
    event.argument = reader.i32v();
    if (reader.bad) return;

    // The host hears a guest's own (and tells the other guests); a guest hears the host's about any player
    const u8 player = g_session->isHost() ? from : id;
    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

        Writer relay;
        bodyEventWrite(relay, player, event);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }

    bodyEventShow(player, event);
}

// ---- what a player's body sounds ----

struct BodySound {
    u8 kind = 0;
    i32 item = 0;
    i32 switchVariable = -1;
    i32 switchValue = -1;
    i32 kitRank = 0;
};

void bodySoundWrite(Writer& packet, u8 id, const BodySound& sound) {
    packet.u8v(kPacketBodySound);
    packet.u8v(id);
    packet.u8v(sound.kind);
    packet.i32v(sound.item);
    packet.i32v(sound.switchVariable);
    packet.i32v(sound.switchValue);
    packet.i32v(sound.kitRank);
}

void bodySoundShow(u8 id, const BodySound& sound) {
    PlayerManager* players = PlayerManager::instance();
    if (!players || id == g_session->localPlayerId() || id >= coop::kMaxPlayers) return;

    const u8 slot = slotOf(id);
    if (slot == PlayerManager::kLocalSlot || !g_remoteSeen[slot]) return;

    const Player* remote = players->player(slot);
    PlayableActor* actor = remote ? remote->actor : nullptr;
    if (!actor || !actor->remoteBody()) return;

    Gear::trace(Gear::Channel::Coop, "coop body sound of=%u kind=%u item=%d kit=%d\n", unsigned(id),
                unsigned(sound.kind), sound.item, sound.kitRank);
    actor->remoteSoundPlay(sound.kind, sound.item, sound.switchVariable, sound.switchValue, sound.kitRank);
}

void bodySoundReceive(u8 from, Reader& reader) {
    const u8 id = reader.u8v();
    BodySound sound;
    sound.kind = reader.u8v();
    sound.item = reader.i32v();
    sound.switchVariable = reader.i32v();
    sound.switchValue = reader.i32v();
    sound.kitRank = reader.i32v();
    if (reader.bad) return;

    const u8 player = g_session->isHost() ? from : id;
    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

        Writer relay;
        bodySoundWrite(relay, player, sound);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }

    bodySoundShow(player, sound);
}

// ---- the name over each other player's head ----

// "Player1" for the host, then each guest by its id (the join order): the names the window draws over the other bodies (Host/Overlay),
// never over this machine's own player
void nameTagsPublish() {
    coop::NameTag tags[coop::kMaxPlayers];
    int count = 0;
    PlayerManager* players = PlayerManager::instance();
    for (u8 slot = 1; slot < coop::kMaxPlayers && players; slot++) {
        if (!g_remoteSeen[slot]) continue;

        const Player* remote = players->player(slot);
        PlayableActor* actor = remote ? remote->actor : nullptr;
        HumanPuppet* body = actor ? actor->puppet() : nullptr;
        if (!body || !body->skeleton() || !actor->alive()) continue;

        Gear::Vec3 head{};
        g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kHeadBoneKey, &head);
        const u32 id = g_session->isHost() ? slot : (slot == g_session->localPlayerId() ? coop::kHostPlayerId : slot);
        coop::NameTag& tag = tags[count++];
        // (the head against the puppet's object, on the actor's place: the puppet is put at the actor's place after the frame's physics,
        // so before it its own place is last frame's)
        const Gear::Vec3 puppetAt = body->object->posGet();
        const Gear::Vec3 actorAt = actor->object->posGet();
        tag.position[0] = actorAt.x + (head.x - puppetAt.x);
        tag.position[1] = actorAt.y + (head.y - puppetAt.y);
        tag.position[2] = actorAt.z + (head.z - puppetAt.z) + kNameTagAboveHead;
        std::snprintf(tag.text, sizeof tag.text, "Player%u", id + 1);
    }

    // (traced when the names change, for the checks)
    static std::string shown;
    std::string now;
    for (int i = 0; i < count; i++) now += std::string(tags[i].text) + " ";
    if (now != shown) {
        shown = now;
        Gear::trace(Gear::Channel::Coop, "coop name tags: %s\n", now.c_str());
    }

    g_session->nameTagsSet(tags, count);
}

// ---- the host's execs on the guests ----

void execReceive(Reader& reader) {
    u64 id = 0;
    reader.read(&id, sizeof id);
    if (reader.bad) return;

    const ai::Trigger* trigger = ai::Trigger::coopFind(id);
    Gear::trace(Gear::Channel::Coop, "coop guest exec id=%016llX found=%d\n", static_cast<unsigned long long>(id),
                trigger ? 1 : 0);
    if (trigger) trigger->runReplayed();
}

// ---- a guest's use of an owner's callback ----

// The model of the level object with that key (its AI instance), null without one
template <class T>
T* modelOfKey(u32 key) {
    // (objectGet is the loader's lookup, the model's: the placed object is the level's)
    OBJ* object = g_ai_EngineInterface->levelObjectGet(key);
    if (!object) return nullptr;

    // An object can hold several AI modifiers (class 0x45): the one whose instance is a T
    for (i32 id = 0; id < kMaxAiModifiers; id++) {
        MDF* model = g_AIFunctionTable->OBJ_MDFGet(object, kAiModifierClass, id);
        if (!model) break;

        if (T* found = dynamic_cast<T*>(g_ai_EngineInterface->modelGet(model))) return found;
    }

    return nullptr;
}

void useReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    const u8 tag = reader.u8v();
    if (reader.bad || from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

    PlayerManager* players = PlayerManager::instance();
    Player* user = players ? players->player(from) : nullptr;
    if (!user || !user->actor) return;

    bool used = false;
    if (tag == 0) {
        if (Door* door = modelOfKey<Door>(key)) {
            InteractiveCallback& callback = door->callback();
            // The user only for the use: a remote player has no controller for the callback's input to read
            callback.userSet(user);
            callback.use(user);
            callback.userSet(nullptr);
            used = true;
        }
    }

    Gear::trace(Gear::Channel::Coop, "coop host use from=%u key=%08X tag=%u used=%d\n", unsigned(from), key,
                unsigned(tag), used ? 1 : 0);
}

// ---- a guest's hits on the host's zombies ----

void pafWrite(Writer& packet, const DamageInfo& paf) {
    packet.u32v(paf.type);
    packet.raw(&paf.dir, sizeof paf.dir);
    packet.raw(&paf.damage, sizeof paf.damage);
    packet.raw(&paf.impulse, sizeof paf.impulse);
    packet.raw(&paf.pos, sizeof paf.pos);
    packet.i32v(paf.weaponType);
    packet.i32v(paf.f2C);
    packet.i32v(paf.f30);
    packet.u8v(u8(paf.parts.empty() ? 0 : 1));
    if (!paf.parts.empty()) packet.raw(&paf.parts.front(), sizeof(DamageInfoBodyPart));
}

bool pafRead(Reader& reader, DamageInfo& paf) {
    paf.type = reader.u32v();
    reader.read(&paf.dir, sizeof paf.dir);
    reader.read(&paf.damage, sizeof paf.damage);
    reader.read(&paf.impulse, sizeof paf.impulse);
    reader.read(&paf.pos, sizeof paf.pos);
    paf.weaponType = reader.i32v();
    paf.f2C = reader.i32v();
    paf.f30 = reader.i32v();
    const u8 partCount = reader.u8v();
    if (partCount > 1) return false;

    DamageInfoBodyPart part;
    if (partCount == 1) {
        reader.read(&part, sizeof part);
        paf.parts.push_back(part);
    }

    return !reader.bad;
}

void zombieHitSend(const ZombieRef& zombie, const DamageInfo& paf) {
    Writer packet;
    packet.u8v(kPacketZombieHit);
    packet.u32v(zombie.key);
    pafWrite(packet, paf);
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);

    Gear::trace(Gear::Channel::Coop, "coop guest hit sent key=%08X type=%#x damage=%.2f\n", zombie.key, paf.type,
                double(paf.damage));
}

void zombieHitReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    DamageInfo paf;
    if (!pafRead(reader, paf) || from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

    PlayerManager* players = PlayerManager::instance();
    Player* sender = players ? players->player(from) : nullptr;
    if (!sender || !sender->actor) return;

    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    for (const ZombieRef& zombie : zombies) {
        if (zombie.key != key) continue;

        // The hit is the body's of that guest on the host's zombie, as the bat of a local player would be
        paf.sender = sender->actor->handle();
        const bool delivered = pafDeliverTo(zombie.actor, paf);
        Gear::trace(Gear::Channel::Coop, "coop host hit from=%u key=%08X type=%#x damage=%.2f delivered=%d\n",
                    unsigned(from), key, paf.type, double(paf.damage), delivered ? 1 : 0);

        return;
    }
}

// A paf for a guest's player (a zombie's hit on its body on the host): sent to that guest, which receives it as its own
// player's, from the replica of the zombie that hit (its spawner's key, 0 for none)
void damageSend(u8 player, u32 zombieKey, const DamageInfo& paf) {
    Writer packet;
    packet.u8v(kPacketDamage);
    packet.u32v(zombieKey);
    pafWrite(packet, paf);
    g_session->send(player, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop host damage sent to=%u zombie=%08X type=%#x damage=%.2f\n", unsigned(player),
                zombieKey, paf.type, double(paf.damage));
}

void damageReceive(Reader& reader) {
    const u32 zombieKey = reader.u32v();
    DamageInfo paf;
    if (!pafRead(reader, paf)) return;

    PlayerManager* players = PlayerManager::instance();
    PlayableActor* local = players ? players->actor() : nullptr;
    if (!local) return;

    // The sender is the replica of the zombie that hit, when this guest shows it
    for (const auto& [entity, replica] : g_replicas)
        if (replica.key == zombieKey) paf.sender = const_cast<Entity*>(entity)->handle();

    const bool delivered = pafDeliverTo(local, paf);
    Gear::trace(Gear::Channel::Coop, "coop guest damage from zombie=%08X type=%#x damage=%.2f delivered=%d\n",
                zombieKey, paf.type, double(paf.damage), delivered ? 1 : 0);
}

void areaSend(const Area& area) {
    Writer packet;
    packet.u8v(kPacketArea);
    packet.u32v(area.serial);
    packet.u32v(area.state);
    packet.i32v(area.map);
    packet.i32v(area.mode);
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

void areaReceive(Reader& reader) {
    Area area;
    area.serial = reader.u32v();
    area.state = reader.u32v();
    area.map = reader.i32v();
    area.mode = reader.i32v();
    if (reader.bad || area.serial <= g_guestArea.serial) return;

    g_guestArea = area;
    Gear::trace(Gear::Channel::Coop, "coop guest area heard serial=%u state=%08X map=%d mode=%d\n", area.serial,
                area.state, area.map, area.mode);
}

// A guest makes the host's last level change when the game flow is playing (its own save kept first, as the flow's own
// airlock does)
void areaFollow() {
    if (g_guestArea.serial <= g_areaApplied) return;

    Universe* universe = Universe::instance();
    if (!universe || universe->gameFlow().current() != GameFlow::kPlay) return;

    if (!universe->gameFlow().lifeEnded()) universe->saves().snapshot();
    g_areaApplied = g_guestArea.serial;
    g_areaFollowing = true;
    universe->gameFlow().levelChange(g_guestArea.state, g_guestArea.map, g_guestArea.mode, true);
    g_areaFollowing = false;
    Gear::trace(Gear::Channel::Coop, "coop guest area followed serial=%u state=%08X map=%d\n", g_guestArea.serial,
                g_guestArea.state, g_guestArea.map);
}

void biteReceive(Reader& reader) {
    const u32 zombieKey = reader.u32v();
    f32 damage = 0;
    reader.read(&damage, sizeof damage);
    const bool lethal = reader.u8v() != 0;
    if (reader.bad) return;

    PlayerManager* players = PlayerManager::instance();
    PlayableActor* local = players ? players->actor() : nullptr;
    if (!local || local->health() <= 0.0f) return;

    // As BehaviourGrab::bite does it for the local player: the health less the bite, all of it when lethal
    f32 health = 0.0f;
    if (!lethal) health = std::max(0.0f, local->healthOf(false) - damage);
    local->healthSet(health, false, true);
    if (local->health() <= 0.0f) local->killed(kGrabKillType);
    Gear::trace(Gear::Channel::Coop, "coop guest bite from zombie=%08X damage=%.2f lethal=%d health=%.2f\n", zombieKey,
                double(damage), lethal ? 1 : 0, double(local->health()));
}

// ---- the host's zombies to the guests ----

// The look each zombie was made with, to the guests (reliable): when its zombie is a new one, and all of them now and then (a guest
// that came later, or lost one)
void zombieLooksSend(const std::vector<ZombieRef>& zombies) {
    static u32 period = 0;
    const bool all = period++ % 100 == 0;
    for (const ZombieRef& zombie : zombies) {
        const ZombieLook& look = zombie.spawner->zombieLook();
        const auto sent = g_zombieLookSent.find(zombie.key);
        if (!look.known || (!all && sent != g_zombieLookSent.end() && sent->second == zombie.actor)) continue;

        g_zombieLookSent[zombie.key] = zombie.actor;
        Writer packet;
        packet.u8v(kPacketZombieLook);
        packet.u32v(zombie.key);
        lookWrite(packet, look.family, look.manager, look.data);
        packet.i32v(look.outfit);
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    }
}

void zombieLookReceive(Reader& reader) {
    const u32 key = reader.u32v();
    RemoteLook parsed;
    if (!lookRead(reader, parsed)) return;

    ZombieLook look;
    look.known = true;
    look.family = parsed.family;
    look.manager = parsed.outfit;
    look.data = parsed.look;
    look.outfit = reader.i32v();
    if (reader.bad) return;

    g_zombieLooks[key] = look;
}

// ---- the doors: the host's states, followed by the guests ----

std::vector<u8> doorLocksOf(const Door& door) {
    std::vector<u8> out;
    for (const DoorBlocker& lock : door.locks()) {
        out.push_back(lock.on() ? 1 : 0);
        out.push_back(u8(lock.enable()));
        out.push_back(lock.usedOnceValue() ? 1 : 0);
    }

    return out;
}

void doorSend(const Door& door, const DoorSent& sent) {
    Writer packet;
    packet.u8v(kPacketDoor);
    packet.u32v(door.object->saveKeyGet());
    packet.u8v(u8(sent.state));
    packet.raw(&sent.direction, sizeof sent.direction);
    packet.u8v(u8(sent.locks.size() / 3));
    packet.raw(sent.locks.data(), sent.locks.size());
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

void doorReceive(Reader& reader) {
    const u32 key = reader.u32v();
    const i32 state = reader.u8v();
    f32 direction = 0;
    reader.read(&direction, sizeof direction);
    const u8 lockCount = reader.u8v();
    std::vector<u8> locks(size_t(lockCount) * 3);
    if (lockCount) reader.read(locks.data(), locks.size());
    if (reader.bad) return;

    Door* door = modelOfKey<Door>(key);
    if (!door) return;

    // Its locks first (a shelf that stands aside, a card that opened it), then the door's way
    std::vector<DoorBlocker>& mine = door->locksEdit();
    for (size_t i = 0; i < mine.size() && i < lockCount; i++) {
        const bool on = locks[i * 3] != 0;
        const i32 enable = locks[i * 3 + 1];
        const bool usedOnce = locks[i * 3 + 2] != 0;
        if (mine[i].on() != on || mine[i].enable() != enable || mine[i].usedOnceValue() != usedOnce)
            mine[i].coopSet(on, enable, usedOnce);
    }

    door->coopApply(state, direction);
    Gear::trace(Gear::Channel::Coop, "coop guest door key=%08X heard state=%d locks=%u\n", key, state,
                unsigned(lockCount));
}

void lockRequestReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    const u8 index = reader.u8v();
    const bool on = reader.u8v() != 0;
    if (reader.bad || from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

    Door* door = modelOfKey<Door>(key);
    if (!door || index >= door->locks().size()) return;

    DoorBlocker& lock = door->locksEdit()[index];
    lock.coopSet(on, lock.enable(), true);
    Gear::trace(Gear::Channel::Coop, "coop host lock request from=%u key=%08X lock=%u on=%d\n", unsigned(from), key,
                unsigned(index), on ? 1 : 0);
}

// For the checks and for a bug report: how many zombies this machine has, how many of them are a spawner's (the ones that are
// replicated) and, on a guest, how many follow the host, about every two seconds
void zombieCensusTrace() {
    static u32 tick = 0;
    if (tick++ % 40 != 0) return;

    const EnemyManager* enemies = EnemyManager::instance();
    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    Gear::trace(Gear::Channel::Coop, "coop %s census alive=%zu spawners=%zu following=%zu\n",
                g_session->isHost() ? "host" : "guest", enemies ? enemies->alive().size() : size_t(0), zombies.size(),
                g_replicas.size());

    // The look of each zombie as this machine made it, for the checks (the guests' are the host's)
    for (const ZombieRef& zombie : zombies) {
        const ZombieLook& look = zombie.spawner->zombieLook();
        Gear::trace(
            Gear::Channel::Coop,
            "coop %s zombie look key=%08X known=%d family=%d manager=%d outfit=%d shape=%d head=%d skin=%d,%d body=%d,%d,%d,%d acc=%d hat=%d\n",
            g_session->isHost() ? "host" : "guest", zombie.key, look.known ? 1 : 0, look.family, look.manager,
            look.outfit, look.data.shape, look.data.head, look.data.skinSet, look.data.skinColor, look.data.upBodyMat,
            look.data.upBodyColor, look.data.lowBodyMat, look.data.lowBodyColor, look.data.accessory,
            look.data.hasHat ? 1 : 0);
    }
}

void zombieStatesSend() {
    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    zombieLooksSend(zombies);

    const u32 hostMilliseconds = u32(g_session->timeMilliseconds());
    for (size_t first = 0; first < zombies.size(); first += kZombiesPerBatch) {
        const size_t count = std::min(kZombiesPerBatch, zombies.size() - first);
        Writer packet;
        packet.u8v(kPacketZombieStates);
        packet.u32v(hostMilliseconds);
        packet.u16v(u16(count));

        for (size_t i = first; i < first + count; i++) {
            const ZombieRef& zombie = zombies[i];
            const BaseEnemy_Puppet* body = zombie.actor->body();
            packet.u32v(zombie.key);
            packet.u16v(zombie.ordinal);
            packet.pose(poseOf(zombie.actor->object));
            packet.i32v(body ? body->actions().action() : kNoAction);

            const Gear::Vec3 position = zombie.actor->object->posGet();
            Gear::trace(Gear::Channel::Coop, "coop host zombie t=%u key=%08X n=%u x=%.3f y=%.3f z=%.3f action=%d\n",
                        hostMilliseconds, zombie.key, unsigned(zombie.ordinal), double(position.x), double(position.y),
                        double(position.z), body ? body->actions().action() : kNoAction);
        }

        g_session->sendToAll(coop::Channel::State, packet.bytes.data(), packet.bytes.size(), false);
    }
}

// The game flow is playing: not loading a level, whose swap drops the zombies a guest would make or remove
bool flowPlaying() {
    Universe* universe = Universe::instance();
    return universe && universe->gameFlow().current() == GameFlow::kPlay;
}

// A guest has the zombies the host names and no others: one the host has not named for a while (its zombie died or went, or it
// is one this guest's own spawner made before the first states came) is removed
void zombiesReconcile() {
    if (!g_clockOffsetKnown || !g_batchSeen || !flowPlaying()) return;

    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    const u64 now = g_session->timeMilliseconds();
    for (const ZombieRef& zombie : zombies) {
        const auto heard = g_zombieHeard.find(zombie.key);
        const auto host = g_zombieLooks.find(zombie.key);
        const bool differs = host != g_zombieLooks.end() && zombie.spawner->zombieLook().known &&
                             !(zombie.spawner->zombieLook() == host->second);
        if (!differs && heard != g_zombieHeard.end() && now < heard->second + kZombieGoneMilliseconds) continue;

        g_replicas.erase(zombie.actor);
        zombie.spawner->zombieRemove();
        Gear::trace(Gear::Channel::Coop, "coop guest zombie removed key=%08X\n", zombie.key);
    }
}

void zombieStatesReceive(Reader& reader) {
    const u32 hostMilliseconds = reader.u32v();
    const u16 count = reader.u16v();
    if (reader.bad || count > kZombiesPerBatch) return;

    // The clock: the smallest (local - host) seen is the one with the least delay in it
    g_clockOffsets.push_back(double(g_session->timeMilliseconds()) - double(hostMilliseconds));
    if (g_clockOffsets.size() > kClockOffsetWindow) g_clockOffsets.pop_front();
    g_clockOffset = *std::min_element(g_clockOffsets.begin(), g_clockOffsets.end());
    g_clockOffsetKnown = true;

    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);

    // A replica of a zombie that is gone is forgotten (its entity may be a dead pointer)
    for (auto it = g_replicas.begin(); it != g_replicas.end();) {
        const bool alive = std::any_of(zombies.begin(), zombies.end(),
                                       [&](const ZombieRef& zombie) { return zombie.actor == it->first; });
        it = alive ? std::next(it) : g_replicas.erase(it);
    }

    g_batchSeen = true;
    u32 matched = 0;
    u32 made = 0;
    for (u16 i = 0; i < count; i++) {
        const u32 key = reader.u32v();
        const u16 ordinal = reader.u16v();
        ZombieSample sample;
        sample.hostMilliseconds = hostMilliseconds;
        sample.pose = reader.pose();
        sample.action = reader.i32v();
        if (reader.bad) return;

        g_zombieHeard[key] = g_session->timeMilliseconds();

        // The host has this zombie and this guest has none at that spawner: it makes one (a few a frame)
        const bool present =
            std::any_of(zombies.begin(), zombies.end(), [&](const ZombieRef& zombie) { return zombie.key == key; });
        const u64 nowMs = g_session->timeMilliseconds();
        const auto madeBefore = g_zombieMadeAt.find(key);
        const bool asked =
            madeBefore != g_zombieMadeAt.end() && nowMs < madeBefore->second + kZombieMakeRetryMilliseconds;
        const auto look = g_zombieLooks.find(key);
        if (!present && !asked && look != g_zombieLooks.end() && made < kZombiesMadePerBatch && flowPlaying()) {
            for (AI_Spawner_Template* spawner : AI_Spawner_Template::allInstances()) {
                if (!spawner || !spawner->object || spawner->object->saveKeyGet() != key) continue;

                g_zombieMadeAt[key] = nowMs;
                spawner->coopSpawnAsk(look->second);
                made++;
                break;
            }
        }

        for (const ZombieRef& zombie : zombies) {
            if (zombie.key != key || zombie.ordinal != ordinal) continue;

            Replica& replica = g_replicas[zombie.actor];
            replica.key = key;
            replica.ordinal = ordinal;
            if (!replica.samples.empty() && replica.samples.back().hostMilliseconds >= hostMilliseconds) break;

            replica.samples.push_back(sample);
            if (replica.samples.size() > kMaxSamples) replica.samples.erase(replica.samples.begin());
            matched++;
            break;
        }
    }

    Gear::trace(Gear::Channel::Coop, "coop guest batch host=%u at=%u zombies=%u matched=%u\n", hostMilliseconds,
                unsigned(g_session->timeMilliseconds()), unsigned(count), matched);
}

// What a guest shows of a replica now: the pose at the host time `shownMilliseconds`, between the two states round it
bool replicaShown(const Replica& replica, double shownMilliseconds, Pose& pose, i32& action) {
    if (replica.samples.empty()) return false;

    const ZombieSample* before = &replica.samples.front();
    const ZombieSample* after = &replica.samples.back();
    for (size_t i = 0; i + 1 < replica.samples.size(); i++) {
        if (replica.samples[i + 1].hostMilliseconds >= shownMilliseconds) {
            before = &replica.samples[i];
            after = &replica.samples[i + 1];
            break;
        }
    }

    if (shownMilliseconds <= before->hostMilliseconds) {
        pose = before->pose;
    } else if (shownMilliseconds >= after->hostMilliseconds) {
        pose = after->pose;
    } else {
        const f32 t = f32((shownMilliseconds - before->hostMilliseconds) /
                          double(after->hostMilliseconds - before->hostMilliseconds));
        pose = poseBlend(before->pose, after->pose, t);
    }

    action = replica.samples.back().action;

    return true;
}

double hostMillisecondsShown() {
    return double(g_session->timeMilliseconds()) - g_clockOffset - double(kShowDelayMilliseconds);
}

}  // namespace

void CoopLink::sessionSet(coop::Session* session) { g_session = session ? session : &g_noSession; }

coop::Session& CoopLink::session() { return *g_session; }

bool CoopLink::active() { return g_session->active(); }

void CoopLink::frame(f32 dt) {
    if (!active()) return;

    if (!g_stepped) update(dt);
    g_stepped = false;
}

void CoopLink::playersReset() {
    for (u8 slot = 0; slot < coop::kMaxPlayers; slot++) {
        g_remoteSeen[slot] = false;
        g_remoteSpeed[slot] = 0;
        g_remoteVelocity[slot] = {};
        g_remotePoseTime[slot] = 0;
        g_remoteExtra[slot] = BodyExtra{};
        g_remoteTurned[slot] = false;
        g_remoteLook[slot].applied = false;
    }

    g_replicas.clear();
    g_doors.clear();
    g_zombieHeard.clear();
    g_zombieMadeAt.clear();
    g_zombieLooks.clear();
    g_zombieLookSent.clear();
    g_batchSeen = false;
}

void CoopLink::bodyGone(u32 slot) {
    if (slot >= coop::kMaxPlayers) return;

    g_remoteSeen[slot] = false;
    g_remoteSpeed[slot] = 0;
    g_remoteVelocity[slot] = {};
    g_remotePoseTime[slot] = 0;
    g_remoteExtra[slot] = BodyExtra{};
    g_remoteTurned[slot] = false;
    g_remoteLook[slot].applied = false;
}

void CoopLink::update(f32 dt) {
    if (!active()) return;

    PerfSpan perf(g_perf.updateSeconds);
    g_stepped = true;
    if (++g_perf.frames >= 120) {
        const auto now = PerfClock::Clock::now();
        const f64 period = std::chrono::duration<f64>(now - g_perf.last).count();
        Gear::trace(Gear::Channel::Coop, "coop perf frames=%u period=%.2f ms update=%.3f ms bodies=%.3f ms\n",
                    g_perf.frames, period * 1000.0 / g_perf.frames, g_perf.updateSeconds * 1000.0 / g_perf.frames,
                    g_perf.bodySeconds * 1000.0 / g_perf.frames);
        g_perf = PerfClock{};
    }

    coop::Message message;
    while (g_session->poll(message)) {
        if (message.data.empty()) continue;

        Reader reader{message.data};
        const u8 kind = reader.u8v();
        if (kind == kPacketPlayerPose && g_session->isHost()) playerPoseReceive(message.from, reader);
        if (kind == kPacketZombieStates && !g_session->isHost()) zombieStatesReceive(reader);
        if (kind == kPacketZombieHit && g_session->isHost()) zombieHitReceive(message.from, reader);
        if (kind == kPacketUse && g_session->isHost()) useReceive(message.from, reader);
        if (kind == kPacketExec && !g_session->isHost()) execReceive(reader);
        if (kind == kPacketLook && g_session->isHost()) playerLookReceive(message.from, reader);
        if (kind == kPacketBodies && !g_session->isHost()) bodiesReceive(reader);
        if (kind == kPacketDamage && !g_session->isHost()) damageReceive(reader);
        if (kind == kPacketBite && !g_session->isHost()) biteReceive(reader);
        if (kind == kPacketArea && !g_session->isHost()) areaReceive(reader);
        if (kind == kPacketZombieLook && !g_session->isHost()) zombieLookReceive(reader);
        if (kind == kPacketDoor && !g_session->isHost()) doorReceive(reader);
        if (kind == kPacketLockRequest && g_session->isHost()) lockRequestReceive(message.from, reader);
        if (kind == kPacketLookOf && !g_session->isHost()) lookOfReceive(reader);
        if (kind == kPacketBodyEvent) bodyEventReceive(message.from, reader);
        if (kind == kPacketBodySound) bodySoundReceive(message.from, reader);
    }

    nameTagsPublish();

    if (g_session->isHost()) {
        playersGoneRemove();

        // The last level change again now and then: a guest that joined after it, or loaded slowly, follows it too
        g_doorClock += dt;
        g_doorResendAll = false;
        if (g_doorClock >= kDoorResendSeconds) {
            g_doorClock = 0;
            g_doorResendAll = true;
        }
        g_areaClock += dt;
        if (g_areaClock >= kAreaAnnouncePeriodSeconds) {
            g_areaClock = 0;
            if (g_hostArea.serial > 0) areaSend(g_hostArea);
        }
    } else {
        bodiesStaleRemove();
        areaFollow();
        zombiesReconcile();
    }

    g_sendClock += dt;
    if (g_sendClock < kSendPeriodSeconds) return;
    g_sendClock -= kSendPeriodSeconds;

    if (g_session->isHost()) {
        zombieStatesSend();
        bodiesSend();
        zombieCensusTrace();
    } else {
        playerPoseSend();
        zombieCensusTrace();

        // The zombies as this guest shows them, for the checks
        if (g_clockOffsetKnown) {
            for (const auto& [entity, replica] : g_replicas) {
                (void)entity;
                Pose pose;
                i32 action = kNoAction;
                if (!replicaShown(replica, hostMillisecondsShown(), pose, action)) continue;

                Gear::trace(Gear::Channel::Coop,
                            "coop guest zombie tick=%u shown=%.1f key=%08X n=%u x=%.3f y=%.3f z=%.3f action=%d\n",
                            g_traceTick, hostMillisecondsShown(), replica.key, unsigned(replica.ordinal),
                            double(pose.position[0]), double(pose.position[1]), double(pose.position[2]), action);
            }
        }

        g_traceTick++;
    }
}

bool CoopLink::pafIntercept(ai::Model* instance, const DamageInfo& paf) {
    // The host: what hits a guest's body goes to that guest, whose own player takes it (the body never updates)
    if (host()) {
        auto* body = dynamic_cast<PlayableActor*>(instance);
        const Player* player = body ? body->player() : nullptr;
        if (!player || !player->remote || player->index < 1 || player->index >= coop::kMaxPlayers) return false;

        u32 zombieKey = 0;
        std::vector<ZombieRef> zombies;
        zombiesCollect(zombies);
        for (const ZombieRef& zombie : zombies)
            if (zombie.actor == paf.sender.entity) zombieKey = zombie.key;

        damageSend(u8(player->index), zombieKey, paf);

        return true;
    }

    if (!guest()) return false;

    auto* bunny = dynamic_cast<BunnyActor*>(instance);
    if (!bunny) return false;

    // Only what the local player does: the guest's zombies are the host's, and the host hears the player's hits
    PlayerManager* players = PlayerManager::instance();
    PlayableActor* local = players ? players->actor() : nullptr;
    if (!local || paf.sender.entity != local) return false;

    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    for (const ZombieRef& zombie : zombies) {
        if (zombie.actor != bunny) continue;

        zombieHitSend(zombie, paf);

        return true;
    }

    return false;
}

void CoopLink::biteSend(Actor& player, BunnyActor* zombie, f32 damage, bool lethal) {
    if (!host()) return;

    auto* body = dynamic_cast<PlayableActor*>(&player);
    const Player* owner = body ? body->player() : nullptr;
    if (!owner || !owner->remote || owner->index < 1 || owner->index >= coop::kMaxPlayers) return;

    u32 zombieKey = 0;
    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    for (const ZombieRef& candidate : zombies)
        if (candidate.actor == zombie) zombieKey = candidate.key;

    Writer packet;
    packet.u8v(kPacketBite);
    packet.u32v(zombieKey);
    packet.raw(&damage, sizeof damage);
    packet.u8v(lethal ? 1 : 0);
    g_session->send(u8(owner->index), coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop host bite sent to=%u zombie=%08X damage=%.2f lethal=%d\n",
                unsigned(owner->index), zombieKey, double(damage), lethal ? 1 : 0);
}

bool CoopLink::levelChangeGate(u32& state, i32& mapId, i32& mode) {
    if (!active()) return true;

    if (g_session->isHost()) {
        g_hostArea = {g_hostArea.serial + 1, state, mapId, mode};
        areaSend(g_hostArea);
        Gear::trace(Gear::Channel::Coop, "coop host area serial=%u state=%08X map=%d mode=%d\n", g_hostArea.serial,
                    state, mapId, mode);

        return true;
    }

    if (g_areaFollowing) return true;

    // A guest's rebirth goes where the host is
    if (mode == kLoadModeRebirth && g_guestArea.serial > 0) {
        state = g_guestArea.state;
        mapId = g_guestArea.map;
        g_areaApplied = g_guestArea.serial;
        Gear::trace(Gear::Channel::Coop, "coop guest rebirth into the host's area state=%08X map=%d\n", state, mapId);

        return true;
    }

    if (mode == kLoadModeRebirth) return true;  // the host has not left where the session began

    Gear::trace(Gear::Channel::Coop, "coop guest level change held back state=%08X map=%d mode=%d\n", state, mapId,
                mode);

    return false;
}

void CoopLink::doorUpdate(Door& door) {
    if (!active() || !door.object) return;

    DoorSent now;
    now.state = door.state();
    now.direction = door.direction();
    now.locks = doorLocksOf(door);
    now.prompt = door.callback().text().text();

    DoorSent& before = g_doors[&door];
    const bool changed = before.state != now.state || before.locks != now.locks || before.direction != now.direction;
    const bool promptChanged = before.prompt != now.prompt || before.state != now.state;
    if (promptChanged)
        Gear::trace(Gear::Channel::Coop,
                    "coop %s door key=%08X state=%d prompt=%s point=%.2f,%.2f,%.2f range=%.1f angle=%.0f\n",
                    host() ? "host" : "guest", door.object->saveKeyGet(), now.state, now.prompt.c_str(),
                    double(door.callback().point().x), double(door.callback().point().y),
                    double(door.callback().point().z), double(door.callback().range()),
                    double(door.callback().allowedAngle()));

    // The host names a change at once, and every door that ever changed now and then (a guest that came late, or lost one)
    if (changed && before.state >= 0) before.touched = true;
    now.touched = before.touched;
    if (host() && (changed || (g_doorResendAll && before.touched))) doorSend(door, now);

    before = now;
}

void CoopLink::lockChanged(OBJ* doorObject, const DoorBlocker& lock, bool on) {
    if (!guest() || !doorObject) return;

    Door* door = instanceOf<Door>(doorObject);
    if (!door) return;

    const std::vector<DoorBlocker>& locks = door->locks();
    for (size_t i = 0; i < locks.size(); i++) {
        if (&locks[i] != &lock) continue;

        Writer packet;
        packet.u8v(kPacketLockRequest);
        packet.u32v(doorObject->saveKeyGet());
        packet.u8v(u8(i));
        packet.u8v(on ? 1 : 0);
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
        Gear::trace(Gear::Channel::Coop, "coop guest lock changed key=%08X lock=%zu on=%d\n", doorObject->saveKeyGet(),
                    i, on ? 1 : 0);

        return;
    }
}

bool CoopLink::applying() { return g_applying; }

void CoopLink::applyingSet(bool on) { g_applying = on; }

void CoopLink::execSend(u64 id) {
    if (!host()) return;

    Writer packet;
    packet.u8v(kPacketExec);
    packet.raw(&id, sizeof id);
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop host exec id=%016llX\n", static_cast<unsigned long long>(id));
}

void CoopLink::bodyEventSend(u8 event, i32 weapon, i32 argument) {
    if (!active()) return;

    Writer packet;
    BodyEvent body;
    body.event = event;
    body.weapon = u16(weapon);
    body.argument = argument;
    bodyEventWrite(packet, g_session->localPlayerId(), body);
    Gear::trace(Gear::Channel::Coop, "coop body event sent event=%u weapon=%d argument=%d\n", unsigned(event), weapon,
                argument);
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

void CoopLink::entitySoundOut(Entity& entity, u8 kind, i32 item, const SoundInstanceList* list, i32 switchVariable,
                              i32 switchValue, i32 kitRank) {
    if (!active()) return;

    auto* actor = dynamic_cast<PlayableActor*>(&entity);
    if (!actor || actor->remoteBody() || !actor->soundShared(list)) return;

    Writer packet;
    BodySound sound;
    sound.kind = kind;
    sound.item = item;
    sound.switchVariable = switchVariable;
    sound.switchValue = switchValue;
    sound.kitRank = kitRank;
    bodySoundWrite(packet, g_session->localPlayerId(), sound);
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

bool CoopLink::replaying() { return g_replaying; }

void CoopLink::replayingSet(bool on) { g_replaying = on; }

bool CoopLink::interactiveForward(InteractiveCallback& callback, Player*) {
    if (!guest() || callback.coopTag() == InteractiveCallback::kNoCoopTag || !callback.object) return false;

    Writer packet;
    packet.u8v(kPacketUse);
    packet.u32v(callback.object->saveKeyGet());
    packet.u8v(callback.coopTag());
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop guest use sent key=%08X tag=%u\n", callback.object->saveKeyGet(),
                unsigned(callback.coopTag()));

    return true;
}

bool CoopLink::replicaPlace(Entity& entity) {
    if (!active()) return false;

    // Another player's body on this machine (the host's guests; on a guest the host and the other guests)
    if (auto* actor = dynamic_cast<PlayableActor*>(&entity)) {
        const Player* player = actor->player();
        if (!player || !player->remote || player->index < 0 || player->index >= coop::kMaxPlayers) return false;

        const size_t slot = size_t(player->index);
        if (!g_remoteSeen[slot]) return false;

        PerfSpan perfBody(g_perf.bodySeconds);

        poseApply(entity.object, g_remotePose[slot]);
        if (Puppet* body = entity.puppet()) {
            // Its third-person body: put where its owner is; which way it faces is the puppet's own (its steering turns it toward the
            // owner's look only when the angle is large: PlayableActorRemote.cpp), set once from the pose
            const Pose& shown = g_remotePose[slot];
            if (!g_remoteTurned[slot]) {
                poseApply(body->object, shown);
                g_remoteTurned[slot] = true;
            } else {
                const Gear::Vec3 position{shown.position[0], shown.position[1], shown.position[2]};
                body->object->posSet(&position);
            }
        }

        const Pose& shown = g_remotePose[slot];
        PlayableActor::RemoteBodyShown body;
        body.velocity = Gear::Vec3{g_remoteVelocity[slot][0], g_remoteVelocity[slot][1], 0.0f};
        body.sight = Gear::Vec3{shown.sight[0], shown.sight[1], shown.sight[2]};
        body.pitch = g_remoteExtra[slot].pitch;
        body.dead = (g_remoteExtra[slot].flags & kBodyDead) != 0;
        body.torchOn = (g_remoteExtra[slot].flags & kBodyTorchOn) != 0;
        body.aiming = (g_remoteExtra[slot].flags & kBodyAiming) != 0;
        body.scanning = (g_remoteExtra[slot].flags & kBodyScanning) != 0;
        body.highBeam = (g_remoteExtra[slot].flags & kBodyHighBeam) != 0;
        body.weapon = g_remoteExtra[slot].weapon;
        actor->remoteBodyAnimate(body);
        if (g_bodyTraceClock % 30 == 0) actor->remoteBodyBonesTrace();
        if (g_bodyTraceClock++ % 6 == 0) actor->remoteBodyStrideTrace();

        return true;
    }

    // A guest's zombie: the host's, a little in the past
    auto* bunny = dynamic_cast<BunnyActor*>(&entity);
    if (!bunny || !g_clockOffsetKnown) return false;

    const auto found = g_replicas.find(&entity);
    if (found == g_replicas.end()) return false;

    Pose pose;
    i32 action = kNoAction;
    if (!replicaShown(found->second, hostMillisecondsShown(), pose, action)) return false;

    poseApply(entity.object, pose);
    if (BaseEnemy_Puppet* body = bunny->body()) {
        poseApply(body->object, pose);
        if (action != kNoAction && body->actions().action() != action) body->actions().play(action, false, false, 0);
    }

    return true;
}

}  // namespace Rabbids
