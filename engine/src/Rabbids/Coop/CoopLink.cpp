#include "Rabbids/Coop/CoopLink.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Abi/Physics.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Audio/Music.h"
#include "Rabbids/Behaviours/ActionBehaviours.h"
#include "Rabbids/Behaviours/Player/PlayerPaired.h"
#include "Rabbids/Behaviours/Player/PlayerPosture.h"
#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/Behaviours/Zombies/ZombieGrabs.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Behaviours/Zombies/ZombieSpecials.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Bunnies/Spawning/PlayerZombieSpawner.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Loading/LoadingKinds.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Gameplay/Hazards/C4_Wall.h"
#include "Rabbids/Gameplay/Hazards/Destructible.h"
#include "Rabbids/Gameplay/Hazards/Paffable.h"
#include "Rabbids/Gameplay/Hazards/Traps.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Gameplay/MountedWeapon.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Gameplay/Traversal/MovementAreas.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Triggers/ActivatorEvent.h"
#include "Rabbids/Triggers/Sequencer_LD.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Weapons/Projectiles/Effect_Explosion.h"
#include "Rabbids/Weapons/Projectiles/Projectile_SentFromHand.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// Gameplay messages use the same little-endian layout on macOS and Windows.
// The session handshake checks the build before the first game message.
namespace Rabbids {

namespace {

constexpr u8 kPacketPlayerPose = 1;
constexpr u8 kPacketPause =
    29;  // a guest's pause menu opened or closed, to the host; the host's world frozen or not, to the guests: events
// The world's items (coop.md 12.28), all on the events channel: a guest's claim of a pickup, to the host; the host's grant of
// it to the claimer; a pickup gone, from the host to everyone; a copy the host made in game (a resources spawner's, a drop),
// to the guests; a guest's drop, to the host (which makes it); a guest come into a level, asking the host for its pickups
constexpr u8 kPacketPickupClaim = 30;
constexpr u8 kPacketPickupGrant = 31;
constexpr u8 kPacketPickupGone = 32;
constexpr u8 kPacketPickupMade = 33;
constexpr u8 kPacketPickupDrop = 34;
constexpr u8 kPacketPickupsAsk = 35;
constexpr u8 kPacketPartyItem =
    41;  // a mission item taken (a container's or a pickup): every player's; both ways, the host relays (coop.md 12.53)
constexpr u8 kPacketBagTaken = 40;  // John Doe's bag taken and its contents: both ways, the host relays (coop.md 12.45)
constexpr u8 kPacketMissions = 39;  // the host's missions' records, to the guests whenever they change
constexpr u8 kPacketDoorSound = 38;  // a door's sound one machine's code alone plays: both ways, the host relays
constexpr u8 kPacketPartyGear =
    37;  // the Prepper pad's level and the backpack, the party's: each one's rise to everyone
constexpr u8 kPacketLastZombie =
    36;  // the previous survivor's record: a guest's death's to the host, the host's zombie's to the guests
// [I] The name of the previous survivor's zombie in the zombies' states (ours: a kit object's, not a spawner placed in the level, whose
// save key would name it; one a level)
constexpr u32 kPlayerZombieKey = 0x5A0D0001u;
constexpr i32 kBackpackLittle =
    0x214;  // the backpacks' items: 0x214 little, 0x215 medium, 0x216 big (APPQuestItems::backpackSize)
constexpr i32 kLostItemsBagType =
    0x204;  // the bag a death leaves the mission items in (APPQuestItems): its owner's alone
constexpr i32 kMapPieceFirstType = 0x259, kMapPieceLastType = 0x266;  // the map's pieces and the Queen's letters
// [I] A survivor's own upgrades among the quest items (AppInventory::questItem, 0x101F8530): the weapon perks (451..456) and
// the backpacks (0x214..0x216, little, medium, big): the claimer's, not the party's
constexpr i32 kPerkFirstType = 0x1C3, kPerkLastType = 0x1C8;
constexpr i32 kBackpackFirstType = 0x214, kBackpackLastType = 0x216;
constexpr i64 kPickupInvisibleBit = 2;  // a resources spawner's hidden copy's custom bit (LootSpawners.cpp)
constexpr u8 kPacketZombieStates = 2;
constexpr i64 kAiModifierClass = 0x45;  // the AI modifier's class
constexpr i32 kMaxAiModifiers = 8;
constexpr u32 kLookPeriodPoses = 300;  // a look every 300 poses (5 s)
constexpr u8 kPacketDoor = 13;  // a door's state and its locks', from the host: on the events channel
constexpr u8 kPacketLockRequest = 14;  // a guest's change of a door's lock, to the host: on the events channel
constexpr f32 kDoorResendSeconds = 8.0f;
constexpr u8 kPacketZombieLook = 12;  // the look of a spawner's zombie, from the host: on the events channel
constexpr u8 kPacketStream = 64;
constexpr u8 kPacketStreamReady = 65;
constexpr u8 kPacketTravel = 61;
constexpr u8 kPacketAreaReady = 62;
constexpr u8 kPacketAreaRelease = 63;
constexpr u8 kPacketArea = 11;  // the host's level change, to the guests: on the events channel
constexpr i32 kLoadModeRebirth = 2;  // the game flow's load mode of a rebirth
constexpr f32 kAreaAnnouncePeriodSeconds = 2.0f;
constexpr u8 kPacketBite = 10;  // a zombie's bite on a guest's player, from the host: on the events channel
constexpr u32 kGrabKillType = 0x1008001;  // the grab's kill (BehaviourGrab's)
constexpr u8 kPacketPlayerBlood = 43;  // a close headshot's blood for a guest's player, from the host (coop.md 12.55)
constexpr u8 kPacketDoorClose =
    45;  // a guest's fast close of a door (a shelf pulled in front of it), to the host (coop.md 12.57)
constexpr u8 kPacketDoorPull = 46;  // a shelf pull began or ended, its door held meanwhile (coop.md 12.57)
constexpr u8 kPacketImpacts = 47;  // a shot's impacts or a blow's miss, ahead of its event (coop.md 12.58)
constexpr u8 kPacketScanned =
    48;  // a scan the save keeps, done by a player: both ways, the host relays (coop.md 12.65)
constexpr u8 kPacketDoorTried =
    49;  // a player tried a door (the mark Test_PlayerTryToOpen reads): both ways, the host relays (coop.md 12.66)
constexpr u8 kPacketManholeOpened =
    50;  // a player opened a manhole (a ShortcutLoading's unlock): both ways, the host relays (coop.md 12.67)
constexpr u8 kPacketInventoryEntered =
    51;  // a guest's GamePad inventory came on (the event Test_EnterInventory reads), to the host (coop.md 12.67)
constexpr u8 kPacketMineExploded = 52;  // a guest's mine went off: its explosion, made by the host (coop.md 12.67)
constexpr u8 kPacketGrabStep =
    54;  // a phase of a zombie's grab of a guest's player, to that guest: events (coop.md 12.72)
constexpr u8 kPacketTowerPassages = 59;
constexpr u8 kPacketC4Wall = 60;
// Thames_Mission_Gen.wor. These scanner glyphs drive SEQ_Scan and SEQ_Scan_2, not Door locks.
struct TowerPassage {
    u32 glyph, sequencer;
};
constexpr TowerPassage kTowerPassages[] = {{0xAED04882, 0x110002DC}, {0xE4200E76, 0xE4200E7B}};
constexpr u8 kPacketInteraction = 58;
constexpr u8 kPacketMounted = 57;
constexpr u8 kPacketSaved = 56;  // reliable, only after the host's profile commit succeeds
constexpr u8 kPacketGrabCounter = 55;  // that guest's counter of its crawler's grab, to the host: events
constexpr i32 kAlignOwnFacingMode =
    5;  // BehaviourPairedAction's alignment: its own reference, turned to face the partner
constexpr u8 kPacketInteractiveUsed =
    53;  // a scripted button (InteractiveObjects) the host used, to the guests: its mode's step (coop.md 12.71)
constexpr u8 kCoopTagInteractiveObjects = 2;  // a guest's use of a scripted button, forwarded (InteractiveObjects::use)

// Ours (co-op, coop.md 12.71, [I]): the Ravens Flat lift's inside buttons (AI_Interaction_ASCMotion, ADD1329B, and its revisit's,
// E4201754, children of the car GHE_Asc_Base_Motion_0) send the car up only with every living player in it, and the box that is
// "in it", in the car's own axes from its pivot, measured by walking a player to its walls (x 127.4 to 131.1 and y 53.6 to 57.0
// at the bottom, the car's pivot at 129.27, 55.65, -9.125): its local x is the world's y, its local y the world's -x
constexpr u32 kLiftInsideButtons[] = {0xADD1329B, 0xE4201754};
constexpr f32 kLiftDoorSide =
    -2.0f;  // the car's local x past which a player is out of its door (53.62 - 55.65 = -2.03)
constexpr f32 kLiftBackSide = 1.8f;  // ... and its back wall's (57.0 + a player's radius)
constexpr f32 kLiftHalfWidth = 2.1f;  // its local y either side (1.85 + a player's radius)
constexpr f32 kLiftBelow = -0.5f, kLiftAbove = 2.5f;  // its height, from the car's pivot (its floor)
constexpr i64 kLiftToldEveryMilliseconds = 3000;  // the chat's word that the lift waits, at most this often

// ... and the landing doors at its top close (SEQ_Close_PortesPalieres, 53D04395: its pivot entered a zone outside the car) only
// when every player is in that zone: the first one out shut the other in the car for good
constexpr u32 kEveryPlayerSequencers[] = {0x53D04395};
constexpr u32 kArmourHelmet = 1;  // BunnyActor's m_Armored bit of the helmet (BehaviourHitReaction's armourClear(1))
constexpr i32 kChestLootType = 6;  // AI_InteractiveObjectCallback's m_lootType of the Safe House's chest
constexpr i32 kRagdollCommandScripted =
    0x35;  // the scripted move's ragdoll start and its value (ZombiePursuit.cpp, 0x10276080)
constexpr f32 kRagdollCommandScriptedValue = 0.1f;
bool g_inventoryEnteredByGuest =
    false;  // the host: a guest's inventory came on since its DRC manager's last update (coop.md 12.67)
constexpr u32 kHordeKeyMix = 0x9E3779B1u;  // [I] ours: mixes a horde's zombie's count into its spawner's key (T597)
constexpr u8 kPacketSignalSound =
    44;  // a sound signal a player's active puppet crossed, to be heard at its body (coop.md 12.56)
constexpr u8 kPacketDamage = 9;  // a paf for a guest's player (a zombie's hit), from the host: on the events channel
constexpr u8 kPacketBodies = 7;  // the host's players' poses, to the guests: on the state channel
constexpr u8 kPacketSurvivor =
    17;  // a player's survivor's identity for the kits (entry, family, template, voice): on the events channel
constexpr u8 kPacketLookOf = 8;  // a player's survivor look as the host knows it, to the guests: on the events channel
constexpr u64 kBodyGoneMilliseconds = 5000;  // a guest drops a body its host has said nothing of for this long
constexpr u8 kPacketLook = 6;  // a guest's survivor look: on the events channel, to the host, now and then
constexpr u8 kPacketExec = 5;  // a script exec the host ran: on the events channel, to the guests
constexpr u8 kPacketUse = 4;  // a guest's use of an owner's callback: on the events channel, to the host
constexpr u8 kPacketZombieHit = 3;  // a guest's hit on a zombie: on the events channel, to the host

// How often each side sends (30 a second, coop.md 12.32; it was 20), and how far in the past a machine shows the others: a
// delay that follows the link (ShowDelay), from kShowDelayMilliseconds at the start
constexpr f32 kSendPeriodSeconds = 1.0f / 30.0f;
// The players' own poses go twice as often (coop.md 12.68): a body is the thing watched most, and a pose is small (about 60 bytes),
// so it is shown nearer its owner's now and on a finer path; the zombies, the ragdolls and the rest stay at kSendPeriodSeconds
constexpr f32 kBodySendPeriodSeconds = 1.0f / 60.0f;
constexpr f64 kShowDelayMilliseconds = 100.0;
constexpr f64 kShowDelayMost = 250.0;
constexpr f64 kClockResetMilliseconds = 400.0;
constexpr f64 kShowDelayRise =
    200.0;  // ms a second: how fast the delay grows when the arrivals spread (a stall is short)
constexpr f64 kShowDelayFall = 25.0;  // ms a second: how fast it shrinks when they tighten (no sudden jump ahead)
constexpr size_t kShowDelayFewest = 8;  // arrivals needed before the delay follows them
constexpr u32 kRagdollSendSkip =
    3;  // the ragdolls go with two sends of every three (20 a second: they are the heavy part)

// Sample arrival jitter once per received timestamp. Rendering between sends only
// slews toward the cached target. Keep the slower world stream more conservative.
template <size_t Window>
struct ShowDelay {
    std::array<f64, Window> arrivals{};
    size_t next = 0, count = 0;
    f64 least = 0;
    f64 value, target;

    explicit ShowDelay(f64 start) : value(start), target(start) {}

    void arrive(f64 offset, f64 periodMs, f64 marginMs) {
        arrivals[next] = offset;
        next = (next + 1) % Window;
        count = std::min(count + 1, Window);
        least = *std::min_element(arrivals.begin(), arrivals.begin() + count);
        if (count < kShowDelayFewest) return;

        auto sorted = arrivals;
        auto percentile = sorted.begin() + count * 9 / 10;
        std::nth_element(sorted.begin(), percentile, sorted.begin() + count);
        target = std::min(kShowDelayMost, periodMs + marginMs + (*percentile - least));
    }

