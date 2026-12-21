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
class Puppet;
class Projectile_Base;
class ScannerPickable;
class ShortcutLoading;
class Weapon_Entity;
class BunnyActor;
class AI_Spawner_Template;
class Door;
class InteractiveTemplate;
class InteractiveObjects;
struct WeaponPafRecord;
class PlayableActor;
class AI_InteractiveObjectCallback;
class Ladder;
class CrouchArea;
class ActivatorEvent;
class DoorBlocker;
class Entity;
class InteractiveCallback;
class PickableObject;
class SaveManager;
struct SoundInstanceList;
struct DamageInfo;
struct WeaponPafRecord;
struct Player;

class CoopLink {
public:
    // The session the host registered, or none (NoSession): kept by the library's start.
    static void sessionSet(coop::Session* session);
    static coop::Session& session();
    // The menu's co-op lobby the host registered (null: none; docs/after-finishing/coop.md 12.25)
    static void lobbySet(coop::Lobby* lobby);
    static coop::Lobby* lobby();

    // A session is running (cheap: every seam asks it first).
    static bool active();
    enum class MountEvent : u8 { Shot, Stop, Reload, Empty, Leave };
    static void mountedEvent(u32 key, MountEvent event, i32 ammo);

    // Ours (coop.md 12.34): a co-op campaign's new game skips the Nightmare: the host's first level (M00_Nightmare) loads the
    // state its exit airlock loads (the Safe House, M01) once its play has begun, as the airlock does; the guests follow
    static void nightmareSkipSet();
    static bool guest() { return active() && !session().isHost(); }
    static bool host() { return active() && session().isHost(); }

    // Ours (coop.md 12.39): the previous survivor's zombie (PlayerZombieSpawner: John Doe in the Safe House, a dead player's
    // survivor) is the host's, shown on the guests as its other zombies are. A death's record (SaveManager::lastZombieRecord): a
    // guest's goes to the host; the host's spawner's zombie made (PlayerZombieSpawner::ready): its record goes to the guests; a guest's
    // spawner makes one only from the host's record (each heard makes one)
    static void lastZombieRecorded(const SaveManager& saves);
    static void playerZombieMade(const SaveManager& saves);
    static bool playerZombieMayMake();
    // ... and John Doe's bag (BunnyActor::playerZombieLootTake, 0x10097C80) is the party's (coop.md 12.45): whoever takes it, its
    // contents go to every player and every machine's John Doe is emptied
    struct BagItem {
        i32 type = -1;
        i32 count = 0;
    };
    static void bagTaken(const std::vector<BagItem>& items, bool giveLocally);
    // Upgrade kits are spent individually, even though each pickup goes to everyone.
    static bool personalKit(i32 type);
    // ... and a mission item (a party item: AppInventory::questItem, the map's pieces) taken out of a container by this machine's
    // player (the inventory application's takes, 0x101F3720's callers) is every player's (coop.md 12.53): told to the others, who
    // are given it and take it out of their copy of the container
    static void containerItemTaken(const AI_InteractiveObjectCallback& container, i32 type, i32 count);
    // A container ready here (AI_InteractiveObjectCallback::init: a level loaded, its record read): the mission items the session
    // took out of it already taken out of this copy (coop.md 12.54)
    static void containerReady(AI_InteractiveObjectCallback& container);
    // One looter at a time (coop.md 12.54): this machine's player opened (the enter's activation) or closed (the exit's) a container
    // or a body; lootHeld: another player is looting it (its enter test refuses)
    static void lootOpened(const AI_InteractiveObjectCallback& container, bool open);
    static bool interactionBlocked(InteractiveTemplate& target);
    static bool interactionAcquire(InteractiveTemplate& target);
    static bool lootHeld(const AI_InteractiveObjectCallback& container);

