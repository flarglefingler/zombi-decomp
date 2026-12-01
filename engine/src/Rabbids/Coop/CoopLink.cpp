#include "Rabbids/Coop/CoopLink.h"

#include <algorithm>
#include <array>
#include <cmath>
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
constexpr i32 kNoAction = -1;

struct Pose {
    f32 position[3] = {};
    f32 sight[3] = {0, 1, 0};
    f32 banking[3] = {0, 0, 1};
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

// Host: the pose of each guest's body, by session player id
std::array<Pose, coop::kMaxPlayers> g_remotePose{};
std::array<bool, coop::kMaxPlayers> g_remoteSeen{};

// Guest: the replicas by their entity, the host's clock against ours, the zombies shown at the last send tick
std::unordered_map<const Entity*, Replica> g_replicas;
double g_clockOffset = 0.0;  // local ms minus host ms, the smallest of the last few seconds' batches
bool g_clockOffsetKnown = false;
std::deque<double> g_clockOffsets;  // the last batches' own, one a batch (a window, so a clock that drifts is followed)
constexpr size_t kClockOffsetWindow = 60;  // three seconds of batches
u32 g_traceTick = 0;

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

        out.push_back({bunny, spawner->object->saveKeyGet(), 0});
    }
}

// ---- a guest that left: its body goes, its slot is free again ----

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

        players->remotePlayerRemove(id);
        g_remoteLook[id] = RemoteLook{};
        g_remoteSeen[id] = false;
        Gear::trace(Gear::Channel::Coop, "coop host body removed for player %u\n", unsigned(id));
    }
}

// ---- the guest's own pose to the host ----

void playerLookSend(PlayableActor& actor);

void playerPoseSend() {
    PlayerManager* players = PlayerManager::instance();
    PlayableActor* actor = players ? players->actor() : nullptr;
    if (!actor || !actor->object || !players->spawned()) return;  // not before it stands at its start

    Writer packet;
    packet.u8v(kPacketPlayerPose);
    packet.u32v(g_sequence++);
    packet.u32v(u32(g_session->timeMilliseconds()));
    packet.pose(poseOf(actor->object));
    g_session->send(coop::kHostPlayerId, coop::Channel::State, packet.bytes.data(), packet.bytes.size(), false);

    // Its look, at once and then every few seconds (a host that makes its body later still hears it)
    if (g_lookClock++ % kLookPeriodPoses == 0) playerLookSend(*actor);
}

void remoteLookApply(u8 from) {
    PlayerManager* players = PlayerManager::instance();
    Player* remote = players ? players->player(from) : nullptr;
    RemoteLook& look = g_remoteLook[from];
    if (!remote || !remote->actor || !look.known || look.applied) return;

    remote->actor->remoteBodySetup(look.family, look.outfit, look.look);
    look.applied = true;
    Gear::trace(Gear::Channel::Coop, "coop host body look applied for player %u\n", unsigned(from));
}