    void follow(f64 seconds) {
        const f64 rate = target > value ? kShowDelayRise : kShowDelayFall;
        value += std::clamp(target - value, -rate * seconds, rate * seconds);
    }
};

struct BodyDelay : ShowDelay<120> {
    BodyDelay() : ShowDelay(50.0) {}
};

// Keep each state datagram under 1.2 KB. Upright actors need only the
// horizontal sight vector. Tilted actors keep both full axes.
constexpr size_t kZombiePacketBytes = 1200;
constexpr size_t kZombieHeaderBytes = 7;
constexpr size_t kZombieFullBytes = 25 + sizeof(f32) * 9;
constexpr u8 kCanFinish = 1, kPairedAction = 2, kUprightPose = 4;
constexpr u8 kHasOrdinal = 8, kHasKitOverride = 16, kHasSpeed = 32;
constexpr size_t zombieStateBytes(u8 fields) {
    return kZombieFullBytes - ((fields & kUprightPose) ? 16 : 0) - ((fields & kHasOrdinal) ? 0 : 2) -
           ((fields & kHasKitOverride) ? 0 : 4) - ((fields & kHasSpeed) ? 0 : 2);
}
constexpr size_t kZombiesPerBatch = (kZombiePacketBytes - kZombieHeaderBytes) / zombieStateBytes(kUprightPose);
constexpr f32 kActionSpeedScale = 1000.0f;  // a zombie's play speed in its states, in thousandths
constexpr u8 kZombieBurning = 1;  // a zombie's flags in the states: on fire
constexpr size_t kMaxSamples = 8;
constexpr u32 kZombiesMadePerBatch = 4;  // a guest makes this many of the host's zombies from one batch
constexpr u64 kSpawnerWakeMilliseconds = 100;
constexpr u64 kZombieMakeRetryMilliseconds =
    3000;  // ... and is not asked again for this long (the zombie is ready on a later frame)
constexpr i32 kNoAction = -1;

struct Pose {
    f32 position[3] = {};
    f32 sight[3] = {0, 1, 0};
    f32 banking[3] = {0, 0, 1};
};

// These gameplay fields go on the wire as raw bytes. Reject an incompatible
// target at build time even if it has the same source fingerprint.
static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(f32) == 4 && sizeof(Pose) == 36);
static_assert(sizeof(Gear::Vec3) == 12 && sizeof(Gear::Mat4) == 64);
static_assert(sizeof(DamageInfoBodyPart) == 36 && offsetof(DamageInfoBodyPart, position) == 4);

// What a player's body shows besides where it stands (docs/after-finishing/coop.md 12.9): dead or alive, the torch on or off, and the
// pitch of its look (its yaw is the pose's sight)
constexpr f32 kRemoteSpeedMost = 15.0f;  // m/s: faster between two poses is a jump of the body, not a walk
constexpr u8 kBodyDead = 1;
constexpr u8 kBodyTorchOn = 2;
constexpr u8 kBodyAiming = 4;
constexpr u8 kBodyScanning = 8;
constexpr u8 kBodyHighBeam = 16;
constexpr u8 kBodyDeepWater = 32;  // in deep water: the bag over its head (BehaviourDeepWater, coop.md 12.23)
constexpr u8 kBodyRunning = 64;  // its gait is the run: its steps sound the run's (coop.md 12.43)
constexpr u8 kBodyRiding =
    128;  // it stands on a moving level object (a lift's car): its key and place follow (coop.md 12.71)
// A rider (ours, coop.md 12.71): the object under a player (its DYN's ground report, type 2, its field 206: the COB's modifier) that
// moved since the last pose, or within this long of it (a car that stops at a floor keeps its riders till they step off)
constexpr i64 kGroundReports = 2;
constexpr i64 kReportCob = 206;
constexpr f32 kRidingMoved = 0.0005f;  // m between two poses
constexpr i64 kRidingKeptMilliseconds = 1000;
constexpr f32 kRidingHeightKept =
    0.3f;  // m: with no ground report, still on it while its height over it is this near the last
constexpr f32 kRidingReach = 4.0f;  // m: ... and it stands this near its pivot (flat)
constexpr u32 kHeadBoneKey = 0x07C159A2;  // the survivor skeleton's head
constexpr f32 kNameTagAboveHead = 0.22f;  // m: a name tag over the head bone
constexpr i64 kMotionComponent =
    0x44;  // the MOTION component's class (a zombie's ragdoll is its second, PuppetRagdoll.cpp)
constexpr u8 kPacketRagdolls = 27;  // the host's ragdolls' bodies, to the guests: on the state channel
constexpr u8 kPacketZombieShown =
    26;  // a zombie's gore or ragdoll command on the host, to the guests: on the events channel
constexpr u8 kZombieEventRagdoll = 6;  // kPacketZombieShown's kind of a ragdoll command (after CoopLink::GoreKind's)
constexpr u8 kZombieEventImpulse = u8(CoopLink::GoreKind::HatEject) + 1;
constexpr u8 kZombieEventSound = 8;  // kPacketZombieShown's kind of a hit reaction's sound (coop.md 12.64)
constexpr u8 kZombieEventGone =
    7;  // kPacketZombieShown's kind of a zombie the host no longer has (destroyed: an explosive's blast, a decayed corpse)
constexpr u32 kHeadBone = 0x07C159A2;  // the Head bone's hash (ZombieHitReactions' kHead)
constexpr u32 kPafTypePush = 0x8000;  // a paf that pushes (ZombieHitReactions' kPafPush)
constexpr u32 kPafTypeMelee = 0x100000;  // a melee paf: no headshot multiplier (ZombieHitReactions' kPafMelee)
constexpr u32 kPafTypeBurn = 0x200;  // a burn tick (ZombieHitReactions' kPafBurn)
constexpr u32 kPafTypeExplosionBit = 12;  // an explosion's paf (ZombieHitReactions' kPafExplosionBit)
constexpr i32 kPredictedHitLevel =
    1;  // the hit effect's level a guest shows its own hit with (the host's combo grade is the host's)
constexpr u64 kPredictionGraceMilliseconds =
    300;  // over the round trip: how long a kill shown here waits for the host's word
constexpr f32 kHealthScale =
    10.0f;  // the states' health: tenths, rounded up (a prediction never calls a kill the host won't)
constexpr u32 kSoftColDeadBit = 8;  // a soft collision's custom bit of a dead body (BehaviourDeath's 0x10012CC0(8, 0))
constexpr u8 kZombieJammerOff = 8;
constexpr u8 kZombieActorVisible = 16;
constexpr u8 kZombieBodyVisible = 32;
constexpr u8 kZombieFullRagdoll = 128;
constexpr u8 kZombieCarrier = 64;
constexpr u8 kZombieDead = 4;  // a zombie's flags in the states: dead (its health out and not reviving)
constexpr u8 kZombieRagdoll = 2;  // a zombie's flags in the states: its ragdoll's bodies (some) limp or powered
constexpr u32 kRagdollRestPeriodTicks = 20;  // sleeping roots update once a second
constexpr size_t kRagdollSamples = 8;  // the guest keeps the last 8 streamed poses of a ragdoll
constexpr u64 kRagdollFreshMilliseconds = 1500;  // a streamed pose older than this is not followed
constexpr u32 kRagdollSteerSpanMilliseconds = 200;
constexpr f32 kCorpseFollowSeconds = 0.8f;
constexpr f32 kCorpseWakeDistance = 0.45f;  // displacement of the host, never local collision drift
constexpr f32 kRagdollRecoveryDistance = 3.0f;  // initial placement or a live zombie far out of reach
constexpr u8 kPacketThrownStates = 25;  // the host's thrown projectiles' places, to the guests: on the state channel
constexpr u8 kPacketThrow =
    24;  // a player's throw: to the host from a guest, to the guests from the host (its own and relayed), events
constexpr f32 kThrownCorrectDistance =
    0.3f;  // a guest's copy of a thrown projectile this far from the host's is put on the host's
constexpr u64 kThrownGoneMilliseconds = 1000;  // a guest's copy the host has stopped naming for this long is removed
constexpr u8 kPacketWorldPaf = 23;  // a hit the host's destructible took, to the guests: on the events channel
constexpr u8 kPacketWorldHit = 22;  // a guest's player's hit on a destructible, to the host: on the events channel
constexpr u8 kPacketExplosion = 21;  // an explosion the host started, to the guests: on the events channel
constexpr u8 kNoHitter = 0xFF;  // a destructible's hit that no player made
constexpr u8 kPacketJammer = 20;  // the radar jammer's teleport on the host, to the guests: on the events channel
constexpr u8 kPacketFinish =
    19;  // a guest's finishing blow's begin or end on a zombie, to the host: on the events channel
constexpr u8 kPacketEventStart = 28;  // an event the host started that takes every player, to the guests: events
constexpr u32 kNightmareChuteEvent = 0xD4900400;  // CineEVT_RTC_MNm__M01_Nightmare_Fall.obj
constexpr u32 kRavensChuteEvent = 0xA6D02BAE;  // CineEVT_RTC_MBrkLnRF__M08_RavensFlat.obj
constexpr bool chuteEvent(u32 key) { return key == kNightmareChuteEvent || key == kRavensChuteEvent; }
constexpr u32 kChurchPistol = 0x0A101F5A;
constexpr u32 kChurchBackpack = 0x53D030EA;
constexpr u32 kTowerEvacEvent = 0xA6D032A1;  // CineEVT_BK_FailedEvac_Continue.obj
constexpr f32 kChuteTogether = 1.5f;  // m: a player this near the chute's entry (flat) is in it already
constexpr u8 kPacketLadder = 18;  // a pull-down ladder the host unfolded, to the guests: on the events channel
constexpr u8 kCoopTagLadderUnfold = 1;  // the ladder's top callback's coop tag (Ladder::reset)
constexpr u8 kPacketBodySound = 16;  // a sound a player made, to be heard at its body: on the events channel, both ways
constexpr u8 kPacketBodyEvent = 15;  // what a player's body does with its weapon: on the events channel, both ways

constexpr i32 kGrabGenericHigh = 0x20;  // a zombie's grab pair's generic actions are 0x2000xx (ZombieGrabs.cpp)
constexpr i32 kThirdPersonKind = 2;  // the puppet kinds (PlayableActorPuppets.cpp): 1 first person, 2 third

struct BodyExtra {
    f32 clipPhase = -1.0f;
    u8 flags = 0;
    f32 pitch = 0;
    u16 weapon = 0;  // the weapon type in its hand, 0 none
    i16 thirdAction = -1;  // the action of its third-person puppet (a loot, the backpack's kneel...), -1 none
    f32 facing = 0;  // the yaw of its body (its puppet's sight), which the scanner's clips turn
    f32 scanAim =
        0;  // while it scans: the yaw of the scanner's sight (BehaviourScanner's aim_, the application's object's sight)
    u8 crouchDrop = 0;  // cm: how far its hips are down for the crouch (PlayableActor::crouchDropShown), 0 standing
    i16 grabAction =
        -1;  // the action of its first person in a zombie's grab (its paired action's, coop.md 12.72), -1 none
    MountedWeapon::Pose mount;
    u32 passage = 0;
    bool hasDose = false;
    u16 health = 0;  // its health in tenths (healthPacked): the zombies' punch-or-grab roll reads it (coop.md 12.72)
    u32 platform =
        0;  // kBodyRiding: the level object it stands on, and where that stood on its owner's machine with the pose
    f32 platformAt[3] = {};
};

// A body's or a zombie's shown place past its latest state, and the jump a late state would make eased out (ours, coop.md 12.68):
// shown between two states a little in the past, a body or zombie whose next state is late goes on at its last velocity for a while
// (kExtrapolateMostMilliseconds) instead of standing still and then leaping; when the state comes, the gap between where it was shown
// and where the states now put it is eased out (kCorrectionRate) instead of shown as a jump. A gap over kCorrectionMost is a move
// (a teleport, a fall) and is shown as it is
constexpr f64 kExtrapolateMostMilliseconds = 120.0;
constexpr f32 kExtrapolateSpeedMost = 9.0f;  // m/s: faster between the last two states is a jump, not carried on
constexpr f32 kCorrectionRate = 12.0f;  // per second
constexpr f32 kCorrectionMost = 1.0f;  // m
struct ShownCorrection {
    f32 offset[3] = {0, 0, 0};  // added to the place the states give
    f32 predicted[3] = {};  // uncorrected position carried forward last frame
    f64 at = 0;  // the time shown last frame
    u32 latest = 0;  // the latest state's time then
    bool ahead = false;  // ... and it was past it (carried on)
    bool known = false;
};

struct ZombieSample {
    u32 hostMilliseconds = 0;
    Pose pose;
    i32 action = kNoAction;
    i32 kitAction =
        -1;  // the clip its play picked (PuppetActions::kitAction), the speed it plays at and its plays (coop.md 12.68)
    f32 speed = 1.0f;
    u8 plays = 0;
    i16 category =
        0;  // its puppet's category (Puppet::categoryCurrent): what the finishing blow's offer reads (coop.md 12.23)
    bool canFinish = false;
    bool paired = false;
    u8 flags = 0;  // kZombieBurning: its effects' fire (CharacterVFX::burning)
    f32 health = 0.0f;  // the body's and the head's health (Actor::healthOf), for a guest's prediction of its own kill
    f32 headHealth = 0.0f;
};

// A guest's prediction of its own hits on a replica (coop.md 12.32): the damage sent and not yet in the host's states, and a kill
// it showed at once (the copy frozen in its pose, its head off for a headshot) until the host's states say dead or the wait runs out
struct HitPrediction {
    f32 pendingBody = 0.0f;  // damage sent on the body's health and the head's, not yet in a state
    f32 pendingHead = 0.0f;
    u64 pendingAt = 0;  // the session's ms of the last hit sent
    u64 killedAt = 0;  // the session's ms of the kill shown here (0: none)
    u64 bloodAt = 0;  // the session's ms of the last blood shown here (the host's echo of it is not shown again)
    i32 frozenAction = -1;  // the action stopped at the kill, and its play speed then
    f32 frozenSpeed = 1.0f;
    bool confirmed =
        false;  // the host's states said dead after the kill shown: the copy is shown at the host's newest state
};

// A zombie of the other machine's simulation: its id and the states the host sent
struct RagdollSample {
    bool dead = false;
    bool idle = false;
    u32 hostMilliseconds = 0;
    Gear::Vec3 root{};
    Quat rotation{};
};
struct RagdollTrack {
    std::deque<RagdollSample> samples;
    Gear::Vec3 hostAtRest{};
    f32 followTime = 0;
    bool placed = false;
    bool settled = false;
};
std::unordered_map<u32, RagdollTrack> g_ragdolls;  // a guest: by the zombie's key

struct Replica {
    OBJRef* objectRef = nullptr;
    bool listed = false;
    u32 corpseRetryAt = 0;
    u32 key = 0;
    u16 ordinal = 0;
    std::vector<ZombieSample> samples;
    HitPrediction prediction;
    ShownCorrection correction;  // the shown place's easing over a late state (coop.md 12.68)
    u32 pairedFloor = 0;  // never replay buffered pre-grab states after release
    u8 playsShown = 0;  // the host's plays the copy last played as (coop.md 12.68)
    bool playsKnown = false;
};

struct ZombieRef {
    AI_Spawner_Template* spawner = nullptr;
    BunnyActor* actor = nullptr;
    u32 key = 0;
    u16 ordinal = 0;
    ZombieLook look;  // the look it was made with (its spawner's last, or a horde's zombie's own)
    bool horde = false;  // a horde's zombie (coop.md 12.66): named by its own key, not its spawner's
};

void lootBusyPlayerGone(u8 player);  // (below: what a player gone was looting, freed)

coop::NoSession g_noSession;
coop::Session* g_session = &g_noSession;
coop::Lobby* g_lobby = nullptr;  // the menu's (CoopLink::lobbySet)

// The pauses (docs/after-finishing/coop.md 12.27): whose pause menu is open (the host's view of everyone; a guest knows its
// own), and whether the world is frozen because everyone's is
std::array<bool, coop::kMaxPlayers> g_paused{};
bool g_frozen = false;

// The pickups (coop.md 12.28). A copy made in game is numbered by the host (both sides keep it by that number); a placed one
// is its object's save key. `Runtime` is which of the two a pickup's id is.
struct PickupCopy {
    OBJ* object = nullptr;
    i32 type = 0, count = 0, max = -1;
    bool invisible = false;
};
std::unordered_map<u32, PickupCopy> g_pickups;
std::vector<u64> g_pickupsGone;  // (runtime << 32 | id): gone on this machine, this level
std::vector<u64> g_pickupsClaimed;  // a guest's claims sent, this level
u32 g_pickupSerial = 0;
bool g_pickupMaking = false;  // a copy being made from a message (not numbered or told again)
bool g_pickupsAsked = false;  // a guest asked the host for this level's pickups

// A guest whose session was on in this run: when it ends in game (the host closed it, the link was lost), back to the menu
bool g_wasGuest = false;

bool g_replaying = false;
f32 g_sendClock = 0;
f32 g_bodySendClock = 0;  // the players' poses' own (kBodySendPeriodSeconds)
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
struct AreaWait {
    u32 serial = 0;
    std::array<bool, coop::kMaxPlayers> waiting{};
    bool reported = false;
    bool released = false;
    std::chrono::steady_clock::time_point since{};
};
std::chrono::steady_clock::time_point g_sewerRequested{};
AreaWait g_areaWait;
AreaWait g_streamWait;
u32 g_streamState = 0;
u32 g_streamSerial = 0;

AreaWait waitForParty(u32 serial) {
    AreaWait wait;
    wait.serial = serial;
    // These peers cannot receive their starting save until this load finishes.
    const u32 joining = g_lobby ? g_lobby->pendingJoins() : 0;
    coop::Peer peer;
    for (int i = 0; i < g_session->peerCount(); ++i)
        if (g_session->peer(i, peer) && !peer.isHost && peer.playerId < wait.waiting.size() &&
            !(joining & (1u << peer.playerId)))
            wait.waiting[peer.playerId] = true;
    return wait;
}

bool partyReady(AreaWait& wait) {
    if (wait.since == std::chrono::steady_clock::time_point{}) wait.since = std::chrono::steady_clock::now();
    if (std::chrono::steady_clock::now() - wait.since > std::chrono::seconds(60)) {
        Gear::trace(Gear::Channel::CoopEvent, "coop load wait timed out serial=%u\n", wait.serial);
        return true;
    }
    if (!g_session->isHost()) return wait.released;
    coop::Peer peer;
    for (int i = 0; i < g_session->peerCount(); ++i)
        if (g_session->peer(i, peer) && peer.playerId < wait.waiting.size() && wait.waiting[peer.playerId])
            return false;
    return true;
}
bool g_spawnAtHost = false;
bool g_checkpointPending = false;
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
// The poses of each body as they came (its owner's sent time), and the time of its owner's it shows: a body is shown a little in the past,
// between two of them, so it moves every frame and not in the steps of the poses (30 a second)
struct PoseSample {
    u32 sent = 0;
    Pose pose;
    f32 scanAim =
        0;  // the look through the pad that came with it (BodyExtra::scanAim), shown between two as the place is
    f32 facing =
        0;  // ... and its body's yaw (BodyExtra::facing), the same (it led the look by the delay: coop.md 12.68)
    u32 platform = 0;  // ... and what it rode (BodyExtra::platform: shown on this machine's copy of it, coop.md 12.71)
    f32 platformAt[3] = {};
    f32 pitch = 0;
    bool scanning = false;
    i16 thirdAction = -1;
    f32 clipPhase = -1.0f;
    u16 weapon = 0;
};
std::array<std::deque<PoseSample>, coop::kMaxPlayers> g_poseSamples{};
std::array<f64, coop::kMaxPlayers> g_poseShownAt{};
std::array<ShownCorrection, coop::kMaxPlayers>
    g_poseCorrection{};  // each body's easing over a late pose (coop.md 12.68)
// The owner's clock against this machine's, from the poses' arrivals: the least of (arrival - sent) over the last ones is the offset plus
// the least delay of the way; the body is shown at this machine's time less that and its adaptive delay, so it moves with the time that
// passes here (a frame's step stood for it, and against the sends' milliseconds the body surged and stalled five times a second)
std::array<f64, coop::kMaxPlayers> g_poseOffset{};
constexpr f64 kPoseOffsetSlewPerSecond = 20.0;  // ms a second: how fast the offset in use follows a new least
std::array<Gear::Vec3, coop::kMaxPlayers> g_shownVelocity{};  // the shown velocity, smoothed (the gait reads it)
constexpr f32 kShownVelocityRate = 14.0f;  // per second
constexpr f32 kShownVelocityStill = 0.05f;  // m/s: slower is standing
std::array<BodyDelay, coop::kMaxPlayers> g_bodyDelay{};
constexpr f32 kBodyCutDistance = 0.5f;
constexpr size_t kPoseSamplesKept = 32;  // (half a second of poses)
constexpr f32 kFullTurn = 6.28318531f;  // rad
std::array<u32, coop::kMaxPlayers> g_remotePoseTime{};  // the sent time of the pose it came from

// Guest: the replicas by their entity, the host's clock against ours, the zombies shown at the last send tick
std::unordered_map<const Entity*, Replica> g_replicas;
struct ZombieHeard {
    u32 at = 0;
    bool seen = false;
};
std::unordered_map<u32, ZombieHeard> g_zombieHeard;
std::unordered_map<u32, u64> g_zombieMadeAt;  // a guest: when its spawner with this key was last asked for a zombie
std::unordered_map<u32, u32>
    g_zombieGoneAt;  // a guest: the host's time its zombie of this key went (older states make none)
std::vector<u32>
    g_zombiesNamed;  // the host: the keys its last states named (one gone from them is told, kZombieEventGone)
std::unordered_set<const Entity*>
    g_corpses;  // a guest: the replicas whose soft collision went as the host's death's (traced once)
std::unordered_map<u32, ZombieLook>
    g_zombieLooks;  // a guest: the look of the host's zombie of the spawner with this key
std::unordered_map<u32, const BunnyActor*>
    g_zombieLookSent;  // the host: the zombie whose look each spawner's was last sent for
// The hordes' zombies (coop.md 12.66): a horde's spawner makes many (EnemyInWave::spawn), so each has a key of its own, the host's,
// kept here with its spawner's key, its object and its look; a guest lists its copies under the host's key
struct HordeZombie {
    u32 key = 0;
    u32 spawnerKey = 0;
    OBJRef* ref = nullptr;
    ZombieLook look;
};
std::vector<HordeZombie> g_hordeZombies;
u32 g_hordeKeyNext = 0;  // the host: the next key tried for a horde's zombie
std::unordered_map<u32, u32>
    g_zombieSpawnerOf;  // a guest: the key of the spawner that makes the host's zombie of this key (a horde's is another)
struct DoorSent {
    i32 state = -1;
    f32 direction = 0;
    std::vector<u8> locks;  // per lock: on, enable, usedOnce
    std::string prompt;
    bool touched = false;  // it changed after it was first seen: a door worth naming again now and then
};
std::unordered_map<const Door*, DoorSent>
    g_doors;  // each machine: what its doors last were (the host's sends, the traces)
// guest: the jammer's teleport events heard, applied when the zombies' shown time reaches them (as her pose is)
struct JammerHeard {
    u32 hostMilliseconds = 0;
    u32 key = 0;
    u8 event = 0;
    Gear::Vec3 at{};
    i32 point = -1;
};
std::vector<JammerHeard> g_jammerHeard;
std::vector<u32>
    g_finishing;  // host: the zombies a guest's finishing blow holds (their keys, from its taken begin to its end)
std::vector<u32>
    g_laddersUnfolded;  // the host: the keys of the pull-down ladders it unfolded in this level (sent again now and then)
f32 g_doorClock = 0;
bool g_doorResendAll = false;  // this frame the host names every door that ever changed again
bool g_applying = false;
bool g_batchSeen = false;  // a guest: the host's states of this level have come
double g_clockOffset =
    0.0;  // local ms minus host ms in use: follows the least below smoothly (kPoseOffsetSlewPerSecond)
bool g_clockOffsetKnown = false;
u32 g_clockSampleAt = 0;
ShowDelay<90> g_zombieDelay{kShowDelayMilliseconds};
u32 g_sendTick = 0;
bool g_nightmareSkip = false;  // the host of a co-op new game: the Nightmare's play not begun yet (nightmareSkipStep)
u32 g_nightmareSkipFrames = 0;
constexpr u32 kNightmareSkipFrames = 2;
constexpr u32 kNightmareState =
    0xADD199BF;  // M00_Nightmare.wog (the New Game's first level, MainMenu's kNightmare)  // play frames before the load (the mission manager's update has run in play)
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

void doorPullReceive(u8 from, Reader& reader);  // (below, with the doors' forwards)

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

// The pose at `at` (the sender's ms) from samples in time order (each with its time given by `timeOf`): between the two round it, or
// past the latest carried on at the last two's velocity for kExtrapolateMostMilliseconds at most; `ahead` says it was carried on
template <typename Samples, typename TimeOf>
Pose poseAtTime(const Samples& samples, f64 at, TimeOf timeOf, bool& ahead) {
    ahead = false;
    if (samples.size() < 2) return samples.back().pose;

    const f64 latest = f64(timeOf(samples.back()));
    if (at > latest) {
        const auto& from = samples[samples.size() - 2];
        const auto& to = samples.back();
        const f64 span = latest - f64(timeOf(from));
        Pose pose = to.pose;
        if (span <= 0.0) return pose;

        f32 velocity[3];
        for (int i = 0; i < 3; i++) velocity[i] = (to.pose.position[i] - from.pose.position[i]) / f32(span);
        if (std::sqrt(velocity[0] * velocity[0] + velocity[1] * velocity[1]) * 1000.0f > kExtrapolateSpeedMost)
            return pose;

        const f32 past = f32(std::min(at - latest, kExtrapolateMostMilliseconds));
        for (int i = 0; i < 3; i++) pose.position[i] += velocity[i] * past;
        ahead = true;
        return pose;
    }

    size_t i = 0;
    while (i + 2 < samples.size() && f64(timeOf(samples[i + 1])) <= at) i++;
    const auto& from = samples[i];
    const auto& to = samples[i + 1];
    const f64 span = f64(timeOf(to)) - f64(timeOf(from));
    const f32 t = span > 0.0 ? f32(std::clamp((at - f64(timeOf(from))) / span, 0.0, 1.0)) : 1.0f;
    return poseBlend(from.pose, to.pose, t);
}

// The shown pose with its correction: when a new state came while the last frame's place was carried on, the gap between that place and
// where the states now put the same moment joins the correction, which is then eased out
template <typename Samples, typename TimeOf>
Pose poseCorrected(ShownCorrection& correction, const Samples& samples, f64 at, TimeOf timeOf, f32 dt) {
    bool ahead = false;
    Pose pose = poseAtTime(samples, at, timeOf, ahead);
    const u32 latest = timeOf(samples.back());
    if (correction.known && correction.ahead && latest != correction.latest) {
        bool wasAhead = false;
        const Pose was = poseAtTime(samples, correction.at, timeOf, wasAhead);
        for (int i = 0; i < 3; i++) correction.offset[i] += correction.predicted[i] - was.position[i];
    }
    if (ahead)
        for (int i = 0; i < 3; i++) correction.predicted[i] = pose.position[i];
    const f32 keep = std::exp(-kCorrectionRate * dt);
    f32 length = 0;
    for (int i = 0; i < 3; i++) {
        correction.offset[i] *= keep;
        length += correction.offset[i] * correction.offset[i];
    }
    if (std::sqrt(length) > kCorrectionMost)
        for (f32& v : correction.offset) v = 0;
    for (int i = 0; i < 3; i++) pose.position[i] += correction.offset[i];
    correction.at = at;
    correction.latest = latest;
    correction.ahead = ahead;
    correction.known = true;
    return pose;
}

// The zombies of the level's spawners, each named by its spawner's save key (the spawner is a placed object of the
// level, so the key is the same on every machine). A spawner has one zombie at a time (the hordes' are not counted);
// the entity manager's request queue is the id's source for the rest in C5 (docs/after-finishing/coop.md 12).
void zombiesCollect(std::vector<ZombieRef>& out) {
    std::unordered_map<u32, AI_Spawner_Template*> hordeSpawners;
    for (const AI_Spawner_Template* spawner : AI_Spawner_Template::allInstances()) {
        if (!spawner || !spawner->object) continue;
        // (a horde's spawner names none: its zombies are listed below, each by its own key)
        if (spawner->horde()) {
            if (!g_hordeZombies.empty())
                hordeSpawners[spawner->object->saveKeyGet()] = const_cast<AI_Spawner_Template*>(spawner);
            continue;
        }
        if (!spawner->zombieObject()) continue;

        // its live zombie, or its corpse (a death clears the spawner's actor, AI_Spawner_Template::spawnedGone, not its object's reference:
        // the corpse stays named until it decays, so the guests' copy falls, ragdolls and lies as the host's, coop.md 12.23)
        BunnyActor* bunny = spawner->zombie();
        if (!bunny) bunny = instanceOf<BunnyActor>(spawner->zombieObject());
        if (!bunny || !bunny->object) continue;

        out.push_back({const_cast<AI_Spawner_Template*>(spawner), bunny, spawner->object->saveKeyGet(), 0,
                       spawner->zombieLook()});
    }

    // ... the hordes' zombies, alive or lying (coop.md 12.66); one whose object went, or whose spawner did, is forgotten
    for (auto it = g_hordeZombies.begin(); it != g_hordeZombies.end();) {
        OBJ* made = it->ref ? g_AIFunctionTable->SCR_ObjRefResolve(it->ref) : nullptr;
        BunnyActor* bunny = made ? instanceOf<BunnyActor>(made) : nullptr;
        const auto spawner = hordeSpawners.find(it->spawnerKey);
        if (!bunny || !bunny->object || spawner == hordeSpawners.end()) {
            it = g_hordeZombies.erase(it);
            continue;
        }

        out.push_back({spawner->second, bunny, it->key, 0, it->look, true});
        ++it;
    }

    // ... and the previous survivor's zombie (no spawner of the level: coop.md 12.39)
    for (PlayerZombieSpawner* spawner : PlayerZombieSpawner::allInstances())
        if (BunnyActor* bunny = spawner ? spawner->zombie() : nullptr; bunny && bunny->object) {
            out.push_back({nullptr, bunny, kPlayerZombieKey, 0, {}});
            break;
        }
}

// The previous survivor's zombie's spawners: its zombie removed (they make it again from the next record)
void playerZombieRemove() {
    for (PlayerZombieSpawner* spawner : PlayerZombieSpawner::allInstances())
        if (spawner) spawner->reset();
}

// A guest's copy removed: a spawner's through it (0x1023CCF0), a horde's zombie's object as that does (OBJ_DestroyRequest)
void zombieCopyRemove(const ZombieRef& zombie) {
    // An explosion can remove the actor before a dead snapshot gets sent.
    if (zombie.actor && zombie.actor->explosive())
        if (auto* body = dynamic_cast<BunnyPuppet*>(zombie.actor->body())) body->gasLeakSet(false);
    if (zombie.horde) {
        if (zombie.actor && zombie.actor->object) g_AIFunctionTable->OBJ_DestroyRequest(zombie.actor->object);
        std::erase_if(g_hordeZombies, [&](const HordeZombie& made) { return made.key == zombie.key; });
    } else if (zombie.spawner) {
        zombie.spawner->zombieRemove();
    } else {
        playerZombieRemove();
    }
}

void extraWrite(Writer& packet, const BodyExtra& extra) {
    packet.u8v(extra.flags);
    packet.raw(&extra.pitch, sizeof extra.pitch);
    packet.u16v(extra.weapon);
    packet.u16v(u16(extra.thirdAction));
    packet.raw(&extra.facing, sizeof extra.facing);
    packet.raw(&extra.scanAim, sizeof extra.scanAim);
    packet.u8v(extra.crouchDrop);
    packet.u16v(u16(extra.grabAction));
    packet.u16v(extra.health);
    packet.u8v((extra.hasDose ? 1 : 0) | (extra.mount.key ? 2 : 0) | (extra.clipPhase >= 0 ? 4 : 0) |
               (extra.passage ? 8 : 0));
    if (extra.passage) packet.u32v(extra.passage);
    if (extra.clipPhase >= 0) packet.u8v(u8(std::lround(extra.clipPhase * 255.0f)));
    if (extra.mount.key) {
        packet.u32v(extra.mount.key);
        packet.raw(&extra.mount.root, sizeof extra.mount.root);
        packet.raw(&extra.mount.barrel, sizeof extra.mount.barrel);
        packet.i32v(extra.mount.ammo);
        packet.u8v(extra.mount.firing);
        packet.u8v(extra.mount.reload);
    }
    if (extra.flags & kBodyRiding) {
        packet.u32v(extra.platform);
        packet.raw(extra.platformAt, sizeof extra.platformAt);
    }
}

BodyExtra extraRead(Reader& reader) {
    BodyExtra extra;
    extra.flags = reader.u8v();
    reader.read(&extra.pitch, sizeof extra.pitch);
    extra.weapon = reader.u16v();
    extra.thirdAction = i16(reader.u16v());
    reader.read(&extra.facing, sizeof extra.facing);
    reader.read(&extra.scanAim, sizeof extra.scanAim);
    extra.crouchDrop = reader.u8v();
    extra.grabAction = i16(reader.u16v());
    extra.health = reader.u16v();
    const u8 equipment = reader.u8v();
    if (equipment & 8) extra.passage = reader.u32v();
    extra.clipPhase = (equipment & 4) ? f32(reader.u8v()) / 255.0f : -1.0f;
    extra.hasDose = (equipment & 1) != 0;
    extra.mount = {};
    if (equipment & 2) {
        extra.mount.key = reader.u32v();
        reader.read(&extra.mount.root, sizeof extra.mount.root);
        reader.read(&extra.mount.barrel, sizeof extra.mount.barrel);
        extra.mount.ammo = reader.i32v();
        extra.mount.firing = reader.u8v() != 0;
        extra.mount.reload = reader.u8v() != 0;
    }
    if (extra.flags & kBodyRiding) {
        extra.platform = reader.u32v();
        reader.read(extra.platformAt, sizeof extra.platformAt);
    }
    return extra;
}

// The moving level object this machine's own player stands on, if any (coop.md 12.71)
void ridingOf(const PlayableActor& actor, BodyExtra& extra) {
    static u32 lastKey = 0;
    static Gear::Vec3 lastAt{};
    static f32 heightOver = 0;  // the player's height over it when last on it
    static i64 movedAt = -1;
    static bool wasRiding = false;
    const HumanPuppet* body = actor.puppet();
    MDF* dyn = body ? body->dyn() : nullptr;
    OBJ* ground = nullptr;
    if (dyn && g_AIFunctionTable->DYN_HasGroundReport(dyn) != 0)
        if (MDF* cob = reinterpret_cast<MDF*>(g_AIFunctionTable->DYN_ReportGetI(dyn, 0, kGroundReports, kReportCob)))
            ground = g_AIFunctionTable->MDF_OwnerGet(cob);
    u32 key = ground ? ground->saveKeyGet() : 0;
    const i64 now = i64(g_session->timeMilliseconds());
    const Gear::Vec3 own = actor.object ? actor.object->posGet() : Gear::Vec3{};
    // (no ground report under it, as on a car that rises under it: still on the last one while it keeps its height over it and
    // stands within its reach)
    if (!key && lastKey) {
        ground = g_AIFunctionTable->OBJ_IsLoaded(lastKey);
        const Gear::Vec3 at = ground ? ground->posGet() : Gear::Vec3{};
        const f32 dx = own.x - at.x, dy = own.y - at.y;
        if (ground && std::fabs(own.z - at.z - heightOver) < kRidingHeightKept &&
            dx * dx + dy * dy < kRidingReach * kRidingReach)
            key = lastKey;
    }
    if (!key || !ground || !actor.alive()) {
        lastKey = 0;
        if (wasRiding) Gear::trace(Gear::Channel::Coop, "coop own riding=0 key=00000000\n");
        wasRiding = false;
        return;
    }

    const Gear::Vec3 at = ground->posGet();
    if (key == u32(ground->saveKeyGet())) heightOver = own.z - at.z;
    const f32 moved = std::fabs(at.x - lastAt.x) + std::fabs(at.y - lastAt.y) + std::fabs(at.z - lastAt.z);
    if (key != lastKey)
        movedAt = -1;
    else if (moved > kRidingMoved)
        movedAt = now;
    const bool riding = movedAt >= 0 && now - movedAt < kRidingKeptMilliseconds;
    if (riding != wasRiding) {
        wasRiding = riding;
        Gear::trace(Gear::Channel::Coop, "coop own riding=%d key=%08X z=%.3f\n", riding ? 1 : 0, key, double(at.z));
    }
    lastKey = key;
    lastAt = at;
    if (!riding) return;

    extra.flags |= kBodyRiding;
    extra.platform = key;
    extra.platformAt[0] = at.x;
    extra.platformAt[1] = at.y;
    extra.platformAt[2] = at.z;
}

// A health sent in tenths, rounded up (kHealthScale)
u16 healthPacked(f32 health) { return u16(std::clamp(std::ceil(health * kHealthScale), 0.0f, 65535.0f)); }

// What this machine's own player shows of itself to the others
BodyExtra extraOf(const PlayableActor& actor) {
    BodyExtra extra;
    if (!actor.alive()) extra.flags |= kBodyDead;
    extra.health = healthPacked(actor.healthOf(false));
    extra.hasDose = BehaviourGrab::coopHasDose();
    if (actor.alive()) {
        if (const BehaviourRecord* record = actor.behaviours().first(kBehaviourMountedWeapon)) {
            const auto* mounted = dynamic_cast<const BehaviourMountedWeapon*>(record->behaviour.get());
            if (mounted && mounted->mountedGun()) extra.mount = mounted->mountedGun()->pose();
        }
    }
    if (actor.flashLightOn()) extra.flags |= kBodyTorchOn;
    if (actor.aimingShown()) extra.flags |= kBodyAiming;
    // BehaviourScanner sets scannerRaised before it even starts waiting for the weapon.
    const bool lowering = actor.scannerRaised() && actor.puppet() && !actor.loweredOrNone();
    if (actor.scannerRaised() && !lowering) extra.flags |= kBodyScanning;
    if (actor.flashLightHighBeam()) extra.flags |= kBodyHighBeam;
    // BehaviourDeepWater stays active through the entire put-away. Send the
    // falling edge when the owner starts Backpack_Lift_TakeIn, not at exit.
    constexpr i32 kLiftTakeIn = 123;
    const bool water = actor.deepWaterShown() && actor.puppet();
    const bool waterLower = water && !actor.loweredOrNone();
    if (water && !waterLower && actor.puppet()->actions().action() != kLiftTakeIn) extra.flags |= kBodyDeepWater;
    if (actor.runningShown()) extra.flags |= kBodyRunning;
    extra.weapon = u16(actor.weaponTypeShown());
    // The scope switches puppets for the local camera. Its aim and release
    // are weapon actions, not full-body interactions on the remote survivor.
    const DRCManager* display = DRCManager::instance();
    const auto* held = actor.weaponInUse();
    const bool optic = held && (held->weaponType() == 4 || held->weaponType() == 0x12);
    const bool scoped = optic && display && display->current() == DRCManager::kSniper;
    const bool scopeExit = optic && actor.puppet() && actor.puppet()->kind() == kThirdPersonKind &&
                           actor.puppet()->actions().action() == 48;
    if (actor.alive() && (scoped || scopeExit)) extra.weapon = u16(held->weaponType());
    if (auto* area = actor.crouchAreaIn(); area && area->object && actor.alive())
        extra.passage = area->object->saveKeyGet();
    extra.crouchDrop = u8(std::clamp(std::lround(actor.crouchDropShown() * 100.0f), 0L, 255L));
    ridingOf(actor, extra);
    static u8 lastFlags = 0xFF;
    static u16 lastWeapon = 0xFFFF;
    if (extra.flags != lastFlags || extra.weapon != lastWeapon) {
        lastFlags = extra.flags;
        lastWeapon = extra.weapon;
        Gear::trace(Gear::Channel::Coop, "coop own flags=%u weapon=%u\n", unsigned(extra.flags),
                    unsigned(extra.weapon));
    }
    if (const HumanPuppet* body = actor.puppet()) {
        extra.pitch = body->pitch();
        const Gear::Vec3 facing = body->object->sightGet();
        extra.facing = std::atan2(facing.y, facing.x);
        // Both pad views rotate separately from the survivor. Send their
        // actual sight so the spine can turn while the feet stay planted.
        extra.scanAim = extra.facing;
        if ((extra.flags & kBodyScanning) || scoped) {
            const auto app = scoped ? DRCManager::kSniper : DRCManager::kAim;
            const auto* application = display ? dynamic_cast<const APPAim*>(display->applicationAt(app)) : nullptr;
            Gear::Vec3 aim = facing;
            if (application && application->object) {
                const auto& view = application->viewMatrix();
                if (std::hypot(view.m[4], view.m[5]) > 1e-4f) aim = {view.m[4], view.m[5], view.m[6]};
            }
            extra.scanAim = std::atan2(aim.y, aim.x);
            // ... and its pitch too: the look the third-person body's aiming IK bends its spine toward (coop.md 12.35)
            extra.pitch = std::asin(std::clamp(aim.z, -1.0f, 1.0f));
        }
        // Slides and vaults both play Weapon_TakeIn at 1.5x before traversal.
        const bool obstacle = actor.isRunning(kBehaviourObstacle);
        const bool vault = obstacle && PlayableActor::RemoteBodyShown::vaultAction(body->actions().action());
        const bool approaching =
            (obstacle && !vault) || (actor.isRunning(kBehaviourSlide) &&
                                     body->actions().action() != PlayableActor::RemoteBodyShown::kSlideUnder);
        // The cinematic's third-person sleep and the first-person get-up
        // share slot 500. Only the get-up carries the first-person clip phase.
        if (actor.alive() && body->kind() != kThirdPersonKind && actor.isRunning(kBehaviourPlayerAction) &&
            body->actions().action() == PlayableActor::RemoteBodyShown::kBedAction) {
            extra.thirdAction = PlayableActor::RemoteBodyShown::kBedAction;
            extra.clipPhase = std::clamp(body->actions().nodeRatio(extra.thirdAction), 0.0f, 1.0f);
        } else if (lowering)
            extra.thirdAction = PlayableActor::RemoteBodyShown::kLowerForScanner;
        else if (actor.alive() && actor.isRunning(kBehaviourLadder)) {
            const i32 action = body->actions().action();
            if (PlayableActor::RemoteBodyShown::ladderAction(action)) {
                extra.thirdAction = i16(action);
                extra.clipPhase = std::clamp(body->actions().nodeRatio(action), 0.0f, 1.0f);
            } else if (actor.lowerPending() || actor.lowering())
                extra.thirdAction = PlayableActor::RemoteBodyShown::kLowerForLadder;
        } else if (waterLower || (approaching && (actor.lowerPending() || actor.lowering())))
            extra.thirdAction = PlayableActor::RemoteBodyShown::kLowerForTraversal;
        else if (actor.alive() && (scoped || scopeExit) && !extra.mount.key && !vault)
            extra.thirdAction = scoped && actor.aimingShown() ? PlayableActor::RemoteBodyShown::kScopedAim : -1;
        else if (actor.alive() && (body->kind() == kThirdPersonKind || extra.mount.key || vault))
            extra.thirdAction = i16(body->actions().action());

        // ... and a zombie's grab, the first person's paired action (a pair's generic, 0x2000xx: BehaviourGrab::pair): the other machines'
        // body plays that one whole (coop.md 12.72)
        if (actor.alive() && body->kind() != kThirdPersonKind && (body->actions().generic() >> 16) == kGrabGenericHigh)
            extra.grabAction = i16(body->actions().action());

        static i16 lastSent = -2;
        if (extra.thirdAction != lastSent) {
            lastSent = extra.thirdAction;
            Gear::trace(Gear::Channel::Coop, "coop own third-person action=%d\n", int(extra.thirdAction));
        }
        static i16 lastGrab = -2;
        if (extra.grabAction != lastGrab) {
            lastGrab = extra.grabAction;
            Gear::trace(Gear::Channel::Coop, "coop own grab action=%d generic=%X\n", int(extra.grabAction),
                        unsigned(body->actions().generic()));
        }
    }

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

// The look this machine's own player tells (once per change, for the checks)
void ownLookTrace(const PlayableActor& actor) {
    static Shape_Manager::SpawnData last;
    static i32 lastFamily = -1, lastOutfit = -1;
    const Shape_Manager::SpawnData& look = actor.survivorLook();
    if (lastFamily == actor.survivorFamily() && lastOutfit == actor.survivorOutfit() && last.shape == look.shape &&
        last.head == look.head && last.skinSet == look.skinSet && last.skinColor == look.skinColor &&
        last.upBodyMat == look.upBodyMat && last.upBodyColor == look.upBodyColor &&
        last.lowBodyMat == look.lowBodyMat && last.lowBodyColor == look.lowBodyColor &&
        last.accessory == look.accessory && last.hasHat == look.hasHat)
        return;

    last = look;
    lastFamily = actor.survivorFamily();
    lastOutfit = actor.survivorOutfit();
    Gear::trace(Gear::Channel::Coop,
                "coop own look family=%d outfit=%d shape=%d head=%d skin=%d,%d body=%d,%d,%d,%d acc=%d hat=%d\n",
                lastFamily, lastOutfit, look.shape, look.head, look.skinSet, look.skinColor, look.upBodyMat,
                look.upBodyColor, look.lowBodyMat, look.lowBodyColor, look.accessory, look.hasHat ? 1 : 0);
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


// What each player's survivor is (for the session's kits: ours, docs/after-finishing/coop.md 12.19)
struct SurvivorIdentity {
    bool known = false;
    i32 index = -1;
    i32 family = 0;
    i32 kind = 0;
    i32 voice = -1;
};

std::array<SurvivorIdentity, coop::kMaxPlayers> g_survivors{};
bool g_survivorOwnDone = false;
std::chrono::steady_clock::time_point
    g_survivorStarted{};  // when the step first ran (the wall clock: the others load in real time)
u64 g_survivorSentAt = 0;
std::vector<i32> g_loadedFamilies;
std::vector<coop::Message> g_deferred;  // what the step read that is not its own: the link's update handles it next
constexpr i64 kSurvivorWaitMilliseconds = 25000;
constexpr u64 kSurvivorResendMilliseconds = 1000;
constexpr int kSurvivorWaitSleepMilliseconds = 5;

void survivorWrite(Writer& packet, u8 player, const SurvivorIdentity& who) {
    packet.u8v(kPacketSurvivor);
    packet.u8v(player);
    packet.i32v(who.index);
    packet.i32v(who.family);
    packet.i32v(who.kind);
    packet.i32v(who.voice);
}

void survivorSend() {
    const u8 me = g_session->localPlayerId();
    if (me >= coop::kMaxPlayers) return;

    Writer packet;
    survivorWrite(packet, me, g_survivors[me]);
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    g_survivorSentAt = g_session->timeMilliseconds();
}

void survivorReceive(Reader& reader) {
    const u8 player = reader.u8v();
    SurvivorIdentity who;
    who.index = reader.i32v();
    who.family = reader.i32v();
    who.kind = reader.i32v();
    who.voice = reader.i32v();
    who.known = !reader.bad;
    if (!who.known || player >= coop::kMaxPlayers || player == g_session->localPlayerId()) return;

    const auto& old = g_survivors[player];
    const bool fresh = !old.known || old.index != who.index || old.kind != who.kind || old.voice != who.voice;
    g_survivors[player] = who;
    if (fresh)
        Gear::trace(Gear::Channel::Coop, "coop survivor of player %u: entry=%d family=%d template=%d voice=%d\n",
                    unsigned(player), who.index, who.family, who.kind, who.voice);
    // The host names every player's to the others (a guest knows the other guests' through it)
    if (g_session->isHost()) {
        Writer packet;
        survivorWrite(packet, player, who);
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    }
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
        const bool same =
            stored.family == parsed.family && stored.outfit == parsed.outfit &&
            stored.look.shape == parsed.look.shape && stored.look.head == parsed.look.head &&
            stored.look.skinSet == parsed.look.skinSet && stored.look.skinColor == parsed.look.skinColor &&
            stored.look.upBodyMat == parsed.look.upBodyMat && stored.look.upBodyColor == parsed.look.upBodyColor &&
            stored.look.lowBodyMat == parsed.look.lowBodyMat && stored.look.lowBodyColor == parsed.look.lowBodyColor &&
            stored.look.accessory == parsed.look.accessory && stored.look.hasHat == parsed.look.hasHat;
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
bool remoteBodyEnsure(PlayerManager& players, u8 slot, const Pose& pose) {
    if (g_remoteSeen[slot]) return true;
    PlayableActor* actor = players.remotePlayerMake(slot);
    if (!actor) return false;

    // The template can be in a different room. Place the actor before any queries this frame,
    // even if more poses arrive before the first after-physics placement.
    poseApply(actor->object, pose);

    g_remoteSeen[slot] = true;
    g_remoteLook[slot].applied = false;
    Gear::trace(Gear::Channel::Coop,
                g_session->isHost() ? "coop host body made for player %u\n" : "coop guest body made for slot %u\n",
                unsigned(slot));

    return true;
}

void motionReset(u8 slot) {
    g_remoteSpeed[slot] = 0;
    g_remoteVelocity[slot] = {};
    g_remotePoseTime[slot] = 0;
    g_poseSamples[slot].clear();
    g_poseShownAt[slot] = 0;
    g_poseCorrection[slot] = {};
    g_bodyDelay[slot] = {};
    g_shownVelocity[slot] = {};
}

bool remotePoseUpdate(u8 slot, const Pose& pose, const BodyExtra& extra, u32 sentMilliseconds) {
    auto& samples = g_poseSamples[slot];
    const u64 now = g_session->timeMilliseconds();
    if (!samples.empty() && sentMilliseconds <= samples.back().sent) {
        // Don't rewind aim, animation or velocity on reordered packets. A newly
        // connected owner of a relayed slot can restart its clock before timeout.
        if (now < g_remoteHeard[slot] + kClockResetMilliseconds) return false;
        motionReset(slot);
    }
    g_remoteHeard[slot] = now;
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
        if (jumped) {
            g_poseSamples[slot].clear();  // (a jump is shown at once)
            g_shownVelocity[slot] = {};
            g_remoteVelocity[slot] = {};
            g_remoteSpeed[slot] = 0;
            g_poseCorrection[slot] = ShownCorrection{};
        }
    }

    const f64 offset = f64(now) - f64(sentMilliseconds);
    // The first pose may have waited through a level load. Use the least delayed arrival
    // during warmup, then let replicaPlace adjust the clock gradually during play.
    BodyDelay& delay = g_bodyDelay[slot];
    delay.arrive(offset, kBodySendPeriodSeconds * 1000.0, 6.0);
    if (delay.count <= kShowDelayFewest) g_poseOffset[slot] = delay.least;
    g_remoteExtra[slot] = extra;
    // A spawn or teleport is shown immediately, without interpolating across the discontinuity.
    if (samples.empty()) g_poseShownAt[slot] = sentMilliseconds;
    samples.push_back({sentMilliseconds, pose, extra.scanAim, extra.facing, extra.platform});
    samples.back().pitch = extra.pitch;
    samples.back().scanning = (extra.flags & kBodyScanning) != 0;
    samples.back().thirdAction = extra.thirdAction;
    samples.back().clipPhase = extra.clipPhase;
    samples.back().weapon = extra.weapon;
    std::copy(std::begin(extra.platformAt), std::end(extra.platformAt), samples.back().platformAt);
    while (samples.size() > kPoseSamplesKept) samples.pop_front();

    g_remotePoseTime[slot] = sentMilliseconds;
    g_remotePose[slot] = pose;
    return true;
}

void remoteBodyRemove(PlayerManager& players, u8 slot) {
    players.remotePlayerRemove(slot);
    g_remoteLook[slot] = RemoteLook{};
    CoopLink::bodyGone(slot);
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

        g_survivors[id] = {};
        remoteBodyRemove(*players, id);
        lootBusyPlayerGone(id);  // (what it was looting, freed: coop.md 12.54)
        Gear::trace(Gear::Channel::CoopEvent, "coop host body removed for player %u\n", unsigned(id));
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
    if (!remoteBodyEnsure(*players, from, pose)) return;

    // The body as it stands now: where the last pose put it (it is placed after each frame's physics)
    const Player* remote = players->player(from);
    const Gear::Vec3 body = remote && remote->actor ? remote->actor->object->posGet() : Gear::Vec3{};

    if (!remotePoseUpdate(from, pose, extra, sentMilliseconds)) return;
    remoteLookApply(from);  // (the look may have come before the body)
    // the other guests have it at once, with its owner's time (passed on at the host's own sends it waited for one, and was shown
    // stamped with the host's time: a third player's view of this guest stuttered; ours, coop.md 12.68)
    if (g_session->peerCount() > 1) {
        Writer packet;
        packet.bytes.reserve(96);
        packet.u8v(kPacketBodies);
        packet.u32v(g_hostArea.serial);
        packet.u8v(1);
        packet.u8v(from);
        packet.u32v(sentMilliseconds);
        packet.pose(pose);
        extraWrite(packet, extra);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::State, packet.bytes.data(), packet.bytes.size(), false);
        }
    }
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
    packet.bytes.reserve(96);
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
        ownLookTrace(*actor);
        lookWrite(look, actor->survivorFamily(), actor->survivorOutfit(), actor->survivorLook());
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, look.bytes.data(), look.bytes.size(), true);
    }
}

// ---- the host's players to the guests ----

// The host's bodies as they stand, its own player's first: one packet a period, each guest filtering its own out
void bodiesSend() {
    PlayerManager* players = PlayerManager::instance();
    PlayableActor* actor = players ? players->actor() : nullptr;

    // (the host's own body; a guest's is passed on as it comes, with its owner's time: playerPoseReceive, coop.md 12.68)
    if (!actor || !actor->object || !players->spawned()) return;

    Writer packet;
    packet.bytes.reserve(96);
    packet.u8v(kPacketBodies);
    packet.u32v(g_hostArea.serial);
    packet.u8v(1);
    packet.u8v(coop::kHostPlayerId);
    const MusicManager* music = MusicManager::instance();
    packet.i32v(music ? music->levelCue() : -1);
    packet.u32v(u32(g_session->timeMilliseconds()));
    packet.pose(poseOf(actor->object));
    extraWrite(packet, extraOf(*actor));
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
    if (actor) {
        ownLookTrace(*actor);
        lookSend(coop::kHostPlayerId, actor->survivorFamily(), actor->survivorOutfit(), actor->survivorLook());
    }
    for (u8 id = 1; id < coop::kMaxPlayers; id++)
        if (g_remoteLook[id].known)
            lookSend(id, g_remoteLook[id].family, g_remoteLook[id].outfit, g_remoteLook[id].look);
}

void bodiesReceive(Reader& reader) {
    const u32 serial = reader.u32v();
    const u8 count = reader.u8v();
    PlayerManager* players = PlayerManager::instance();
    const u8 own = g_session->localPlayerId();
    for (u8 i = 0; i < count && !reader.bad; i++) {
        const u8 id = reader.u8v();
        const i32 cue = id == coop::kHostPlayerId ? reader.i32v() : -1;
        // (each body's own owner's time: the host's own, or a guest's as it sent it; each slot follows its own clock's offset)
        const u32 sentMilliseconds = reader.u32v();
        const Pose pose = reader.pose();
        const BodyExtra extra = extraRead(reader);
        if (reader.bad || id == own || id >= coop::kMaxPlayers) continue;
        if (!players || !players->actor() || !players->spawned()) continue;  // not in play yet

        const u8 slot = slotOf(id);
        if (slot == PlayerManager::kLocalSlot || !remoteBodyEnsure(*players, slot, pose)) continue;
        if (!remotePoseUpdate(slot, pose, extra, sentMilliseconds)) continue;

        // Only the host's snapshot carries music for the current area.
        if (cue >= 0 && serial == g_areaApplied && GameFlow::instance() &&
            GameFlow::instance()->current() == GameFlow::kPlay) {
            if (MusicManager* music = MusicManager::instance()) music->followLevelCue(cue);
        }

        // A live join uses the first playable host pose in the loaded area, never a pose
        // queued during a transition. A normal continue keeps its bed spawn.
        if (g_spawnAtHost && id == coop::kHostPlayerId && serial == g_areaApplied && !(extra.flags & kBodyDead) &&
            GameFlow::instance() && GameFlow::instance()->current() == GameFlow::kPlay) {
            Gear::Mat4 at = Gear::Mat4::identity();
            for (int axis = 0; axis < 3; ++axis) at.at(axis, 3) = pose.position[axis];
            at.at(0, 1) = std::cos(extra.facing);
            at.at(1, 1) = std::sin(extra.facing);
            players->teleport(at);
            g_spawnAtHost = false;
            Gear::trace(Gear::Channel::CoopEvent, "coop joined at host serial=%u\n", serial);
        }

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
        Gear::trace(Gear::Channel::CoopEvent, "coop guest body removed for slot %u\n", unsigned(slot));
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

    // The weapon the event is about is the one in hand (the pose's may be a packet behind); the blood, the breath and the anxious voice
    // are about no weapon
    using Event = PlayableActor::RemoteBodyEvent;
    const auto kind = Event(event.event);
    const bool weaponless =
        kind == Event::Blood || kind == Event::Breath || kind == Event::Anxious || kind == Event::Mash;
    if (!weaponless && i32(event.weapon) != actor->remoteWeaponAsked()) actor->remoteWeaponSet(i32(event.weapon));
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

constexpr u8 kSoundStopped = 2;  // a body sound's kind: its owner stopped the item's sound (coop.md 12.67)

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

// A sound signal of a player's active puppet (Puppet::signalsPlay: its voice's yells and breaths, its reload's and its blows' sounds),
// heard at its body on the other machines (coop.md 12.56): `flags` 1 a start (else the held one's stop), 2 a held one
struct SignalSound {
    u8 flags = 0;
    i32 item = 0;
    i32 rank = 0;
    u32 bank = 0;
};

void signalSoundWrite(Writer& packet, u8 id, const SignalSound& sound) {
    packet.u8v(kPacketSignalSound);
    packet.u8v(id);
    packet.u8v(sound.flags);
    packet.i32v(sound.item);
    packet.i32v(sound.rank);
    packet.u32v(sound.bank);
}

void signalSoundReceive(u8 from, Reader& reader) {
    const u8 id = reader.u8v();
    SignalSound sound;
    sound.flags = reader.u8v();
    sound.item = reader.i32v();
    sound.rank = reader.i32v();
    sound.bank = reader.u32v();
    if (reader.bad) return;

    const u8 player = g_session->isHost() ? from : id;
    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

        Writer relay;
        signalSoundWrite(relay, player, sound);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }

    PlayerManager* players = PlayerManager::instance();
    if (!players || player == g_session->localPlayerId() || player >= coop::kMaxPlayers) return;
    const u8 slot = slotOf(player);
    if (slot == PlayerManager::kLocalSlot || !g_remoteSeen[slot]) return;
    const Player* remote = players->player(slot);
    PlayableActor* actor = remote ? remote->actor : nullptr;
    if (!actor || !actor->remoteBody()) return;

    Gear::trace(Gear::Channel::Coop, "coop body signal of=%u start=%d held=%d item=%d rank=%d\n", unsigned(player),
                (sound.flags & 1) ? 1 : 0, (sound.flags & 2) ? 1 : 0, sound.item, sound.rank);
    actor->remoteSignalSound((sound.flags & 1) != 0, (sound.flags & 2) != 0, sound.item, sound.rank, sound.bank);
}

// A shot's impacts (coop.md 12.58): each record its kind (0 the environment or what isn't a zombie, 1 a zombie by its key), where, the
// normal, the material, the distance, the order and, for a zombie, the body part; `lone` a blow's miss, shown at once
std::array<std::vector<WeaponPafRecord>, coop::kMaxPlayers>
    g_shotImpacts;  // by slot, until the shot's event takes them
std::array<bool, coop::kMaxPlayers> g_shotImpactsHeld{};
constexpr size_t kMaxImpactRecords = 64;

void impactsWrite(Writer& packet, u8 id, bool lone, i32 weaponType, const std::vector<WeaponPafRecord>& records) {
    std::vector<ZombieRef> zombies;
    for (const WeaponPafRecord& record : records)
        if (record.entity) {
            zombiesCollect(zombies);
            break;
        }

    packet.u8v(kPacketImpacts);
    packet.u8v(id);
    packet.u8v(lone ? 1 : 0);
    packet.i32v(weaponType);
    const size_t count = std::min(records.size(), kMaxImpactRecords);
    packet.u8v(u8(count));
    for (size_t r = 0; r < count; r++) {
        const WeaponPafRecord& record = records[r];
        u32 key = 0;
        for (const ZombieRef& zombie : zombies)
            if (record.entity && static_cast<Entity*>(zombie.actor) == record.entity) key = zombie.key;
        packet.u8v(key ? 1 : 0);
        packet.u32v(key);
        packet.raw(&record.position, sizeof record.position);
        packet.raw(&record.normal, sizeof record.normal);
        packet.u32v(record.material);
        packet.raw(&record.distance, sizeof record.distance);
        packet.i32v(record.order);
        packet.raw(&record.part, sizeof record.part);
    }
}

void impactsSendOut(bool lone, i32 weaponType, const std::vector<WeaponPafRecord>& records) {
    if (!g_session->active()) return;
    Writer packet;
    impactsWrite(packet, g_session->localPlayerId(), lone, weaponType, records);
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

void impactsReceive(u8 from, Reader& reader) {
    const u8 id = reader.u8v();
    const bool lone = reader.u8v() != 0;
    const i32 weaponType = reader.i32v();
    const u8 count = reader.u8v();
    if (reader.bad || count > kMaxImpactRecords) return;

    std::vector<ZombieRef> zombies;
    std::vector<WeaponPafRecord> records;
    for (u8 r = 0; r < count; r++) {
        WeaponPafRecord record;
        const bool zombie = reader.u8v() != 0;
        const u32 key = reader.u32v();
        reader.read(&record.position, sizeof record.position);
        reader.read(&record.normal, sizeof record.normal);
        record.material = reader.u32v();
        reader.read(&record.distance, sizeof record.distance);
        record.order = reader.i32v();
        reader.read(&record.part, sizeof record.part);
        if (reader.bad) return;
        if (zombie) {
            // its zombie here, at the shooter's point (a zombie not known here: the impact without it)
            if (zombies.empty()) zombiesCollect(zombies);
            for (const ZombieRef& found : zombies)
                if (found.key == key && found.actor && found.actor->object) {
                    record.entity = found.actor;
                    record.objectRef = g_AIFunctionTable->OBJ_ObjRefGet(found.actor->object);
                }
        }
        records.push_back(record);
    }

    const u8 player = g_session->isHost() ? from : id;
    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;
        // (relayed as heard: the records' zombies by their keys)
        Writer relay;
        relay.u8v(kPacketImpacts);
        relay.u8v(player);
        const size_t head = 2;  // (the kind and the sender's id, written again)
        relay.bytes.insert(relay.bytes.end(), reader.bytes.begin() + i64(head), reader.bytes.end());
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }
    if (player == g_session->localPlayerId() || player >= coop::kMaxPlayers) return;

    if (lone) {
        if (SFXManager* sfx = SFXManager::instance())
            for (const WeaponPafRecord& record : records)
                sfx->impact(nullptr, record.position, record.normal, i32(record.material), weaponType);
        return;
    }
    const u8 slot = slotOf(player);
    if (slot >= coop::kMaxPlayers) return;
    g_shotImpacts[slot] = std::move(records);
    g_shotImpactsHeld[slot] = true;
    Gear::trace(Gear::Channel::Coop, "coop body impacts of=%u count=%u\n", unsigned(player), unsigned(count));
}

// ---- the name over each other player's head ----

// "Player1" for the host, then each guest by its id (the join order): the names the window draws over the other bodies (Host/Overlay),
// never over this machine's own player
std::array<f32, coop::kMaxPlayers> g_tagAlpha{};  // each tag's fade
constexpr f32 kNameTagReach = 40.0f;  // m
constexpr f32 kNameTagFadeDistance = 10.0f;
constexpr f32 kNameTagFadeSeconds = 7.0f / 30.0f;
constexpr f32 kNameTagEyeHeight = 1.6f;  // m above the local player's feet

// A tag shows only while the head it is over can be seen from the local player's eyes: the zombies' own sight ray (ActorDetector::lineOfSight,
// mask 0x801), the two bodies left out
bool nameTagSeen(const Gear::Vec3& from, const Gear::Vec3& to, const Puppet* ownBody, const Puppet* theirBody) {
    if (!g_physics_Interface) return true;

    constexpr u32 kSightRayMask = 0x801;
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* query = physics.queryParamsNew();
    physics::Ray* ray = physics.rayNew();
    const Gear::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};
    ray->set(&from, &delta);
    query->queryMaskSet(kSightRayMask, 0);
    if (ownBody) query->ignoreObject(ownBody->object);
    if (theirBody) query->ignoreObject(theirBody->object);
    ray->commit();
    query->commit();
    physics::Result* result = physics.castRayWorld(0, physics.worldGet(0), ray, 0, query);
    physics.queriesRun(0);
    const bool seen = !(result && result->hasHit());
    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(query);
    physics.rayRelease(ray);

    return seen;
}