    // A player manager was made (every level makes one, and drops the last level's bodies of the other players with it): the
    // link forgets the bodies it made, so each is made again in the new level when its player is next heard of.
    static void campaignBegin(bool late, u32 areaSerial);
    static void profileSaved();
    static void playersReset();
    static constexpr u32 kChurchBox = 0x53D0313B;
    static bool churchRespawn(PlayableActor& actor);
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
    // ... and each phase of its grab (docs/after-finishing/coop.md 12.72): the player's side of the pair (a generic action, -1 the grab
    // over), done once played or not, with the struggle's prompt or the kill's third person, to that guest, whose player plays it
    static constexpr i32 kAutoInjector = 0x1FB;
    static bool remoteHasDose(u32 slot);
    static constexpr u8 kGrabStepInjector = 4;
    static constexpr u8 kGrabStepInjected = 8;
    static constexpr u8 kGrabStepPrompt = 1;
    static constexpr u8 kGrabStepThirdPerson = 2;
    static constexpr u8 kGrabStepPassage = 16;
    static CrouchArea* grabArea(PlayableActor& player);
    static void grabStepSend(Actor& player, BunnyActor* zombie, i32 generic, bool done, u8 flags,
                             const Gear::Mat4* passage = nullptr);

    // A guest's finishing blow on one of the host's zombies (docs/after-finishing/coop.md 12.23): its begin (`end` false) or its end,
    // sent to the host, which runs the game's own on its zombie. True on a guest (the caller leaves the zombie's part to the host)
    static bool finishForward(BunnyActor& zombie, bool end);
    // The radar jammer's teleport on the host (BehaviourJammerTeleport, docs/after-finishing/coop.md 12.23): what the guests show of it,
    // as its pose, a little in the past: she vanishes (the ghost along `at`), her presence's whisper at her teleport point `point`, she
    // reappears. Nothing on a guest
    enum class JammerEvent : u8 { Vanish = 1, Whisper = 2, Reappear = 3 };
    // Explosions (docs/after-finishing/coop.md 12.23): the host's are the session's. A guest starts none of its own (true: dropped; the
    // gamecode's own start on a guest, whatever made it: a barrel, a grenade, a mine, a C4 charge, an explosive zombie), and the host names
    // each one it starts (the effect's model, its matrix, the apply's offset, the record's point and normal, the weapon type), which the
    // guests start as their own copy with no damage of its own (Effect_Explosion::pafPass: the host's damage reaches a guest's player as
    // its body's)
    static bool explosionDropped(const ai::Model& effect);
    static void explosionSend(u32 model, const Gear::Mat4& matrix, const Gear::Vec3& offset, const Gear::Vec3& at,
                              const Gear::Vec3& normal, i32 weaponType);
    // A destructible's hits (GPE_Destructible_Gen::onPaf, coop.md 12.23): on the host each one it takes is named to the guests, whose
    // copy takes the same (its leak, its health, its destruction); a guest's own player's hit on one goes to the host instead
    static void destructiblePaf(ai::Model& destructible, const DamageInfo& paf);
    static void jammerSend(BunnyActor& zombie, JammerEvent event, const Gear::Vec3& at, i32 point);
    // A thrown thing (a grenade, a molotov, a flare: Weapon_Entity::pafSend's projectile, docs/after-finishing/coop.md 12.23): a local
    // player's throw is named to the other machines (its start, the weapon's sight and banking, the launch's velocity, the record), and
    // each launches the same projectile from its body of the thrower: the host's is the session's (its effect is the explosion the
    // guests replay), a guest's a copy that the host's positions keep on the host's path (and whose own effect is dropped)
    // A zombie's gore and ragdoll on the host (docs/after-finishing/coop.md 12.23), named to the guests, which show them on their copy of
    // the zombie at the moment its pose is the host's: the CharacterVFX calls (a cut, a hit's effect, the splash behind, the head smashed,
    // an explosion's own effect: each cut of it is named by itself) and each of its ragdoll's effector commands (Puppet::ragdollCommand,
    // with the flags +0x283 and +0x284 that let it run); the ragdoll's bodies follow the host's stream while it lies (CoopLink.cpp)
    enum class GoreKind : u8 {
        Cut = 1,
        HitEffect = 2,
        Splash = 3,
        HeadSmash = 4,
        Explode = 5,
        HatEject = 9
    };  // (6 to 8: kZombieEvent*)
    static void goreSend(const Puppet& body, GoreKind kind, const Gear::Vec3& pos, const Gear::Vec3& dir, f32 damage,
                         u32 type, i32 weaponType, i32 level, u32 bone, bool flag);
    static void ragdollImpulseSend(const Puppet& body, u8 kind, u16 part, const Gear::Vec3& impulse);
    static void ragdollCommandSend(const Puppet& body, i32 command, f32 value);
    // BehaviourHitReaction's sounds on the host's zombie (its reaction's, a cut's, a death by a weapon's): played at the guests' copies
    // with the hit's blood, at the time their pose is the host's (coop.md 12.64)
    static void zombieSoundSend(const Entity& zombie, i32 item, i32 switchVariable, i32 switchValue, i32 kitRank);
    // The scanner's scan done here (APPAim's, 0x101DFB80 after the state): one the save keeps (a CCTV camera or hub, a door, a door's
    // hack) is every player's, done on the other machines' copies as it is here (coop.md 12.65)
    static void passageLoaded(u32 key);
    static void scanned(const ScannerPickable& pickable);
    // A horde's zombie made (EnemyInWave::spawn, 0x10171C00: one spawner makes many, so the spawner's key names none of them): on the
    // host it gets a key of its own (`key` 0), which its states, look and events carry; a guest's copy is made by the host's key
    // (AI_Spawner_Template::coopSpawnAsk) and listed under it (coop.md 12.66)
    static void hordeSpawned(AI_Spawner_Template& spawner, OBJ* made, u32 key);
    // A player of this machine tried a door (Door::beginCheck, 0x101567B0, and DoorBlocker::beginCheck, 0x1016D660: the mark
    // Test_PlayerTryToOpen reads): every machine's copy is tried too, so the scripts, hordes and music players that wait on it start
    // everywhere (coop.md 12.66)
    static void doorTried(const OBJ* doorObject);
    // A player opened a manhole (APPMashing's success): every machine's copy is unlocked (coop.md 12.67)
    static void manholeOpened(const ShortcutLoading& manhole);
    // A guest's GamePad inventory came on (its DRC manager's kInventoryEntered): told to the host, whose next update takes it as its own
    // (inventoryEnteredTake), so a mission step's Test_EnterInventory there sees it (coop.md 12.67)
    static void inventoryEntered();
    // A guest's mine went off (AI_MineTrap::explode): its explosion is made by the host (AI_MineTrap::explosionMake), whose own comes
    // back to every guest (coop.md 12.67)
    static void mineExploded(u32 explosion, const Gear::Vec3& position, const Gear::Vec3& normal);
    static bool inventoryEnteredTake();
    // A guest's copy of a zombie that is dead on the host (its health is the guest's own, untouched: the host's states say it): what the
    // finishing blow's offer reads, as the host's dead zombie offers none (BunnyActor::finishHimRefresh)
    static bool replicaDead(const Entity& zombie);
    static bool replicaCanFinish(const Entity& zombie);
    // Another player of the session is here and alive (its body's state): a death then leaves the party's mission items with it, no lost
    // items' bag (coop.md 12.69)
    static bool othersAlive();
    static void throwSend(Weapon_Entity& weapon, Projectile_Base& projectile, const Gear::Vec3& start,
                          const WeaponPafRecord& record);

