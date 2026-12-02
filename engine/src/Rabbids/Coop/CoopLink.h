#pragma once

#include "Abi/AiModel.h"
#include "Abi/Coop.h"
#include "Abi/Handles.h"
#include "Gear/Types.h"

// CoopLink: the gamecode's side of a co-op session (docs/after-finishing/coop.md 2, 4 and 5; step C3, the spike).
// Ours: the original has no replication code behind its network hooks (coop/original-hooks.md 2.3).
//
// What it does today, with a session running and nothing otherwise:
//   - a guest sends its own player's pose to the host about 20 times a second (State channel, unreliable);
//   - the host makes a body for that guest (a PlayableActor in the guest's slot, Player::remote) and places it at
//     the pose after the physics, as the DLL's replica check (Entity +0x18, "with no network replica") would;
//   - the host sends the zombies' states (place, facing, the action the puppet wants) the same way, and a guest
//     shows them about 100 ms in the past, interpolated between the last two states it holds; on a guest the
//     zombies don't think (BunnyActor::mayThink), they are puppets of the host's.
// A zombie is named by its spawner's save key (the spike's id: the level's spawners are the same objects on every
// machine; the entity manager's request queue becomes the id's source in C5).
//
// The seams in existing code are one call each: PlayerManager::update (once a frame), Entity::afterPhysics (the
// replica's place) and BunnyActor::mayThink (a guest's zombie doesn't think).
namespace Rabbids {

class Actor;
class BunnyActor;
class Door;
class DoorBlocker;
class Entity;
class InteractiveCallback;
class SaveManager;
struct SoundInstanceList;
struct DamageInfo;
struct Player;

class CoopLink {
public:
    // The session the host registered, or none (NoSession): kept by the library's start.
    static void sessionSet(coop::Session* session);
    static coop::Session& session();

    // A session is running (cheap: every seam asks it first).
    static bool active();
    static bool guest() { return active() && !session().isHost(); }
    static bool host() { return active() && session().isHost(); }

    // A player manager was made (every level makes one, and drops the last level's bodies of the other players with it): the
    // link forgets the bodies it made, so each is made again in the new level when its player is next heard of.
    static void playersReset();
    // ... and one body that went by itself
    static void bodyGone(u32 slot);

    // Once a frame: receive, then send what this machine owns.
    static void update(f32 dt);

    // Once a frame from the host's frame, after the object pass: runs `update` when the pass did not (the player manager is
    // an object of the world, which a world pause or a cinematic's hold keeps out of the pass), so a machine's link goes on
    // whatever its game is doing: the host's death, its pause, its cinematics.
    static void frame(f32 dt);

    // Entity::afterPhysics: true when `entity` is a replica of the other machine's and was placed (the caller
    // skips its own follow); false for every other entity.
    static bool replicaPlace(Entity& entity);

    // pafMessageSend: a paf about to be delivered to `instance`. On a guest, a hit of the local player on one of the host's
    // zombies is sent to the host (reliable) and not applied here: true. Everything else is the caller's.
    static bool pafIntercept(ai::Model* instance, const DamageInfo& paf);

    // BehaviourGrab::bite: a zombie of the host bit the body of a guest's player. The bite goes to that guest (reliable),
    // whose own player takes it: its health less `damage` (all of it when `lethal`), killed at 0. `player` is the body.
    static void biteSend(Actor& player, BunnyActor* zombie, f32 damage, bool lethal);

    // GameFlow::levelChange: the game flow is about to change level (an airlock, a lift, a shortcut, a rebirth). The host
    // names the change to the guests (reliable, and again every few seconds for a guest that is not there yet), which
    // change level too, to the same state and map: a guest never changes level by itself. True when the change goes on;
    // on a guest, false for everything but the host's (its door, its rebirth: the host's last area, when it has one,
    // in place of the rebirth's own).
    static bool levelChangeGate(u32& state, i32& mapId, i32& mode);

    // Door::update3, every machine's doors: the host names a door's state and its locks' when they change (reliable, and all of
    // them again now and then), a guest opens or closes its copy the way the host's went and sets its locks, so its prompt
    // ("Open" or "Close") and its shelf's blocking read the same state; each machine traces the door's state and prompt
    // when they change (for the checks)
    static void doorUpdate(Door& door);

    // DoorBlocker::onSet: on a guest, a lock changed by its own player's use (a card, a lockpick, a shelf pulled): told to the host,
    // which sets its own and names the result. `applying` is true while a state the other machine named is being set
    static void lockChanged(OBJ* doorObject, const DoorBlocker& lock, bool on);
    static bool applying();
    static void applyingSet(bool on);

    // InteractiveCallback::use: the local player used `callback`. On a guest, a callback that has a coop tag (the owner
    // is one the host runs) is not used here: its owner's key and tag go to the host (reliable), which uses its own as the
    // guest's body. True when forwarded.
    static bool interactiveForward(InteractiveCallback& callback, Player* player);

    // The scripts' execs (ai::Trigger::run): the host names each it ran (`execSend`, a trigger's coop id), a guest runs its own
    // copy of that trigger as a replay: `replaying` is true for its length, so the gates a guest has (Door::open) let it through
    static void execSend(u64 id);
    static bool replaying();
    static void replayingSet(bool on);

    // GameFlow::loadingUpdate, each frame until it answers true, before the level's kits are chosen (docs/after-finishing/coop.md 12.19): this
    // machine's survivor is settled (a new one is picked now, a guest's after the host's is known, so it takes another entry), told to the
    // others (reliable, again every second) and the others' awaited (a few seconds at most). True when every one is known: `extraKits` then
    // holds the character kits (the .wog of each family) of the others' survivors, which the level loads with its own, so their bodies
    // have their clothes and not the casual man's. False while one is still to come.
    static bool survivorsStep(SaveManager& saves, std::vector<u32>& extraKits);
    // The families of the survivors whose kits the level loaded: a rebirth in a session takes one of them, so the other machine can dress it
    static const std::vector<i32>& loadedFamilies();
    // Another player's body plays its voice's items from its owner's survivor's voice bank (the object PC_SoundBank_<Male|Female>_<NN>.obj of the
    // voice kit the session loaded for it): that bank's sound kit ID 1, null when it is not loaded
    static MDF* remoteVoiceKit(u32 slot);

    // The local player's weapon's events (PlayableActor::shoot, reloadStart): sent to the others (reliable) as what that player's body
    // shows (PlayableActor::remoteBodyEvent): a guest tells the host, which tells the others; the host tells the guests. `event` is a
    // PlayableActor::RemoteBodyEvent, `weapon` the weapon type in hand and `argument` the attack's index or whether a reload starts
    // from the aim
    static void bodyEventSend(u8 event, i32 weapon, i32 argument);

    // Entity::playSound and playItem (an entity's sounds, played by its puppet): what the local player plays for its body (its voice,
    // its foley, its torch's click, the weapon's take-out) is played again at its body on the other machines (reliable): `kind` 0 a
    // sound of the list, 1 an item. Nothing for another entity's, a remote body's own (never played here) or the sounds that are
    // its owner's alone (its heartbeat and breath)
    static void entitySoundOut(Entity& entity, u8 kind, i32 item, const SoundInstanceList* list, i32 switchVariable,
                               i32 switchValue, i32 kitRank);
};

}  // namespace Rabbids