// [I] (ours, T544) Players pass through each other. Characters meet only through their puppets' soft collisions (the
// DYN's candidates are COBs, 0x7B8F60; sharedLib::SoftCol: a zone at the feet whose custom bits are 2 for the player, 4
// for a zombie, pushed by the overlapping zones whose bits it doesn't exclude): every player's puppet here (its own and
// the other players' bodies) excludes the player's bit, so the players neither push nor stop each other while the
// zombies (4) still meet them all and they the zombies. Set every frame: the game's own code rewrites the excluded bits
// (a crouch area's 2 | 4 set and cleared, PlayerPosture; a survivor's takeover copies them). The aim's rays and the
// blows' sweeps don't read the zones.
constexpr u32 kPlayerSoftColBit = 2;  // sharedLib::SoftCol's i_CBits of the player's puppet
std::array<bool, coop::kMaxPlayers> g_softColTraced{};

void playersUncollide() {
    PlayerManager* players = PlayerManager::instance();
    for (u8 slot = 0; slot < coop::kMaxPlayers && players; slot++) {
        const Player* player = players->player(slot);
        HumanPuppet* body = player && player->actor ? player->actor->puppet() : nullptr;
        sharedLib::SoftCol* softCol = body ? body->softColGet() : nullptr;
        if (!softCol) continue;
        softCol->excludedSet(kPlayerSoftColBit, 0);
        if (!g_softColTraced[slot]) {
            g_softColTraced[slot] = true;
            Gear::trace(Gear::Channel::Coop, "coop players pass through: slot %u bits=%u zone=%d\n", unsigned(slot),
                        softCol->zone() ? unsigned(g_AIFunctionTable->ZDE_CustomBitsGet(softCol->zone())) : 0u,
                        softCol->zone() ? 1 : 0);
        }
    }
}

// The chat's line about this machine's player (docs/after-finishing/coop.md 12.26): its death and its rebirth (a survivor alive
// again: the next one, or the same one revived), told through the lobby; nothing while there is no player (a level loading)
void deathsTell() {
    static i8 aliveBefore = -1;
    PlayerManager* players = PlayerManager::instance();
    const Player* local = players ? players->player(0) : nullptr;
    const PlayableActor* own = local ? local->actor : nullptr;
    if (!own) return;

    const i8 alive = own->alive() ? 1 : 0;
    if (aliveBefore >= 0 && alive != aliveBefore && g_lobby)
        g_lobby->chatEvent(alive ? coop::ChatEvent::Reborn : coop::ChatEvent::Died);
    aliveBefore = alive;
}

void nameTagsPublish() {
    coop::NameTag tags[coop::kMaxPlayers];
    int count = 0;
    PlayerManager* players = PlayerManager::instance();
    const Player* local = players ? players->player(0) : nullptr;
    const PlayableActor* own = local ? local->actor : nullptr;
    const f32 dt = g_AIFunctionTable->TIME_GetDT();
    // [I] No tag over anything but the game itself: the pause menu, the backpack, a GamePad application, the death screen
    // and the other full-screen states hide them at once (the game's own HUD is not drawn under them either)
    const GameFlow* flow = GameFlow::instance();
    const auto* lobby = CoopLink::lobby();
    const bool playing = (!lobby || lobby->nameTagsOn()) && flow && flow->current() == GameFlow::kPlay && players &&
                         players->mouseHeld();
    for (u8 slot = 1; slot < coop::kMaxPlayers && players; slot++) {
        f32& alpha = g_tagAlpha[slot];
        if (!g_remoteSeen[slot] || !playing) {
            alpha = 0.0f;
            continue;
        }

        const Player* remote = players->player(slot);
        PlayableActor* actor = remote ? remote->actor : nullptr;
        HumanPuppet* body = actor ? actor->puppet() : nullptr;
        if (!body || !body->skeleton()) continue;

        Gear::Vec3 head{};
        g_AIFunctionTable->SKL_GlobalTranslationGet(body->skeleton(), kHeadBoneKey, &head);
        // (the head against the puppet's object, on the actor's place: the puppet is put at the actor's place after the frame's physics,
        // so before it its own place is last frame's)
        const Gear::Vec3 puppetAt = body->object->posGet();
        const Gear::Vec3 actorAt = actor->object->posGet();
        const Gear::Vec3 at{actorAt.x + (head.x - puppetAt.x), actorAt.y + (head.y - puppetAt.y),
                            actorAt.z + (head.z - puppetAt.z)};

        // Shown while alive, within reach and in sight; faded in and out over the game's gamer tag's 7 frames at 30 a second
        // (GAMERTAG_ANIME of the Wii U's HUD movie) and down over the last 10 m of the reach
        f32 wanted = 0.0f;
        if (actor->alive() && own) {
            const Gear::Vec3 ownAt = own->object->posGet();
            const Gear::Vec3 eye{ownAt.x, ownAt.y, ownAt.z + kNameTagEyeHeight};
            const f32 distance = std::sqrt((at.x - eye.x) * (at.x - eye.x) + (at.y - eye.y) * (at.y - eye.y) +
                                           (at.z - eye.z) * (at.z - eye.z));
            const bool seen = distance < kNameTagReach && nameTagSeen(eye, at, own->puppet(), body);
            if (seen) wanted = std::clamp((kNameTagReach - distance) / kNameTagFadeDistance, 0.0f, 1.0f);
            static std::array<i8, coop::kMaxPlayers> seenBefore{-1, -1, -1, -1};
            if (seenBefore[slot] != i8(seen)) {  // (for the checks)
                seenBefore[slot] = i8(seen);
                Gear::trace(Gear::Channel::Coop, "coop name tag of slot %u: seen=%d distance=%.1f\n", unsigned(slot),
                            seen ? 1 : 0, double(distance));
            }
        }
        const f32 step = dt / kNameTagFadeSeconds;
        alpha = wanted > alpha ? std::min(wanted, alpha + step) : std::max(wanted, alpha - step);
        if (alpha <= 0.0f) continue;

        const u32 id = g_session->isHost() ? slot : (slot == g_session->localPlayerId() ? coop::kHostPlayerId : slot);
        coop::NameTag& tag = tags[count++];
        tag.position[0] = at.x;
        tag.position[1] = at.y;
        tag.position[2] = at.z + kNameTagAboveHead;
        tag.alpha = alpha;
        // The player's name in the session (12.25: the menu's SET NAME), else "PlayerN" by the id
        std::string name;
        for (int i = 0; i < g_session->peerCount() && name.empty(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId == id) name = peer.name;
        }

        if (name.empty()) name = "Player" + std::to_string(id + 1);
        std::snprintf(tag.text, sizeof tag.text, "%s", name.c_str());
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
    Gear::trace(Gear::Channel::Coop, "coop guest exec id=%016llX found=%d %s\n", static_cast<unsigned long long>(id),
                trigger ? 1 : 0, trigger ? trigger->methodName() : "-");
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
        // (not while it moves: the host's own callback is off then, Door.cpp's update (its kFlagIdle), and a use it never takes would
        // turn an opening door back, closing an airlock or a teleport door before its loading; ours, coop.md 12.67)
        if (Door* door = modelOfKey<Door>(key); door && !door->pulled() && (door->flags() & Door::kFlagIdle) != 0) {
            InteractiveCallback& callback = door->callback();
            // The user only for the use: a remote player has no controller for the callback's input to read
            // (its use's mark, +0xA2, as it was: no end of use comes for a remote player's use, which would hold the host's own
            // selection's user off, coop.md 12.57)
            const bool wasUsed = callback.usedNow();
            callback.userSet(user);
            callback.use(user);
            callback.userSet(nullptr);
            if (!wasUsed) callback.usedClear();
            used = true;
        }
    }

    if (tag == kCoopTagLadderUnfold) {
        if (Ladder* ladder = modelOfKey<Ladder>(key)) {
            InteractiveCallback& callback = ladder->up();
            // (its use's mark, +0xA2, as it was: no end of use comes for a remote player's use, which would hold the host's own
            // selection's user off, coop.md 12.57)
            const bool wasUsed = callback.usedNow();
            callback.userSet(user);
            callback.use(user);
            callback.userSet(nullptr);
            if (!wasUsed) callback.usedClear();
            used = true;
        }
    }

    if (tag == kCoopTagInteractiveObjects) {
        // A scripted button: used as the guest's body if the host's own copy offers it now (coop.md 12.71)
        if (InteractiveObjects* button = modelOfKey<InteractiveObjects>(key); button && button->coopOffered()) {
            const bool wasUsed = button->usedNow();
            button->userSet(user);
            button->use(user);
            button->userSet(nullptr);
            if (!wasUsed) button->usedClear();
            used = true;
        }
    }

    Gear::trace(Gear::Channel::Coop, "coop host use from=%u key=%08X tag=%u used=%d\n", unsigned(from), key,
                unsigned(tag), used ? 1 : 0);
}

// A scripted button the host used: its mode's step on this guest's copy (coop.md 12.71)
void interactiveUsedReceive(Reader& reader) {
    const u32 key = reader.u32v();
    if (reader.bad) return;

    InteractiveObjects* button = modelOfKey<InteractiveObjects>(key);
    if (button) button->coopUsedApply();
    Gear::trace(Gear::Channel::Coop, "coop guest button key=%08X used found=%d\n", key, button ? 1 : 0);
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

double hostMillisecondsShown();

// A guest: how long a kill shown here waits for the host's word (the round trip to the host and kPredictionGraceMilliseconds)
u64 predictionWindow() {
    u64 roundTrip = 0;
    coop::Peer peer;
    for (int i = 0; i < g_session->peerCount(); i++)
        if (g_session->peer(i, peer) && peer.isHost) roundTrip = peer.roundTripMilliseconds;
    return roundTrip + kPredictionGraceMilliseconds;
}

// A guest's own hit on a replica, shown at once (ours, coop.md 12.32): its blood, and when the health the host's last state gave,
// less the damage this guest sent since, is gone, the kill: the copy stopped where it stands and, for a gun's headshot, its head
// off. The host still decides; its states confirm the kill, or the copy goes back to following them (zombieKillPredictionStep).
// Only the plain case is predicted: a bullet's or a melee weapon's hit on a zombie that is not special (no armour, explosive,
// jammer, spitter, screamer or super zombie) nor the doctor's; a push, a burn and an explosion are the host's alone
void zombieHitPredict(const ZombieRef& zombie, const DamageInfo& paf) {
    const auto found = g_replicas.find(zombie.actor);
    BaseEnemy_Puppet* body = zombie.actor->body();
    if (found == g_replicas.end() || found->second.samples.empty() || !body) return;
    if ((paf.type & (kPafTypePush | kPafTypeBurn)) != 0 || ((paf.type >> kPafTypeExplosionBit) & 1) != 0) return;
    if (paf.damage <= 0.0f || paf.weaponType == -1) return;

    Replica& replica = found->second;
    HitPrediction& prediction = replica.prediction;
    const ZombieSample& last = replica.samples.back();
    const u64 now = g_session->timeMilliseconds();
    const u32 bone = pafBone(paf.parts);

    // The blood (BehaviourHitReaction's hit effect, the level this guest can't know: kPredictedHitLevel)
    body->effects().hitEffect(paf.pos, paf.dir, paf.damage, paf.type, paf.weaponType, kPredictedHitLevel, bone, false);
    prediction.bloodAt = now;

    if ((last.flags & kZombieDead) != 0 || prediction.killedAt != 0) return;
    if (zombie.actor->special() || zombie.actor->d2e()) return;

    // The damage as the hit reaction grades it (gradeDamage: the head's multiplier but for a melee weapon) and applies it (BehaviourHit::apply:
    // the head's health for a head hit)
    if (now > prediction.pendingAt + predictionWindow()) prediction.pendingBody = prediction.pendingHead = 0.0f;
    const bool head = bone == kHeadBone;
    const bool melee = (paf.type & kPafTypeMelee) != 0;
    const f32 damage = head && !melee ? paf.damage * zombie.actor->headshotMultiplier() : paf.damage;
    f32& pending = head ? prediction.pendingHead : prediction.pendingBody;
    const f32 left = (head ? last.headHealth : last.health) - pending;
    pending += damage;
    prediction.pendingAt = now;
    if (damage < left) return;

    prediction.killedAt = now;
    prediction.confirmed = false;
    prediction.frozenAction = body->actions().action();
    prediction.frozenSpeed = body->actions().speed();
    body->actions().speedSet(prediction.frozenAction, 0.0f);
    if (head && !melee) body->effects().cut(kHeadBone);
    Gear::trace(Gear::Channel::Coop, "coop guest kill predicted key=%08X damage=%.2f left=%.2f head=%d\n", replica.key,
                double(damage), double(left), head ? 1 : 0);
}

// A guest: a kill shown here against the host's states, each frame: confirmed when they say dead (the copy then shows the host's
// newest state, its death playing as soon as it comes), undone when the wait runs out with the zombie alive (it moves again).
// True while the copy stays frozen
bool zombieKillPredictionStep(Replica& replica, BaseEnemy_Puppet& body) {
    HitPrediction& prediction = replica.prediction;
    if (prediction.killedAt == 0 || prediction.confirmed || replica.samples.empty()) return false;

    const bool hostDead = (replica.samples.back().flags & kZombieDead) != 0;
    const bool expired = g_session->timeMilliseconds() > prediction.killedAt + predictionWindow();
    if (!hostDead && !expired) return true;

    body.actions().speedSet(prediction.frozenAction, prediction.frozenSpeed);
    if (hostDead) {
        prediction.confirmed = true;
        Gear::trace(Gear::Channel::Coop, "coop guest kill confirmed key=%08X after=%u ms\n", replica.key,
                    unsigned(g_session->timeMilliseconds() - prediction.killedAt));
    } else {
        prediction = HitPrediction{};
        Gear::trace(Gear::Channel::Coop, "coop guest kill prediction undone key=%08X\n", replica.key);
    }
    return false;
}

// The host time a replica is shown at: the guest's delayed time, or the host's newest state for a kill confirmed here (no smoothing
// left to wait for: the death is shown as soon as the host's word is in)
double replicaShownAt(const Replica& replica) {
    const double shown = std::max(hostMillisecondsShown(), double(replica.pairedFloor));
    if (!replica.prediction.confirmed || replica.samples.empty()) return shown;
    return std::max(shown, double(replica.samples.back().hostMilliseconds));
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

// A guest's finishing blow (coop.md 12.23): its begin and its end on the host's zombie of that key, run there as the game's own
void finishReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    const bool end = reader.u8v() != 0;
    if (reader.bad || from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    for (const ZombieRef& zombie : zombies) {
        if (zombie.key != key) continue;

        // The first claim wins: a begin is taken while this machine still offers the blow (not in use by its own player, the zombie
        // still down), and only a taken begin's end kills
        const auto taken = std::find(g_finishing.begin(), g_finishing.end(), key);
        const bool take =
            zombie.actor->alive() && (end ? taken != g_finishing.end() : zombie.actor->finishHimOffered());
        Gear::trace(Gear::Channel::Coop, "coop host finish from=%u key=%08X %s alive=%d taken=%d\n", unsigned(from),
                    key, end ? "end" : "begin", zombie.actor->alive() ? 1 : 0, take ? 1 : 0);
        if (end && taken != g_finishing.end()) g_finishing.erase(taken);
        if (!take) return;

        if (end) {
            zombie.actor->coopFinishEnd();
        } else {
            g_finishing.push_back(key);
            zombie.actor->coopFinishBegin();
        }

        return;
    }
}

void jammerReceive(Reader& reader) {
    JammerHeard heard;
    heard.hostMilliseconds = reader.u32v();
    heard.key = reader.u32v();
    heard.event = reader.u8v();
    reader.read(&heard.at, sizeof heard.at);
    heard.point = reader.i32v();
    if (reader.bad) return;

    g_jammerHeard.push_back(heard);
}

double hostMillisecondsShown();

// The ones due: shown on the guest's replica of her (its spawner's key) at the time its pose is
void jammerApply() {
    if (g_jammerHeard.empty() || !g_clockOffsetKnown) return;

    const double shown = hostMillisecondsShown();
    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    for (auto heard = g_jammerHeard.begin(); heard != g_jammerHeard.end();) {
        if (double(heard->hostMilliseconds) > shown) {
            ++heard;
            continue;
        }

        for (const ZombieRef& zombie : zombies)
            if (zombie.key == heard->key) {
                jammerTeleportShown(*zombie.actor, heard->event, heard->at, heard->point);
                const BaseEnemy_Puppet* body = zombie.actor->body();
                Gear::trace(Gear::Channel::Coop, "coop guest jammer key=%08X event=%u point=%d rendered=%d ghost=%d\n",
                            heard->key, unsigned(heard->event), heard->point,
                            body && body->object->controlRenderGet() ? 1 : 0,
                            body && body->effects().ghostLive() ? 1 : 0);
            }
        heard = g_jammerHeard.erase(heard);
    }
}

void explosionReceive(Reader& reader) {
    const u32 model = reader.u32v();
    Gear::Mat4 matrix;
    Gear::Vec3 offset, at, normal;
    reader.read(&matrix, sizeof matrix);
    reader.read(&offset, sizeof offset);
    reader.read(&at, sizeof at);
    reader.read(&normal, sizeof normal);
    const i32 weaponType = reader.i32v();
    if (reader.bad) return;

    const bool before = g_replaying;
    g_replaying = true;
    const bool started = Effect_Explosion::coopReplay(model, matrix, offset, at, normal, weaponType);
    g_replaying = before;
    Gear::trace(Gear::Channel::Coop, "coop guest explosion model=%08X weapon=%d at=%.2f,%.2f,%.2f started=%d\n", model,
                weaponType, double(matrix.m[12]), double(matrix.m[13]), double(matrix.m[14]), started ? 1 : 0);
}

// ---- thrown things (coop.md 12.23) ----

// A thrown projectile of the session on this machine: the thrower's session id and its own serial name it on every machine
struct Thrown {
    u8 player = 0;
    u16 serial = 0;
    OBJRef* ref = nullptr;
    u64 heard = 0;  // a guest: when the host last named it (0 never)
    bool own =
        false;  // this machine's player threw it: its own flight, never put on the host's (which is later by the way there and back)
};
std::vector<Thrown> g_thrown;
u16 g_throwSerial = 0;

Projectile_SentFromHand* thrownResolve(const Thrown& thrown) {
    OBJ* object = thrown.ref ? g_AIFunctionTable->SCR_ObjRefResolve(thrown.ref) : nullptr;
    return object ? instanceOf<Projectile_SentFromHand>(object) : nullptr;
}

struct ThrowSent {
    u16 serial = 0;
    u16 weapon = 0;
    Gear::Vec3 start, sight, banking, velocity, at, normal;
};

void throwWrite(Writer& packet, u8 player, const ThrowSent& sent) {
    packet.u8v(kPacketThrow);
    packet.u8v(player);
    packet.u16v(sent.serial);
    packet.u16v(sent.weapon);
    for (const Gear::Vec3* v : {&sent.start, &sent.sight, &sent.banking, &sent.velocity, &sent.at, &sent.normal})
        packet.raw(v, sizeof *v);
}

void throwReceive(u8 from, Reader& reader) {
    u8 player = reader.u8v();
    ThrowSent sent;
    sent.serial = reader.u16v();
    sent.weapon = reader.u16v();
    for (Gear::Vec3* v : {&sent.start, &sent.sight, &sent.banking, &sent.velocity, &sent.at, &sent.normal})
        reader.read(v, sizeof *v);
    if (reader.bad) return;

    // The host hears a guest's own (and names it to the other guests); a guest hears the host's about any player
    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

        player = from;
        Writer relay;
        throwWrite(relay, player, sent);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }
    if (player == g_session->localPlayerId() || player >= coop::kMaxPlayers) return;

    // Launched from the thrower's body here, with the weapon it threw (the pose's may be a packet behind)
    PlayerManager* players = PlayerManager::instance();
    const u8 slot = slotOf(player);
    const Player* remote = players && slot != PlayerManager::kLocalSlot ? players->player(slot) : nullptr;
    PlayableActor* actor = remote ? remote->actor : nullptr;
    OBJ* made = nullptr;
    if (actor && actor->remoteBody()) {
        if (i32(sent.weapon) != actor->remoteWeaponAsked()) actor->remoteWeaponSet(i32(sent.weapon));
        Weapon_Entity* weapon = actor->weaponInUse();
        if (weapon && weapon->weaponType() == i32(sent.weapon)) {
            WeaponPafRecord record;
            record.position = sent.at;
            record.normal = sent.normal;
            made = weapon->coopProjectileLaunch(sent.start, sent.sight, sent.banking, sent.velocity, record);
        }
    }
    if (made) g_thrown.push_back(Thrown{player, sent.serial, g_AIFunctionTable->OBJ_ObjRefGet(made), 0, false});
    Gear::trace(Gear::Channel::Coop,
                "coop throw shown of=%u serial=%u weapon=%u at=%.2f,%.2f,%.2f velocity=%.2f,%.2f,%.2f made=%d\n",
                unsigned(player), unsigned(sent.serial), unsigned(sent.weapon), double(sent.start.x),
                double(sent.start.y), double(sent.start.z), double(sent.velocity.x), double(sent.velocity.y),
                double(sent.velocity.z), made ? 1 : 0);
}

// The host: where each thrown projectile is, with its velocities
void thrownStatesSend() {
    Writer packet;
    packet.u8v(kPacketThrownStates);
    std::vector<std::pair<const Thrown*, Projectile_SentFromHand*>> live;
    for (const Thrown& thrown : g_thrown)
        if (Projectile_SentFromHand* projectile = thrownResolve(thrown)) live.emplace_back(&thrown, projectile);
    if (live.empty()) return;

    packet.u16v(u16(live.size()));
    for (const auto& [thrown, projectile] : live) {
        Gear::Mat4 matrix;
        projectile->object->matrixGetM44(&matrix);
        Gear::Vec3 linear{}, angular{};
        projectile->coopMotion(linear, angular);
        packet.u8v(thrown->player);
        packet.u16v(thrown->serial);
        packet.raw(&matrix, sizeof matrix);
        packet.raw(&linear, sizeof linear);
        packet.raw(&angular, sizeof angular);
        Gear::trace(Gear::Channel::Coop, "coop host thrown of=%u serial=%u at=%.3f,%.3f,%.3f\n",
                    unsigned(thrown->player), unsigned(thrown->serial), double(matrix.m[12]), double(matrix.m[13]),
                    double(matrix.m[14]));
    }
    g_session->sendToAll(coop::Channel::State, packet.bytes.data(), packet.bytes.size(), false);
}

// A guest: its copies kept on the host's path (put there when they are further off than kThrownCorrectDistance)
void thrownStatesReceive(Reader& reader) {
    const u16 count = reader.u16v();
    const u64 now = g_session->timeMilliseconds();
    for (u16 i = 0; i < count && !reader.bad; i++) {
        const u8 player = reader.u8v();
        const u16 serial = reader.u16v();
        Gear::Mat4 matrix;
        Gear::Vec3 linear, angular;
        reader.read(&matrix, sizeof matrix);
        reader.read(&linear, sizeof linear);
        reader.read(&angular, sizeof angular);
        if (reader.bad) return;

        for (Thrown& thrown : g_thrown) {
            if (thrown.player != player || thrown.serial != serial) continue;

            thrown.heard = now;
            Projectile_SentFromHand* projectile = thrownResolve(thrown);
            if (!projectile || thrown.own) break;

            const Gear::Vec3 at = projectile->object->posGet();
            const f32 dx = at.x - matrix.m[12], dy = at.y - matrix.m[13], dz = at.z - matrix.m[14];
            const f32 off = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (off > kThrownCorrectDistance) projectile->coopPlace(matrix, linear, angular);
            Gear::trace(Gear::Channel::Coop, "coop guest thrown of=%u serial=%u at=%.3f,%.3f,%.3f off=%.3f placed=%d\n",
                        unsigned(player), unsigned(serial), double(at.x), double(at.y), double(at.z), double(off),
                        off > kThrownCorrectDistance ? 1 : 0);
            break;
        }
    }
}

// Every machine: a projectile that is gone is forgotten; a guest's copy the host no longer names is removed
void thrownForget() {
    const u64 now = g_session->timeMilliseconds();
    for (auto it = g_thrown.begin(); it != g_thrown.end();) {
        Projectile_SentFromHand* projectile = thrownResolve(*it);
        const bool stale =
            !g_session->isHost() && !it->own && it->heard != 0 && now > it->heard + kThrownGoneMilliseconds;
        if (projectile && stale) {
            g_AIFunctionTable->OBJ_DestroyRequest(projectile->object);
            Gear::trace(Gear::Channel::Coop, "coop guest thrown gone of=%u serial=%u\n", unsigned(it->player),
                        unsigned(it->serial));
        }
        it = projectile && !stale ? std::next(it) : g_thrown.erase(it);
    }
}

// ---- a zombie's gore and ragdoll (coop.md 12.23) ----

// The spawner key of the zombie whose puppet `body` is, 0 for none
u32 zombieKeyOf(const Puppet& body) {
    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    for (const ZombieRef& zombie : zombies)
        if (zombie.actor->body() == &body) return zombie.key;
    return 0;
}

// A guest: what the host named of a zombie, shown at the time its pose is the host's
struct ZombieShownHeard {
    u32 hostMilliseconds = 0;
    u32 key = 0;
    u8 kind = 0;
    std::vector<u8> payload;
};
std::vector<ZombieShownHeard> g_zombieShownHeard;

void zombieShownReceive(Reader& reader) {
    ZombieShownHeard heard;
    heard.hostMilliseconds = reader.u32v();
    heard.key = reader.u32v();
    heard.kind = reader.u8v();
    if (reader.bad) return;

    heard.payload.assign(reader.bytes.begin() + i64(reader.at), reader.bytes.end());
    g_zombieShownHeard.push_back(std::move(heard));
}

void zombieShownShow(BaseEnemy_Puppet& body, u32 key, u8 kind, Reader& reader) {
    Gear::Vec3 pos{}, dir{};
    reader.read(&pos, sizeof pos);
    reader.read(&dir, sizeof dir);
    f32 damage = 0;
    reader.read(&damage, sizeof damage);
    const u32 type = reader.u32v();
    const i32 weaponType = reader.i32v();
    const i32 level = reader.i32v();
    const u32 bone = reader.u32v();
    const bool flag = reader.u8v() != 0;
    if (reader.bad) return;

    CharacterVFX& effects = body.effects();
    switch (CoopLink::GoreKind(kind)) {
        case CoopLink::GoreKind::Cut:
            effects.cut(bone);
            break;
        case CoopLink::GoreKind::HitEffect:
            effects.hitEffect(pos, dir, damage, type, weaponType, level, bone, flag);
            break;
        case CoopLink::GoreKind::Splash:
            effects.splash(pos, dir, flag);
            break;
        case CoopLink::GoreKind::HeadSmash:
            effects.headSmash();
            break;
        case CoopLink::GoreKind::Explode:
            effects.explode(0, flag);
            break;
        case CoopLink::GoreKind::HatEject:
            // (its helmet or hat thrown as the host's, BunnyPuppet::hatEject, 0x1008CA20, with its sound when the host's had it; a
            // riot zombie's helmet's armour goes with it, as the host's BehaviourHitReaction clears it; ours, coop.md 12.67)
            if (auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(&body)) bunnyPuppet->hatEject(dir, pos, flag);
            if (flag)
                if (auto* bunny = instanceOf<BunnyActor>(body.object)) bunny->armourClear(kArmourHelmet);
            break;
    }
    Gear::trace(Gear::Channel::Coop, "coop guest gore key=%08X kind=%u bone=%08X\n", key, unsigned(kind), bone);
}

void zombieShownApply() {
    if (g_zombieShownHeard.empty() || !g_clockOffsetKnown) return;

    const double shown = hostMillisecondsShown();
    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);

    // Each is due at its zombie's shown time (a kill confirmed here shows the host's newest: its gore comes at once), in order
    // within a zombie
    const auto replicaOf = [&](u32 key) -> Replica* {
        for (const ZombieRef& zombie : zombies) {
            if (zombie.key != key) continue;
            const auto found = g_replicas.find(zombie.actor);
            return found == g_replicas.end() ? nullptr : &found->second;
        }
        return nullptr;
    };
    std::vector<ZombieShownHeard> later;
    std::vector<u32> waiting;  // the keys with one not due yet (the next ones of that key wait behind it)
    for (ZombieShownHeard& heard : g_zombieShownHeard) {
        const Replica* replica = replicaOf(heard.key);
        const double due = replica ? replicaShownAt(*replica) : shown;
        if (double(heard.hostMilliseconds) > due ||
            std::find(waiting.begin(), waiting.end(), heard.key) != waiting.end()) {
            waiting.push_back(heard.key);
            later.push_back(std::move(heard));
            continue;
        }

        // The host's zombie went: this copy goes now, after what was told before it (an explosive's blast), as the host's did
        if (heard.kind == kZombieEventGone) {
            // State and event channels can arrive in either order after a spawner is reused.
            auto latest = g_zombieHeard.find(heard.key);
            if (latest != g_zombieHeard.end() && latest->second.at > heard.hostMilliseconds) continue;
            g_zombieHeard.erase(heard.key);
            g_zombieMadeAt.erase(heard.key);
            g_ragdolls.erase(heard.key);
            u32& goneAt = g_zombieGoneAt[heard.key];
            goneAt = std::max(goneAt, heard.hostMilliseconds);
            for (const ZombieRef& zombie : zombies) {
                if (zombie.key != heard.key) continue;

                g_replicas.erase(zombie.actor);
                g_corpses.erase(zombie.actor);
                zombieCopyRemove(zombie);
                Gear::trace(Gear::Channel::Coop, "coop guest zombie gone key=%08X\n", heard.key);
            }
            continue;
        }

        // The host's blood of a hit this guest already showed its own of (zombieHitPredict) is not shown again
        if (heard.kind == u8(CoopLink::GoreKind::HitEffect) && replica && replica->prediction.bloodAt != 0 &&
            g_session->timeMilliseconds() <= replica->prediction.bloodAt + predictionWindow())
            continue;

        for (const ZombieRef& zombie : zombies) {
            BaseEnemy_Puppet* body = zombie.key == heard.key ? zombie.actor->body() : nullptr;
            if (!body) continue;

            Reader reader{heard.payload};
            const bool before = g_replaying;
            g_replaying = true;
            if (heard.kind == kZombieEventSound) {
                const i32 item = reader.i32v();
                const i32 switchVariable = reader.i32v();
                const i32 switchValue = reader.i32v();
                const i32 kitRank = reader.i32v();
                if (!reader.bad) {
                    SoundInstanceList list{{0}, 0};  // (a one-shot, as BehaviourHitReaction's)
                    if (switchVariable == -1)
                        body->playSound(item, list, -1, -1, kitRank);
                    else
                        body->playSoundAt(item, list, body->object, switchVariable, switchValue, kitRank);
                    Gear::trace(Gear::Channel::Coop, "coop guest zombie sound key=%08X item=%d\n", heard.key, item);
                }
            } else if (heard.kind == kZombieEventImpulse) {
                // Same ordered channel as the limp command. Replay the hit once,
                // before subsequent pose samples steer the whole ragdoll.
                const u8 kind = reader.u8v();
                const u16 part = reader.u16v();
                Gear::Vec3 impulse{};
                if (reader.read(&impulse, sizeof impulse) && kind <= 3 && std::isfinite(Gear::length(impulse))) {
                    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(body->object, kMotionComponent, kind);
                    auto* entity = motion ? g_physics_Interface->entityGet(motion) : nullptr;
                    if (entity && part < entity->bodyCountGet()) {
                        if (auto* hit = entity->bodyGet(part)) {
                            hit->impulseApply(&impulse, true, true);
                            Gear::trace(Gear::Channel::Coop, "coop guest ragdoll impulse key=%08X part=%u\n", heard.key,
                                        unsigned(part));
                        }
                    }
                }
            } else if (heard.kind == kZombieEventRagdoll) {
                const i32 command = reader.i32v();
                f32 value = 0;
                reader.read(&value, sizeof value);
                const u8 flags = reader.u8v();
                if (!reader.bad) {
                    body->ragdollFlagsSet((flags & 1) != 0, (flags & 2) != 0);
                    body->ragdollCommand(command, value);
                    Gear::trace(Gear::Channel::Coop, "coop guest ragdoll command key=%08X command=%d value=%.2f\n",
                                heard.key, command, double(value));
                }
            } else {
                zombieShownShow(*body, heard.key, heard.kind, reader);
            }
            g_replaying = before;
        }
    }
    g_zombieShownHeard = std::move(later);
}