void playerLookSend(PlayableActor& actor) {
    const Shape_Manager::SpawnData& look = actor.survivorLook();
    Writer packet;
    packet.u8v(kPacketLook);
    packet.i32v(actor.survivorFamily());
    packet.i32v(actor.survivorOutfit());
    for (i32 value : {look.shape, look.head, look.skinSet, look.skinColor, look.upBodyMat, look.upBodyColor,
                      look.lowBodyMat, look.lowBodyColor, look.accessory})
        packet.i32v(value);
    packet.u8v(look.hasHat ? 1 : 0);
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

void playerLookReceive(u8 from, Reader& reader) {
    RemoteLook parsed;
    parsed.family = reader.i32v();
    parsed.outfit = reader.i32v();
    Shape_Manager::SpawnData& look = parsed.look;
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
    if (reader.bad || from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

    RemoteLook& stored = g_remoteLook[from];
    if (stored.known) return;  // one look a session: the body wears the first it was told

    parsed.known = true;
    stored = parsed;
    remoteLookApply(from);
}

void playerPoseReceive(u8 from, Reader& reader) {
    const u32 sequence = reader.u32v();
    const u32 sentMilliseconds = reader.u32v();
    const Pose pose = reader.pose();
    if (reader.bad || from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

    PlayerManager* players = PlayerManager::instance();
    if (!players || !players->actor()) return;  // not in play yet: the next pose finds it

    if (!g_remoteSeen[from]) {
        if (!players->remotePlayerMake(from)) return;
        g_remoteSeen[from] = true;
        g_remoteLook[from].applied = false;
        Gear::trace(Gear::Channel::Coop, "coop host body made for player %u\n", unsigned(from));
    }

    // The body as it stands now: where the last pose put it (it is placed after each frame's physics)
    const Player* remote = players->player(from);
    const Gear::Vec3 body = remote && remote->actor ? remote->actor->object->posGet() : Gear::Vec3{};

    g_remotePose[from] = pose;
    remoteLookApply(from);  // (the look may have come before the body)
    Gear::trace(
        Gear::Channel::Coop, "coop host pose from=%u seq=%u sent=%u at=%u x=%.3f y=%.3f z=%.3f body=%.3f,%.3f,%.3f\n",
        unsigned(from), sequence, sentMilliseconds, unsigned(g_session->timeMilliseconds()), double(pose.position[0]),
        double(pose.position[1]), double(pose.position[2]), double(body.x), double(body.y), double(body.z));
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

void zombieHitSend(const ZombieRef& zombie, const DamageInfo& paf) {
    Writer packet;
    packet.u8v(kPacketZombieHit);
    packet.u32v(zombie.key);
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
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);

    Gear::trace(Gear::Channel::Coop, "coop guest hit sent key=%08X type=%#x damage=%.2f\n", zombie.key, paf.type,
                double(paf.damage));
}

void zombieHitReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    DamageInfo paf;
    paf.type = reader.u32v();
    reader.read(&paf.dir, sizeof paf.dir);
    reader.read(&paf.damage, sizeof paf.damage);
    reader.read(&paf.impulse, sizeof paf.impulse);
    reader.read(&paf.pos, sizeof paf.pos);
    paf.weaponType = reader.i32v();
    paf.f2C = reader.i32v();
    paf.f30 = reader.i32v();
    const u8 partCount = reader.u8v();
    if (partCount > 1) return;

    DamageInfoBodyPart part;
    if (partCount == 1) {
        reader.read(&part, sizeof part);
        paf.parts.push_back(part);
    }

    if (reader.bad || from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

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

// ---- the host's zombies to the guests ----

void zombieStatesSend() {
    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);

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

    u32 matched = 0;
    for (u16 i = 0; i < count; i++) {
        const u32 key = reader.u32v();
        const u16 ordinal = reader.u16v();
        ZombieSample sample;
        sample.hostMilliseconds = hostMilliseconds;
        sample.pose = reader.pose();
        sample.action = reader.i32v();
        if (reader.bad) return;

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

void CoopLink::update(f32 dt) {
    if (!active()) return;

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
    }

    if (g_session->isHost()) playersGoneRemove();

    g_sendClock += dt;
    if (g_sendClock < kSendPeriodSeconds) return;
    g_sendClock -= kSendPeriodSeconds;

    if (g_session->isHost()) {
        zombieStatesSend();
    } else {
        playerPoseSend();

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

void CoopLink::execSend(u64 id) {
    if (!host()) return;

    Writer packet;
    packet.u8v(kPacketExec);
    packet.raw(&id, sizeof id);
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop host exec id=%016llX\n", static_cast<unsigned long long>(id));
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

    // The host's body of a guest
    if (g_session->isHost()) {
        auto* actor = dynamic_cast<PlayableActor*>(&entity);
        const Player* player = actor ? actor->player() : nullptr;
        if (!player || !player->remote || player->index < 0 || player->index >= coop::kMaxPlayers) return false;
        if (!g_remoteSeen[size_t(player->index)]) return false;

        poseApply(entity.object, g_remotePose[size_t(player->index)]);
        if (Puppet* body = entity.puppet())
            poseApply(body->object, g_remotePose[size_t(player->index)]);  // its third-person body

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