    // GameFlow::levelChange: the game flow is about to change level (an airlock, a lift, a shortcut, a rebirth). The host
    // names the change to the guests (reliable, and again every few seconds for a guest that is not there yet), which
    // change level too, to the same state and map: a guest never changes level by itself. True when the change goes on;
    // on a guest, false for everything but the host's (its door, its rebirth: the host's last area, when it has one,
    // in place of the rebirth's own).
    static bool areaReady();
    static void areaRelease();
    static bool areaReleased();
    static bool levelChangeGate(u32& state, i32& mapId, i32& mode);

    // Door::update3, every machine's doors: the host names a door's state and its locks' when they change (reliable, and all of
    // them again now and then), a guest opens or closes its copy the way the host's went and sets its locks, so its prompt
    // ("Open" or "Close") and its shelf's blocking read the same state; each machine traces the door's state and prompt
    // when they change (for the checks)
    static void doorUpdate(Door& door);
    // Ours (coop.md 12.41): a door's sound that only one machine's code plays (a bash, the handle's rattle, a zombie's bangs, a card,
    // a barricade, a hack's end) is played on the others too (a guest's through the host); the opening's and closing's own sounds
    // each machine plays itself
    static void doorSound(Door& door, i32 item, bool tracked);

    // Ladder::unfold, a pull-down ladder unfolded (docs/after-finishing/coop.md 12.23): on the host, named to the guests (reliable, and
    // all of them again now and then); on a guest, only the host's word unfolds its copy (a guest's use of the top goes to the host)
    static void ladderUnfolded(const Ladder& ladder);