void zombieShownSend(const Puppet& body, u8 kind, const Writer& payload) {
    const u32 key = zombieKeyOf(body);
    if (!key) return;

    Writer packet;
    packet.u8v(kPacketZombieShown);
    packet.u32v(u32(g_session->timeMilliseconds()));
    packet.u32v(key);
    packet.u8v(kind);
    packet.raw(payload.bytes.data(), payload.bytes.size());
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

// Root position plus four signed normalized quaternion components.
constexpr size_t kAnchorBytes = 17 + 4 * sizeof(i16);
constexpr u16 kRagdollsPerBatch = (1200 - 7) / kAnchorBytes;
u32 g_ragdollTick = 0;

physics::Entity* ragdollEntityOf(const Puppet& body) {
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(body.object, kMotionComponent, 1);
    return motion ? g_physics_Interface->entityGet(motion) : nullptr;
}

void ragdollsSend(const std::vector<ZombieRef>& zombies) {
    g_ragdollTick++;
    Writer packet;
    const u32 sent = u32(g_session->timeMilliseconds());
    u16 count = 0;
    const auto flush = [&] {
        if (!count) return;
        std::memcpy(packet.bytes.data() + sizeof(u8) + sizeof(u32), &count, sizeof count);
        g_session->sendToAll(coop::Channel::State, packet.bytes.data(), packet.bytes.size(), false);
        packet.bytes.clear();
        count = 0;
    };
    for (const ZombieRef& zombie : zombies) {
        const BaseEnemy_Puppet* body = zombie.actor->body();
        const u32 flags = body ? body->ragdollFlagsGet() : 0;
        if (!(flags & 1)) continue;
        // Stagger sparse corpse anchors so a pile of sleeping bodies doesn't
        // produce a burst of updates. Live knockdowns still stream at full rate.
        const bool dead = !(0.0f < zombie.actor->health() || zombie.actor->reviving());
        const bool idle = (flags & 2) != 0;
        const u32 period = idle ? kRagdollRestPeriodTicks : (dead ? 4u : 1u);
        if ((g_ragdollTick + zombie.key) % period != 0) continue;

        physics::Entity* entity = ragdollEntityOf(*body);
        if (!entity || !entity->bodyCountGet()) continue;
        Gear::Mat4 frame;
        entity->bodyGet(0)->matrixGet(&frame);
        const Gear::Vec3 root{frame.m[12], frame.m[13], frame.m[14]};
        const Quat rotation = quatFromMatrix(frame);
        Gear::trace(Gear::Channel::Coop, "coop host ragdoll key=%08X t=%u idle=%d body=%.3f,%.3f,%.3f dead=%d\n",
                    zombie.key, sent, int(idle), double(root.x), double(root.y), double(root.z), int(dead));
        if (!count) {
            packet.bytes.reserve(7 + kAnchorBytes * std::min<size_t>(zombies.size(), kRagdollsPerBatch));
            packet.u8v(kPacketRagdolls);
            packet.u32v(sent);
            packet.u16v(0);
        }
        packet.u32v(zombie.key);
        packet.u8v((dead ? 1 : 0) | (idle ? 2 : 0));
        packet.raw(&root, sizeof root);
        for (f32 component : {rotation.x, rotation.y, rotation.z, rotation.w})
            packet.u16v(u16(i16(std::lround(component * 32767.0f))));
        if (++count == kRagdollsPerBatch) flush();
    }
    flush();
}

void ragdollsReceive(Reader& reader) {
    const u32 hostMilliseconds = reader.u32v();
    const u16 count = reader.u16v();
    if (reader.bad || count > kRagdollsPerBatch) return;
    for (u16 i = 0; i < count; i++) {
        const u32 key = reader.u32v();
        RagdollSample sample;
        const u8 flags = reader.u8v();
        sample.dead = (flags & 1) != 0;
        sample.idle = (flags & 2) != 0;
        sample.hostMilliseconds = hostMilliseconds;
        if (!reader.read(&sample.root, sizeof sample.root)) return;
        auto component = [&] { return f32(i16(reader.u16v())) / 32767.0f; };
        const Quat q{component(), component(), component(), component()};
        const f32 norm = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (reader.bad || norm < 0.99f || norm > 1.01f) return;
        sample.rotation = {q.x / norm, q.y / norm, q.z / norm, q.w / norm};

        auto& track = g_ragdolls[key];
        auto& samples = track.samples;
        if (!samples.empty() && samples.back().hostMilliseconds >= hostMilliseconds) continue;
        if (!samples.empty() && samples.back().dead != sample.dead) {
            track = RagdollTrack{};
        }
        samples.push_back(std::move(sample));
        while (samples.size() > kRagdollSamples) samples.pop_front();
    }
}

// A guest's copy of a zombie whose host's ragdoll runs, knocked down: its own ragdoll (the host's commands, kZombieEventRagdoll) with
// its root drawn toward the host's (coop.md 12.37, 12.52); corpses ignore small position and rotation errors
void ragdollShow(u32 key, BaseEnemy_Puppet& body, bool ragdolled, bool dead, double shown) {
    const auto found = g_ragdolls.find(key);
    if (found == g_ragdolls.end()) return;
    if (!ragdolled) {
        g_ragdolls.erase(found);
        return;
    }

    auto& track = found->second;
    const auto& samples = track.samples;
    if (samples.empty() || double(samples.back().hostMilliseconds) + double(kRagdollFreshMilliseconds) < shown) return;

    const RagdollSample* from = &samples.front();
    const RagdollSample* to = &samples.front();
    for (const RagdollSample& sample : samples) {
        if (double(sample.hostMilliseconds) <= shown) from = &sample;
        to = &sample;
        if (double(sample.hostMilliseconds) >= shown) break;
    }
    const f64 span = f64(to->hostMilliseconds) - f64(from->hostMilliseconds);
    const f32 t = span > 0.0 ? f32(std::clamp((shown - f64(from->hostMilliseconds)) / span, 0.0, 1.0)) : 1.0f;

    physics::Entity* entity = ragdollEntityOf(body);
    if (!entity || entity->bodyCountGet() == 0) return;

    if (!(body.ragdollFlagsGet() & 1) || from->dead != dead) return;
    const f32 dt = std::clamp(g_AIFunctionTable->TIME_GetDT(), 0.0f, 0.05f);
    if (dt == 0) return;
    const Gear::Vec3 host = from->root + (to->root - from->root) * t;
    // matrixSet wakes every link. Stop entirely after a short correction
    // window, even when terrain keeps the two simulations far apart.
    if (dead) {
        if (track.settled) {
            const f32 moved = Gear::length(host - track.hostAtRest);
            if (moved < kCorpseWakeDistance) return;
            Gear::trace(Gear::Channel::Coop, "coop guest ragdoll resume key=%08X moved=%.3f\n", key, double(moved));
            track.settled = false;
            track.followTime = 0;
        }
        track.followTime += dt;
        if (track.followTime >= kCorpseFollowSeconds || (from->idle && track.followTime >= 0.3f)) {
            track.settled = true;
            track.hostAtRest = host;
            Gear::trace(Gear::Channel::Coop, "coop guest ragdoll settled key=%08X\n", key);
            return;
        }
    }
    Gear::Mat4 root;
    entity->bodyGet(0)->matrixGet(&root);
    const Gear::Vec3 here{root.m[12], root.m[13], root.m[14]};
    const Quat hereQ = quatFromMatrix(root);
    const Quat target = quatSlerp(from->rotation, to->rotation, t);
    const f32 dot = hereQ.x * target.x + hereQ.y * target.y + hereQ.z * target.z + hereQ.w * target.w;
    const f32 angle = 2.0f * std::acos(std::min(std::fabs(dot), 1.0f));
    const Gear::Vec3 gap = host - here;
    const f32 distance = Gear::length(gap);
    const bool snap = distance > kRagdollRecoveryDistance && (!dead || !track.placed);
    track.placed = true;

    // Keep limb contacts intact. Bound both the rate and the maximum step
    // under frame stalls, and don't twist a sleeping body to match a slope.
    const f32 fade = dead ? std::clamp((kCorpseFollowSeconds - track.followTime) / 0.3f, 0.0f, 1.0f) : 1.0f;
    const f32 speed = dead ? 1.6f : 3.0f;
    f32 share = 0;
    if (snap)
        share = 1.0f;
    else if (distance > (dead ? 0.10f : 0.025f))
        share = fade * std::min(1.0f - std::exp(-3.0f * dt), speed * dt / distance);
    const bool rotate = !from->idle && !(body.ragdollFlagsGet() & 2) && angle > (dead ? 0.20f : 0.07f);
    const f32 turn = rotate ? fade * std::min(1.0f - std::exp(-2.0f * dt), (dead ? 0.8f : 1.6f) * dt / angle) : 0;
    const bool steer = !dead && !from->idle && span > 0.0 && span <= f64(kRagdollSteerSpanMilliseconds);
    if (!rotate && share == 0 && !steer) return;
    // Apply one rigid change of frame to every link, including its velocity.
    // With row vectors the change is inverse(local root) * corrected root.
    auto corrected = matrixFromQuat(quatSlerp(hereQ, target, turn));
    corrected.m[12] = here.x + gap.x * share;
    corrected.m[13] = here.y + gap.y * share;
    corrected.m[14] = here.z + gap.z * share;
    const auto delta = mulRows(rigidInverseRows(root), corrected);
    const auto inverse = rigidInverseRows(delta);
    if (rotate && g_traceTick % 3 == 0 && Gear::traceOn(Gear::Channel::Coop))
        Gear::trace(Gear::Channel::Coop, "coop guest ragdoll turn key=%08X radians=%.3f share=%.3f dead=%d\n", key,
                    double(angle), double(turn), int(dead));

    // The initial hit already supplies momentum. Blend out velocity
    // differences rather than overwriting a guest's collision response.
    Gear::Vec3 change{};
    if (steer) {
        const Gear::Vec3 hostVelocity = (to->root - from->root) * f32(1000.0 / span);
        Gear::Vec3 rootVelocity{};
        entity->bodyGet(0)->linearVelocityGet(&rootVelocity);
        const Gear::Vec3 error = hostVelocity - vecInFrame(inverse, rootVelocity);
        change = error * std::min(1.0f - std::exp(-5.0f * dt), 12.0f * dt / std::max(0.01f, Gear::length(error)));
    }

    for (u32 i = 0; i < entity->bodyCountGet(); i++) {
        physics::Body* physicsBody = entity->bodyGet(i);
        if (!physicsBody->isEnabled()) continue;
        if (rotate || share > 0) {
            Gear::Mat4 matrix;
            physicsBody->matrixGet(&matrix);
            matrix = mulRows(matrix, delta);
            physicsBody->matrixSet(&matrix);
        }
        if (dead && snap) {
            const Gear::Vec3 stopped{};
            physicsBody->linearVelocitySet(&stopped, true);
            physicsBody->angularVelocitySet(&stopped, true);
        } else {
            if (rotate) {
                Gear::Vec3 spin{};
                physicsBody->angularVelocityGet(&spin);
                spin = vecInFrame(inverse, spin);
                physicsBody->angularVelocitySet(&spin, false);
            }
            if (rotate || steer) {
                Gear::Vec3 velocity{};
                physicsBody->linearVelocityGet(&velocity);
                velocity = vecInFrame(inverse, velocity);
                if (steer) velocity = {velocity.x + change.x, velocity.y + change.y, velocity.z + change.z};
                physicsBody->linearVelocitySet(&velocity, !dead);
            }
        }
    }
    if (snap)
        Gear::trace(Gear::Channel::Coop, "coop guest ragdoll snapped key=%08X gap=%.3f\n", key, double(distance));
    else if (g_traceTick % 3 == 0)
        Gear::trace(Gear::Channel::Coop, "coop guest ragdoll own key=%08X gap=%.3f\n", key, double(distance));
}

// The player whose actor hit (the hitter of a destructible's hit on the wire), kNoHitter for none
u8 hitterOf(const DamageInfo& paf) {
    PlayerManager* players = PlayerManager::instance();
    for (i32 i = 0; players && i < coop::kMaxPlayers; i++)
        if (Player* player = players->player(i); player && player->actor && paf.sender.entity == player->actor)
            return u8(i);
    return kNoHitter;
}

// Placed radio jammers listen for the same hits as destructibles but derive from AI_Paffable.
// Keep the network targets narrow: other paffables can fire unrelated level scripts.
Entity* worldHitTarget(u32 key) {
    if (auto* prop = modelOfKey<GPE_Destructible_Gen>(key)) return prop;
    return modelOfKey<RadarJammer>(key);
}

// A guest's player's hit on a destructible, on the host: the hit of that guest's body, taken by the host's copy (whose onPaf names it on)
void worldHitReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    DamageInfo paf;
    if (!pafRead(reader, paf) || from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;

    PlayerManager* players = PlayerManager::instance();
    Player* sender = players ? players->player(from) : nullptr;
    Entity* destructible = worldHitTarget(key);
    if (!sender || !sender->actor || !destructible) return;

    paf.sender = sender->actor->handle();
    const bool delivered = pafDeliverTo(destructible, paf);
    Gear::trace(Gear::Channel::Coop, "coop host destructible hit from=%u key=%08X damage=%.2f delivered=%d\n",
                unsigned(from), key, double(paf.damage), delivered ? 1 : 0);
}

// A hit the host's destructible took, on a guest: its copy takes the same, from the same player's actor (this one's own or a body)
void worldPafReceive(Reader& reader) {
    const u32 key = reader.u32v();
    const u8 hitter = reader.u8v();
    DamageInfo paf;
    if (!pafRead(reader, paf)) return;

    Entity* destructible = worldHitTarget(key);
    if (!destructible) return;

    PlayerManager* players = PlayerManager::instance();
    Player* player = players && hitter < coop::kMaxPlayers ? players->player(hitter) : nullptr;
    if (player && player->actor) paf.sender = player->actor->handle();
    const bool before = g_applying;
    g_applying = true;
    pafDeliverTo(destructible, paf);
    g_applying = before;
    Gear::trace(Gear::Channel::Coop, "coop guest destructible paf key=%08X hitter=%u damage=%.2f\n", key,
                unsigned(hitter), double(paf.damage));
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

bool shownDead(u32 zombieKey);

void damageReceive(Reader& reader) {
    const u32 zombieKey = reader.u32v();
    DamageInfo paf;
    if (!pafRead(reader, paf)) return;
    if (zombieKey != 0 && shownDead(zombieKey)) {
        Gear::trace(Gear::Channel::Coop, "coop guest damage from a zombie dead here dropped zombie=%08X\n", zombieKey);
        return;
    }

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

    g_sewerRequested = {};
    g_guestArea = area;
    Gear::trace(Gear::Channel::CoopEvent, "coop guest area heard serial=%u state=%08X map=%d mode=%d\n", area.serial,
                area.state, area.map, area.mode);
}

// A guest makes the host's last level change when the game flow is playing (its own save kept first, as the flow's own
// airlock does)
void areaFollow() {
    // The macro map already faded to black. Recover if the host could not accept the destination.
    if (g_sewerRequested != std::chrono::steady_clock::time_point{} &&
        std::chrono::steady_clock::now() - g_sewerRequested > std::chrono::seconds(8)) {
        g_sewerRequested = {};
        if (auto* sfx = SFXManager::instance()) sfx->fade({1, 0.25f, 0, -1});
    }
    if (g_guestArea.serial <= g_areaApplied) return;

    Universe* universe = Universe::instance();
    if (!universe || universe->gameFlow().current() != GameFlow::kPlay) return;

    if (!universe->gameFlow().lifeEnded()) universe->saves().snapshot();
    g_areaApplied = g_guestArea.serial;
    g_areaWait = {};
    g_areaWait.serial = g_areaApplied;
    g_areaFollowing = true;
    universe->gameFlow().levelChange(g_guestArea.state, g_guestArea.map, g_guestArea.mode, true);
    g_areaFollowing = false;
    Gear::trace(Gear::Channel::CoopEvent, "coop guest area followed serial=%u state=%08X map=%d\n", g_guestArea.serial,
                g_guestArea.state, g_guestArea.map);
}

// A guest: the zombie of this key shown dead here, by the guest's own kill (zombieHitPredict) or the host's states. Its hit or bite
// that comes now was dealt on the host before the host knew (the guest's shot was on its way): the shooter is favoured and it is
// not taken (ours, coop.md 12.32)
bool shownDead(u32 zombieKey) {
    for (const auto& [entity, replica] : g_replicas) {
        if (replica.key != zombieKey) continue;
        return replica.prediction.killedAt != 0 ||
               (!replica.samples.empty() && (replica.samples.back().flags & kZombieDead) != 0);
    }
    return false;
}

// A guest: the zombie's grab of its player, the host's (coop.md 12.72): the paired action of each phase its player plays (the game's
// player side, BehaviourPairedPlayer, partnerless: the zombie here is the host's copy), the struggle's prompt and its counter
struct GuestGrab {
    bool restoreWeapon = false;
    bool loweredWeapon = false;
    bool injector = false;
    u32 zombieKey = 0;
    bool prompt = false;
    BehaviourHandle paired;
};
GuestGrab g_guestGrab;

void guestGrabRelease() {
    if (!g_guestGrab.paired.null()) {
        if (!g_guestGrab.paired.ended()) g_guestGrab.paired.kill(true);
        g_guestGrab.paired.release();
    }
    // A partnerless pair can finish before the host's release, or be killed
    // before it even enters. In either case its exit may never raise the gun.
    if (g_guestGrab.loweredWeapon) g_guestGrab.restoreWeapon = true;
    g_guestGrab.loweredWeapon = false;
    if (g_guestGrab.prompt) BehaviourGrab::coopCounterPrompt(false);
    g_guestGrab.prompt = false;
    g_guestGrab.injector = false;
    g_guestGrab.zombieKey = 0;
}

void grabStepReceive(Reader& reader) {
    const u32 zombieKey = reader.u32v();
    const i32 generic = i32(reader.u32v());
    const bool done = reader.u8v() != 0;
    const u8 flags = reader.u8v();
    const bool passage = (flags & CoopLink::kGrabStepPassage) != 0;
    Gear::Mat4 frame{};
    if (passage) reader.read(&frame, sizeof frame);
    if (reader.bad) return;

    PlayerManager* players = PlayerManager::instance();
    PlayableActor* local = players ? players->actor() : nullptr;
    const Entity* zombie = nullptr;
    for (const auto& [entity, replica] : g_replicas)
        if (replica.key == zombieKey) zombie = entity;
    Gear::trace(Gear::Channel::Coop, "coop guest grab step zombie=%08X generic=%X done=%d flags=%u found=%d\n",
                zombieKey, unsigned(generic), done ? 1 : 0, unsigned(flags), zombie ? 1 : 0);
    if ((flags & CoopLink::kGrabStepInjected) && g_guestGrab.injector && g_guestGrab.zombieKey == zombieKey) {
        BehaviourGrab::coopInject();
        g_guestGrab.injector = false;
    }
    if (generic == -1 || !local || !zombie || local->health() <= 0.0f) {
        if (generic == -1 || !zombie) guestGrabRelease();
        return;
    }

    // (the kill's camera, the third person's, before its pair: BehaviourGrab::update's thirdPersonRequest)
    if (flags & CoopLink::kGrabStepThirdPerson)
        if (CAM_PlayableActorCamera* camera = local->camera()) camera->thirdPersonRequest(0);
    if (passage) {
        if (auto* crouched = local->behaviours().first(kBehaviourCrouched))
            static_cast<BehaviourCrouched&>(*crouched->behaviour).keepWeaponLowered();
    } else if (g_guestGrab.zombieKey == 0) {
        g_guestGrab.loweredWeapon = local->weaponInUse() != nullptr;
        local->lowerWeapon(-1.0f);
    }
    g_guestGrab.zombieKey = zombieKey;

    std::unique_ptr<Behaviour> behaviour = local->behaviourTable().create(kBehaviourPairedAction);
    if (!behaviour) behaviour = std::make_unique<BehaviourPairedPlayer>();
    if (auto* paired = dynamic_cast<BehaviourPairedAction*>(behaviour.get())) {
        const AIManager* ai = AIManager::instance();
        constexpr i32 kAlignFixedFrame = 6;
        paired->configure(generic, zombie, ai ? ai->updates() : 0, 0, passage ? kAlignFixedFrame : kAlignOwnFacingMode,
                          done, frame);
        paired->partnerlessSet(true);
    }
    local->startDirect(g_guestGrab.paired, std::move(behaviour));

    const bool prompt = (flags & CoopLink::kGrabStepPrompt) != 0;
    g_guestGrab.injector = (flags & CoopLink::kGrabStepInjector) != 0;
    if (prompt != g_guestGrab.prompt) BehaviourGrab::coopCounterPrompt(prompt, g_guestGrab.injector);
    g_guestGrab.prompt = prompt;
}

// ... each frame: the counter pressed while the prompt is up goes to the host, which throws the zombie off (BehaviourGrab::coopCounter)
void guestGrabStep() {
    if (g_guestGrab.restoreWeapon && !g_guestGrab.zombieKey) {
        PlayerManager* players = PlayerManager::instance();
        PlayableActor* local = players ? players->actor() : nullptr;
        if (local && local->isRunning(kBehaviourPairedAction)) return;
        g_guestGrab.restoreWeapon = false;
        if (local && local->alive() && local->health() > 0 && local->puppet() && !local->inCrouchArea() &&
            !local->puppet()->inDeepWater() && !local->puppet()->weapon() && local->weaponInUse()) {
            local->raiseWeapon(true);
            Gear::trace(Gear::Channel::Coop, "coop guest restored weapon after grab\n");
        }
    }
    if (!g_guestGrab.prompt || !BehaviourGrab::coopCounterPressed(g_guestGrab.injector)) return;

    BehaviourGrab::coopCounterPrompt(false);
    g_guestGrab.prompt = false;
    Writer packet;
    packet.u8v(kPacketGrabCounter);
    packet.u32v(g_guestGrab.zombieKey);
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop guest grab counter sent zombie=%08X\n", g_guestGrab.zombieKey);
}

// The host: a guest's counter, to its zombie's grab
void grabCounterReceive(u8 from, Reader& reader) {
    const u32 zombieKey = reader.u32v();
    if (reader.bad) return;

    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    bool taken = false;
    for (const ZombieRef& zombie : zombies) {
        if (zombie.key != zombieKey || !zombie.actor) continue;
        if (const BehaviourRecord* record = zombie.actor->behaviours().first(kBehaviourGrab))
            if (auto* grab = dynamic_cast<BehaviourGrab*>(record->behaviour.get())) {
                taken = grab->coopCounter(from);
            }
    }
    Gear::trace(Gear::Channel::Coop, "coop host grab counter from=%u zombie=%08X taken=%d\n", unsigned(from), zombieKey,
                taken ? 1 : 0);
}

void biteReceive(Reader& reader) {
    const u32 zombieKey = reader.u32v();
    f32 damage = 0;
    reader.read(&damage, sizeof damage);
    const bool lethal = reader.u8v() != 0;
    if (reader.bad) return;
    if (shownDead(zombieKey)) {
        Gear::trace(Gear::Channel::Coop, "coop guest bite from a zombie dead here dropped zombie=%08X\n", zombieKey);
        return;
    }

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
        if (!zombie.spawner) continue;  // (the previous survivor's is made from its record: kPacketLastZombie)
        const ZombieLook& look = zombie.look;
        const auto sent = g_zombieLookSent.find(zombie.key);
        if (!look.known || (!all && sent != g_zombieLookSent.end() && sent->second == zombie.actor)) continue;

        g_zombieLookSent[zombie.key] = zombie.actor;
        Writer packet;
        packet.u8v(kPacketZombieLook);
        packet.u32v(zombie.key);
        packet.u32v(zombie.spawner->object->saveKeyGet());  // its spawner's (a horde's zombie's own key is another)
        lookWrite(packet, look.family, look.manager, look.data);
        packet.i32v(look.outfit);
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    }
}

void zombieLookReceive(Reader& reader) {
    const u32 key = reader.u32v();
    const u32 spawnerKey = reader.u32v();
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
    g_zombieSpawnerOf[key] = spawnerKey;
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

void ladderSend(u32 key) {
    Writer packet;
    packet.u8v(kPacketLadder);
    packet.u32v(key);
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

void ladderReceive(Reader& reader) {
    const u32 key = reader.u32v();
    if (reader.bad) return;

    Ladder* ladder = modelOfKey<Ladder>(key);
    const bool unfolded = ladder && ladder->up().reachPosition();
    if (ladder && !unfolded) {
        CoopLink::applyingSet(true);
        ladder->coopUnfold();
        CoopLink::applyingSet(false);
        Gear::trace(Gear::Channel::Coop, "coop guest ladder key=%08X unfolded\n", key);
    }
}

// Every player into the chute: the local player, when it is not where the entering one stood, is moved there (facing as it does)
// and falls as that one does
Gear::Vec3 g_zoneEnteredAt{};

void chuteJoin(const Gear::Vec3& at) {
    PlayerManager* players = PlayerManager::instance();
    const HumanPuppet* own = players ? players->puppet() : nullptr;
    if (!own) return;

    const Gear::Vec3 feet = own->position();
    const f32 flat = std::sqrt((feet.x - at.x) * (feet.x - at.x) + (feet.y - at.y) * (feet.y - at.y));
    const bool move = flat > kChuteTogether || std::fabs(feet.z - at.z) > kChuteTogether;
    if (move) {
        Gear::Mat4 to;
        own->object->matrixGetM44(&to);
        to.m[12] = at.x, to.m[13] = at.y, to.m[14] = at.z;
        players->teleport(to);
    }
    Gear::trace(Gear::Channel::CoopEvent, "coop chute join at=%.2f,%.2f,%.2f from=%.2f,%.2f,%.2f moved=%d\n",
                double(at.x), double(at.y), double(at.z), double(feet.x), double(feet.y), double(feet.z), move ? 1 : 0);
}

void eventStartReceive(Reader& reader) {
    const u32 key = reader.u32v();
    Gear::Vec3 at{};
    reader.read(&at, sizeof at);
    if (reader.bad) return;

    if (!chuteEvent(key) && key != kTowerEvacEvent) return;

    ActivatorEvent* event = modelOfKey<ActivatorEvent>(key);
    const bool already = event && event->running();
    if (event && !already && !event->over()) {
        // Guests can enter the chute first. Never move someone back to the
        // entrance once their own fall has begun or finished.
        if (chuteEvent(key)) chuteJoin(at);
        // Wake scripted events before queuing their start on the guest.
        if (key == kTowerEvacEvent || key == kRavensChuteEvent) {
            g_AIFunctionTable->OBJ_ControlApplySet(event->object, 1);
            g_AIFunctionTable->MDF_ControlApplySet(event->modifier, 1);
        }
        event->coopStart();
    }
    Gear::trace(Gear::Channel::Coop, "coop guest event key=%08X found=%d already=%d\n", key, event ? 1 : 0,
                already ? 1 : 0);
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
    // A guest's unlock opens the door, as its use's end does where the door is the machine's own (DoorBlocker::useEnd, 0x1016E110:
    // the padlocks switched off, lockOpen for its user), which a guest's door leaves to the host (ours, coop.md 12.41)
    if (!on) {
        if (lock.unlockOpensDoor()) {
            door->padlocksSet(false);
            PlayerManager* players = PlayerManager::instance();
            if (!door->locked() && door->state() == Door::kClosed)
                door->lockOpen(players ? players->player(from) : nullptr);
        }
    }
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
        if (!zombie.spawner) continue;
        const ZombieLook& look = zombie.look;
        Gear::trace(
            Gear::Channel::Coop,
            "coop %s zombie look key=%08X known=%d family=%d manager=%d outfit=%d shape=%d head=%d skin=%d,%d body=%d,%d,%d,%d acc=%d hat=%d\n",
            g_session->isHost() ? "host" : "guest", zombie.key, look.known ? 1 : 0, look.family, look.manager,
            look.outfit, look.data.shape, look.data.head, look.data.skinSet, look.data.skinColor, look.data.upBodyMat,
            look.data.upBodyColor, look.data.lowBodyMat, look.data.lowBodyColor, look.data.accessory,
            look.data.hasHat ? 1 : 0);
    }
}


void zombieStatesSend(const std::vector<ZombieRef>& zombies) {
    zombieLooksSend(zombies);

    const u32 hostMilliseconds = u32(g_session->timeMilliseconds());
    // A zombie the last states named and these don't is gone on the host (its object destroyed: an explosive's blast kills it
    // outright, ActorDamage's kPafTypeKilled, and a corpse decays). This event is reliable.
    std::vector<u32> named;
    named.reserve(zombies.size());
    for (const ZombieRef& zombie : zombies) named.push_back(zombie.key);
    for (const u32 key : g_zombiesNamed) {
        if (std::find(named.begin(), named.end(), key) != named.end()) continue;

        Writer packet;
        packet.u8v(kPacketZombieShown);
        packet.u32v(hostMilliseconds);
        packet.u32v(key);
        packet.u8v(kZombieEventGone);
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
        Gear::trace(Gear::Channel::Coop, "coop host zombie gone key=%08X t=%u\n", key, hostMilliseconds);
    }
    g_zombiesNamed = std::move(named);
    Writer packet;
    packet.bytes.reserve(std::min(kZombiePacketBytes, kZombieHeaderBytes + zombies.size() * kZombieFullBytes));
    for (size_t i = 0; i < zombies.size();) {
        packet.bytes.clear();
        packet.u8v(kPacketZombieStates);
        packet.u32v(hostMilliseconds);
        packet.u16v(0);
        u16 count = 0;
        while (i < zombies.size()) {
            const ZombieRef& zombie = zombies[i];
            const Pose pose = poseOf(zombie.actor->object);
            const bool upright = std::abs(pose.sight[2]) < 1e-6f && std::abs(pose.banking[0]) < 1e-6f &&
                                 std::abs(pose.banking[1]) < 1e-6f && std::abs(pose.banking[2] - 1) < 1e-6f;
            const BaseEnemy_Puppet* body = zombie.actor->body();
            const i32 action = body ? body->actions().action() : kNoAction;
            const i32 kit = body ? body->actions().kitAction() : -1;
            const u16 speed =
                u16(std::clamp(body ? body->actions().speed() : 1.0f, 0.0f, 65.0f) * kActionSpeedScale + 0.5f);
            // All defaults are local to this record. A dropped packet never
            // invalidates a later snapshot or a mid-game join.
            const u8 fields = (upright ? kUprightPose : 0) | (zombie.ordinal ? kHasOrdinal : 0) |
                              (kit != action ? kHasKitOverride : 0) | (speed != kActionSpeedScale ? kHasSpeed : 0);
            if (packet.bytes.size() + zombieStateBytes(fields) > kZombiePacketBytes) break;
            ++i;
            ++count;
            const bool dead = !(0.0f < zombie.actor->health() || zombie.actor->reviving());
            packet.u32v(zombie.key);
            packet.u8v(fields | (!dead && zombie.actor->finishHimOffered() ? kCanFinish : 0) |
                       (!dead && zombie.actor->isRunning(kBehaviourPairedAction) ? kPairedAction : 0));
            if (fields & kHasOrdinal) packet.u16v(zombie.ordinal);
            packet.raw(&pose, upright ? 5 * sizeof(f32) : sizeof pose);
            packet.i32v(action);
            if (fields & kHasKitOverride) packet.i32v(kit);
            if (fields & kHasSpeed) packet.u16v(speed);
            packet.u8v(body ? body->actions().plays() : 0);
            packet.u16v(u16(body ? body->categoryCurrent() : 0));
            const bool burning = body && body->effects().burning();
            const bool ragdolled = body && (body->ragdollFlagsGet() & 1) != 0;
            u8 flags = (burning ? kZombieBurning : 0) | (ragdolled ? kZombieRagdoll : 0) | (dead ? kZombieDead : 0);
            if (body && body->ragdollFull()) flags |= kZombieFullRagdoll;
            if (zombie.actor->coopCarrier()) flags |= kZombieCarrier;
            if (zombie.actor->jammerDeathHandled()) flags |= kZombieJammerOff;
            if (zombie.actor->object->controlRenderGet()) flags |= kZombieActorVisible;
            if (body && body->object && body->object->controlRenderGet()) flags |= kZombieBodyVisible;
            packet.u8v(flags);
            packet.u16v(healthPacked(zombie.actor->healthOf(false)));
            packet.u16v(healthPacked(zombie.actor->healthOf(true)));

            if (!Gear::traceOn(Gear::Channel::Coop)) continue;
            const Gear::Vec3 position{pose.position[0], pose.position[1], pose.position[2]};
            Gear::trace(
                Gear::Channel::Coop,
                "coop host zombie t=%u key=%08X n=%u x=%.3f y=%.3f z=%.3f action=%d burning=%d kit=%d plays=%u speed=%.2f\n",
                hostMilliseconds, zombie.key, unsigned(zombie.ordinal), double(position.x), double(position.y),
                double(position.z), body ? body->actions().action() : kNoAction, int(burning),
                body ? body->actions().kitAction() : -1, unsigned(body ? body->actions().plays() : 0),
                double(body ? body->actions().speed() : 1.0f));
        }

        std::memcpy(packet.bytes.data() + kZombieHeaderBytes - sizeof count, &count, sizeof count);
        Gear::trace(Gear::Channel::Coop, "coop zombie packet count=%u bytes=%zu\n", unsigned(count),
                    packet.bytes.size());
        g_session->sendToAll(coop::Channel::State, packet.bytes.data(), packet.bytes.size(), false);
    }
}

// The game flow is playing: not loading a level, whose swap drops the zombies a guest would make or remove
bool flowPlaying() {
    Universe* universe = Universe::instance();
    return universe && universe->gameFlow().current() == GameFlow::kPlay;
}

// The host of a co-op new game (CoopLink::nightmareSkipSet): a few frames into the Nightmare's play (the mission manager has taken
// its +0xB4 there, docs/deviations.md T205), its exit airlock's load (SynchroLoading::load, 0x101B46E0: the state its
// m_TargetMapByMission picks, the Safe House's M01M02_SafeHouseRoomSASS, with its m_TargetMapId and mode), as the door does after
// the title cinematic; the guests follow the host's level change. Ours, coop.md 12.34
void nightmareSkipStep() {
    if (!g_nightmareSkip || !flowPlaying()) return;
    // only in the Nightmare (a skip asked for a session that never reached it is not done in another level)
    Universe* universe = Universe::instance();
    if (!universe || !universe->loading().isLoaded(kNightmareState)) {
        g_nightmareSkip = false;
        return;
    }
    if (++g_nightmareSkipFrames < kNightmareSkipFrames) return;

    g_nightmareSkip = false;
    for (SynchroLoading* door : SynchroLoading::allInstances()) {
        if (!door || door->stateToPick() == 0) continue;

        Gear::trace(Gear::Channel::Coop, "coop host skips the Nightmare: state %08X\n", door->stateToPick());
        door->load();
        return;
    }
    Gear::trace(Gear::Channel::CoopEvent, "coop host could not skip the Nightmare: no airlock state\n");
}

// A stall or a lost state batch does not retire a body. The host sends a reliable
// Gone event for both living zombies and corpses when they leave the world.
void zombiesReconcile() {
    if (!g_clockOffsetKnown || !g_batchSeen || !flowPlaying()) return;

    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    for (auto& entry : g_zombieHeard) entry.second.seen = false;
    for (const ZombieRef& zombie : zombies) {
        if (!zombie.spawner)
            continue;  // (the previous survivor's goes with the host's word: its record, its gone event)
        const auto heard = g_zombieHeard.find(zombie.key);
        const auto host = g_zombieLooks.find(zombie.key);
        const bool differs = host != g_zombieLooks.end() && zombie.look.known && !(zombie.look == host->second);
        if (!differs && heard != g_zombieHeard.end() && !heard->second.seen) {
            heard->second.seen = true;
            continue;
        }

        g_replicas.erase(zombie.actor);
        g_corpses.erase(zombie.actor);
        zombieCopyRemove(zombie);
        Gear::trace(Gear::Channel::Coop, "coop guest zombie removed key=%08X\n", zombie.key);
    }
}

void zombieStatesReceive(Reader& reader) {
    const u32 hostMilliseconds = reader.u32v();
    const u16 count = reader.u16v();
    if (reader.bad || count > kZombiesPerBatch) return;

    // Large groups use multiple packets for one tick. Count the first arrival
    // once so the jitter estimate doesn't depend on the number of zombies.
    if (!g_clockOffsetKnown || hostMilliseconds > g_clockSampleAt) {
        g_clockSampleAt = hostMilliseconds;
        g_zombieDelay.arrive(double(g_session->timeMilliseconds()) - hostMilliseconds, kSendPeriodSeconds * 1000.0,
                             15.0);
        if (!g_clockOffsetKnown || std::fabs(g_zombieDelay.least - g_clockOffset) > kClockResetMilliseconds)
            g_clockOffset = g_zombieDelay.least;
        g_clockOffsetKnown = true;
    }

    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);

    // Mark each surviving actor once instead of scanning the full spawner list
    // for every replica. Check the object too, since entity addresses get reused.
    for (const ZombieRef& zombie : zombies) {
        auto found = g_replicas.find(zombie.actor);
        if (found != g_replicas.end() &&
            g_AIFunctionTable->SCR_ObjRefResolve(found->second.objectRef) == zombie.actor->object)
            found->second.listed = true;
    }
    for (auto it = g_replicas.begin(); it != g_replicas.end();) {
        Replica& replica = it->second;
        if (replica.listed) {
            replica.listed = false;
            ++it;
            continue;
        }
        // A reset may have orphaned a still-visible actor.
        OBJ* obj = g_AIFunctionTable->SCR_ObjRefResolve(replica.objectRef);
        if (obj && instanceOf<BunnyActor>(obj) == it->first && replica.key != kPlayerZombieKey)
            g_AIFunctionTable->OBJ_DestroyRequest(obj);
        g_corpses.erase(it->first);
        it = g_replicas.erase(it);
    }

    g_batchSeen = true;
    u32 matched = 0;
    u32 made = 0;
    for (u16 i = 0; i < count; i++) {
        const u32 key = reader.u32v();
        const u8 interaction = reader.u8v();
        const u16 ordinal = (interaction & kHasOrdinal) ? reader.u16v() : 0;
        ZombieSample sample;
        sample.hostMilliseconds = hostMilliseconds;
        sample.canFinish = (interaction & kCanFinish) != 0;
        sample.paired = (interaction & kPairedAction) != 0;
        // Pose defaults supply the omitted vertical sight and up axis.
        if (!reader.read(&sample.pose, (interaction & kUprightPose) ? 5 * sizeof(f32) : sizeof(Pose))) return;
        sample.action = reader.i32v();
        sample.kitAction = (interaction & kHasKitOverride) ? reader.i32v() : sample.action;
        if (interaction & kHasSpeed) sample.speed = f32(reader.u16v()) / kActionSpeedScale;
        sample.plays = reader.u8v();
        sample.category = i16(reader.u16v());
        sample.flags = reader.u8v();
        sample.health = f32(reader.u16v()) / kHealthScale;
        sample.headHealth = f32(reader.u16v()) / kHealthScale;
        if (reader.bad) return;

        // states sent before the host's zombie went (a late unreliable batch) neither make nor move a copy of it
        const auto gone = g_zombieGoneAt.find(key);
        if (gone != g_zombieGoneAt.end()) {
            if (hostMilliseconds <= gone->second) continue;
            g_zombieGoneAt.erase(gone);
        }

        u32& latest = g_zombieHeard[key].at;
        if (hostMilliseconds < latest) continue;
        latest = hostMilliseconds;

        // The host has this zombie and this guest has none at that spawner: it makes one (a few a frame)
        const auto matches = [key](const ZombieRef& zombie) { return zombie.key == key; };
        auto firstMatch = std::find_if(zombies.begin(), zombies.end(), matches);
        const bool present = firstMatch != zombies.end();
        const u64 nowMs = g_session->timeMilliseconds();
        const auto madeBefore = g_zombieMadeAt.find(key);
        const bool asked =
            madeBefore != g_zombieMadeAt.end() && nowMs < madeBefore->second + kZombieMakeRetryMilliseconds;
        const auto look = g_zombieLooks.find(key);
        const bool checkPending = asked && nowMs >= madeBefore->second + kSpawnerWakeMilliseconds;
        if (!present && (!asked || checkPending) && look != g_zombieLooks.end() && made < kZombiesMadePerBatch &&
            flowPlaying()) {
            // (its spawner's key: a horde's zombie has its own, coop.md 12.66)
            const auto of = g_zombieSpawnerOf.find(key);
            const u32 spawnerKey = of != g_zombieSpawnerOf.end() ? of->second : key;
            for (AI_Spawner_Template* spawner : AI_Spawner_Template::allInstances()) {
                if (!spawner || !spawner->object || spawner->object->saveKeyGet() != spawnerKey) continue;

                // The guest may still be outside the trigger that keeps the spawner awake.
                // Consume an unprocessed request once, never duplicate an in-flight entity.
                if (checkPending) {
                    if (spawnerKey == key && spawner->coopSpawnPending()) {
                        spawner->coopSpawnProcess();
                        g_zombieMadeAt[key] = nowMs;
                        ++made;
                    }
                    break;
                }
                g_zombieMadeAt[key] = nowMs;
                if (spawnerKey == key) {
                    // Revisit sections roll their active spawners independently. A dormant
                    // guest spawner never processes coopSpawnAsk in update(). Wake only
                    // the placed spawner for the zombie the host actually sent.
                    if (!g_AIFunctionTable->OBJ_IsApply(spawner->object))
                        g_AIFunctionTable->OBJ_ControlApplySet(spawner->object, 1);
                    spawner->coopSpawnAsk(look->second);
                } else if (OBJ* copy = spawner->coopHordeSpawn(look->second)) {
                    CoopLink::hordeSpawned(*spawner, copy, key);
                    zombies.clear();
                    zombiesCollect(zombies);  // the rebuild invalidates the old iterator
                    firstMatch = std::find_if(zombies.begin(), zombies.end(), matches);
                }
                made++;
                break;
            }
        }

        for (auto candidate = firstMatch; candidate != zombies.end(); ++candidate) {
            const ZombieRef& zombie = *candidate;
            if (zombie.key != key || zombie.ordinal != ordinal) continue;

            Replica& replica = g_replicas[zombie.actor];
            if (!replica.objectRef) replica.objectRef = g_AIFunctionTable->OBJ_ObjRefGet(zombie.actor->object);
            replica.key = key;
            replica.ordinal = ordinal;
            if (!replica.samples.empty() && replica.samples.back().hostMilliseconds >= hostMilliseconds) break;

            g_zombieMadeAt.erase(key);
            if (!zombie.actor->d2e()) zombie.actor->coopCarrierSet((sample.flags & kZombieCarrier) != 0);
            if ((sample.flags & kZombieDead) && zombie.actor->explosive())
                if (auto* body = dynamic_cast<BunnyPuppet*>(zombie.actor->body())) body->gasLeakSet(false);
            // Guests skip the AI death behaviour that switches off the nurse's jammer.
            if (zombie.actor->jammer() && (sample.flags & (kZombieJammerOff | kZombieDead)) &&
                !zombie.actor->jammerDeathHandled()) {
                zombie.actor->jammerDeathHandledSet();
                Gear::trace(Gear::Channel::Coop, "coop guest jammer disabled key=%08X\n", key);
            }
            // A local scripted section can leave a perfectly matched actor or its puppet
            // dormant. Restore visible host replicas before their next update, including
            // the first grab. The nurse's teleport has its own visibility events.
            if (!zombie.actor->jammer()) {
                const auto wake = [&](OBJ* obj, u8 flag) {
                    if (!obj || !(sample.flags & flag)) return;
                    if (!g_AIFunctionTable->OBJ_IsApply(obj)) g_AIFunctionTable->OBJ_ControlApplySet(obj, 1);
                    if (!obj->controlRenderGet()) obj->controlRenderSet(true);
                };
                wake(zombie.actor->object, kZombieActorVisible);
                if (auto* body = zombie.actor->body()) wake(body->object, kZombieBodyVisible);
            }
            // Show both sides of a grab on arrival, including the first unpaired
            // state. Let the interpolation clock catch up without rewinding.
            if (sample.paired || (!replica.samples.empty() && replica.samples.back().paired)) {
                replica.pairedFloor = hostMilliseconds;
                replica.correction = {};
            }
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
bool replicaShown(const Replica& replica, double shownMilliseconds, Pose& pose, i32& action,
                  const ZombieSample** current = nullptr) {
    if (replica.samples.empty()) return false;

    const auto timeOf = [](const ZombieSample& sample) { return sample.hostMilliseconds; };
    const double at = std::max(shownMilliseconds, double(replica.samples.front().hostMilliseconds));
    bool ahead = false;
    pose = poseAtTime(replica.samples, at, timeOf, ahead);

    // the action of the state at the time shown, so the clip goes with the place (the latest's ran a delay ahead of it: an attack
    // begun before the zombie came, a stop's clip while it still walked; ours, coop.md 12.68)
    const ZombieSample* shown = &replica.samples.front();
    for (const ZombieSample& sample : replica.samples)
        if (double(sample.hostMilliseconds) <= at) shown = &sample;
    action = shown->action;
    if (current) *current = shown;

    return true;
}

// ... and the same with the easing over a late state, for the copy shown this frame (replicaPlace)
bool replicaShownEased(Replica& replica, double shownMilliseconds, Pose& pose, i32& action,
                       const ZombieSample** current) {
    if (!replicaShown(replica, shownMilliseconds, pose, action, current)) return false;

    const double at = std::max(shownMilliseconds, double(replica.samples.front().hostMilliseconds));
    pose = poseCorrected(
        replica.correction, replica.samples, at, [](const ZombieSample& sample) { return sample.hostMilliseconds; },
        g_AIFunctionTable->TIME_GetDT());

    return true;
}

double hostMillisecondsShown() { return double(g_session->timeMilliseconds()) - g_clockOffset - g_zombieDelay.value; }

}  // namespace

namespace {

// The host: the world frozen while every player in the session has its pause menu open, running again as soon as one
// closes it or leaves; the guests are told, and freeze their own world with it
void pausesFreeze() {
    bool all = g_paused[coop::kHostPlayerId];
    std::array<bool, coop::kMaxPlayers> present{};
    present[coop::kHostPlayerId] = true;
    for (int i = 0; i < g_session->peerCount(); i++) {
        coop::Peer peer;
        if (!g_session->peer(i, peer) || peer.playerId >= coop::kMaxPlayers) continue;
        present[peer.playerId] = true;
        all = all && g_paused[peer.playerId];
    }

    for (u8 id = 1; id < coop::kMaxPlayers; id++)
        if (!present[id]) g_paused[id] = false;  // (one who left is paused no more)
    if (all == g_frozen) return;

    g_frozen = all;
    if (all)
        g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
    else
        g_AIFunctionTable->WOR_UnPauseApply(0, 0, 0, 0);
    Gear::trace(Gear::Channel::Coop, "coop world %s\n", all ? "frozen: everyone is paused" : "runs again");
    const u8 packet[2] = {kPacketPause, u8(all)};
    g_session->sendToAll(coop::Channel::Events, packet, sizeof packet, true);
}

void pauseReceive(u8 from, Reader& reader) {
    const u8 on = reader.u8v();
    if (reader.bad || from >= coop::kMaxPlayers) return;

    if (g_session->isHost()) {
        g_paused[from] = on != 0;
        Gear::trace(Gear::Channel::CoopEvent, "coop pause of player %u: %d\n", unsigned(from), int(on));
        return;
    }

    // A guest: the host's world frozen or running again, and this one's with it
    if (bool(on) == g_frozen) return;
    g_frozen = on != 0;
    if (g_frozen)
        g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
    else
        g_AIFunctionTable->WOR_UnPauseApply(0, 0, 0, 0);
    Gear::trace(Gear::Channel::Coop, "coop world %s (the host's)\n", g_frozen ? "frozen" : "runs again");
}

}  // namespace

namespace {

// --- The pickups (coop.md 12.28): the host owns the world's items ---

u64 pickupKey(bool runtime, u32 id) { return u64(runtime) << 32 | id; }

bool pickupIn(const std::vector<u64>& list, u64 key) { return std::find(list.begin(), list.end(), key) != list.end(); }

// A pickup's id: the host's number of a copy made in game, else its object's save key
bool pickupRuntime(const PickableObject& pickup) { return pickup.coopId() != 0; }
u32 pickupId(const PickableObject& pickup) { return pickup.coopId() ? pickup.coopId() : pickup.object->saveKeyGet(); }

PickableObject* pickupFind(bool runtime, u32 id) {
    if (!runtime) return modelOfKey<PickableObject>(id);

    const auto found = g_pickups.find(id);
    return found != g_pickups.end() && found->second.object ? instanceOf<PickableObject>(found->second.object)
                                                            : nullptr;
}

// [I] One copy per party: the mission items, the map's pieces and the letters go to the host's inventory (the party's,
// whose missions and scripts read it) whoever picks them up
bool partyItem(i32 type) {
    if (CoopLink::personalKit(type) || (kBackpackFirstType <= type && type <= kBackpackLastType)) return false;
    return AppInventory::questItem(type) || (kMapPieceFirstType <= type && type <= kMapPieceLastType);
}

Inventory* localInventory() {
    PlayerManager* players = PlayerManager::instance();
    Player* local = players ? players->player(0) : nullptr;
    return local && local->actor ? local->actor->inventory() : nullptr;
}

i32 currentMapId() {
    Universe* universe = Universe::instance();
    return universe ? universe->gameFlow().mapId() : -1;
}

// M14 confiscates each inventory locally. The recovery backpack ends that state.
bool g_churchPlaced = false;

bool churchArena() {
    const DRCManager* drc = DRCManager::instance();
    return drc && drc->inventory() && drc->inventory()->naked() && currentMapId() == 6;
}

void churchPlace(PlayerManager& players) {
    // CG_TheCage rises during the encounter. Keep the spawn on the fixed arena floor.
    const u8 slot = g_session->localPlayerId();
    Gear::Mat4 to = Gear::Mat4::identity();
    to.m[0] = to.m[5] = 0;
    to.m[1] = 1;
    to.m[4] = -1;
    to.m[12] = 113.178f + (slot >= 2 ? 0.65f : 0.0f);
    to.m[13] = 12.096f + ((slot & 1) ? 0.33f : -0.33f);
    to.m[14] = -0.59f;
    players.teleport(to);
    g_churchPlaced = true;
    Gear::trace(Gear::Channel::CoopEvent, "coop church cage slot=%u\n", unsigned(slot));
}

void churchStep() {
    if (!churchArena()) {
        g_churchPlaced = false;
        return;
    }
    PlayerManager* players = PlayerManager::instance();
    if (g_churchPlaced || !players || !players->puppet() || !players->spawned()) return;
    if (GameFlow::instance()->flags() & GameFlow::kFlagCinematicCamera) return;
    churchPlace(*players);
}

void matrixWrite(Writer& packet, const Gear::Mat4& matrix) { packet.raw(&matrix, sizeof matrix); }
Gear::Mat4 matrixRead(Reader& reader) {
    Gear::Mat4 matrix = Gear::Mat4::identity();
    reader.read(&matrix, sizeof matrix);
    return matrix;
}

// A copy of an item's pickup as the game makes one (the template of the local player's inventory, as RessourceSpawner::add and
// PlayableActor::itemLeftover make theirs), at `matrix`
OBJ* pickupCopyMake(i32 type, i32 count, i32 max, bool invisible, const Gear::Mat4& matrix) {
    Inventory* inventory = localInventory();
    OBJ* model = inventory ? inventory->itemTemplate(type) : nullptr;
    if (!model) return nullptr;

    OBJ* copy = g_AIFunctionTable->OBJ_Duplicate(model);
    if (!copy) return nullptr;
    copy->matrixSetM44(&matrix);
    if (PickableObject* pickable = instanceOf<PickableObject>(copy)) {
        pickable->capacitySet(count);
        if (0 <= max) pickable->capacityMaxSet(max);
    }

    copy->controlRenderSet(!invisible);
    copy->controlApplySet(true);
    if (invisible) g_AIFunctionTable->OBJ_CustomBitsSet(copy, kPickupInvisibleBit, 0);
    return copy;
}

void pickupMadeSend(u32 id, const PickupCopy& copy, u8 to) {
    Writer packet;
    packet.u8v(kPacketPickupMade);
    packet.i32v(currentMapId());
    packet.u32v(id);
    packet.i32v(copy.type);
    packet.i32v(copy.count);
    packet.i32v(copy.max);
    packet.u8v(u8(copy.invisible));
    Gear::Mat4 matrix = Gear::Mat4::identity();
    copy.object->matrixGetM44(&matrix);
    matrixWrite(packet, matrix);
    if (to == coop::kNoPlayer)
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(to, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

// (`live`: taken now, not a record told to a player coming into the area: a kit's grab heard only then, 12.61)
void pickupGoneSend(bool runtime, u32 id, u8 to, bool live = true) {
    Writer packet;
    packet.u8v(kPacketPickupGone);
    packet.u8v(u8(runtime));
    packet.u32v(id);
    packet.u8v(live ? 1 : 0);
    if (to == coop::kNoPlayer)
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(to, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

// The host: the guest whose claim is being taken (its grant is its kit: the others are given theirs, 12.61)
u8 g_pickupClaimer = coop::kNoPlayer;

// A kit given here: the grab's sound with it, as the taker heard it. A pickup's own (its kit's item 1, PickableObject::use,
// 0x101698D0) at this player's body; from a container, the inventory's take notice (0x2A, 0x101F3720's) at its camera
constexpr i32 kPickupSoundItem = 1;
constexpr i32 kNoticeTaken = 0x2A;
constexpr i64 kSoundItemNoSlot = -1;

void kitSoundPlay(PickableObject* pickup) {
    PlayerManager* players = PlayerManager::instance();
    PlayableActor* local = players ? players->actor() : nullptr;
    if (pickup && local && local->object) {
        pickup->sounds().playItem(kPickupSoundItem, false, local->object, 0, false, kSoundItemNoSlot);
        return;
    }
    if (const DRCManager* drc = DRCManager::instance())
        if (const AppInventory* inventory = drc->inventory()) inventory->notice(kNoticeTaken);
}

// The host: a guest's claim. The first wins: the pickup is taken here (its record, its triggers, its gone told to everyone)
// and the item granted to the claimer, or, a party item, put in the host's inventory; a claim of one already gone is answered
// with its gone
constexpr i32 kPrepperPadQuestItem = 0x208;  // the quest items' pad, its count the level (APPQuestItems, 0x10211890)
constexpr i32 kPrepperPadWorkbenchItem = 0x209;  // the workbench's pad (Inventory::itemInstance, 0x10249EC0)
struct PartyGear {
    i32 padLevel = 0;
    i32 backpack = -1;
};
PartyGear g_partyGearSent;

PartyGear g_partyGearWanted;
std::vector<CoopLink::BagItem> g_pendingBag;
constexpr u32 kBagCinematic = 0x87D1324B;  // CineEVT_RTC_SafeHouse_M01_BOB

bool gearReady() {
    const DRCManager* drc = DRCManager::instance();
    return drc && drc->inventory() && drc->questItems() && drc->questItems()->isReady() && localInventory();
}

bool churchPickup(bool runtime, u32 id) { return !runtime && (id == kChurchPistol || id == kChurchBackpack); }

void pickupGrantSend(const PickableObject& pickup, bool runtime, u32 id, u8 to) {
    Writer packet;
    packet.u8v(kPacketPickupGrant);
    packet.u8v(u8(runtime));
    packet.u32v(id);
    packet.i32v(pickup.inventoryType());
    packet.i32v(pickup.capacityCount());
    packet.i32v(pickup.capacityMax());
    Gear::Mat4 matrix = Gear::Mat4::identity();
    pickup.object->matrixGetM44(&matrix);
    matrixWrite(packet, matrix);
    if (to == coop::kNoPlayer)
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(to, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

// The workbench may stream in later on the host. Hold only one request per peer,
// scoped to this world. Only the host's actual pickup can authorize a grant.
struct PadClaim {
    u32 id = 0;
    bool pending = false;
};
std::array<PadClaim, coop::kMaxPlayers> g_padClaims{};

void pickupResolve(u8 from, bool runtime, u32 id, bool pad) {
    PickableObject* pickup = pickupFind(runtime, id);
    const bool gone = pickupIn(g_pickupsGone, pickupKey(runtime, id));
    if (pad && !runtime && !gone) {
        if (pickup && pickup->inventoryType() != kPrepperPadWorkbenchItem) return;
        if (!pickup || !gearReady()) {
            g_padClaims[from] = {id, true};
            return;
        }
    }
    if (!pickup || gone) {
        Gear::trace(Gear::Channel::CoopEvent, "coop pickup claim from=%u id=%08X refused: gone\n", unsigned(from), id);
        pickupGoneSend(runtime, id, from, false);
        return;
    }

    const i32 type = pickup->inventoryType();
    const bool party = partyItem(type) || churchPickup(runtime, id);
    if (!party) pickupGrantSend(*pickup, runtime, id, from);

    Gear::trace(Gear::Channel::CoopEvent, "coop pickup claim from=%u id=%08X type=%d %s\n", unsigned(from), id, type,
                party ? "to the party (the host's inventory)" : "granted");
    g_pickupClaimer = from;
    pickup->takenBy(party ? localInventory() : nullptr);
    g_pickupClaimer = coop::kNoPlayer;
}

void pickupClaimReceive(u8 from, Reader& reader) {
    const bool runtime = reader.u8v() != 0;
    const u32 id = reader.u32v();
    const i32 type = reader.i32v();
    if (reader.bad || from >= coop::kMaxPlayers) return;
    pickupResolve(from, runtime, id, type == kPrepperPadWorkbenchItem);
}

void padClaimsStep() {
    for (u8 from = 0; from < g_padClaims.size(); ++from) {
        PadClaim& claim = g_padClaims[from];
        if (!claim.pending) continue;
        claim.pending = false;
        pickupResolve(from, false, claim.id, true);
    }
}

// A guest: the host's grant of its claim: the item added to its inventory, its copy gone
void pickupGrantReceive(Reader& reader) {
    const bool runtime = reader.u8v() != 0;
    const u32 id = reader.u32v();
    const i32 type = reader.i32v();
    const i32 count = reader.i32v();
    const i32 max = reader.i32v();
    const Gear::Mat4 matrix = matrixRead(reader);
    if (reader.bad) return;

    if (Inventory* inventory = localInventory()) inventory->add(type, matrix, count, max, true);
    Gear::trace(Gear::Channel::CoopEvent, "coop pickup granted id=%08X type=%d count=%d\n", id, type, count);
    const u64 key = pickupKey(runtime, id);
    if (pickupIn(g_pickupsGone, key)) return;
    g_pickupsGone.push_back(key);
    if (PickableObject* pickup = pickupFind(runtime, id)) pickup->removed();
    if (runtime) g_pickups.erase(id);
}

// A guest: a pickup gone on the host: its copy here goes
void pickupGoneReceive(Reader& reader) {
    const bool runtime = reader.u8v() != 0;
    const u32 id = reader.u32v();
    const bool live = reader.u8v() != 0;
    if (reader.bad) return;

    const u64 key = pickupKey(runtime, id);
    if (pickupIn(g_pickupsGone, key)) return;
    g_pickupsGone.push_back(key);
    PickableObject* pickup = pickupFind(runtime, id);
    Gear::trace(Gear::Channel::Coop, "coop pickup gone id=%08X%s\n", id, pickup ? "" : " (none here)");
    if (pickup && live && CoopLink::personalKit(pickup->inventoryType()))
        kitSoundPlay(pickup);  // (another player's kit: this one's comes, 12.61)
    if (pickup) pickup->removed();
    if (runtime) g_pickups.erase(id);
}

// A guest: a copy the host made in this level, made here with the host's number
void pickupMadeReceive(Reader& reader) {
    const i32 map = reader.i32v();
    const u32 id = reader.u32v();
    PickupCopy copy;
    copy.type = reader.i32v();
    copy.count = reader.i32v();
    copy.max = reader.i32v();
    copy.invisible = reader.u8v() != 0;
    const Gear::Mat4 matrix = matrixRead(reader);
    if (reader.bad || map != currentMapId() || g_pickups.count(id) || pickupIn(g_pickupsGone, pickupKey(true, id)))
        return;

    g_pickupMaking = true;
    copy.object = pickupCopyMake(copy.type, copy.count, copy.max, copy.invisible, matrix);
    g_pickupMaking = false;
    if (!copy.object) return;

    if (PickableObject* pickable = instanceOf<PickableObject>(copy.object)) pickable->coopIdSet(id);
    g_pickups[id] = copy;
    Gear::trace(Gear::Channel::Coop, "coop pickup made id=%u type=%d count=%d (the host's)\n", id, copy.type,
                copy.count);
}

// The host: a guest's drop, made here (numbered and told to everyone, the dropper too, by pickupMade)
void pickupDropReceive(u8 from, Reader& reader) {
    const i32 type = reader.i32v();
    const i32 count = reader.i32v();
    const i32 max = reader.i32v();
    const Gear::Mat4 matrix = matrixRead(reader);
    if (reader.bad) return;

    Gear::trace(Gear::Channel::Coop, "coop pickup drop from=%u type=%d count=%d\n", unsigned(from), type, count);
    if (OBJ* copy = pickupCopyMake(type, count, max, false, matrix))
        CoopLink::pickupMade(copy, type, count, max, false);
}

// The host: a guest come into the host's level: the copies made in it, and the placed pickups taken from it
// The previous survivor's record on the wire (coop.md 12.39): its map, place, flags, score, backpack, items and DNA (reflx::encodeNode)
void lastZombieWrite(Writer& packet, const SaveManager::LastZombie& record) {
    packet.i32v(record.map);
    packet.i32v(record.backpackLevel);
    packet.raw(&record.position, sizeof record.position);
    packet.u32v(record.score);
    packet.u8v(u8((record.fake ? 1 : 0) | (record.infected ? 2 : 0)));
    packet.u16v(u16(std::min<size_t>(record.inventory.size(), 0xFFFF)));
    for (size_t i = 0; i < std::min<size_t>(record.inventory.size(), 0xFFFF); i++) {
        packet.i32v(record.inventory[i].type);
        packet.i32v(record.inventory[i].count);
    }
    const std::vector<u8> dna = record.dna.hash ? reflx::encodeNode(record.dna) : std::vector<u8>{};
    packet.u32v(u32(dna.size()));
    if (!dna.empty()) packet.raw(dna.data(), dna.size());
}

bool lastZombieRead(Reader& reader, SaveManager::LastZombie& record) {
    record.map = reader.i32v();
    record.backpackLevel = reader.i32v();
    reader.read(&record.position, sizeof record.position);
    record.score = reader.u32v();
    const u8 flags = reader.u8v();
    record.fake = (flags & 1) != 0;
    record.infected = (flags & 2) != 0;
    const u16 items = reader.u16v();
    for (u16 i = 0; i < items && !reader.bad; i++) {
        SaveManager::ZombieItem item;
        item.type = reader.i32v();
        item.count = reader.i32v();
        record.inventory.push_back(item);
    }
    const u32 size = reader.u32v();
    if (reader.bad || size > reader.bytes.size()) return false;
    if (size > 0) {
        std::vector<u8> dna(size);
        if (!reader.read(dna.data(), size)) return false;
        record.dna = reflx::decodeNode(dna);
    }
    return !reader.bad;
}

bool g_bagTaken = false;  // John Doe's bag was taken (coop.md 12.45)
bool g_playerZombieMake = false;  // a guest: the host's record came, its spawner may make the zombie once
SaveManager::LastZombie g_deathRecord;  // a guest: its own death's record, sent to the host at its rebirth (12.60)
bool g_deathRecordHeld = false;

void lastZombieSend(const SaveManager::LastZombie& record, i32 to) {
    Writer packet;
    packet.u8v(kPacketLastZombie);
    lastZombieWrite(packet, record);
    if (to < 0)
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(u8(to), coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::CoopEvent, "coop last zombie sent to=%d map=%d fake=%d at=%.2f,%.2f,%.2f\n", to,
                record.map, record.fake ? 1 : 0, double(record.position.x), double(record.position.y),
                double(record.position.z));
}

// The host: a guest's death's record is the session's now (its zombie made where the guest died, as the game's one previous
// survivor: the earlier one goes). A guest: the host's zombie's record, made here from it
void lastZombieReceive(u8 from, Reader& reader) {
    SaveManager::LastZombie record;
    if (!lastZombieRead(reader, record)) return;
    Universe* universe = Universe::instance();
    if (!universe) return;

    const SaveManager::LastZombie& was = universe->saves().lastZombie();
    const Gear::Vec3 moved = was.position - record.position;
    if (was.map != record.map || was.fake != record.fake || Gear::length(moved) > 0.01f)
        g_bagTaken = false;  // (another survivor's zombie, not this one sent again: a new bag, coop.md 12.45)
    universe->saves().lastZombieTake(record);
    playerZombieRemove();
    if (!g_session->isHost()) g_playerZombieMake = true;
    Gear::trace(Gear::Channel::CoopEvent, "coop last zombie from=%u map=%d fake=%d taken\n", unsigned(from), record.map,
                record.fake ? 1 : 0);
}

// The party's gear (ours, coop.md 12.40): the Prepper pad's level (Player::drcLevel, 0x1019A820) and the backpack (APPQuestItems::backpack,
// 0x10210AD0: 0 little, 1 medium, 2 big, −1 none) are everyone's: whoever takes the pad at the workbench or the bug-out bag from John
// Doe, every player has them. A machine's own rise goes out (a guest's to the host, the host's to everyone); one heard raises this
// machine's to it (the pad's level set as the game sets it, the backpack added as a loot's is)
constexpr i32 kCricketBatOfBag = 6;  // the cricket bat (weapon type 6)
constexpr i32 kPistolDiscoveryRankOfBag = 0x8F;  // the pistol's first-time line, skipped by the take (0x10097CD7)
PartyGear partyGearOwn() {
    PartyGear gear;
    PlayerManager* players = PlayerManager::instance();
    if (const Player* local = players ? players->player(0) : nullptr) gear.padLevel = local->drcLevel;
    if (const DRCManager* drc = DRCManager::instance())
        if (const APPQuestItems* quest = drc->questItems()) gear.backpack = quest->backpack();
    return gear;
}

void partyGearSend(const PartyGear& gear, i32 to) {
    Writer packet;
    packet.u8v(kPacketPartyGear);
    packet.i32v(gear.padLevel);
    packet.i32v(gear.backpack);
    if (to < 0)
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(u8(to), coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::CoopEvent, "coop party gear sent to=%d pad=%d backpack=%d\n", to, gear.padLevel,
                gear.backpack);
}

// For the checks and the user's logs: what the minimap's picture in picture reads (MiniMap's update, 0x101EDA10's caller), each
// time it changes: shown, the inventory naked, the pad held, the pad's level, the cinematic camera's flag
void minimapTrace() {
    PlayerManager* players = PlayerManager::instance();
    const Player* local = players ? players->player(0) : nullptr;
    const DRCManager* drc = DRCManager::instance();
    const GameFlow* flow = GameFlow::instance();
    if (!local || !drc || !flow) return;
    const AppInventory* slots = drc->inventory();
    const bool naked = slots && slots->naked();
    const bool cinematic = (flow->flags() & GameFlow::kFlagCinematicCamera) != 0;
    const DRCApplication* map = drc->applicationAt(DRCManager::kMiniMap);
    const bool on = map && map->on();
    const ActivatorEvent* current = players->cinematicCurrent();
    const u32 currentKey = current && current->object ? current->object->saveKeyGet() : 0;
    const i64 key = (local->minimapShown ? 1 : 0) | (naked ? 2 : 0) | (drc->hasPrepperPad() ? 4 : 0) |
                    (cinematic ? 8 : 0) | (i64(local->drcLevel) << 4) | (i64(flow->firePlayers()) << 12) |
                    (i64(currentKey) << 24) | (i64(on) << 56);
    static i64 last = -1;
    if (key == last) return;
    last = key;
    Gear::trace(Gear::Channel::Coop,
                "coop minimap shown=%d on=%d naked=%d pad=%d level=%d cinematic=%d fire=%X event=%08X\n",
                local->minimapShown ? 1 : 0, on ? 1 : 0, naked ? 1 : 0, drc->hasPrepperPad() ? 1 : 0, local->drcLevel,
                cinematic ? 1 : 0, unsigned(flow->firePlayers()), currentKey);
}

// [I] (ours, T577) Once a frame on a guest: the minimap left hidden by a cinematic that never gave it back (PlayerManager::cinematicSet
// hides it and cinematicRemove shows it again only for the current event; one that a load or the host's flow took away first,
// cinematicForget, leaves MiniMap.rdp applied and the map gone) is shown again once no cinematic is current and the HUD shows
// (coop.md 12.49)
void minimapGuard() {
    if (!CoopLink::guest()) return;
    const PlayerManager* players = PlayerManager::instance();
    const GameManager* game = GameManager::instance();
    DRCManager* drc = DRCManager::instance();
    auto* map = drc ? dynamic_cast<MiniMap*>(drc->applicationAt(DRCManager::kMiniMap)) : nullptr;
    if (!players || !map || !map->on() || players->cinematicCurrent() || (game && !game->hudGaugesShown())) return;

    // A live join can set up the map before the player's second camera exists.
    // Only repair an empty slot while the map itself owns the GamePad.
    Player* local = PlayerManager::instance()->player(0);
    if (local && local->drcLevel > 0 && !local->cameras[1] && drc->current() == DRCManager::kMiniMap &&
        !drc->requestPending() && map->camera() && flowPlaying())
        local->cameraSet(1, map->camera());
    if (map->visible()) return;
    map->visibleSet(true);
    Gear::trace(Gear::Channel::CoopEvent, "coop guest minimap shown again: no cinematic gave it back\n");
}

// Keep the absolute campaign gear across actor replacement and late quest initialization.
void partyGearStep() {
    if (!gearReady() || DRCManager::instance()->inventory()->naked()) return;
    Player* local = PlayerManager::instance()->player(0);
    const APPQuestItems* quest = DRCManager::instance()->questItems();
    Inventory* inventory = localInventory();
    PartyGear& wanted = g_partyGearWanted;
    wanted.padLevel = std::max(wanted.padLevel, local->drcLevel);
    wanted.backpack = std::max(wanted.backpack, quest->backpack());
    if (local->drcLevel == 0 && wanted.padLevel >= 2) inventory->add(kPrepperPadWorkbenchItem, 1, 1, true);
    if (wanted.padLevel > local->drcLevel || (wanted.padLevel && !quest->has(kPrepperPadQuestItem)))
        local->drcLevelSet(wanted.padLevel);
    if (wanted.backpack > quest->backpack()) inventory->add(kBackpackLittle + wanted.backpack, 1, 1, true);
    const PartyGear own = partyGearOwn();
    if (own.padLevel <= g_partyGearSent.padLevel && own.backpack <= g_partyGearSent.backpack) return;

    g_partyGearSent.padLevel = std::max(g_partyGearSent.padLevel, own.padLevel);
    g_partyGearSent.backpack = std::max(g_partyGearSent.backpack, own.backpack);
    partyGearSend(g_partyGearSent, g_session->isHost() ? -1 : i32(coop::kHostPlayerId));
}

void partyGearReceive(u8 from, Reader& reader) {
    PartyGear heard;
    heard.padLevel = reader.i32v();
    heard.backpack = reader.i32v();
    if (reader.bad || heard.padLevel < 0 || heard.padLevel > 5 || heard.backpack < -1 || heard.backpack > 2) return;
    const PartyGear own = partyGearOwn();
    g_partyGearWanted.padLevel = std::max(g_partyGearWanted.padLevel, heard.padLevel);
    g_partyGearWanted.backpack = std::max(g_partyGearWanted.backpack, heard.backpack);
    Gear::trace(Gear::Channel::CoopEvent, "coop party gear from=%u pad=%d backpack=%d (was %d, %d)\n", unsigned(from),
                heard.padLevel, heard.backpack, own.padLevel, own.backpack);
    // (a guest's own sent mark follows, so what it was given does not go back; the host's rise goes on to the others next frame)
    if (!g_session->isHost()) {
        g_partyGearSent.padLevel = std::max(g_partyGearSent.padLevel, heard.padLevel);
        g_partyGearSent.backpack = std::max(g_partyGearSent.backpack, heard.backpack);
    }
}

// John Doe's bag (ours, coop.md 12.45): the taker's machine sends what it was given (the bag and his loot's entries); every other
// machine gives its own player the same (as the take does: each added with its notice, the pistol's discovery line skipped) and
// empties its John Doe. Taken stays known for one made here later (a guest's copy, made from the host's record): g_bagTaken

void johnDoeEmpty() {
    for (PlayerZombieSpawner* spawner : PlayerZombieSpawner::allInstances())
        if (BunnyActor* zombie = spawner ? spawner->zombie() : nullptr) zombie->playerZombieLootEmpty();
}

void bagTakenWrite(Writer& packet, const std::vector<CoopLink::BagItem>& items) {
    packet.u8v(kPacketBagTaken);
    packet.u8v(u8(std::min<size_t>(items.size(), 255)));
    for (size_t i = 0; i < items.size() && i < 255; i++) {
        packet.i32v(items[i].type);
        packet.i32v(items[i].count);
    }
}

void bagTakenReceive(u8 from, Reader& reader) {
    std::vector<CoopLink::BagItem> items(reader.u8v());
    for (CoopLink::BagItem& item : items) {
        item.type = reader.i32v();
        item.count = reader.i32v();
    }
    if (reader.bad || (g_bagTaken && !items.empty())) return;

    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;
        Writer relay;
        bagTakenWrite(relay, items);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }

    if (!items.empty()) g_pendingBag = std::move(items);
    g_bagTaken = true;
    johnDoeEmpty();
}

// Keep a live handoff until the local survivor can receive it. Empty late-join
// snapshots only hide the bag. Never replay ammunition while waiting on the pistol.
void bagGrantStep() {
    if (g_pendingBag.empty() || !gearReady()) return;
    Inventory* inventory = localInventory();
    const DRCManager* drc = DRCManager::instance();
    const APPQuestItems* quest = drc->questItems();
    if (quest->backpack() < 0) inventory->add(kBackpackLittle, 1, 1, true);
    if (quest->backpack() < 0) return;

    constexpr i32 pistol = 1;  // SafeHouse_M01_BOB_CINE tests for this entry.
    const AppInventory* slots = drc->inventory();
    for (const auto& item : g_pendingBag) {
        if (item.type != pistol || slots->holds(pistol)) continue;
        if (DialogManager* dialogs = DialogManager::instance()) dialogs->skipRankSet(kPistolDiscoveryRankOfBag);
        inventory->add(pistol, item.count, -1, true);
        if (!slots->holds(pistol)) return;
    }
    for (const auto& item : g_pendingBag)
        if (item.type != pistol) inventory->add(item.type, item.count, -1, true);
    if (!slots->holds(kCricketBatOfBag)) inventory->add(kCricketBatOfBag, 1, -1, true);
    Gear::trace(Gear::Channel::CoopEvent, "coop bag granted locally: %zu items, pistol=%d\n", g_pendingBag.size(),
                int(slots->holds(pistol)));
    g_pendingBag.clear();
}

// A container as every machine names it (ours, coop.md 12.53, 12.54): a placed one by its object's save key (kind 0), a zombie's body by
// the zombie's session key (kind 1: the host's numbering, the same on every machine)
struct LootKey {
    u8 kind = 0;
    u32 key = 0;
    bool operator==(const LootKey& other) const { return kind == other.kind && key == other.key; }
};
constexpr u8 kLootPlaced = 0, kLootBody = 1;

LootKey lootKeyOf(const AI_InteractiveObjectCallback& container) {
    if (!container.object) return {};
    if (BunnyActor* bunny = instanceOf<BunnyActor>(container.object)) {
        std::vector<ZombieRef> zombies;
        zombiesCollect(zombies);
        for (const ZombieRef& zombie : zombies)
            if (zombie.actor == bunny) return {kLootBody, zombie.key};
        return {};
    }
    return {kLootPlaced, container.object->saveKeyGet()};
}

AI_InteractiveObjectCallback* lootOfKey(const LootKey& key) {
    if (key.key == 0) return nullptr;
    if (key.kind == kLootPlaced) return modelOfKey<AI_InteractiveObjectCallback>(key.key);
    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    for (const ZombieRef& zombie : zombies)
        if (zombie.key == key.key) return zombie.actor->loot();
    return nullptr;
}

// A mission item taken (ours, coop.md 12.53): out of a container or a pickup (key 0, the host's take, told with the pickup's gone).
// The taker's machine sends it (a guest's to the host, which relays it); every other machine gives its own player the item unless it
// has one already, and takes it out of its copy of the container (each machine's own, 12.28). The takes are remembered for the
// session (g_containerTaken): a container loaded later here (another level, a reload) loses them too (CoopLink::containerReady), and
// a player coming into an area is told the host's (12.54)
bool g_partyItemHeard = false;  // a heard item is being given (not sent again)
struct ContainerTake {
    LootKey container;
    i32 type = -1;
};
std::vector<ContainerTake> g_containerTaken;

void partyItemWrite(Writer& packet, const LootKey& container, i32 type, i32 count, bool give) {
    packet.u8v(kPacketPartyItem);
    packet.u8v(container.kind);
    packet.u32v(container.key);
    packet.i32v(type);
    packet.i32v(count);
    packet.u8v(give ? 1 : 0);
}

void partyItemSend(const LootKey& container, i32 type, i32 count, u8 except) {
    Writer packet;
    partyItemWrite(packet, container, type, count, true);
    if (!g_session->isHost()) {
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
        return;
    }
    for (int i = 0; i < g_session->peerCount(); i++) {
        coop::Peer peer;
        if (g_session->peer(i, peer) && peer.playerId != except && peer.playerId != coop::kHostPlayerId)
            g_session->send(peer.playerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    }
}

// The first entry of `type` out of this machine's copy of the container (with its save's record written, so a reload does not
// bring it back: 0x101BFBD0 as the close writes it)
bool containerTakeApply(const LootKey& key, i32 type) {
    AI_InteractiveObjectCallback* copy = lootOfKey(key);
    if (!copy) return false;
    for (i32 i = 0; i < copy->entryCount(); i++) {
        if (copy->item(i).type != type) continue;
        copy->remove(i);
        copy->recordWrite();
        return true;
    }
    return false;
}

void containerTakeRemember(const LootKey& key, i32 type) {
    if (key.key == 0) return;
    for (const ContainerTake& take : g_containerTaken)
        if (take.container == key && take.type == type) return;
    g_containerTaken.push_back({key, type});
}

void partyItemReceive(u8 from, Reader& reader) {
    LootKey container;
    container.kind = reader.u8v();
    container.key = reader.u32v();
    const i32 type = reader.i32v();
    const i32 count = reader.i32v();
    const bool give = reader.u8v() != 0;
    if (reader.bad) return;

    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;
        partyItemSend(container, type, count, from);
    }

    containerTakeRemember(container, type);
    const bool removed = container.key != 0 && containerTakeApply(container, type);

    Inventory* inventory = localInventory();
    const DRCManager* drc = DRCManager::instance();
    const APPQuestItems* quest = drc ? drc->questItems() : nullptr;
    const bool kit = CoopLink::personalKit(type);  // (a kit: one more, whatever this player holds, 12.61)
    const bool had = !kit && inventory && (inventory->has(type) || (quest && quest->has(type)));
    if (give && inventory && !had) {
        g_partyItemHeard = true;
        // The case grants an empty injector. Its count is the survivor's serum,
        // not the number of items. Use the normal pickup path for the loot HUD.
        if (type == CoopLink::kAutoInjector)
            inventory->add(type, 0, 1, true);
        else
            inventory->add(type, std::max(count, 1), -1, true);
        g_partyItemHeard = false;
        if (kit && container.key != 0) kitSoundPlay(nullptr);  // (a pickup's sound came with its gone)
    }
    Gear::trace(Gear::Channel::CoopEvent,
                "coop party item from=%u container=%u:%08X type=%d count=%d given=%d removed=%d\n", unsigned(from),
                unsigned(container.kind), container.key, type, count, int(give && inventory && !had), int(removed));
}

// Who loots what (ours, coop.md 12.54): a container or a body one player is looting is not offered to the others until that player
// closes it. The looter's machine sends its open and its close (kPacketLootBusy; a guest's to the host, which relays it); a player
// who leaves frees what it held
struct LootBusy {
    LootKey container;
    u8 player = coop::kNoPlayer;
};
std::vector<LootBusy> g_lootBusy;
constexpr u8 kPacketLootBusy = 42;  // a player opened or closed a container or a body: both ways, the host relays

// (a close carries what the looter left in it, `items`: every other copy is set to it, 12.63; a player gone's close carries none)
void lootBusyWrite(Writer& packet, const LootKey& key, u8 player, bool on,
                   const std::vector<AI_InteractiveObjectCallback::Item>* items = nullptr) {
    packet.u8v(kPacketLootBusy);
    packet.u8v(key.kind);
    packet.u32v(key.key);
    packet.u8v(player);
    packet.u8v(on ? 1 : 0);
    packet.u8v(items ? 1 : 0);
    if (!items) return;
    packet.u16v(u16(items->size()));
    for (const AI_InteractiveObjectCallback::Item& item : *items) {
        packet.i32v(item.type);
        packet.i32v(item.count);
    }
}

// What a looter left in a container at its close, by the container (12.63): a copy made later here (another level, a reload) takes it
std::map<std::pair<u8, u32>, std::vector<AI_InteractiveObjectCallback::Item>> g_containerLeft;

void lootBusySet(const LootKey& key, u8 player, bool on) {
    g_lootBusy.erase(
        std::remove_if(g_lootBusy.begin(), g_lootBusy.end(),
                       [&](const LootBusy& busy) { return busy.container == key && busy.player == player; }),
        g_lootBusy.end());
    if (on) g_lootBusy.push_back({key, player});
}

void relayEventExcept(const Writer& packet, u8 except) {
    for (int i = 0; i < g_session->peerCount(); i++) {
        coop::Peer peer;
        if (g_session->peer(i, peer) && peer.playerId != except && peer.playerId != coop::kHostPlayerId)
            g_session->send(peer.playerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    }
}

void lootBusyReceive(u8 from, Reader& reader) {
    LootKey key;
    key.kind = reader.u8v();
    key.key = reader.u32v();
    const u8 player = reader.u8v();
    const bool on = reader.u8v() != 0;
    const bool hasItems = reader.u8v() != 0;
    std::vector<AI_InteractiveObjectCallback::Item> items;
    if (hasItems) {
        const u16 count = reader.u16v();
        for (u16 i = 0; i < count && !reader.bad; i++) {
            AI_InteractiveObjectCallback::Item item;
            item.type = reader.i32v();
            item.count = reader.i32v();
            items.push_back(item);
        }
    }
    if (reader.bad) return;
    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers || player != from) return;
        Writer relay;
        lootBusyWrite(relay, key, player, on, hasItems ? &items : nullptr);
        relayEventExcept(relay, from);
    }
    const bool was = std::any_of(g_lootBusy.begin(), g_lootBusy.end(),
                                 [&](const LootBusy& busy) { return busy.container == key && busy.player == player; });
    lootBusySet(key, player, on);
    // The other player's loot heard at this copy (once per open and close), and what it left in it made this copy's (ours, coop.md 12.63)
    if (AI_InteractiveObjectCallback* copy = lootOfKey(key)) {
        if (hasItems) copy->coopItemsSet(items);  // (first: an emptied container stays open, as its looter's)
        if (was != on) copy->coopLootShow(on);
    }
    if (hasItems) {
        g_containerLeft[{key.kind, key.key}] = items;
        Gear::trace(Gear::Channel::Coop, "coop loot left by player %u container=%u:%08X items=%zu copy=%d\n",
                    unsigned(player), unsigned(key.kind), key.key, items.size(), lootOfKey(key) ? 1 : 0);
    }
    Gear::trace(Gear::Channel::Coop, "coop loot busy from=%u container=%u:%08X player=%u on=%d\n", unsigned(from),
                unsigned(key.kind), key.key, unsigned(player), int(on));
}

// One reservation per player. All blockers on the same door share its placed key.
// Requests, grants and releases use the same ordered channel as the actual use.
std::array<u32, coop::kMaxPlayers> g_interactions{};
struct LocalInteraction {
    InteractiveTemplate* target = nullptr;
    std::weak_ptr<const char> life;
    u32 key = 0;
    bool waiting = false;
} g_localInteraction;

u32 interactionKey(InteractiveTemplate& target) {
    if (!target.object) return 0;
    if (auto* sewer = dynamic_cast<ShortcutLoading*>(&target))
        return sewer->unlocked() ? 0 : target.object->saveKeyGet();
    if (dynamic_cast<InteractiveObjects*>(&target) || instanceOf<Door>(target.object))
        return target.object->saveKeyGet();
    return 0;
}

bool interactionTaken(u32 key, u8 self) {
    for (u8 id = 0; id < coop::kMaxPlayers; ++id)
        if (id != self && g_interactions[id] == key) return true;
    return false;
}

void interactionSend(u8 id, u32 key, bool release = false) {
    Writer packet;
    packet.u8v(kPacketInteraction);
    packet.u8v(id);
    packet.u32v(key);
    if (g_session->isHost()) {
        g_interactions[id] = key;
        // An echo of a voluntary release could be mistaken for denial of the next request.
        relayEventExcept(packet, release ? id : coop::kNoPlayer);
    } else {
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    }
    Gear::trace(Gear::Channel::Coop, "coop interaction player=%u key=%08X\n", unsigned(id), key);
}

Player* interactionPlayer() {
    PlayerManager* players = PlayerManager::instance();
    return players ? players->player(0) : nullptr;
}

void interactionStep() {
    const auto& local = g_localInteraction;
    if (!local.target || local.waiting) return;
    Player* player = interactionPlayer();
    if (!local.life.expired() && player && player->actor && player->actor->currentInteraction() == local.target) return;
    g_localInteraction = {};
    interactionSend(g_session->localPlayerId(), 0);
}

void interactionReceive(u8 from, Reader& reader) {
    const u8 id = reader.u8v();
    const u32 key = reader.u32v();
    if (reader.bad || id >= coop::kMaxPlayers) return;
    if (g_session->isHost()) {
        if (id != from || id == coop::kHostPlayerId) return;
        const bool allowed =
            key && !interactionTaken(key, id) &&
            (modelOfKey<Door>(key) || modelOfKey<ShortcutLoading>(key) || modelOfKey<InteractiveObjects>(key));
        interactionSend(id, allowed ? key : 0, !key);
        return;
    }
    if (from != coop::kHostPlayerId) return;
    g_interactions[id] = key;
    if (id != g_session->localPlayerId()) return;
    auto& local = g_localInteraction;
    if (!key) {
        if (local.waiting) local = {};
        return;
    }
    Player* player = interactionPlayer();
    if (local.waiting && local.key == key && !local.life.expired() && local.target->selected() && player &&
        player->actor && player->actor->canSelectInteraction() && interactionKey(*local.target) == key &&
        local.target->canInteract(player)) {
        local.waiting = false;
        local.target->startUse(player);
    } else {
        local = {};
        interactionSend(id, 0);
    }
}

// The host: a player gone frees what it was looting, here and on the guests
void lootBusyPlayerGone(u8 player) {
    if (player < coop::kMaxPlayers && g_interactions[player]) interactionSend(player, 0);
    std::vector<LootKey> freed;
    for (const LootBusy& busy : g_lootBusy)
        if (busy.player == player) freed.push_back(busy.container);
    for (const LootKey& key : freed) {
        lootBusySet(key, player, false);
        Writer packet;
        lootBusyWrite(packet, key, player, false);
        relayEventExcept(packet, coop::kNoPlayer);
    }
}

bool g_doorSoundHeard = false;  // a door's sound heard is being played (not sent again)

void mountedSend(u32 key, CoopLink::MountEvent event, i32 ammo, u8 except) {
    Writer packet;
    packet.u8v(kPacketMounted);
    packet.u32v(key);
    packet.u8v(u8(event));
    packet.i32v(ammo);
    if (g_session->isHost())
        relayEventExcept(packet, except);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

void mountedReceive(u8 from, Reader& reader) {
    using Event = CoopLink::MountEvent;
    const u32 key = reader.u32v();
    const Event event = Event(reader.u8v());
    const i32 ammo = reader.i32v();
    if (reader.bad || !key || event > Event::Leave || from >= coop::kMaxPlayers) return;
    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId) return;
        mountedSend(key, event, ammo, from);
    }
    // A reliable leave can arrive before the next body snapshot.
    if (event == Event::Leave) {
        for (auto& body : g_remoteExtra)
            if (body.mount.key == key) body.mount = {};
    }
    auto* gun = modelOfKey<MountedWeapon>(key);
    if (!gun || gun->localUse()) return;
    switch (event) {
        case Event::Shot:
            gun->remoteShot();
            break;
        case Event::Stop:
            gun->stopEffects();
            break;
        case Event::Empty:
            gun->emptyClick();
            break;
        case Event::Reload:
            gun->reloadSound();
            break;
        case Event::Leave:
            gun->remoteRelease(ammo);
            break;
    }
}

void doorSoundReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    const i32 item = reader.i32v();
    const bool tracked = reader.u8v() != 0;
    if (reader.bad) return;

    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;
        Writer relay;
        relay.u8v(kPacketDoorSound);
        relay.u32v(key);
        relay.i32v(item);
        relay.u8v(tracked ? 1 : 0);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }

    Door* door = modelOfKey<Door>(key);
    if (!door) return;
    g_doorSoundHeard = true;
    door->sharedSoundPlay(item, tracked);
    g_doorSoundHeard = false;
    Gear::trace(Gear::Channel::Coop, "coop door sound from=%u key=%08X item=%d\n", unsigned(from), key, item);
}

// The missions (ours, coop.md 12.42): the host's are the session's. Its records (MissionManager::saveCapture, 0x102E7850) go to the
// guests whenever they change and to a guest coming into an area; a guest follows them (MissionManager::coopFollow), its own progress off
std::vector<u8> g_missionsSent;  // the host: the records last sent
std::vector<MissionManager::SaveMission> g_hostMissions;

std::vector<u8> missionsBytes() {
    Writer packet;
    MissionManager* missions = MissionManager::instance();
    if (!missions) return {};
    const std::vector<MissionManager::SaveMission> records = missions->saveCapture();
    packet.u16v(u16(records.size()));
    for (const MissionManager::SaveMission& record : records) {
        packet.i32v(record.id);
        packet.u8v(u8((record.active ? 1 : 0) | (record.validated ? 2 : 0)));
        packet.u16v(u16(record.objectives.size()));
        for (const MissionManager::SaveObjective& objective : record.objectives) {
            packet.i32v(objective.id);
            packet.u8v(u8((objective.active ? 1 : 0) | (objective.validated ? 2 : 0)));
        }
    }
    return packet.bytes;
}

void missionsSend(const std::vector<u8>& bytes, i32 to) {
    Writer packet;
    packet.u8v(kPacketMissions);
    packet.raw(bytes.data(), bytes.size());
    if (to < 0)
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(u8(to), coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::CoopEvent, "coop missions sent to=%d bytes=%zu\n", to, bytes.size());
}

// Once a frame: the host's change sent; a guest's heard records followed once its manager is there and in play
void missionsStep() {
    if (g_session->isHost()) {
        if (!flowPlaying()) return;
        std::vector<u8> bytes = missionsBytes();
        if (bytes.empty() || bytes == g_missionsSent) return;
        g_missionsSent = std::move(bytes);
        missionsSend(g_missionsSent, -1);
        return;
    }

    // A level script can still change the guest's state after the last host update.
    // Reconcile locally without another packet, including after a world reload.
    if (g_hostMissions.empty() || !flowPlaying()) return;
    if (MissionManager* missions = MissionManager::instance()) missions->coopFollow(g_hostMissions);
}

void missionsReceive(Reader& reader) {
    const size_t count = reader.u16v();
    if (reader.bad || count > (reader.bytes.size() - reader.at) / 7) return;
    std::vector<MissionManager::SaveMission> records(count);
    for (MissionManager::SaveMission& record : records) {
        record.id = reader.i32v();
        const u8 flags = reader.u8v();
        record.active = (flags & 1) != 0;
        record.validated = (flags & 2) != 0;
        const size_t objectives = reader.u16v();
        if (reader.bad || objectives > (reader.bytes.size() - reader.at) / 5) return;
        record.objectives.resize(objectives);
        for (MissionManager::SaveObjective& objective : record.objectives) {
            objective.id = reader.i32v();
            const u8 objectiveFlags = reader.u8v();
            objective.active = (objectiveFlags & 1) != 0;
            objective.validated = (objectiveFlags & 2) != 0;
        }
    }
    if (reader.bad || reader.at != reader.bytes.size()) return;
    g_hostMissions = std::move(records);
    Gear::trace(Gear::Channel::CoopEvent, "coop guest missions received: %zu\n", g_hostMissions.size());
}

// A rebirth can reinitialize both sequencers several times during one load.
// Ask once from the next game update, when the guest can apply the reply.
bool g_passagesPending = false;

// M10's retained Mission_Helico_Script is already waiting for the catacombs
// exit. WOR_Reinit restores the parked model's authored flags without running
// its hide track again. Restore only a dormant aircraft, before sound updates.
class TowerHelicopterRebirth final : public LyNUser {
    static constexpr u32 kHelicopter = 0x110004C3;

public:
    void arm() {
        if (!g_LyNUserManagerInterface) return;
        OBJ* helicopter = g_AIFunctionTable->OBJ_IsLoaded(kHelicopter);
        if (helicopter && !g_AIFunctionTable->OBJ_IsApply(helicopter) && !helicopter->controlRenderGet())
            g_LyNUserManagerInterface->userAdd(this, LyNUserManagerInterface::kWorldReinitEnd);
    }

    void cancel() {
        if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userRemove(this);
    }

    void worldReinitEnd() override {
        cancel();
        if (!CoopLink::active() || currentMapId() != 10) return;
        if (OBJ* helicopter = g_AIFunctionTable->OBJ_IsLoaded(kHelicopter)) {
            helicopter->controlApplySet(false);
            helicopter->controlRenderSet(false);
        }
    }
};

TowerHelicopterRebirth g_towerHelicopter;

// Reconstruct the finished passages on a fresh level without replaying the
// opening sounds, rat cinematic, dialogue or sleeper spawn.
void towerPassagesSend(u8 to) {
    u8 mask = 0;
    for (size_t i = 0; i < std::size(kTowerPassages); ++i) {
        const auto* seq = modelOfKey<Sequencer_LD>(kTowerPassages[i].sequencer);
        if (seq && !seq->sequences().empty() && seq->sequences().front().complete) mask |= u8(1u << i);
    }
    Gear::trace(Gear::Channel::Coop, "coop passages sent to=%u mask=%u\n", unsigned(to), unsigned(mask));
    const u8 packet[] = {kPacketTowerPassages, mask};
    g_session->send(to, coop::Channel::Events, packet, sizeof packet, true);
}

void towerPassagesReceive(Reader& reader) {
    const u8 mask = reader.u8v();
    if (reader.bad) return;
    for (size_t i = 0; i < std::size(kTowerPassages); ++i) {
        if (!(mask & (1u << i))) continue;
        if (auto* seq = modelOfKey<Sequencer_LD>(kTowerPassages[i].sequencer)) {
            seq->coopRestorePassage();
            Gear::trace(Gear::Channel::Coop, "coop restored passage key=%08X\n", kTowerPassages[i].sequencer);
        }
    }
}

void pickupsAskReceive(u8 from, Reader& reader) {
    const i32 map = reader.i32v();
    if (reader.bad || map != currentMapId()) return;

    for (const auto& [id, copy] : g_pickups)
        if (copy.object) pickupMadeSend(id, copy, from);
    std::vector<u32> taken;
    const Universe* universe = Universe::instance();
    if (universe) taken = universe->saves().pickupsTaken();
    for (const u32 key : taken) pickupGoneSend(false, key, from, false);
    partyGearSend(partyGearOwn(), from);  // (the party's gear: coop.md 12.40)
    if (std::vector<u8> missions = missionsBytes(); !missions.empty()) missionsSend(missions, from);  // (coop.md 12.42)
    // (and the previous survivor's zombie made here, for the guest to make its copy: coop.md 12.39)
    for (PlayerZombieSpawner* spawner : PlayerZombieSpawner::allInstances())
        if (spawner && spawner->zombie() && universe) {
            lastZombieSend(universe->saves().lastZombie(), from);
            break;
        }
    if (g_bagTaken) {  // (John Doe's bag gone: coop.md 12.45)
        Writer bag;
        bagTakenWrite(bag, {});
        g_session->send(from, coop::Channel::Events, bag.bytes.data(), bag.bytes.size(), true);
    }
    Gear::trace(Gear::Channel::Coop, "coop pickups sent to player %u: %zu made, %zu taken\n", unsigned(from),
                g_pickups.size(), taken.size());
}

// A guest: once in a level (its player there), the host is asked for its pickups
void pickupsAsk() {
    if (g_pickupsAsked || g_session->isHost() || !localInventory()) return;

    g_pickupsAsked = true;
    Writer packet;
    packet.u8v(kPacketPickupsAsk);
    packet.i32v(currentMapId());
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

}  // namespace

bool CoopLink::pickupClaim(PickableObject& pickup) {
    // [I] The lost mission items' bag is its owner's own, on its owner's machine only: taken there
    if (!guest() || pickup.inventoryType() == kLostItemsBagType) return false;

    const bool runtime = pickupRuntime(pickup);
    const u32 id = pickupId(pickup);
    const u64 key = pickupKey(runtime, id);
    if (pickupIn(g_pickupsClaimed, key)) return true;  // (asked already: the host's answer is on its way)

    g_pickupsClaimed.push_back(key);
    Writer packet;
    packet.u8v(kPacketPickupClaim);
    packet.u8v(u8(runtime));
    packet.u32v(id);
    packet.i32v(pickup.inventoryType());
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::CoopEvent, "coop pickup claim sent id=%08X type=%d\n", id, pickup.inventoryType());
    return true;
}

void CoopLink::pickupGone(const PickableObject& pickup) {
    if (!host() || pickup.inventoryType() == kLostItemsBagType) return;  // (the bag: its owner's own)

    const bool runtime = pickupRuntime(pickup);
    const u32 id = pickupId(pickup);
    const u64 key = pickupKey(runtime, id);
    if (pickupIn(g_pickupsGone, key)) return;

    g_pickupsGone.push_back(key);
    if (runtime) g_pickups.erase(id);
    if (churchPickup(runtime, id)) pickupGrantSend(pickup, runtime, id, coop::kNoPlayer);
    pickupGoneSend(runtime, id, coop::kNoPlayer);
    Gear::trace(Gear::Channel::CoopEvent, "coop pickup taken id=%08X type=%d\n", id, pickup.inventoryType());
    // a mission item (in the host's inventory, 12.28) is every player's too (ours, coop.md 12.53)
    // The pad is an absolute level. Replaying its pickup separately can downgrade it or apply an upgrade twice.
    if (pickup.inventoryType() == kPrepperPadWorkbenchItem || pickup.inventoryType() == kPrepperPadQuestItem) {
        g_partyGearWanted.padLevel =
            std::max(g_partyGearWanted.padLevel,
                     pickup.inventoryType() == kPrepperPadWorkbenchItem ? 2 : partyGearOwn().padLevel);
        partyGearStep();
    } else if (partyItem(pickup.inventoryType()))
        partyItemSend(LootKey{}, pickup.inventoryType(), pickup.capacityCount(), coop::kNoPlayer);
    // a weapon upgrade's kit, one to every player (12.61): the claimer was granted its own; the host is given one when it was not
    // its own take
    if (CoopLink::personalKit(pickup.inventoryType())) {
        partyItemSend(LootKey{}, pickup.inventoryType(), pickup.capacityCount(), g_pickupClaimer);
        if (g_pickupClaimer != coop::kNoPlayer)
            if (Inventory* inventory = localInventory()) {
                g_partyItemHeard = true;
                inventory->add(pickup.inventoryType(), std::max(pickup.capacityCount(), 1), -1, true);
                g_partyItemHeard = false;
                kitSoundPlay(const_cast<PickableObject*>(&pickup));
            }
    }
}

void CoopLink::pickupMade(OBJ* copy, i32 type, i32 count, i32 max, bool invisible) {
    // [I] The lost mission items' bag stays its owner's, on its owner's machine (its record is that player's save's)
    if (!copy || g_pickupMaking || type == kLostItemsBagType) return;

    if (guest()) {

        // A guest's drop: made by the host, for everyone (this machine's copy goes; the host's comes back)
        Writer packet;
        packet.u8v(kPacketPickupDrop);
        packet.i32v(type);
        packet.i32v(count);
        packet.i32v(max);
        Gear::Mat4 matrix = Gear::Mat4::identity();
        copy->matrixGetM44(&matrix);
        matrixWrite(packet, matrix);
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
        if (PickableObject* pickable = instanceOf<PickableObject>(copy))
            pickable->removed();
        else
            g_AIFunctionTable->OBJ_DestroyRequest(copy);
        Gear::trace(Gear::Channel::Coop, "coop pickup drop sent type=%d count=%d\n", type, count);
        return;
    }

    // The host: numbered, and told (a single player's game has no session to tell: a menu-made session is made before its
    // level loads)
    PickableObject* pickable = instanceOf<PickableObject>(copy);
    if (!pickable || !active()) return;

    const u32 id = ++g_pickupSerial;
    pickable->coopIdSet(id);
    PickupCopy made{copy, type, count, max, invisible};
    g_pickups[id] = made;
    pickupMadeSend(id, made, coop::kNoPlayer);
    Gear::trace(Gear::Channel::Coop, "coop pickup made id=%u type=%d count=%d\n", id, type, count);
}

namespace {

// A scan another player did (12.65): this machine's copy takes its state, its record and its result as the scanner gives them
// (AppAimScan's end: stateSet, 0x101E0800; result, 0x101DFB80; a persistent one's mark, 0x101DF190), the Prepper's hack armed
// with it. The host passes a guest's on
// Another machine's player opened a manhole: this copy is unlocked as its opener's was (ShortcutLoading::unlock, 0x101B3AB0: its
// prompt, the macro map's discovery, the scanner's mark, its visuals), not through the mashing; one this machine has not loaded
// is discovered (GameManager::shortcutDiscover), which its init reads when it loads. The host's told on to the others
void manholeOpenedReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    const i32 shortcutId = reader.i32v();
    if (reader.bad) return;
    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;
        Writer relay;
        relay.u8v(kPacketManholeOpened);
        relay.u32v(key);
        relay.i32v(shortcutId);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }

    ShortcutLoading* manhole = modelOfKey<ShortcutLoading>(key);
    CoopLink::applyingSet(true);
    if (manhole) {
        if (!manhole->unlocked()) manhole->unlock();
    } else if (GameManager* gameManager = GameManager::instance()) {
        gameManager->shortcutDiscover(shortcutId);
    }
    CoopLink::applyingSet(false);
    Gear::trace(Gear::Channel::Coop, "coop manhole opened from=%u key=%08X shortcut=%d %s\n", unsigned(from), key,
                shortcutId, manhole ? "unlocked here" : "discovered");
}

// Another machine's player tried a door: this copy is tried too (Door::coopTriedSet), the host's told on to the others
void doorTriedReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    if (reader.bad) return;
    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;
        Writer relay;
        relay.u8v(kPacketDoorTried);
        relay.u32v(key);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }

    Door* door = modelOfKey<Door>(key);
    if (door) door->coopTriedSet();
    Gear::trace(Gear::Channel::Coop, "coop door tried from=%u key=%08X %s\n", unsigned(from), key,
                door ? "marked here" : "no door here");
}

void scannedReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    const i32 state = reader.i32v();
    if (reader.bad) return;
    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;
        Writer relay;
        relay.u8v(kPacketScanned);
        relay.u32v(key);
        relay.i32v(state);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }

    ScannerPickable* pickable = modelOfKey<ScannerPickable>(key);
    const bool done = pickable && pickable->state() == state;
    if (pickable && !done) {
        pickable->scanningSet(false);
        pickable->stateSet(state, true);
        pickable->result(pickable->object);
        if (pickable->persistant()) pickable->mark(pickable->object, -1, nullptr, 0, 0);
    }
    Gear::trace(Gear::Channel::Coop, "coop scanned from=%u key=%08X state=%d %s\n", unsigned(from), key, state,
                !pickable ? "none here"
                : done    ? "already"
                          : "done here");
}

}  // namespace

void CoopLink::passageLoaded(u32 key) {
    if (!guest()) return;
    for (const auto& wall : kTowerPassages)
        if (wall.sequencer == key) g_passagesPending = true;
}

void CoopLink::scanned(const ScannerPickable& pickable) {
    if (!active() || !pickable.object) return;
    const i32 type = pickable.type();
    const u32 key = pickable.object->saveKeyGet();
    const bool passage = std::any_of(std::begin(kTowerPassages), std::end(kTowerPassages),
                                     [key](const TowerPassage& wall) { return key == wall.glyph; });
    if (!passage && type != ScannerPickable::kCctvHub && type != ScannerPickable::kCctvHubAnalysed &&
        !APPAim::blockerType(type))
        return;

    Writer packet;
    packet.u8v(kPacketScanned);
    packet.u32v(pickable.object->saveKeyGet());
    packet.i32v(pickable.state());
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop scanned here key=%08X type=%d state=%d\n", pickable.object->saveKeyGet(),
                type, pickable.state());
}

void CoopLink::hordeSpawned(AI_Spawner_Template& spawner, OBJ* made, u32 key) {
    if (!active() || !made || !spawner.object) return;

    const u32 spawnerKey = spawner.object->saveKeyGet();
    if (key == 0) {
        if (!host()) return;
        // [I] ours (T597): a key of its own, which no placed object of the level has, nor another zombie named here
        auto taken = [](u32 candidate) {
            return candidate == 0 || candidate == kPlayerZombieKey || g_ai_EngineInterface->levelObjectGet(candidate) ||
                   std::any_of(g_hordeZombies.begin(), g_hordeZombies.end(),
                               [&](const HordeZombie& other) { return other.key == candidate; });
        };
        do {
            key = spawnerKey ^ (kHordeKeyMix * ++g_hordeKeyNext);
        } while (taken(key));
    }

    g_hordeZombies.push_back({key, spawnerKey, g_AIFunctionTable->OBJ_ObjRefGet(made), spawner.zombieLook()});
    Gear::trace(Gear::Channel::Coop, "coop %s horde zombie key=%08X spawner=%08X\n", host() ? "host" : "guest", key,
                spawnerKey);
}