    // ActivatorEvent::sessionEnter, an event started (docs/after-finishing/coop.md 12.24): [I] (ours, T547) the Nightmare's chute
    // (CineEVT_RTC_MNm__M01_Nightmare_Fall, started by its Test_PivotInBV on LD_entre_teleport, which on the host any player's body
    // passes, T507) takes every player: on the host its start is named to the guests (reliable), and a guest's copy starts at its
    // next update (ActivatorEvent::coopStart), its own player falling with it. Ravens Flat uses the same
    // handling for its escape chute. The Tower evacuation movie also starts
    // for every guest, with no relocation. Its final cue advances the door and the two exit spawners.
    static void eventStarted(ActivatorEvent& event);
    // ... the place of the player the host's last passed Test_PivotInBV of the data's player 0 found in its zone (TriggerTestObjects.cpp):
    // where the chute's event takes the others to (each player not within 1.5 m of it is moved there, then falls as its owner did)
    static void zoneEnteredAt(const Gear::Vec3& at);
    // ... and on a guest, that event's track's cues (its teleports of the player, its action) run there, on its own player
    // (ai::eventTriggerRun): a cue's trigger is made for the cue alone, so the host's name of it finds nothing on a guest. Of any
    // other event a guest's own copy plays (John Doe's bag, CineEVT_RTC_SafeHouse_M01_BOB, started by its own pistol), the
    // cinematic camera's cues run there (method: the cue's; coop.md 12.49)
    static bool cuesLocal(const OBJ* eventOwner, const char* method);
    // ... a cue run there (the camera started by an event, or stopped), and an event ended or gone (ActivatorEvent::sessionExit and
    // its destructor): one that started the camera and never stopped it (a load cut it short) leaves the game flow's cinematic
    // camera bit set, which hides the minimap (MiniMap::update), so it is cleared
    static void cueRan(const OBJ* eventOwner, const char* method);
    static void eventEnded(const ActivatorEvent& event);

    // DoorBlocker::onSet: on a guest, a lock changed by its own player's use (a card, a lockpick, a shelf pulled): told to the host,
    // which sets its own and names the result. `applying` is true while a state the other machine named is being set
    static void lockChanged(OBJ* doorObject, const DoorBlocker& lock, bool on);
    // Door::closeFast on a guest (a shelf pulled in front of an open door): sent to the host, which closes its door (true: sent)
    static bool doorCloseForward(const Door& door, bool fast);
    // A shelf pull of this machine's player began or ended (behaviour 0x4C): the others hold the door (Door::pullSet), the host refusing
    // its use meanwhile (reliable; a guest tells the host, which tells the others)
    static void doorPullTell(const Door& door, bool on);

    // A gun's shot of the local player: its impacts (its weapon's paf records, PlayableActor::shoot) sent ahead of the shot's event, so
    // its body on the other machines shows them at those very points, not where its own rays from the body would find them (coop.md
    // 12.58); and a blow's miss (Weapon_Entity_HandToHand::pafSend), whose lone impact is shown there too
    static void shotImpactsSend(const std::vector<WeaponPafRecord>& records, i32 weaponType);
    static void impactSend(Gear::Vec3 position, Gear::Vec3 normal, i32 material, i32 weaponType);
    // ... and for that body's shot (PlayableActor::remoteShotShow): the records its owner sent for it, taken (false: none came)
    static bool shotImpactsTake(const PlayableActor& body, std::vector<WeaponPafRecord>& out);
    static bool applying();
    static void applyingSet(bool on);