void CoopLink::doorTried(const OBJ* doorObject) {
    if (!active() || !doorObject || applying()) return;

    Writer packet;
    packet.u8v(kPacketDoorTried);
    packet.u32v(doorObject->saveKeyGet());
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop door tried here key=%08X\n", doorObject->saveKeyGet());
}

void CoopLink::mineExploded(u32 explosion, const Gear::Vec3& position, const Gear::Vec3& normal) {
    if (!guest()) return;
    Writer packet;
    packet.u8v(kPacketMineExploded);
    packet.u32v(explosion);
    packet.raw(&position, sizeof position);
    packet.raw(&normal, sizeof normal);
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop guest mine exploded at=%.2f,%.2f,%.2f\n", double(position.x),
                double(position.y), double(position.z));
}

void C4_Wall::coopSend(Sync action, int target) const {
    Writer packet;
    packet.u8v(kPacketC4Wall);
    packet.u32v(object->saveKeyGet());
    packet.u8v(u8(action));
    packet.raw(&countdown_, sizeof countdown_);
    if (CoopLink::guest()) target = coop::kHostPlayerId;
    if (target >= 0)
        g_session->send(u8(target), coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

void CoopLink::inventoryEntered() {
    if (!guest()) return;
    const u8 packet[] = {kPacketInventoryEntered};
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet, sizeof packet, true);
    Gear::trace(Gear::Channel::Coop, "coop guest inventory entered\n");
}

bool CoopLink::inventoryEnteredTake() {
    const bool entered = g_inventoryEnteredByGuest;
    g_inventoryEnteredByGuest = false;
    return entered && host();
}

void CoopLink::manholeOpened(const ShortcutLoading& manhole) {
    if (!active() || !manhole.object || applying()) return;

    Writer packet;
    packet.u8v(kPacketManholeOpened);
    packet.u32v(manhole.object->saveKeyGet());
    packet.i32v(manhole.shortcutId());
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop manhole opened here key=%08X shortcut=%d\n", manhole.object->saveKeyGet(),
                manhole.shortcutId());
}

void CoopLink::pausedSet(bool paused) {
    if (!active()) return;

    if (g_session->isHost()) {
        g_paused[coop::kHostPlayerId] = paused;
        return;
    }

    const u8 packet[2] = {kPacketPause, u8(paused)};
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet, sizeof packet, true);
}

void CoopLink::campaignBegin(bool late, u32 areaSerial) {
    // Per-level state and the loot that intentionally persists between areas both
    // belong to the previous campaign. A continue rebuilds them from the chosen save.
    playersReset();
    g_containerLeft.clear();
    g_containerTaken.clear();
    g_pickupSerial = 0;
    g_pickupClaimer = coop::kNoPlayer;
    g_doorResendAll = false;
    g_shotImpactsHeld = {};
    for (auto& impacts : g_shotImpacts) impacts.clear();
    // The menu reuses the lobby and the game library across disconnects.
    g_hostArea = {};
    g_streamWait = {};
    g_sewerRequested = {};
    g_streamState = g_streamSerial = 0;
    g_guestArea = {};
    g_areaWait = {};
    g_areaApplied = areaSerial;
    g_spawnAtHost = late;
    g_stepped = false;
    g_inventoryEnteredByGuest = false;
    g_checkpointPending = false;
    g_passagesPending = false;
    g_towerHelicopter.cancel();
    g_survivors = {};
    g_survivorOwnDone = false;
    g_survivorStarted = {};
    g_survivorSentAt = 0;
    g_deferred.clear();
    g_partyGearSent = {};
    g_partyGearWanted = {};
    g_pendingBag.clear();
    g_padClaims = {};
    g_bagTaken = false;
    g_missionsSent.clear();
    g_hostMissions.clear();
    g_remoteLook = {};
    g_poseSamples = {};
    g_bodyDelay = {};
    g_poseCorrection = {};
    g_poseShownAt = {};
    g_zombieDelay = ShowDelay<90>{kShowDelayMilliseconds};
    g_clockOffsetKnown = false;
    g_paused = {};
    g_nightmareSkip = false;
    g_deathRecordHeld = false;
}

void CoopLink::profileSaved() {
    if (!host()) return;
    const u8 packet[] = {kPacketSaved};
    g_session->sendToAll(coop::Channel::Events, packet, sizeof packet, true);
    if (g_lobby) g_lobby->chatEvent(coop::ChatEvent::Saved);
}

void CoopLink::sessionSet(coop::Session* session) {
    g_session = session ? session : &g_noSession;
    g_deathRecordHeld = false;
}

coop::Session& CoopLink::session() { return *g_session; }

void CoopLink::lobbySet(coop::Lobby* lobby) { g_lobby = lobby; }

coop::Lobby* CoopLink::lobby() { return g_lobby; }

bool CoopLink::active() { return g_session->active(); }

namespace {

// [I] A guest's session over in game (coop.md 12.29): the game goes back to the menu as the pause menu's quit does
// (GameFlow::quitToMenu), from a state that has that way out (the death screen's and the loads' do not: it waits for one), and
// the menu shows the lobby's message on the co-op page (MainMenu::topUpdate). The host plays on alone
void guestSessionEnded() {
    if (CoopLink::active()) {
        g_wasGuest = !g_session->isHost();
        return;
    }

    if (!g_wasGuest || !g_lobby || g_lobby->state() != coop::LobbyState::Closed) return;
    GameFlow* flow = GameFlow::instance();
    if (!flow) return;

    const i32 state = flow->current();
    if (state != GameFlow::kPlay && state != GameFlow::kPause && state != GameFlow::kBackpackPause &&
        state != GameFlow::kInGameMenu && state != GameFlow::kState18 && state != GameFlow::kLifeEnd &&
        state != GameFlow::kRoundEnd)
        return;

    g_wasGuest = false;
    Gear::trace(Gear::Channel::CoopEvent, "coop guest back to the menu: the session is over\n");
    flow->quitToMenu();
}

// [I] This machine's player quits the game to the menu (the pause menu's quit, the death screen's, the credits': the flow's event
// 0x14 into its front end's load, GameFlow::quitToMenu) while in a session: it leaves the session as the menu's co-op page's leave
// does (Lobby::leave: a host's guests are told it closed and go back to the menu, a guest's place is freed and its body goes on the
// others' machines), not only when the window closes (ours, coop.md 12.36)
void quitLeavesSession() {
    if (!CoopLink::active() || !g_lobby) return;
    GameFlow* flow = GameFlow::instance();
    if (!flow || flow->current() != GameFlow::kFrontEndLoad) return;

    Gear::trace(Gear::Channel::CoopEvent, "coop left the session: this player quit to the menu\n");
    g_wasGuest = false;
    g_lobby->leave();
}

// The lobby only handles transport. Take a live profile on the game thread, after the
// local player has spawned, so a connection during a load waits for the destination.
void campaignStep() {
    const u32 joins = g_lobby ? g_lobby->pendingJoins() : 0;
    if (!joins && !g_checkpointPending) return;
    PlayerManager* players = PlayerManager::instance();
    Universe* universe = Universe::instance();
    if (!universe || !players || !players->spawned() || !players->actor()) return;
    const auto& flow = universe->gameFlow();
    if (!flowPlaying() || flow.lifeEnded() || g_nightmareSkip) return;

    SaveManager& saves = universe->saves();
    if (CoopLink::guest()) {
        g_checkpointPending = false;
        const bool saved = saves.coopCheckpoint();
        Gear::trace(Gear::Channel::CoopEvent, "coop guest checkpoint saved=%d\n", int(saved));
        if (!saved) Gear::logCoded("Rabbids", Gear::Severity::Warning, 9016, "co-op: guest save failed");
        return;
    }

    // The party may have streamed through several rooms since the last full level change.
    const auto& loading = universe->loading();
    if (!loading.idle() || g_areaWait.serial) return;
    const auto package = saves.coopJoinProfile(loading.loaded() ? loading.loaded() : flow.stateToLoad(), flow.mapId());
    if (package.empty()) return;
    for (u8 id = 1; id < coop::kMaxPlayers; ++id) {
        if (!(joins & (1u << id))) continue;
        // A retry can replace its old connection in the same pump, with no frame in between.
        g_survivors[id] = {};
        if (g_remoteSeen[id]) remoteBodyRemove(*players, id);
        lootBusyPlayerGone(id);
        g_paused[id] = false;
        g_lobby->admitGuest(id, package, g_hostArea.serial);
        partyGearSend(partyGearOwn(), id);
        for (u8 other = 0; other < coop::kMaxPlayers; ++other) {
            if (!g_survivors[other].known || (joins & (1u << other))) continue;
            Writer identity;
            survivorWrite(identity, other, g_survivors[other]);
            g_session->send(id, coop::Channel::Events, identity.bytes.data(), identity.bytes.size(), true);
        }
    }
}

}  // namespace

void CoopLink::frame(f32 dt) {
    // The co-op log's switch (coop.md 12.29): this library's own lines follow the lobby's choice (its own copy of the switches)
    if (g_lobby) Gear::traceForce(Gear::Channel::CoopEvent, g_lobby->logOn());
    quitLeavesSession();
    guestSessionEnded();
    if (!active()) return;

    if (!g_stepped) update(dt);
    g_stepped = false;
}

// Avoid posting the solo death event, which reloads the world and restarts the waves.
bool CoopLink::churchRespawn(PlayableActor& actor) {
    if (!active() || !churchArena()) return false;
    PlayerManager* players = PlayerManager::instance();
    if (!players || players->actor() != &actor || !players->puppet()) return false;
    churchPlace(*players);
    return true;
}

void CoopLink::playersReset() {
    g_churchPlaced = false;
    for (u8 slot = 0; slot < coop::kMaxPlayers; slot++) bodyGone(slot);

    g_replicas.clear();
    g_zombieDelay = ShowDelay<90>{kShowDelayMilliseconds};
    g_clockOffsetKnown = false;
    g_doors.clear();
    g_laddersUnfolded.clear();
    g_finishing.clear();
    g_guestGrab.paired.release();
    g_guestGrab.restoreWeapon = g_guestGrab.loweredWeapon = false;
    g_guestGrab.injector = false;
    g_guestGrab.prompt = false;
    g_guestGrab.zombieKey = 0;
    g_jammerHeard.clear();
    g_thrown.clear();
    g_zombieShownHeard.clear();
    g_ragdolls.clear();
    g_softColTraced = {};
    g_zombieHeard.clear();
    g_zombieMadeAt.clear();
    g_zombieGoneAt.clear();
    g_zombiesNamed.clear();
    g_corpses.clear();
    g_zombieLooks.clear();
    g_zombieLookSent.clear();
    g_hordeZombies.clear();
    g_zombieSpawnerOf.clear();
    g_batchSeen = false;
    g_pickups.clear();
    g_pickupsGone.clear();
    g_pickupsClaimed.clear();
    g_padClaims = {};
    g_lootBusy.clear();
    g_interactions = {};
    g_localInteraction = {};
    g_pickupsAsked = false;
    g_playerZombieMake = false;
}

void CoopLink::bodyGone(u32 slot) {
    if (slot >= coop::kMaxPlayers) return;

    g_remoteSeen[slot] = false;
    motionReset(u8(slot));
    g_remoteExtra[slot] = BodyExtra{};
    g_remoteTurned[slot] = false;
    g_remoteLook[slot].applied = false;
}

namespace {

void hostPacketReceive(u8 kind, u8 from, Reader& reader) {
    switch (kind) {
        case kPacketStreamReady: {
            const u32 serial = reader.u32v();
            if (!reader.bad && serial == g_streamWait.serial && from < coop::kMaxPlayers)
                g_streamWait.waiting[from] = false;
            return;
        }
        case kPacketTravel: {
            const u32 serial = reader.u32v();
            const i32 map = reader.i32v();
            Universe* universe = Universe::instance();
            if (reader.bad || !universe || serial != g_hostArea.serial || g_areaWait.serial || !flowPlaying()) return;
            const auto* game = GameManager::instance();
            const auto* item = game ? game->shortcutOfMap(map) : nullptr;
            if (!item || !item->discovered) return;
            const u32 destination = item->targetMap.key();
            if (!destination) return;
            universe->saves().snapshot();
            universe->gameFlow().levelChange(destination, map, 3, true);
            return;
        }
        case kPacketPlayerPose:
            playerPoseReceive(from, reader);
            return;
        case kPacketZombieHit:
            zombieHitReceive(from, reader);
            return;
        case kPacketFinish:
            finishReceive(from, reader);
            return;
        case kPacketWorldHit:
            worldHitReceive(from, reader);
            return;
        case kPacketUse:
            useReceive(from, reader);
            return;
        case kPacketLook:
            playerLookReceive(from, reader);
            return;
        case kPacketGrabCounter:
            grabCounterReceive(from, reader);
            return;
        case kPacketLockRequest:
            lockRequestReceive(from, reader);
            return;
        case kPacketDoorClose: {
            const u32 key = reader.u32v();
            const bool fast = reader.u8v() != 0;
            if (Door* door = reader.bad ? nullptr : modelOfKey<Door>(key); door && door->openOrHidden())
                door->closeFast(fast);
            Gear::trace(Gear::Channel::Coop, "coop host door close from=%u key=%08X\n", unsigned(from), key);
            return;
        }
        case kPacketMineExploded:
            if (from != coop::kHostPlayerId) {
                const u32 explosion = reader.u32v();
                Gear::Vec3 position{}, normal{};
                reader.read(&position, sizeof position);
                reader.read(&normal, sizeof normal);
                if (!reader.bad) {
                    AI_MineTrap::explosionMake(explosion, position, normal);
                    Gear::trace(Gear::Channel::Coop, "coop host mine exploded for player %u at=%.2f,%.2f,%.2f\n",
                                unsigned(from), double(position.x), double(position.y), double(position.z));
                }
            }
            return;
        case kPacketInventoryEntered:
            if (from != coop::kHostPlayerId) {
                g_inventoryEnteredByGuest = true;
                Gear::trace(Gear::Channel::Coop, "coop host inventory entered by player %u\n", unsigned(from));
            }
            return;
        case kPacketPickupClaim:
            pickupClaimReceive(from, reader);
            return;
        case kPacketPickupDrop:
            pickupDropReceive(from, reader);
            return;
        case kPacketPickupsAsk:
            pickupsAskReceive(from, reader);
            return;
        default:
            return;
    }
}

void guestPacketReceive(u8 kind, u8 from, Reader& reader) {
    switch (kind) {
        case kPacketSaved:
            if (from == coop::kHostPlayerId) g_checkpointPending = true;
            return;
        case kPacketZombieStates:
            zombieStatesReceive(reader);
            return;
        case kPacketJammer:
            jammerReceive(reader);
            return;
        case kPacketExplosion:
            explosionReceive(reader);
            return;
        case kPacketWorldPaf:
            worldPafReceive(reader);
            return;
        case kPacketInteractiveUsed:
            interactiveUsedReceive(reader);
            return;
        case kPacketExec:
            execReceive(reader);
            return;
        case kPacketBodies:
            bodiesReceive(reader);
            return;
        case kPacketDamage:
            damageReceive(reader);
            return;
        case kPacketPlayerBlood: {
            // the host's word that this guest's player made a close headshot: its own blood, as a single game's
            if (PlayerManager* players = PlayerManager::instance())
                if (Player* local = players->player(0); local && local->actor) local->actor->headshotBlood();
            Gear::trace(Gear::Channel::Coop, "coop player blood from the host\n");
            return;
        }
        case kPacketBite:
            biteReceive(reader);
            return;
        case kPacketGrabStep:
            grabStepReceive(reader);
            return;
        case kPacketStream: {
            const u32 area = reader.u32v(), serial = reader.u32v(), key = reader.u32v(), state = reader.u32v();
            auto* universe = Universe::instance();
            if (reader.bad || !state || !serial || !universe || area != g_areaApplied || g_areaWait.serial) return;
            if (auto* trigger = modelOfKey<DynLoading>(key)) trigger->streamFollow(state);
            g_streamState = state;
            g_streamSerial = serial;
            auto& loading = universe->loading();
            if (!loading.isLoaded(state) && !loading.isWantedLoad(state)) loading.request(state, 3, true);
            return;
        }
        case kPacketArea:
            areaReceive(reader);
            return;
        case kPacketZombieLook:
            zombieLookReceive(reader);
            return;
        case kPacketDoor:
            doorReceive(reader);
            return;
        case kPacketLookOf:
            lookOfReceive(reader);
            return;
        case kPacketLadder:
            ladderReceive(reader);
            return;
        case kPacketEventStart:
            if (from == coop::kHostPlayerId) eventStartReceive(reader);
            return;
        case kPacketPickupGrant:
            pickupGrantReceive(reader);
            return;
        case kPacketPickupGone:
            pickupGoneReceive(reader);
            return;
        case kPacketPickupMade:
            pickupMadeReceive(reader);
            return;
        case kPacketMissions:
            missionsReceive(reader);
            return;
        case kPacketZombieShown:
            zombieShownReceive(reader);
            return;
        case kPacketRagdolls:
            ragdollsReceive(reader);
            return;
        case kPacketThrownStates:
            thrownStatesReceive(reader);
            return;
        default:
            return;
    }
}

// During loading the normal player update is suspended. Consume only barrier
// traffic here, preserving gameplay messages until their objects exist again.
bool areaControl(const coop::Message& message) {
    if (message.data.empty()) return false;
    Reader reader{message.data};
    const u8 kind = reader.u8v();
    if (kind != kPacketAreaReady && kind != kPacketAreaRelease) return false;
    const u32 serial = reader.u32v();
    if (reader.bad || !serial || serial != g_areaWait.serial) return true;
    if (kind == kPacketAreaReady && g_session->isHost() && message.from < coop::kMaxPlayers)
        g_areaWait.waiting[message.from] = false;
    if (kind == kPacketAreaRelease && !g_session->isHost() && message.from == coop::kHostPlayerId)
        g_areaWait.released = true;
    return true;
}

// Shared messages may travel either way. The remaining kinds are specific to the receiver's role.
void packetReceive(const coop::Message& message, bool isHost) {
    if (message.data.empty() || areaControl(message)) return;
    const u8 from = message.from;
    Reader reader{message.data};
    const u8 kind = reader.u8v();
    switch (kind) {
        case kPacketC4Wall:
            if (from < coop::kMaxPlayers && (from == coop::kHostPlayerId) != isHost) {
                const u32 key = reader.u32v();
                const auto action = C4_Wall::Sync(reader.u8v());
                f32 remaining = 0;
                if (reader.read(&remaining, sizeof remaining) && !reader.bad)
                    if (auto* wall = modelOfKey<C4_Wall>(key)) wall->coopReceive(action, remaining, from);
            }
            return;
        case kPacketDoorPull:
            doorPullReceive(from, reader);
            return;
        case kPacketBodyEvent:
            bodyEventReceive(from, reader);
            return;
        case kPacketBodySound:
            bodySoundReceive(from, reader);
            return;
        case kPacketSignalSound:
            signalSoundReceive(from, reader);
            return;
        case kPacketImpacts:
            impactsReceive(from, reader);
            return;
        case kPacketTowerPassages: {
            if (isHost)
                towerPassagesSend(from);
            else
                towerPassagesReceive(reader);
            return;
        }
        case kPacketScanned:
            scannedReceive(from, reader);
            return;
        case kPacketDoorTried:
            doorTriedReceive(from, reader);
            return;
        case kPacketManholeOpened:
            manholeOpenedReceive(from, reader);
            return;
        case kPacketSurvivor:
            survivorReceive(reader);
            return;
        case kPacketPause:
            pauseReceive(from, reader);
            return;
        case kPacketLastZombie:
            lastZombieReceive(from, reader);
            return;
        case kPacketPartyGear:
            partyGearReceive(from, reader);
            return;
        case kPacketBagTaken:
            bagTakenReceive(from, reader);
            return;
        case kPacketPartyItem:
            partyItemReceive(from, reader);
            return;
        case kPacketInteraction:
            interactionReceive(from, reader);
            return;
        case kPacketLootBusy:
            lootBusyReceive(from, reader);
            return;
        case kPacketMounted:
            mountedReceive(from, reader);
            return;
        case kPacketDoorSound:
            doorSoundReceive(from, reader);
            return;
        case kPacketThrow:
            throwReceive(from, reader);
            return;
        default:
            break;
    }

    if (isHost)
        hostPacketReceive(kind, from, reader);
    else
        guestPacketReceive(kind, from, reader);
}

// Survivor selection can read ahead during loading. Drain those messages first, in arrival order.
void packetsReceive() {
    const bool isHost = g_session->isHost();
    std::vector<coop::Message> deferred;
    deferred.swap(g_deferred);
    for (const auto& message : deferred) packetReceive(message, isHost);
    for (coop::Message message; g_session->poll(message);) packetReceive(message, isHost);
}

}  // namespace

void CoopLink::update(f32 dt) {
    if (!active()) return;

    interactionStep();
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

    packetsReceive();
    nameTagsPublish();
    deathsTell();
    playersUncollide();
    thrownForget();
    if (g_passagesPending && guest()) {
        const u8 request = kPacketTowerPassages;
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, &request, sizeof request, true);
        g_passagesPending = false;
    }
    pickupsAsk();
    padClaimsStep();
    bagGrantStep();
    churchStep();
    partyGearStep();
    minimapGuard();
    if (Gear::traceOn(Gear::Channel::Coop)) minimapTrace();
    missionsStep();
    if (!g_session->isHost()) guestGrabStep();

    campaignStep();

    if (g_session->isHost()) {
        playersGoneRemove();
        pausesFreeze();
        nightmareSkipStep();

        // The last level change again now and then: a guest that joined after it, or loaded slowly, follows it too
        g_doorClock += dt;
        g_doorResendAll = false;
        if (g_doorClock >= kDoorResendSeconds) {
            g_doorClock = 0;
            g_doorResendAll = true;
            for (const u32 key : g_laddersUnfolded) ladderSend(key);
        }
        g_areaClock += dt;
        if (g_areaClock >= kAreaAnnouncePeriodSeconds) {
            g_areaClock = 0;
            if (g_hostArea.serial > 0) areaSend(g_hostArea);
        }
    } else {
        bodiesStaleRemove();
        g_zombieDelay.follow(dt);
        if (g_clockOffsetKnown) {
            const f64 slew = kPoseOffsetSlewPerSecond * f64(dt);
            g_clockOffset += std::clamp(g_zombieDelay.least - g_clockOffset, -slew, slew);
        }
        areaFollow();
        if (g_streamState && !g_areaWait.serial && Universe::instance()) {
            auto& loading = Universe::instance()->loading();
            if (loading.isLoaded(g_streamState) && loading.idle()) {
                Writer packet;
                packet.u8v(kPacketStreamReady);
                packet.u32v(g_streamSerial);
                g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(),
                                true);
                Gear::trace(Gear::Channel::CoopEvent, "coop guest stream ready state=%08X serial=%u\n", g_streamState,
                            g_streamSerial);
                g_streamState = 0;
            }
        }
        zombiesReconcile();
        jammerApply();
        zombieShownApply();
    }

    g_bodySendClock += dt;
    if (g_bodySendClock >= kBodySendPeriodSeconds) {
        g_bodySendClock = std::fmod(g_bodySendClock, kBodySendPeriodSeconds);
        if (g_session->isHost())
            bodiesSend();
        else
            playerPoseSend();
    }

    g_sendClock += dt;
    if (g_sendClock < kSendPeriodSeconds) return;
    g_sendClock = std::fmod(g_sendClock, kSendPeriodSeconds);  // never replay missed ticks after loading

    if (g_session->isHost()) {
        std::vector<ZombieRef> zombies;
        zombiesCollect(zombies);
        zombieStatesSend(zombies);
        if (g_sendTick++ % kRagdollSendSkip != kRagdollSendSkip - 1) ragdollsSend(zombies);
        thrownStatesSend();
        if (Gear::traceOn(Gear::Channel::Coop)) zombieCensusTrace();
    } else if (Gear::traceOn(Gear::Channel::Coop)) {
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
    // No player hurts another (coop.md 12.61, the user's ask): a blow, a shove or a shot of one player's on another's body is dropped on
    // every machine, before it is sent to that body's owner or taken by the copy here; a player's own (its explosion) still reaches it
    if (active()) {
        const auto* target = dynamic_cast<const PlayableActor*>(instance);
        Entity* from = target ? paf.sender.entity : nullptr;  // (the actor, or what it holds: its playable)
        const auto* sender =
            from ? dynamic_cast<const PlayableActor*>(from->playableGet() ? from->playableGet() : from) : nullptr;
        if (sender && sender != target) {
            Gear::trace(Gear::Channel::Coop, "coop player hit dropped type=%#x damage=%.2f\n", paf.type,
                        double(paf.damage));
            return true;
        }
    }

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

    // A destructible's hits are the host's (coop.md 12.23): this guest's own player's goes there, the host's copy's are named back
    // (worldPafReceive, delivered past this), and no other is taken here
    Entity* destructible = dynamic_cast<GPE_Destructible_Gen*>(instance);
    if (!destructible) destructible = dynamic_cast<RadarJammer*>(instance);
    if (destructible) {
        PlayerManager* players = PlayerManager::instance();
        PlayableActor* local = players ? players->actor() : nullptr;
        if (local && paf.sender.entity == local) {
            Writer packet;
            packet.u8v(kPacketWorldHit);
            packet.u32v(destructible->object->saveKeyGet());
            pafWrite(packet, paf);
            g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
            Gear::trace(Gear::Channel::Coop, "coop guest destructible hit sent key=%08X damage=%.2f\n",
                        destructible->object->saveKeyGet(), double(paf.damage));
        }
        return true;
    }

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

        zombieHitPredict(zombie, paf);
        zombieHitSend(zombie, paf);

        return true;
    }

    return false;
}

bool CoopLink::finishForward(BunnyActor& zombie, bool end) {
    if (!guest()) return false;

    for (const auto& [entity, replica] : g_replicas) {
        if (entity != &zombie) continue;

        Writer packet;
        packet.u8v(kPacketFinish);
        packet.u32v(replica.key);
        packet.u8v(end ? 1 : 0);
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
        Gear::trace(Gear::Channel::Coop, "coop guest finish sent key=%08X %s\n", replica.key, end ? "end" : "begin");
        break;
    }

    return true;
}

void CoopLink::doorSound(Door& door, i32 item, bool tracked) {
    if (!active() || g_doorSoundHeard || !door.object) return;

    Writer packet;
    packet.u8v(kPacketDoorSound);
    packet.u32v(door.object->saveKeyGet());
    packet.i32v(item);
    packet.u8v(tracked ? 1 : 0);
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

void CoopLink::mountedEvent(u32 key, MountEvent event, i32 ammo) {
    if (active() && key) mountedSend(key, event, ammo, coop::kNoPlayer);
}

void CoopLink::lastZombieRecorded(const SaveManager& saves) {
    g_bagTaken = false;  // (a new survivor's zombie: a new bag)
    if (!guest()) return;

    // (held until this guest's rebirth: levelChangeGate, 12.60)
    g_deathRecord = saves.lastZombie();
    g_deathRecordHeld = true;
    Gear::trace(Gear::Channel::CoopEvent, "coop last zombie held until the rebirth map=%d\n", g_deathRecord.map);
}

void CoopLink::playerZombieMade(const SaveManager& saves) {
    if (host()) lastZombieSend(saves.lastZombie(), -1);
    g_playerZombieMake = false;
    if (g_bagTaken) johnDoeEmpty();  // (its bag was taken already: coop.md 12.45)
}

// A weapon upgrade's kit (ours, coop.md 12.61): unlike a mission item, one is every player's own, so a kit taken by any player
// gives one to each of the others (one more, whatever they hold)
bool CoopLink::personalKit(i32 type) { return kPerkFirstType <= type && type <= kPerkLastType; }

void CoopLink::containerItemTaken(const AI_InteractiveObjectCallback& container, i32 type, i32 count) {
    if (!active() || g_partyItemHeard || !(partyItem(type) || CoopLink::personalKit(type)) || !container.object) return;
    const LootKey key = lootKeyOf(container);
    if (key.kind == kLootPlaced && key.key == kChurchBox) return;
    containerTakeRemember(key, type);
    partyItemSend(key, type, count, coop::kNoPlayer);
    Gear::trace(Gear::Channel::CoopEvent, "coop party item taken here container=%u:%08X type=%d count=%d\n",
                unsigned(key.kind), key.key, type, count);
}

void CoopLink::containerReady(AI_InteractiveObjectCallback& container) {
    if (!active()) return;
    const LootKey key = lootKeyOf(container);
    // (what the last looter left in it, 12.63: the session's takes are in it already)
    if (const auto left = g_containerLeft.find({key.kind, key.key}); left != g_containerLeft.end()) {
        container.coopItemsSet(left->second);
        Gear::trace(Gear::Channel::Coop, "coop loot left here container=%u:%08X items=%zu\n", unsigned(key.kind),
                    key.key, left->second.size());
        return;
    }
    for (const ContainerTake& take : g_containerTaken) {
        if (!(take.container == key)) continue;
        for (i32 i = 0; i < container.entryCount(); i++) {
            if (container.item(i).type != take.type) continue;
            container.remove(i);
            Gear::trace(Gear::Channel::CoopEvent, "coop party item already taken container=%u:%08X type=%d\n",
                        unsigned(key.kind), key.key, take.type);
            break;
        }
    }
}

bool CoopLink::interactionBlocked(InteractiveTemplate& target) {
    if (!active() || std::none_of(g_interactions.begin(), g_interactions.end(), [](u32 key) { return key != 0; }))
        return false;
    const u32 key = interactionKey(target);
    return key && interactionTaken(key, g_session->localPlayerId());
}

bool CoopLink::interactionAcquire(InteractiveTemplate& target) {
    if (!active()) return true;
    const u32 key = interactionKey(target);
    if (!key) return true;
    const u8 id = g_session->localPlayerId();
    if (id >= coop::kMaxPlayers || g_localInteraction.target || interactionTaken(key, id)) return false;
    g_localInteraction = {&target, target.life(), key, !g_session->isHost()};
    interactionSend(id, key);
    return g_session->isHost();
}

bool CoopLink::lootHeld(const AI_InteractiveObjectCallback& container) {
    if (!active() || g_lootBusy.empty()) return false;
    const LootKey key = lootKeyOf(container);
    const u8 self = g_session->localPlayerId();
    for (const LootBusy& busy : g_lootBusy)
        if (busy.container == key && busy.player != self) return true;
    return false;
}

void CoopLink::lootOpened(const AI_InteractiveObjectCallback& container, bool open) {
    if (!active()) return;
    const LootKey key = lootKeyOf(container);
    if (key.key == 0) return;
    const u8 self = g_session->localPlayerId();
    lootBusySet(key, self, open);
    Writer packet;
    std::vector<AI_InteractiveObjectCallback::Item> left;
    for (i32 i = 0; i < container.entryCount(); i++) left.push_back(container.item(i));
    // (the Safe House's chest holds each player's own, coop.md 1: what this one left in it is no other's; ours, coop.md 12.67)
    const bool shared = container.lootType() != kChestLootType && key.key != kChurchBox;
    lootBusyWrite(packet, key, self, open, open || !shared ? nullptr : &left);
    if (!open && shared) g_containerLeft[{key.kind, key.key}] = left;
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop loot %s here container=%u:%08X\n", open ? "opened" : "closed",
                unsigned(key.kind), key.key);
}

void CoopLink::bagTaken(const std::vector<BagItem>& items, bool giveLocally) {
    if (!active() || g_bagTaken || items.empty()) return;
    if (giveLocally) {
        g_pendingBag = items;
        bagGrantStep();
    }
    g_bagTaken = true;
    Writer packet;
    bagTakenWrite(packet, items);
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::CoopEvent, "coop bag taken here: %zu items sent\n", items.size());
}

bool CoopLink::playerZombieMayMake() { return !guest() || g_playerZombieMake; }

bool CoopLink::othersAlive() {
    if (!active()) return false;

    for (size_t slot = 0; slot < coop::kMaxPlayers; slot++)
        if (g_remoteSeen[slot] && (g_remoteExtra[slot].flags & kBodyDead) == 0) return true;

    return false;
}

bool CoopLink::replicaCanFinish(const Entity& zombie) {
    if (!guest()) return true;
    const auto found = g_replicas.find(&zombie);
    return found != g_replicas.end() && !found->second.samples.empty() && found->second.samples.back().canFinish &&
           !found->second.prediction.killedAt;
}

bool CoopLink::replicaDead(const Entity& zombie) {
    if (!guest()) return false;

    const auto found = g_replicas.find(&zombie);
    return found != g_replicas.end() && !found->second.samples.empty() &&
           (found->second.samples.back().flags & kZombieDead) != 0;
}

void CoopLink::goreSend(const Puppet& body, GoreKind kind, const Gear::Vec3& pos, const Gear::Vec3& dir, f32 damage,
                        u32 type, i32 weaponType, i32 level, u32 bone, bool flag) {
    if (!host()) return;

    Writer payload;
    payload.raw(&pos, sizeof pos);
    payload.raw(&dir, sizeof dir);
    payload.raw(&damage, sizeof damage);
    payload.u32v(type);
    payload.i32v(weaponType);
    payload.i32v(level);
    payload.u32v(bone);
    payload.u8v(flag ? 1 : 0);
    zombieShownSend(body, u8(kind), payload);
    Gear::trace(Gear::Channel::Coop, "coop host gore kind=%u bone=%08X\n", unsigned(kind), bone);
}

void CoopLink::zombieSoundSend(const Entity& zombie, i32 item, i32 switchVariable, i32 switchValue, i32 kitRank) {
    if (!host() || !zombie.puppet()) return;

    Writer payload;
    payload.i32v(item);
    payload.i32v(switchVariable);
    payload.i32v(switchValue);
    payload.i32v(kitRank);
    zombieShownSend(*zombie.puppet(), kZombieEventSound, payload);
}

void CoopLink::ragdollImpulseSend(const Puppet& body, u8 kind, u16 part, const Gear::Vec3& impulse) {
    if (!host() || !std::isfinite(Gear::length(impulse))) return;
    Writer payload;
    payload.u8v(kind);
    payload.u16v(part);
    payload.raw(&impulse, sizeof impulse);
    zombieShownSend(body, kZombieEventImpulse, payload);
    Gear::trace(Gear::Channel::Coop, "coop host ragdoll impulse part=%u\n", unsigned(part));
}

void CoopLink::ragdollCommandSend(const Puppet& body, i32 command, f32 value) {
    if (!host()) return;

    const u32 flags = body.ragdollFlagsGet();
    Writer payload;
    payload.i32v(command);
    payload.raw(&value, sizeof value);
    payload.u8v(u8(((flags >> 3) & 1) | (((flags >> 4) & 1) << 1)));
    zombieShownSend(body, kZombieEventRagdoll, payload);
    Gear::trace(Gear::Channel::Coop, "coop host ragdoll command command=%d value=%.2f\n", command, double(value));
}

void CoopLink::throwSend(Weapon_Entity& weapon, Projectile_Base& projectile, const Gear::Vec3& start,
                         const WeaponPafRecord& record) {
    if (!active()) return;

    // A local player's throw only (a body's is its owner's), of a thrown projectile (not a gun's bullet)
    const auto* thrower = weapon.owner() ? dynamic_cast<const PlayableActor*>(weapon.owner()->playableGet()) : nullptr;
    if (!thrower || thrower->remoteBody() || !instanceOf<Projectile_SentFromHand>(projectile.object)) return;

    ThrowSent sent;
    sent.serial = ++g_throwSerial;
    sent.weapon = u16(weapon.weaponType());
    sent.start = start;
    sent.sight = weapon.object->sightGet();
    sent.banking = weapon.object->bankingGet();
    sent.velocity = projectile.launchVelocity();
    sent.at = record.position;
    sent.normal = record.normal;
    const u8 player = g_session->localPlayerId();
    g_thrown.push_back(Thrown{player, sent.serial, g_AIFunctionTable->OBJ_ObjRefGet(projectile.object), 0, true});

    Writer packet;
    throwWrite(packet, player, sent);
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop throw sent serial=%u weapon=%u at=%.2f,%.2f,%.2f velocity=%.2f,%.2f,%.2f\n",
                unsigned(sent.serial), unsigned(sent.weapon), double(start.x), double(start.y), double(start.z),
                double(sent.velocity.x), double(sent.velocity.y), double(sent.velocity.z));
}

bool CoopLink::explosionDropped(const ai::Model& effect) {
    return guest() && !g_replaying && dynamic_cast<const Effect_Explosion*>(&effect) != nullptr;
}

void CoopLink::explosionSend(u32 model, const Gear::Mat4& matrix, const Gear::Vec3& offset, const Gear::Vec3& at,
                             const Gear::Vec3& normal, i32 weaponType) {
    if (!host()) return;

    Writer packet;
    packet.u8v(kPacketExplosion);
    packet.u32v(model);
    packet.raw(&matrix, sizeof matrix);
    packet.raw(&offset, sizeof offset);
    packet.raw(&at, sizeof at);
    packet.raw(&normal, sizeof normal);
    packet.i32v(weaponType);
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop host explosion model=%08X weapon=%d at=%.2f,%.2f,%.2f\n", model, weaponType,
                double(matrix.m[12]), double(matrix.m[13]), double(matrix.m[14]));
}

void CoopLink::destructiblePaf(ai::Model& destructible, const DamageInfo& paf) {
    if (!host()) return;

    auto* entity = dynamic_cast<Entity*>(&destructible);
    if (!entity || !entity->object) return;

    Writer packet;
    packet.u8v(kPacketWorldPaf);
    packet.u32v(entity->object->saveKeyGet());
    packet.u8v(hitterOf(paf));
    pafWrite(packet, paf);
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop host destructible paf key=%08X hitter=%u damage=%.2f\n",
                entity->object->saveKeyGet(), unsigned(hitterOf(paf)), double(paf.damage));
}

void CoopLink::jammerSend(BunnyActor& zombie, JammerEvent event, const Gear::Vec3& at, i32 point) {
    if (!host()) return;

    std::vector<ZombieRef> zombies;
    zombiesCollect(zombies);
    for (const ZombieRef& ref : zombies) {
        if (ref.actor != &zombie) continue;

        Writer packet;
        packet.u8v(kPacketJammer);
        packet.u32v(u32(g_session->timeMilliseconds()));
        packet.u32v(ref.key);
        packet.u8v(u8(event));
        packet.raw(&at, sizeof at);
        packet.i32v(point);
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
        Gear::trace(Gear::Channel::Coop, "coop host jammer key=%08X event=%u point=%d\n", ref.key, unsigned(event),
                    point);
        return;
    }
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

bool CoopLink::remoteHasDose(u32 slot) {
    return host() && slot < g_remoteExtra.size() && g_remoteSeen[slot] && g_remoteExtra[slot].hasDose;
}

CrouchArea* CoopLink::grabArea(PlayableActor& player) {
    if (!player.remoteBody()) return player.inCrouchArea() ? player.crouchAreaIn() : nullptr;
    const Player* owner = player.player();
    if (!host() || !owner) return nullptr;
    const u32 slot = owner->index;
    if (slot >= g_remoteExtra.size() || !g_remoteSeen[slot]) return nullptr;
    const u32 key = g_remoteExtra[slot].passage;
    return key ? modelOfKey<CrouchArea>(key) : nullptr;
}

void CoopLink::grabStepSend(Actor& player, BunnyActor* zombie, i32 generic, bool done, u8 flags,
                            const Gear::Mat4* passage) {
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
    packet.u8v(kPacketGrabStep);
    packet.u32v(zombieKey);
    packet.u32v(u32(generic));
    packet.u8v(done ? 1 : 0);
    if (passage) flags |= kGrabStepPassage;
    packet.u8v(flags);
    if (passage) packet.raw(passage, sizeof *passage);
    g_session->send(u8(owner->index), coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop host grab step to=%u zombie=%08X generic=%X done=%d flags=%u\n",
                unsigned(owner->index), zombieKey, unsigned(generic), done ? 1 : 0, unsigned(flags));
}

void DynLoading::streamSend(u32 objectKey, u32 state) {
    if (g_areaWait.serial || !state) return;
    g_streamState = state;
    g_streamWait = waitForParty(++g_streamSerial);
    Writer packet;
    packet.u8v(kPacketStream);
    packet.u32v(g_hostArea.serial);
    packet.u32v(g_streamSerial);
    packet.u32v(objectKey);
    packet.u32v(state);
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::CoopEvent, "coop host stream state=%08X serial=%u\n", state, g_streamSerial);
}