    // InteractiveCallback::use: the local player used `callback`. On a guest, a callback that has a coop tag (the owner
    // is one the host runs) is not used here: its owner's key and tag go to the host (reliable), which uses its own as the
    // guest's body. True when forwarded.
    static bool interactiveForward(InteractiveCallback& callback, Player* player);

    // InteractiveObjects::use (a scripted button, coop.md 12.71): true when it is not used here. A guest's goes to the host (its key,
    // reliable), which uses its own as the guest's body; the host's own or a guest's use of the Ravens Flat lift's inside button
    // waits, told in the chat, while a living player is out of the car. interactiveObjectsUsed: the host's use done, its mode's
    // step named to the guests (InteractiveObjects::coopUsedApply)
    static bool interactiveObjectsUse(InteractiveObjects& button, Player* player);
    static void interactiveObjectsUsed(const InteractiveObjects& button);

    // A sequencer whose player zone tests take every player of the session (Test_PivotInBV with the data's player: entered once
    // all are in, coop.md 12.71): the Ravens Flat lift's landing doors
    static bool everyPlayerSequencer(u32 key);

    // The scripts' execs (ai::Trigger::run): the host names each it ran (`execSend`, a trigger's coop id), a guest runs its own
    // copy of that trigger as a replay: `replaying` is true for its length, so the gates a guest has (Door::open) let it through
    static void execSend(u64 id, const char* name);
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
    static OBJ* localVoiceBank();
    static MDF* remoteVoiceKit(u32 slot);

    // The local player's weapon's events (PlayableActor::shoot, reloadStart): sent to the others (reliable) as what that player's body
    // shows (PlayableActor::remoteBodyEvent): a guest tells the host, which tells the others; the host tells the guests. `event` is a
    // PlayableActor::RemoteBodyEvent, `weapon` the weapon type in hand and `argument` the attack's index or whether a reload starts
    // from the aim
    static void bodyEventSend(u8 event, i32 weapon, i32 argument);
    // The host: a close headshot's blood for a guest's player (a zombie's hit reaction's bloodOnPlayer, on its body here): told to that
    // guest, whose own player runs it (coop.md 12.55)
    static void playerBloodTell(const PlayableActor& body);

    // The local player's pause menu opened or closed (GameFlow's pause): in a session the world runs on under it, and is
    // frozen only while every player's is open (docs/after-finishing/coop.md 12.27)
    static void pausedSet(bool paused);

    // The world's items (docs/after-finishing/coop.md 12.28): the host owns them. A guest's use of a pickup is its claim to the
    // host (true: asked, the pickup is the host's to give); the host's taking of one tells the guests it is gone; a pickup's
    // copy made in game (a resources spawner's, a drop) is the host's, numbered and made on the guests too (a guest's drop
    // goes to the host, which makes it)
    static bool pickupClaim(PickableObject& pickup);
    static void pickupGone(const PickableObject& pickup);
    static void pickupMade(OBJ* copy, i32 type, i32 count, i32 max, bool invisible);

    // Entity::playSound and playItem (an entity's sounds, played by its puppet): what the local player plays for its body (its voice,
    // its foley, its torch's click, the weapon's take-out) is played again at its body on the other machines (reliable): `kind` 0 a
    // sound of the list, 1 an item. Nothing for another entity's, a remote body's own (never played here) or the sounds that are
    // its owner's alone (its heartbeat and breath)
    static void entitySoundOut(Entity& entity, u8 kind, i32 item, const SoundInstanceList* list, i32 switchVariable,
                               i32 switchValue, i32 kitRank);
    // ... and the local player's stop of such a sound's list (the walk's crouched breath, BehaviourWalk, 0x100F9930 and its update):
    // the body's on the other machines stops too (kind 2; coop.md 12.67)
    static void entitySoundStopOut(Entity& entity, const SoundInstanceList& list, i32 kitRank);
    // Puppet::signalsPlay's sounds (the anims' sound signals: the voice's yells and breaths, the reload's and the blows' sounds): the
    // local player's active puppet's sounds played again at its body on the other machines (reliable, coop.md 12.56): a start (`held` a sound
    // that stops with its signal) or a held one's stop
    static void signalSoundOut(const Puppet& puppet, bool start, bool held, i32 item, i32 rank, u32 bank);
};

}  // namespace Rabbids