bool DynLoading::streamReady() {
    if (!CoopLink::host() || !g_streamWait.serial) return true;
    if (!partyReady(g_streamWait)) return false;
    g_streamWait = {};
    return true;
}

bool CoopLink::areaReady() {
    if (!active() || !g_areaWait.serial) return true;
    for (coop::Message incoming; g_session->poll(incoming);)
        if (!areaControl(incoming)) g_deferred.push_back(std::move(incoming));
    if (!g_areaWait.reported) {
        g_areaWait.reported = true;
        if (guest()) {
            Writer packet;
            packet.u8v(kPacketAreaReady);
            packet.u32v(g_areaWait.serial);
            g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
        }
        Gear::trace(Gear::Channel::CoopEvent, "coop area ready serial=%u\n", g_areaWait.serial);
    }
    return partyReady(g_areaWait);
}

bool CoopLink::areaReleased() { return guest() && g_areaWait.serial && g_areaWait.released; }

void CoopLink::areaRelease() {
    if (!g_areaWait.serial) return;
    if (host()) {
        Writer packet;
        packet.u8v(kPacketAreaRelease);
        packet.u32v(g_areaWait.serial);
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    }
    Gear::trace(Gear::Channel::CoopEvent, "coop area resumed serial=%u\n", g_areaWait.serial);
    g_areaWait = {};
}

bool CoopLink::levelChangeGate(u32& state, i32& mapId, i32& mode) {
    if (!active()) return true;

    if (g_session->isHost() || g_areaFollowing || mode == kLoadModeRebirth) {
        g_towerHelicopter.cancel();
        g_streamWait = {};
        g_streamState = 0;
    }
    // A rebirth in a session is in the session's area, the one loaded (ours, coop.md 12.38): the game's own goes to the Safe House
    // (GameFlowDeath.cpp's resume, rebirthWogByMission), which would take the others with it or leave this player alone in another
    // area; so every player, the host and the guests, wakes at the start of the area the session is in, and the others stay
    if (mode == kLoadModeRebirth) {
        u32 hereState = g_session->isHost() ? g_hostArea.state : g_guestArea.state;
        i32 hereMap = g_session->isHost() ? g_hostArea.map : g_guestArea.map;
        if ((g_session->isHost() ? g_hostArea.serial : g_guestArea.serial) == 0)
            if (Universe* universe = Universe::instance()) {
                hereState = universe->gameFlow().stateToLoad();
                hereMap = universe->gameFlow().mapId();
            }
        // The game's own rebirth is kept when it is in the session's area (the Safe House's state by the mission, 12.60): the
        // state the session loaded the area with may be its arrival (M01's dark room, the pad on the workbench, no previous
        // survivor's spawner), which a rebirth there does not replay
        if (hereState != 0 && hereMap != mapId) {
            state = hereState;
            mapId = hereMap;
        }
        if (mapId == 10) g_towerHelicopter.arm();
        if (!g_session->isHost()) g_areaApplied = g_guestArea.serial;
        // A guest's death's record goes to the host now, at the rebirth, not at the death (12.60): the dead survivor's zombie or
        // body is made when its player wakes, as the game's own is made by the rebirth's load
        if (!g_session->isHost() && g_deathRecordHeld) {
            lastZombieSend(g_deathRecord, coop::kHostPlayerId);
            g_deathRecordHeld = false;
        }
        Gear::trace(Gear::Channel::Coop, "coop rebirth in the session's area state=%08X map=%d\n", state, mapId);

        return true;  // (the host's is not named to the guests: they stay where they are)
    }

    if (g_session->isHost()) {
        g_hostArea = {g_hostArea.serial + 1, state, mapId, mode};
        g_areaWait = waitForParty(g_hostArea.serial);
        areaSend(g_hostArea);
        Gear::trace(Gear::Channel::Coop, "coop host area serial=%u state=%08X map=%d mode=%d\n", g_hostArea.serial,
                    state, mapId, mode);

        return true;
    }

    if (g_areaFollowing) return true;

    // Doors already go through the host's use checks. The sewer map needs its own request.
    if (state && mode == 3 && !g_areaWait.serial) {
        g_sewerRequested = std::chrono::steady_clock::now();
        Writer packet;
        packet.u8v(kPacketTravel);
        packet.u32v(g_areaApplied);
        packet.i32v(mapId);
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    }
    Gear::trace(Gear::Channel::Coop, "coop guest level change held back state=%08X map=%d mode=%d\n", state, mapId,
                mode);

    return false;
}

void CoopLink::ladderUnfolded(const Ladder& ladder) {
    if (!active() || !ladder.object) return;

    const u32 key = ladder.object->saveKeyGet();
    if (host()) {
        if (std::find(g_laddersUnfolded.begin(), g_laddersUnfolded.end(), key) == g_laddersUnfolded.end())
            g_laddersUnfolded.push_back(key);
        ladderSend(key);
        Gear::trace(Gear::Channel::Coop, "coop host ladder key=%08X unfolded\n", key);
    } else if (!applying()) {
        // (a guest's own unfold, other than by its use of the top, which went to the host: its shot at the part, coop.md 12.23)
        Gear::trace(Gear::Channel::Coop, "coop guest ladder key=%08X unfolded by itself\n", key);
    }
}

void CoopLink::zoneEnteredAt(const Gear::Vec3& at) { g_zoneEnteredAt = at; }

namespace {
// [I] (ours, T576) The cues a guest's own copy of any event runs there: the cinematic camera's start and stop (each machine's view
// is its own; the host's cue is a trigger made for the cue alone, which a guest cannot find by its name, coop.md 12.49)
constexpr const char* kCameraCueStart = "Exec_StartCinematicCamera";
constexpr const char* kCameraCueStop = "Exec_StopCinematicCamera";
const OBJ* g_cameraEventOwner =
    nullptr;  // a guest: the event whose cue started the cinematic camera, not stopped yet (compared only)
}  // namespace

bool CoopLink::cuesLocal(const OBJ* eventOwner, const char* method) {
    if (!guest() || !eventOwner) return false;
    const u32 key = eventOwner->saveKeyGet();
    if (chuteEvent(key) || key == kTowerEvacEvent) return true;

    return method && (std::strcmp(method, kCameraCueStart) == 0 || std::strcmp(method, kCameraCueStop) == 0);
}

void CoopLink::cueRan(const OBJ* eventOwner, const char* method) {
    if (!guest() || !method) return;
    if (std::strcmp(method, kCameraCueStart) == 0) g_cameraEventOwner = eventOwner;
    if (std::strcmp(method, kCameraCueStop) == 0) g_cameraEventOwner = nullptr;
}

void CoopLink::eventEnded(const ActivatorEvent& event) {
    if (!g_cameraEventOwner || event.object != g_cameraEventOwner) return;

    g_cameraEventOwner = nullptr;
    GameFlow* flow = GameFlow::instance();
    if (!guest() || !flow || !(flow->flags() & GameFlow::kFlagCinematicCamera)) return;

    flow->flagsSet(GameFlow::kFlagCinematicCamera, false);
    Gear::trace(Gear::Channel::Coop, "coop guest cinematic camera flag cleared: its event ended without its stop\n");
}

void CoopLink::eventStarted(ActivatorEvent& event) {
    if (!active() || !event.object) return;

    const u32 key = event.object->saveKeyGet();
    if (key == kBagCinematic) Gear::trace(Gear::Channel::CoopEvent, "coop bag cinematic started\n");
    if (!chuteEvent(key) && key != kTowerEvacEvent) return;

    if (host()) {
        if (chuteEvent(key)) chuteJoin(g_zoneEnteredAt);
        Writer packet;
        packet.u8v(kPacketEventStart);
        packet.u32v(key);
        packet.raw(&g_zoneEnteredAt, sizeof g_zoneEnteredAt);
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    }
    Gear::trace(Gear::Channel::Coop, "coop %s event key=%08X started\n", host() ? "host" : "guest", key);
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

namespace {

void doorPullWrite(Writer& packet, u32 key, bool on) {
    packet.u8v(kPacketDoorPull);
    packet.u32v(key);
    packet.u8v(on ? 1 : 0);
}

void doorPullReceive(u8 from, Reader& reader) {
    const u32 key = reader.u32v();
    const bool on = reader.u8v() != 0;
    if (reader.bad) return;

    if (g_session->isHost()) {
        if (from == coop::kHostPlayerId || from >= coop::kMaxPlayers) return;
        Writer relay;
        doorPullWrite(relay, key, on);
        for (int i = 0; i < g_session->peerCount(); i++) {
            coop::Peer peer;
            if (g_session->peer(i, peer) && peer.playerId != from && peer.playerId != coop::kHostPlayerId)
                g_session->send(peer.playerId, coop::Channel::Events, relay.bytes.data(), relay.bytes.size(), true);
        }
    }
    if (Door* door = modelOfKey<Door>(key)) door->pullSet(on);
    Gear::trace(Gear::Channel::Coop, "coop door pull from=%u key=%08X on=%d\n", unsigned(from), key, on ? 1 : 0);
}

}  // namespace

void CoopLink::doorPullTell(const Door& door, bool on) {
    if (!active() || !door.object) return;

    Writer packet;
    doorPullWrite(packet, door.object->saveKeyGet(), on);
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

bool CoopLink::doorCloseForward(const Door& door, bool fast) {
    if (!guest() || g_replaying || !door.object) return false;

    Writer packet;
    packet.u8v(kPacketDoorClose);
    packet.u32v(door.object->saveKeyGet());
    packet.u8v(fast ? 1 : 0);
    g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop guest door close sent key=%08X fast=%d\n", door.object->saveKeyGet(),
                fast ? 1 : 0);
    return true;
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

void CoopLink::execSend(u64 id, const char* name) {
    if (!host()) return;

    Writer packet;
    packet.u8v(kPacketExec);
    packet.raw(&id, sizeof id);
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop host exec id=%016llX %s\n", static_cast<unsigned long long>(id), name);
}

void CoopLink::playerBloodTell(const PlayableActor& body) {
    if (!host()) return;
    const Player* player = body.player();
    if (!player || !player->remote || player->index < 1 || player->index >= coop::kMaxPlayers) return;
    const u8 packet[] = {kPacketPlayerBlood};
    g_session->send(u8(player->index), coop::Channel::Events, packet, sizeof packet, true);
    Gear::trace(Gear::Channel::Coop, "coop player blood sent to=%d\n", player->index);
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

void CoopLink::entitySoundStopOut(Entity& entity, const SoundInstanceList& list, i32 kitRank) {
    if (list.item == -1) return;
    entitySoundOut(entity, kSoundStopped, list.item, &list, -1, -1, kitRank);
}

void CoopLink::signalSoundOut(const Puppet& puppet, bool start, bool held, i32 item, i32 rank, u32 bank) {
    if (!active()) return;

    // Door interactions switch to third person. Forward only the local actor's active puppet.
    PlayerManager* players = PlayerManager::instance();
    const Player* local = players ? players->player(PlayerManager::kLocalSlot) : nullptr;
    const PlayableActor* actor = local ? local->actor : nullptr;
    if (!actor || actor->remoteBody() || actor->puppet() != &puppet) return;

    Writer packet;
    SignalSound sound;
    sound.flags = u8((start ? 1 : 0) | (held ? 2 : 0));
    sound.item = item;
    sound.rank = rank;
    sound.bank = bank;
    signalSoundWrite(packet, g_session->localPlayerId(), sound);
    if (g_session->isHost())
        g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    else
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
}

void CoopLink::shotImpactsSend(const std::vector<WeaponPafRecord>& records, i32 weaponType) {
    if (active()) impactsSendOut(false, weaponType, records);
}

void CoopLink::impactSend(Gear::Vec3 position, Gear::Vec3 normal, i32 material, i32 weaponType) {
    if (!active()) return;
    WeaponPafRecord record;
    record.position = position;
    record.normal = normal;
    record.material = u32(material);
    impactsSendOut(true, weaponType, {record});
}

bool CoopLink::shotImpactsTake(const PlayableActor& body, std::vector<WeaponPafRecord>& out) {
    PlayerManager* players = PlayerManager::instance();
    if (!players) return false;
    for (u8 slot = 0; slot < coop::kMaxPlayers; slot++) {
        const Player* player = players->player(slot);
        if (!player || player->actor != &body || !g_shotImpactsHeld[slot]) continue;
        out = std::move(g_shotImpacts[slot]);
        g_shotImpacts[slot].clear();
        g_shotImpactsHeld[slot] = false;
        return true;
    }
    return false;
}

bool CoopLink::replaying() { return g_replaying; }

void CoopLink::nightmareSkipSet() {
    g_nightmareSkip = true;
    g_nightmareSkipFrames = 0;
}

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

// ---- the scripted buttons (InteractiveObjects, coop.md 12.71) ----

namespace {

i64 g_liftToldAt = -kLiftToldEveryMilliseconds;

// Every living player of the session is in the lift whose inside button this is (its father, the car)
bool liftEveryoneIn(const InteractiveObjects& button) {
    OBJ* car = button.object ? g_AIFunctionTable->OBJ_HieGetFather(button.object) : nullptr;
    PlayerManager* players = PlayerManager::instance();
    if (!car || !players) return true;

    const Gear::Vec3 carAt = car->posGet();
    bool everyone = true;
    for (u32 slot = 0; slot < PlayerManager::kSlotCount; slot++) {
        Player* player = players->player(slot);
        if (!player || !player->actor || !player->actor->object || player->actor->health() <= 0.0f) continue;
        if (slot != 0 && !player->remote) continue;

        const Gear::Vec3 world = player->actor->object->posGet() - carAt;
        Gear::Vec3 local;
        g_AIFunctionTable->OBJ_VecGlobalToLocal(car, &world, &local);
        const bool in = local.x > kLiftDoorSide && local.x < kLiftBackSide && std::fabs(local.y) < kLiftHalfWidth &&
                        local.z > kLiftBelow && local.z < kLiftAbove;
        Gear::trace(Gear::Channel::Coop, "coop lift player %u local %.2f,%.2f,%.2f in=%d\n", slot, local.x, local.y,
                    local.z, in ? 1 : 0);
        everyone = everyone && in;
    }

    return everyone;
}

}  // namespace

bool CoopLink::interactiveObjectsUse(InteractiveObjects& button, Player* player) {
    if (!active() || !button.object) return false;

    const u32 key = button.object->saveKeyGet();
    if (guest()) {
        Writer packet;
        packet.u8v(kPacketUse);
        packet.u32v(key);
        packet.u8v(kCoopTagInteractiveObjects);
        g_session->send(coop::kHostPlayerId, coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
        Gear::trace(Gear::Channel::Coop, "coop guest use sent key=%08X tag=%u\n", key,
                    unsigned(kCoopTagInteractiveObjects));

        return true;
    }

    // The host: the lift's inside button waits for every player in the car
    const bool liftButton =
        std::find(std::begin(kLiftInsideButtons), std::end(kLiftInsideButtons), key) != std::end(kLiftInsideButtons);
    if (!liftButton || liftEveryoneIn(button)) return false;

    const i64 now = i64(g_session->timeMilliseconds());
    if (now - g_liftToldAt >= kLiftToldEveryMilliseconds) {
        g_liftToldAt = now;
        if (g_lobby) g_lobby->chatEvent(coop::ChatEvent::LiftWaits);
    }
    Gear::trace(Gear::Channel::Coop, "coop host lift waits key=%08X user=%d\n", key, player ? player->index : -1);

    return true;
}

void CoopLink::interactiveObjectsUsed(const InteractiveObjects& button) {
    if (!host() || !button.object) return;

    Writer packet;
    packet.u8v(kPacketInteractiveUsed);
    packet.u32v(button.object->saveKeyGet());
    g_session->sendToAll(coop::Channel::Events, packet.bytes.data(), packet.bytes.size(), true);
    Gear::trace(Gear::Channel::Coop, "coop host button key=%08X used\n", button.object->saveKeyGet());
}

bool CoopLink::everyPlayerSequencer(u32 key) {
    return active() && std::find(std::begin(kEveryPlayerSequencers), std::end(kEveryPlayerSequencers), key) !=
                           std::end(kEveryPlayerSequencers);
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

        // Where it is shown: between the two poses around its owner's time a little in the past (this machine's time less the owner's
        // clock's offset and the delay: g_bodyDelay), and its velocity that pair's
        Pose shown = g_remotePose[slot];
        f32 shownAim = g_remoteExtra[slot].scanAim;
        f32 shownPitch = g_remoteExtra[slot].pitch;
        i16 shownAction = g_remoteExtra[slot].thirdAction;
        f32 clipPhase = g_remoteExtra[slot].clipPhase;
        u16 shownWeapon = g_remoteExtra[slot].weapon;
        f32 shownFacing = g_remoteExtra[slot].facing;
        Gear::Vec3 velocity{g_remoteVelocity[slot][0], g_remoteVelocity[slot][1], 0.0f};
        std::deque<PoseSample>& samples = g_poseSamples[slot];
        if (samples.size() >= 2) {
            const f64 latest = samples.back().sent;
            auto& delay = g_bodyDelay[slot];
            const f64 dt = g_AIFunctionTable->TIME_GetDT();
            f64& offset = g_poseOffset[slot];
            const f64 slew = kPoseOffsetSlewPerSecond * dt;
            offset += std::clamp(delay.least - offset, -slew, slew);
            if (std::fabs(delay.least - offset) > kClockResetMilliseconds) offset = delay.least;
            delay.follow(dt);
            f64& at = g_poseShownAt[slot];
            // (past the latest pose a little: carried on while the next is late, coop.md 12.68)
            const f64 desired = f64(g_session->timeMilliseconds()) - offset - delay.value;
            at = std::clamp(std::max(at, desired), f64(samples.front().sent), latest + kExtrapolateMostMilliseconds);
            size_t i = 0;
            while (i + 2 < samples.size() && samples[i + 1].sent <= at) i++;
            const PoseSample& from = samples[i];
            const PoseSample& to = samples[i + 1];
            const f64 span = f64(to.sent) - f64(from.sent);
            const f32 t = span > 0.0 ? f32(std::clamp((at - f64(from.sent)) / span, 0.0, 1.0)) : 1.0f;
            shown = poseCorrected(
                g_poseCorrection[slot], samples, at, [](const PoseSample& sample) { return sample.sent; },
                g_AIFunctionTable->TIME_GetDT());
            // A rider (coop.md 12.71): where its owner stood on the object it rode (its place less the object's, between the two poses;
            // the one that rode alone as the ride starts or ends), put on this machine's copy of that object as it is now (the copy and
            // the body are each a little in the past by their own ways here, a car's speed apart)
            const u32 rode = to.platform ? to.platform : from.platform;
            if (rode && (!from.platform || !to.platform || from.platform == to.platform))
                if (OBJ* platform = g_AIFunctionTable->OBJ_IsLoaded(rode)) {
                    const Gear::Vec3 at = platform->posGet();
                    const f32 here[3] = {at.x, at.y, at.z};
                    for (int axis = 0; axis < 3; axis++) {
                        const f32 before = from.pose.position[axis] - from.platformAt[axis];
                        const f32 after = to.pose.position[axis] - to.platformAt[axis];
                        const f32 offset = !from.platform ? after
                                           : !to.platform ? before
                                                          : before + (after - before) * t;
                        shown.position[axis] = here[axis] + offset;
                    }
                }
            // Both camera axes must describe the same instant. Outside these modes
            // scanAim holds the feet's yaw, so never blend across a mode change.
            const bool scanning = (g_remoteExtra[slot].flags & kBodyScanning) != 0;
            const bool scoped = shownAction == PlayableActor::RemoteBodyShown::kScopedAim;
            const auto sameView = [&](const PoseSample& sample) {
                return sample.scanning == scanning &&
                       (sample.thirdAction == PlayableActor::RemoteBodyShown::kScopedAim) == scoped;
            };
            if ((scanning || scoped) && sameView(from) && sameView(to)) {
                shownAim = from.scanAim + std::remainder(to.scanAim - from.scanAim, kFullTurn) * t;
                shownPitch = from.pitch + (to.pitch - from.pitch) * t;
            }
            // Keep the ladder or wake pose and weapon transitions on the same clock as the interpolated position.
            const auto phaseDriven = [](const auto& sample) {
                return sample.clipPhase >= 0 || sample.thirdAction == PlayableActor::RemoteBodyShown::kLowerForLadder;
            };
            if (phaseDriven(from) || phaseDriven(to) || phaseDriven(g_remoteExtra[slot])) {
                const auto& nearest = t < 0.5f ? from : to;
                shownAction = nearest.thirdAction;
                shownWeapon = nearest.weapon;
                clipPhase = nearest.clipPhase;
                if (from.thirdAction == to.thirdAction && from.clipPhase >= 0 && to.clipPhase >= 0)
                    clipPhase = from.clipPhase + (to.clipPhase - from.clipPhase) * t;
            }
            shownFacing = from.facing + std::remainder(to.facing - from.facing, kFullTurn) * t;
            velocity = {};
            if (span > 0.0 && desired < latest + kExtrapolateMostMilliseconds) {
                const f32 seconds = f32(span * 0.001);
                velocity = Gear::Vec3{(to.pose.position[0] - from.pose.position[0]) / seconds,
                                      (to.pose.position[1] - from.pose.position[1]) / seconds, 0.0f};
                if (std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y) > kRemoteSpeedMost) velocity = {};
            }
        }
        Gear::Vec3& smoothed = g_shownVelocity[slot];
        const f32 follow = std::min(1.0f, g_AIFunctionTable->TIME_GetDT() * kShownVelocityRate);
        smoothed = Gear::Vec3{smoothed.x + (velocity.x - smoothed.x) * follow,
                              smoothed.y + (velocity.y - smoothed.y) * follow, 0.0f};
        if (std::sqrt(smoothed.x * smoothed.x + smoothed.y * smoothed.y) < kShownVelocityStill) smoothed = {};
        velocity = smoothed;

        poseApply(entity.object, shown);
        Gear::trace(Gear::Channel::Coop, "coop shown body slot=%zu now=%llu at=%.1f latest=%u x=%.3f y=%.3f z=%.3f\n",
                    slot, (unsigned long long)g_session->timeMilliseconds(), g_poseShownAt[slot],
                    samples.empty() ? 0u : samples.back().sent, double(shown.position[0]), double(shown.position[1]),
                    double(shown.position[2]));
        if (Puppet* body = entity.puppet()) {
            // Its third-person body: put where its owner is; which way it faces is the puppet's own (its steering turns it toward the
            // owner's look only when the angle is large: PlayableActorRemote.cpp), set once from the pose
            if (!g_remoteTurned[slot]) {
                poseApply(body->object, shown);
                g_remoteTurned[slot] = true;
            } else {
                const Gear::Vec3 position{shown.position[0], shown.position[1], shown.position[2]};
                const Gear::Vec3 was = body->object->posGet();
                const f32 gap = std::sqrt((was.x - position.x) * (was.x - position.x) +
                                          (was.y - position.y) * (was.y - position.y) +
                                          (was.z - position.z) * (was.z - position.z));
                if (gap > kBodyCutDistance)
                    g_AIFunctionTable->OBJ_PosSetCut(body->object, &position);
                else
                    body->object->posSet(&position);
            }
        }

        PlayableActor::RemoteBodyShown body;
        body.velocity = velocity;
        body.sight = Gear::Vec3{shown.sight[0], shown.sight[1], shown.sight[2]};
        body.pitch = shownPitch;
        body.dead = (g_remoteExtra[slot].flags & kBodyDead) != 0;
        body.torchOn = (g_remoteExtra[slot].flags & kBodyTorchOn) != 0;
        body.aiming = (g_remoteExtra[slot].flags & kBodyAiming) != 0;
        body.scanning = (g_remoteExtra[slot].flags & kBodyScanning) != 0;
        body.highBeam = (g_remoteExtra[slot].flags & kBodyHighBeam) != 0;
        body.deepWater = (g_remoteExtra[slot].flags & kBodyDeepWater) != 0;
        body.running = (g_remoteExtra[slot].flags & kBodyRunning) != 0;
        body.crouchDrop = f32(g_remoteExtra[slot].crouchDrop) * 0.01f;
        body.weapon = shownWeapon;
        body.clipPhase = clipPhase;
        body.thirdAction = shownAction;
        body.grabAction = g_remoteExtra[slot].grabAction;
        body.health = f32(g_remoteExtra[slot].health) / kHealthScale;
        body.facing = shownFacing;
        body.scanAim = shownAim;
        const auto& mount = g_remoteExtra[slot].mount;
        body.mounted = mount.key != 0;
        actor->remoteBodyAnimate(body);
        if (body.mounted) {
            if (auto* gun = modelOfKey<MountedWeapon>(mount.key))
                gun->remotePose(mount, actor->puppet(), body.thirdAction);
        }
        if (Gear::traceOn(Gear::Channel::Coop)) {
            if (g_bodyTraceClock % 30 == 0) actor->remoteBodyBonesTrace();
            actor->remoteBodyArmsTrace();
            if (g_bodyTraceClock++ % 6 == 0) actor->remoteBodyStrideTrace();
        }

        return true;
    }

    // A guest's zombie: the host's, a little in the past
    auto* bunny = dynamic_cast<BunnyActor*>(&entity);
    if (!bunny || !g_clockOffsetKnown) return false;

    const auto found = g_replicas.find(&entity);
    if (found == g_replicas.end()) return false;

    // A kill this guest showed at once (zombieHitPredict): the copy stays where it stood until the host's word
    if (BaseEnemy_Puppet* body = bunny->body(); body && zombieKillPredictionStep(found->second, *body)) {
        body->coopReplicaSet(true);
        body->afterPhysics(g_AIFunctionTable->TIME_GetDT());
        return true;
    }

    Pose pose;
    i32 action = kNoAction;
    const double shownAt = replicaShownAt(found->second);
    const ZombieSample* current = nullptr;
    if (!replicaShownEased(found->second, shownAt, pose, action, &current)) return false;

    poseApply(entity.object, pose);
    Gear::trace(Gear::Channel::Coop,
                "coop shown zombie key=%08X now=%llu at=%.1f latest=%u x=%.3f y=%.3f z=%.3f action=%d\n",
                found->second.key, (unsigned long long)g_session->timeMilliseconds(), shownAt,
                found->second.samples.back().hostMilliseconds, double(pose.position[0]), double(pose.position[1]),
                double(pose.position[2]), action);
    if (BaseEnemy_Puppet* body = bunny->body()) {
        poseApply(body->object, pose);
        // the action of the host's at the time shown: played again when the host's played again (the same action too: two attacks in a
        // row), with the clip the host's picked and at its speed (an attack's wind-up fitted to its window, a stun's freeze; ours,
        // coop.md 12.68)
        Replica& replica = found->second;
        if (current && action != kNoAction) {
            PuppetActions& actions = body->actions();
            const bool again = replica.playsKnown && current->plays != replica.playsShown;
            if (actions.action() != action || again) {
                actions.play(action, false, false, 0);
                if (current->kitAction >= 0) actions.kitActionSet(current->kitAction);
                Gear::trace(Gear::Channel::Coop, "coop guest zombie play key=%08X action=%d kit=%d again=%d plays=%u\n",
                            replica.key, action, current->kitAction, int(again), unsigned(current->plays));
            }
            if (actions.speed() != current->speed) actions.speedSet(action, current->speed);
        }
        if (current) {
            replica.playsShown = current->plays;
            replica.playsKnown = true;
        }
        // the host's category as it is (the game's vt+0x120 of a zombie picks a random child: Puppet's own sets it exactly), which the
        // finishing blow's offer reads (coop.md 12.23)
        if (!found->second.samples.empty() && body->categoryCurrent() != found->second.samples.back().category)
            body->Puppet::categorySet(found->second.samples.back().category);
        // the host's fire on it (BehaviourBurn, BehaviourBurnDeath: the behaviours run on the host only), started and stopped as the host's
        if (!found->second.samples.empty()) {
            const bool burning = (found->second.samples.back().flags & kZombieBurning) != 0;
            if (burning != body->effects().burning()) {
                if (burning)
                    body->effects().burnStart();
                else
                    body->effects().burnStop();
                Gear::trace(Gear::Channel::Coop, "coop guest zombie fire key=%08X burning=%d\n", found->second.key,
                            int(burning));
            }
        }
        // The reliable command can arrive before this replica exists. Recover from
        // snapshots even for ordinary kills, keeping the host's exact category.
        const ZombieSample& last = replica.samples.back();
        const bool dead = (last.flags & kZombieDead) != 0;
        const bool ragdolled = (last.flags & kZombieRagdoll) != 0;
        const bool missing =
            !(body->ragdollFlagsGet() & 1) || ((last.flags & kZombieFullRagdoll) && !body->ragdollFull());
        if (!dead || !ragdolled || !missing) {
            replica.corpseRetryAt = 0;
        } else if (!replica.corpseRetryAt || last.hostMilliseconds >= replica.corpseRetryAt) {
            body->ragdollUsedSet(true);
            body->ragdollCommand(kRagdollCommandScripted, kRagdollCommandScriptedValue);
            replica.corpseRetryAt = last.hostMilliseconds + 500;
            Gear::trace(Gear::Channel::Coop, "coop guest zombie lying ragdoll started key=%08X\n", replica.key);
        }
        ragdollShow(replica.key, *body, ragdolled, dead, shownAt);
        // the host's death: BehaviourDeath (enter and every update, DeathBehaviours.cpp) lets the soft collision go and marks
        // its zone a dead body's (custom bit 8), on the host only (the brain's); a copy the host's states call dead does the
        // same, so a guest no longer bumps into the corpse (nothing turns it on again, as on the host; ours, coop.md 12.31)
        if (!found->second.samples.empty() && (found->second.samples.back().flags & kZombieDead) != 0) {
            if (sharedLib::SoftCol* softCol = body->softColGet()) {
                softCol->applySet(false);
                softCol->bitsSet(kSoftColDeadBit, 0);
                if (g_corpses.insert(&entity).second)
                    Gear::trace(Gear::Channel::Coop, "coop guest zombie corpse key=%08X\n", found->second.key);
            }
        }
        // its animation's signals, as the entity's after-physics reads them (Entity::afterPhysics, the puppet's vt+0x80): the sounds, the
        // steps and the effects of the action it plays (the radar jammer's death, coop.md 12.23), not the ragdoll's commands
        body->coopReplicaSet(true);
        body->afterPhysics(g_AIFunctionTable->TIME_GetDT());
    }

    return true;
}

bool CoopLink::survivorsStep(SaveManager& saves, std::vector<u32>& extraKits) {
    if (!active()) return true;

    const u64 now = g_session->timeMilliseconds();
    if (g_survivorStarted == std::chrono::steady_clock::time_point{})
        g_survivorStarted = std::chrono::steady_clock::now();
    const bool timedOut =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_survivorStarted)
            .count() > kSurvivorWaitMilliseconds;
    const u8 me = g_session->localPlayerId();
    if (me >= coop::kMaxPlayers) return true;

    // What the others said so far (the packets the link's update has not yet read: the session's pump runs every frame, the link's
    // update not while a level loads)
    for (coop::Message incoming; g_session->poll(incoming);) {
        if (areaControl(incoming)) continue;
        if (!incoming.data.empty() && incoming.data[0] == kPacketSurvivor) {
            Reader reader{incoming.data};
            reader.u8v();
            survivorReceive(reader);
        } else {
            g_deferred.push_back(std::move(incoming));
        }
    }

    // This machine's: a guest's after the host's is known (it takes another entry than the host's)
    // The connection survives rebirth, but the profile now describes a different survivor.
    const auto& previous = g_survivors[me];
    if (g_survivorOwnDone && (previous.index != saves.coopSurvivorEntry() || previous.family != saves.family() ||
                              previous.kind != saves.kind() || previous.voice != saves.voice()))
        g_survivorOwnDone = false;
    if (!g_survivorOwnDone && (g_session->isHost() || g_survivors[coop::kHostPlayerId].known || timedOut)) {
        if (g_survivors[coop::kHostPlayerId].known) saves.coopHostSurvivorSet(g_survivors[coop::kHostPlayerId].index);
        saves.coopSurvivorMake();
        g_survivors[me] = {true, saves.coopSurvivorEntry(), saves.family(), saves.kind(), saves.voice()};
        g_survivorOwnDone = true;
        Gear::trace(Gear::Channel::Coop, "coop survivor of player %u (own): entry=%d family=%d template=%d voice=%d\n",
                    unsigned(me), g_survivors[me].index, g_survivors[me].family, g_survivors[me].kind,
                    g_survivors[me].voice);
        if (const PlayerManager* players = PlayerManager::instance())
            if (const CharactersCyclingManager* cycling = CharactersCyclingManager::instance())
                Gear::trace(Gear::Channel::Coop, "coop own kits: family kit=%08X voice kit=%08X\n",
                            players->wogOf(g_survivors[me].family),
                            cycling->soundBankWog(g_survivors[me].kind, g_survivors[me].voice));
        survivorSend();
    }

    if (!g_survivorOwnDone) {
        std::this_thread::sleep_for(std::chrono::milliseconds(kSurvivorWaitSleepMilliseconds));
        return false;
    }
    if (now - g_survivorSentAt >= kSurvivorResendMilliseconds) survivorSend();

    bool everyone = true;
    coop::Peer peer;
    for (int i = 0; i < g_session->peerCount(); i++)
        if (g_session->peer(i, peer) && peer.playerId < coop::kMaxPlayers && !g_survivors[peer.playerId].known)
            everyone = false;
    if (!everyone && !timedOut) {
        std::this_thread::sleep_for(
            std::chrono::milliseconds(kSurvivorWaitSleepMilliseconds));  // (the others load in real time)
        return false;
    }

    // A late join cannot add a character kit to an already running level. Include every
    // playable family on every peer so puppetTemplate never needs the casual fallback.
    const PlayerManager* players = PlayerManager::instance();
    g_loadedFamilies = {g_survivors[me].family};
    auto addFamily = [&](i32 family) {
        if (std::find(g_loadedFamilies.begin(), g_loadedFamilies.end(), family) != g_loadedFamilies.end()) return;
        const u32 kit = players ? players->wogOf(family) : 0;
        if (!kit) return;
        g_loadedFamilies.push_back(family);
        extraKits.push_back(kit);
    };
    for (const auto& survivor : g_survivors)
        if (survivor.known) addFamily(survivor.family);
    if (players)
        for (i32 family : players->survivorFamilies()) addFamily(family);

    // Another player can respawn or join without this peer reloading its level.
    // Keep all six voice banks available just like the playable family kits.
    if (const auto* cycling = CharactersCyclingManager::instance()) {
        const u32 own = cycling->soundBankWog(saves.kind(), saves.voice());
        for (i32 kind : {1, 2}) {
            for (i32 voice = 0; voice < 3; ++voice) {
                const u32 kit = cycling->soundBankWog(kind, voice);
                if (kit && kit != own && std::find(extraKits.begin(), extraKits.end(), kit) == extraKits.end())
                    extraKits.push_back(kit);
            }
        }
    }

    return true;
}

const std::vector<i32>& CoopLink::loadedFamilies() { return g_loadedFamilies; }

namespace {

// The object of a survivor's voice bank in its kit (_kit_PC_SoundBank_Female_03.wog holds PC_SoundBank_Female_03.obj): the templates 1 and 3
// are men's, 2 and 4 women's, and the voice is 0 to 2
OBJ* voiceBankObject(const SurvivorIdentity& who) {
    const bool man = who.kind == 1 || who.kind == 3;
    const bool woman = who.kind == 2 || who.kind == 4;
    if (!who.known || (!man && !woman) || who.voice < 0) return nullptr;

    char name[48];
    std::snprintf(name, sizeof name, "PC_SoundBank_%s_%02d.obj", woman ? "Female" : "Male", who.voice + 1);
    return g_ai_EngineInterface->objectGetByName(name);
}

}  // namespace

OBJ* CoopLink::localVoiceBank() {
    if (!active()) return nullptr;
    const u8 me = g_session->localPlayerId();
    return me < coop::kMaxPlayers ? voiceBankObject(g_survivors[me]) : nullptr;
}

MDF* CoopLink::remoteVoiceKit(u32 slot) {
    if (!active()) return nullptr;

    constexpr i64 kSoundKitComponent = 0x16;
    constexpr i64 kVoiceKitId = 1;
    const u8 me = g_session->localPlayerId();
    for (int id = 0; id < coop::kMaxPlayers; id++) {
        if (id == me || !g_survivors[id].known || slotOf(u8(id)) != slot) continue;

        OBJ* bank = voiceBankObject(g_survivors[id]);
        return bank ? g_AIFunctionTable->OBJ_MDFGetByID(bank, kSoundKitComponent, kVoiceKitId) : nullptr;
    }

    return nullptr;
}

}  // namespace Rabbids
