#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// Inspection.h: the tools interface of the gamecode library (RabbidsTools), with the plain structs it fills.
// Tools only, not the game's: what ZOMBI's headless mode and window need from the gamecode library to show
// the gamecode's state (player, doors, loot, zombies, flow events, inventory, GamePad applications, weather,
// gore, pafs and shots) and their test switches. The original DLL has no such export (docs/deviations.md 7),
// and the engine never uses it. The comments give the DLL's addresses and field offsets each struct mirrors.
// The library exports it as `rabbidsToolsGet` (see the end of the file).
// Was: tools.h.
// Specified by: docs/deviations.md, docs/debug_features.md, docs/player.md, docs/gameplay/*.md, docs/gpe/*.md.

// A puppet's water state (rabbids::Puppet +0x28C..+0x2A4; docs/gameplay/water.md 3)
struct WaterState {
    bool inWater = false;
    bool deep = false;
    f32 depth = 0;
    f32 level = 0;
    i32 material = -1;
    bool ripple = false;
    bool deadRipple = false;
    bool lens = false;    // the player's water on the lens (the actor's +0xF78) alive, and its clock (+0xF7C)
    f32 lensTime = 0;
};

// The player's gamecode state, for the headless mode's table and the viewer's title.
struct PlayerState {
    // the actor controller's leaf state (0xD / 0xE idle, 0xF walk, 0x10 run, 0x11 crouch-in, 8 locked)
    i32 behaviour = 0;
    i32 gait = 0;            // the puppet's gait (+0x2B0, 1 running)
    f32 pitch = 0;           // the puppet's view pitch (+0x6A0, rad)
    f32 stamina = 0;         // the actor's stamina (+0xC34, 0..1)
    bool staminaLow = false; // its low flag (+0xC30)
    f32 roll = 0;            // the puppet's run roll (+0x738, rad)
    f32 groundTimer = 0;     // the puppet's ground timer (+0x234)
    f32 airTime = 0;         // the puppet's air time (+0x734)
    f32 landingTime = 0;     // the landing curves' time (+0x728, -1 when none)

    // The look and the aim assist (docs/player.md, The pad; docs/gameplay/firearms.md 7.4): the controller's look
    // (+0x198 / +0x19C), its turn rates (+0xB8 / +0xB4) and the assist's state (+0x18 strength, +0x20 blend,
    // +0x24 strafe, +0x1C turn factor, +0x28 / +0x2C the snap), with the manager's helper count and the best
    // target's distance (+0x10C) and ratio (+0x110)
    f32 lookYaw = 0;
    f32 lookPitch = 0;
    f32 yawRate = 0;
    f32 pitchRate = 0;
    f32 assistStrength = 0;
    f32 assistBlend = 0;
    f32 assistStrafe = 0;
    f32 assistTurnFactor = 1;
    f32 assistSnapTimer = 0;
    bool assistSnapOn = false;
    i32 assistHelpers = 0;
    bool assistTarget = false;
    f32 assistDistance = 0;
    f32 assistRatio = 0;

    // The torch (docs/player.md, Flashlight)
    bool torchOn = false;        // the actor's m_displayFlashLight (+0x950)
    bool torchHighBeam = false;  // +0xEA0
    f32 torchBattery = 0;        // +0xEC0, 0..99
    f32 torchFactor = 0;         // the intensity factor of the last update (the active beam's lights: base x it)

    // The cinematic state the torch's input ignores (player.md, Flashlight): the player manager's sequence check
    // (0x10288D60, a cinematic's LockInputs), the actor's third-person puppet (0x100E0700) and the held / changed
    // Torch key as the torch reads it
    bool cinematicLocksInputs = false;
    bool thirdPerson = false;
    i32 actionSet = 0;  // the controller's action set (+0x250)

    // The breath (docs/player.md, Stamina and breathing): the actor's list (+0xC38), the voice item
    // it holds (0 run, 2 recovery; -1 none) and its first instance (0 none), and the wall bump's
    // latch (+0xC50)
    i32 breathItem = -1;
    i32 breathInstance = 0;
    bool wallBumped = false;

    // The anxious voice's list (+0xCB0): its item (4, -1 none) and first instance (0 none)
    i32 anxiousItem = -1;
    i32 anxiousInstance = 0;

    // The animation (docs/formats/animation.md 5)
    i32 action = -1;             // the puppet's action (+0xE8), -1 none

    // The camera action list (docs/player.md, Shakes): the actor's entries (+0xC0C), the first
    // one's action (0 without one) and the action the camera object's kit plays (-1 without a kit)
    i32 shakeCount = 0;
    i32 shakeAction = 0;
    i32 cameraKitAction = -1;

    // The hit feedback (docs/player.md, The hit indicators): the marks kept (+0xD58), their copies of
    // HIT_DIR.obj (+0xD68), and the vomit flag (+0x32C) with the screen's seconds left (+0xD78)
    i32 hitMarks = 0;
    i32 hitCopies = 0;
    bool vomiting = false;
    f32 vomitTime = 0;

    // The actor's puppet (+0xBC): its kind (+0x288: 1 first person, 2 third person) and the views it
    // shows in (+0x230 & 0xF, a bit per view: 1 the TV's); 0 before the actor's spawn
    i32 puppetKind = 0;
    u32 puppetViews = 0;
    f32 animSpeed = 0;           // the speed its weights use (+0x264)

    // The interactions (docs/player.md, Interactions): the prompts in the HUD's active text slots
    // (UTF-8; the slots of icons 5, 4, 1 and 2 that hold one, joined by " / "; empty for none; a
    // message, icon 10, isn't in a slot), the object of player 0's selection (0 none) and of the
    // actor's current interaction (+0xE40), the actor's crouch area (+0xC90) and the interaction
    // behaviours running
    char prompt[64] = {};
    OBJ* selectedObject = nullptr;
    OBJ* interactionObject = nullptr;
    OBJ* crouchAreaObject = nullptr;
    char behaviours[64] = {};

    // The water (docs/gameplay/water.md 3, 4): the first-person puppet's in water (+0x28C), deep
    // (+0x28D), depth (+0x294), level (+0x298), material (+0x29C) and ripple (+0x2A0 / +0x2A4)
    WaterState water;

    // The health (docs/gameplay/melee.md 7): the actor's m_Health (+0x1B4) and its maximum
    // (+0x2C0), dead (vt+0x114), the heartbeat list's item (+0xD3C, -1 none)
    f32 health = 0;
    f32 maxHealth = 0;
    bool dead = false;
    i32 heartbeatItem = -1;

    // The weapons (docs/gameplay/melee.md 2–4): the one in use (+0xDE0) and the front kick's
    // (+0xE18): their objects, their machines' leaf states, their puppets' actions (+0x47C) and
    // what their shots counted (+0x58C) and reached (+0x598); aiming (+0xCAD)
    OBJ* weaponObject = nullptr;
    i32 weaponState = -1;
    i32 weaponPuppetAction = -1;
    OBJ* weaponPuppetObject = nullptr;  // the weapon in use's puppet (+0xBC), whose actions those are

    // Its shells, the double-barrelled shotgun's (docs/gameplay/firearms.md 6.7): +0x36C left,
    // +0x370 left fired, +0x378 right, +0x37C right fired (null none), and +0x374 / +0x380
    OBJ* weaponCartridges[4] = {};
    bool weaponCartridgeLeftShown = false;
    bool weaponCartridgeRightShown = false;
    u32 weaponShots = 0;
    u32 weaponEntitiesHit = 0;
    OBJ* kickObject = nullptr;
    i32 kickState = -1;
    i32 kickPuppetAction = -1;
    u32 kickShots = 0;
    u32 kickEntitiesHit = 0;
    bool aiming = false;
    f32 actionSpeed = 0;  // the puppet's action's play speed (+0xFC)

    // A fire-arm in use (m_ComputePafOnShoot: the Browning): its clip (+0x4B4) and capacity (+0x4B0)
    bool weaponFireArm = false;
    i32 weaponClip = 0;
    i32 weaponClipCapacity = 0;

    // Its handling category (+0x5A4) and the game player's level in it (docs/gameplay/firearms.md
    // 7.1); the first-person puppet's recoil (7.5): the gauge (+0x764) and at the last shot (+0x768),
    // the kick the IK added to the view's pitch and yaw (radians)
    i32 weaponCategory = -1;
    i32 weaponLevel = 0;
    f32 recoilGauge = 0;
    f32 recoilGaugeAtShot = 0;
    f32 recoilPitch = 0;
    f32 recoilYaw = 0;

    // The first-person hand IK (0x10077BB0, docs/player.md): the frames it ran, and the last run's
    // gap between the hand's owner position and the target bone's after the set (metres; the hand
    // takes the target's frame, so it is 0 up to the float rounding of the locals)
    u32 handIkRuns = 0;
    f32 handIkGap = 0;

    // Its reserve (0x100533F0: the tools' stand-in reserve), the actor's reload blocking flags
    // (+0xDE8, firearms.md 6.5) and the automatic reload request (+0xDF4)
    i32 weaponReserve = 0;
    u32 weaponFlags = 0;
    bool reloadRequested = false;

    // The last capsule sweep of the weapon in use or the front kick (when they swept this frame):
    // its axis, radius, half-length, centre, direction and length, and how many hits it had
    bool sweep = false;
    Gear::Vec3 sweepAxis;
    Gear::Vec3 sweepCentre;
    Gear::Vec3 sweepDirection;
    f32 sweepRadius = 0;
    f32 sweepHalfLength = 0;
    f32 sweepLength = 0;
    i32 sweepHits = 0;
};

// One line of the developer features' text: x and y fractions of the screen, ARGB, the text
struct DebugTextLineReport {
    f32 x = 0;
    f32 y = 0;
    u32 argb = 0xFFFFFFFF;  // opaque white
    char text[120] = {};
};

// One row of the DLL's Cheat page or Debug pages, for the host's developer console (ZD_CONSOLE,
// docs/after-finishing/dev-console.md): the console command that groups it (cheat, debug, display), the word it is
// called by, the DLL's label and the value its page shows
struct DeveloperRowReport {
    char group[12] = {};
    char word[20] = {};
    char label[40] = {};
    char value[48] = {};
};

// A stimulus a weapon's shot emitted (0x10295490's call; the interest manager isn't mirrored).
struct StimulusInfo {
    Gear::Vec3 position;
    i32 type = 0;
    f32 timer = 0;
    f32 radius = 0;
    i32 priority = 0;
};

// A fire-arm's press and its shot (docs/gameplay/firearms.md 4.2), for ZOMBI --headless --melee: the
// press's hits (its aim ray, cone, draws and bullet ray), then the shooting enter's paf records.
struct ShotRecordInfo {
    OBJ* entity = nullptr;  // the entity's object (none: the environment)

    // a body part's (its flags' bits 1-2 and from 3), −1 an environment's
    i32 kind = 0;
    i32 part = -1;
    bool one = false;          // its flags' bit 0 (a body part's)
    i32 material = 0;          // (an environment's sign-extended)
    Gear::Vec3 position;       // the hit (an environment's), the offset from its body (a press's body
                               // part), the body's position plus it (a shot's record)
    Gear::Vec3 normal;
    i32 order = 0;
    f32 distance = 0;          // a shot's record's, from the weapon's object
};

struct ShotInfo {
    OBJ* weapon = nullptr;
    bool shot = false;  // false: the press; true: its shot's records
    Gear::Vec3 origin;
    Gear::Vec3 aim;
    Gear::Vec3 aimPoint;
    Gear::Vec3 dir;
    f32 angle = 0;
    f32 tilt = 0;
    f32 roll = 0;
    i32 rayHits = 0;
    f32 criticalBonus = 0;
    i32 count = 0;
    ShotRecordInfo records[8];
};

// A bullet's launch and impact (docs/gameplay/firearms.md 4.3, 4.4), for ZOMBI --headless --melee (the
// impact's effects: --gore).
struct BulletInfo {
    i32 kind = 0;              // 0 launched, 1 impact, 2 the arrow's in-flight sample
    OBJ* object = nullptr;  // the bullet
    Gear::Vec3 position;
    Gear::Vec3 dir;            // the flight's direction
    f32 speed = 0;
    f32 life = 0;
    i32 order = 0;             // the record's order
    Gear::Vec3 velocity;       // a weapon launch's velocity (+0x138: a thrown item's; zero for the guns)
};

// A paf as it was sent (docs/gameplay/melee.md 5.2), for the headless mode's lines.
struct PafInfo {
    OBJ* target = nullptr;  // the object of the modifier it was sent to
    OBJ* sender = nullptr;  // the sender entity's object (none: null)
    u32 type = 0;
    f32 damage = 0;
    f32 impulse = 0;
    Gear::Vec3 pos;
    Gear::Vec3 dir;
    i32 weaponType = 0;
    u16 partFlags = 0;         // its first body-part record's flags (bits 1-2 the kind, from 3 the part)
    Gear::Vec3 partNormal;
    u32 partMaterial = 0;
};

// An effect's event (docs/gameplay/gore.md 13), for ZOMBI --headless --gore: an effect object spawned (a
// copy of a kit's template, rabbids::Puppet's 0x102728D0), an effect object's state change
// (rabbids::SFX_ParticuleAutoDestroy: 5 stopped, 4 waiting to start, 3 alive, 2 decaying, 1 ending,
// 0 done) and its destruction; an effect object's projector made, faded and released; an impact on
// the environment (rabbids::SFXManager: the template it picked, or none) and the cap's retirement;
// a character's part cut (rabbids::CharacterVFX's 0x102663C0: the part, the owner).
struct GoreEvent {
    enum Kind : i32 {
        kSpawn = 0,
        kState = 1,
        kDestroy = 2,
        kProjector = 3,
        kProjectorAlpha = 4,
        kProjectorRelease = 5,
        kImpact = 6,
        kRetire = 7,
        kCut = 8,
        // The player's close headshot blood (rabbids::PlayableActor::headshotBlood, 0x100DC660):
        // object the camera blood's copy (null without), templateKey its template, count the arms'
        // blood channel's entries switched on (-1 without a Shape_Manager), material the weapon's
        // levels switched on (-1 without a weapon), to the zero reads left (4)
        kBlood = 9,
        // The update (0x100DC8B0) fathering the copy `object` to the camera's view object `owner` at
        // `position`
        kBloodCamera = 10,
        // The update's zero read: the reads left `from` -> `to`, the arms' opacity in `alpha`; at 0
        // the arms' entries switched off in `count` and the weapon's levels in `material` (-1 none)
        kBloodState = 11,
        // A hit's wound (rabbids::CharacterVFX 0x10271400, the fields below)
        kWound = 12
    };

    i32 kind = kSpawn;
    OBJ* object = nullptr;   // the effect object (an impact's: its copy, or its template moved there)
    u32 objectSerial = 0;       // tool-only identity captured when this event is emitted
    OBJ* owner = nullptr;    // spawn: the puppet's object that spawned it; cut: the puppet's object
    u32 templateKey = 0;        // spawn, impact: its template (.obj; 0 none)
    u32 bone = 0;               // spawn: the bone it's linked to (0 none); cut: the part

    // spawn, impact: its matrix (an impact's: its position)
    Gear::Vec3 position;
    Gear::Vec3 axisX;
    Gear::Vec3 axisY;
    Gear::Vec3 axisZ;

    // state: the change
    i32 from = 0;
    i32 to = 0;

    // projector: its handle and the description's full size, roll, near and far planes and alpha;
    // alpha: the alpha set; release: with `now` in `to`
    i32 projector = -1;
    f32 size = 0;
    f32 roll = 0;
    f32 nearPlane = 0;
    f32 farPlane = 0;
    f32 alpha = 0;

    // impact: the game material, the weapon type and the SFX manager's count after it (+0x8B8);
    // wound: count the Shape_Manager's entries it reached
    i32 material = -1;
    i32 weaponType = -1;
    i32 count = 0;

    // wound (the hit effect's, 0x10271400): the channel, the region and the bone's rank; owner the
    // puppet's object, bone, position the bone's, axisZ the direction, size the box's width, roll, and
    // templateKey the texture
    i32 channel = 0;
    i32 region = 0;
    i32 rank = -1;
};

// A door (rabbids::Door, docs/gpe/doors.md) as the tools show it: ZOMBI --headless --doors.
struct DoorState {
    OBJ* object = nullptr;
    i32 state = 0;          // D+0x69C: 6 closed, 8 waiting, 10 opening, 11 closing, 12 opened, 13 destroyed
    u32 flags = 0;          // D+0x690
    f32 angle = 0;          // |its sight's angle from the initial one| (deg)
    f32 progress = 0;       // D+0x694
    f32 direction = 0;      // D+0x608: −1 or +1
    bool enabled = false;   // its callback's +0xA1 (it can be selected)
    i32 locks = 0;          // m_Locks' count
    i32 lockedMask = 0;     // the locks active and on
    i32 keypadCode = -1;    // the type-9 blocker's assigned or restored code

    // The first four locks (rabbids::DoorBlocker, docs/gpe/doors.md 11.1) as they stand: for --doors
    struct Lock {
        i32 type = 0;            // +0x54 m_LockType
        bool active = false;     // 0x1016CFE0
        bool on = false;         // +0x34 m_IsOn
        bool offered = false;    // +0x3D4: the door's update offers its prompt
        bool enabled = false;    // its callback's +0xA1
        char text[64] = {};      // the callback's current text (m_Text_Lock / m_Text_Unlock, or a timed one)
        char failText[64] = {};  // m_Text_FailUnlock
    };

    Lock lockInfo[4];
    i32 fieldBind[2] = {-1, -1};  // D+0x620 / +0x624: its sound-field bind's UID on layers 0 and 1

    // The stops' zone queries (0x10152730): how many ran, the last one's objects in the zone and
    // stuck actors placed beside the door
    u32 unstickRuns = 0;
    i32 unstickFound = 0;
    i32 unstickPlaced = 0;
};

// A loot container (rabbids::AI_InteractiveObjectCallback, docs/gameplay/loot.md), for the headless mode
// --loot: its type, callbacks, parts, items, and whether the inventory application loots it.
struct LootState {
    OBJ* object = nullptr;
    i32 type = 0;              // m_lootType
    bool applied = false;      // its AI modifier applies (a body's: when it may be searched)
    bool enterOn = false;      // the enter callback's +0xA1
    bool enterUse = false;     // its +0xA0
    bool exitOn = false;       // the exit callback's +0xA1
    bool exitUse = false;
    i32 parts = 0;             // +0x5A4: 0 still, 1 opening, 2 closing
    bool open = false;         // +0x5A8
    bool looted = false;       // the inventory application's looting names it (+0x9C8)
    i32 count = 0;             // its entries
    i32 items[8][2] = {};      // the first eight entries' type and count
    i32 dialogs = 0;           // m_DialogByMission's entries
    i32 dialogIndex = 0;       // +0x5B0
    bool noMoreDialog = false; // +0x5A0
};

// A loot container's two callbacks' saved actions (vt+0xFC, +0x24C: 0x1000008 / 0x1000009 for a body, the water
// search's 0x1000027 / 0x1000028 for a hung one) and m_PositionGlobal (+0x114: a body's m_Offset), for ZOMBI
// --headless --loot-callbacks (docs/gameplay/zombie_actor_fields.md 6.3).
struct LootCallbackState {
    OBJ* object = nullptr;
    i32 enterSaved = -1;
    i32 exitSaved = -1;
    Gear::Vec3 enterPoint{};
    Gear::Vec3 exitPoint{};
};

// A pickup (rabbids::PickableObject, docs/gameplay/inventory.md 7), for ZOMBI --headless --pickups: its
// object (a copy for a dropped item), inventory type, count and maximum, picked, whether its AI
// modifier applies.
struct PickupState {
    OBJ* object = nullptr;
    i32 type = -1;         // m_Pickable_InventoryType
    i32 count = 0;         // +0x434
    i32 countMax = 0;      // +0x438
    bool picked = false;   // +0x641
    bool applied = false;  // its AI modifier applies
    bool copy = false;     // OBJ_IsDuplicated
};

// One of the resources manager's entries (rabbids::RessourcesManager, docs/gameplay/loot.md 8), for
// ZOMBI --headless --ressources: a lost weapon (weapon, qty 1) or a local item, its map and area.
struct RessourceState {
    bool weapon = false;
    i32 qty = 0;
    i32 type = -1;
    i32 mapId = 0;
    i32 area = 0;
};

// A door's commode (a rabbids::DoorBlocker of type 5, docs/gpe/commodes.md), for the headless mode
// --commodes.
struct CommodeState {
    OBJ* door = nullptr;
    OBJ* commode = nullptr;  // m_Visual.m_Blocker, the level's object
    bool on = false;            // m_IsOn: in front of the door
    bool active = false;        // 0x1016CFE0
    bool offered = false;       // +0x3D4 (its callback's enable follows it)
    bool enabled = false;       // its callback's +0xA1
    bool inUse = false;         // its callback's +0xA0
};

// A zombie spawner (rabbids::AI_Spawner_Template, docs/gameplay/zombies.md 3.1) and the zombie it
// made (rabbids::BunnyActor and its rabbids::BunnyPuppet), for ZOMBI --headless --zombies.
struct ZombieState {
    OBJ* spawner = nullptr;
    bool applied = false;     // the spawner's object applies (its delay counts)
    i32 status = -1;          // +0x144: −1 not spawned, 0 alive, 1 dead, 2 gone
    f32 timer = 0;            // +0x15C (−1 once it tried)
    f32 delay = 0;            // m_DelaiBeforeActivation
    i32 zombieType = 0;       // zombi_type's m_ZombieType (0 a family's, else a special)
    OBJ* actor = nullptr;  // the zombie's actor (Zombie_Actor.obj's copy)
    OBJ* puppet = nullptr; // its body (an outfit's copy with the fixed part's modifiers)
    bool actorApplies = false;
    bool puppetApplies = false;

    // OBJ_ApplyRankGet
    i32 actorRank = 0;
    i32 puppetRank = 0;

    // the puppet's
    Gear::Vec3 position;
    Gear::Vec3 sight;
    f32 health = 0;
    f32 maxHealth = 0;
    bool registered = false;  // with the enemy manager
    i32 speedCategory = 0;    // +0x46C
    i32 action = -1;          // the puppet's wanted action (+0xE8)
    i32 nodeAction = -1;      // the action its node plays (ACT_NodeActionGet)
    i32 category = 0;         // the puppet's category (+0x130)
    f32 groundTimer = 0;      // +0x234
    f32 speed = 0;            // +0x264

    // Shape_Manager
    i32 family = 0;
    i32 outfit = 0;
    i32 shape = -1;
    i32 variant = -1;
    i32 head = 0;
    i32 accessory = 0;
    OBJ* headObject = nullptr;

    // rendered Shape_Manager body parts
    OBJ* upperObject = nullptr;
    OBJ* lowerObject = nullptr;

    // The rest of the Shape_Manager's picks (its m_SpawnData): the head's skin set and colour, the
    // bodies' materials and colours, the hat shown
    i32 skinSet = 0;
    i32 skinColor = 0;
    i32 upBodyMat = 0;
    i32 upBodyColor = 0;
    i32 lowBodyMat = 0;
    i32 lowBodyColor = 0;

    // The upper and lower bodies' part definitions' sub-materials for the skin (m_SubEnum 0) and
    // the garment (1), -1 without (0x1027AA10)
    i32 upSkinSub = -1;
    i32 upClothSub = -1;
    i32 lowSkinSub = -1;
    i32 lowClothSub = -1;
    bool hat = false;

    // The brain (Rabbids/Bunnies/BunnyController/BunnyController.h): its leaf state, the behaviour its handle holds (−1
    // none) and that one's flags, the target (its object), the point and the stimulus it came from,
    // the scripted phase
    i32 brainState = -1;
    i32 behaviour = -1;
    u32 behaviourFlags = 0;
    char behaviours[64] = {};   // the behaviour manager's (pending p, suspended s)
    OBJ* target = nullptr;
    bool pointValid = false;
    Gear::Vec3 point;
    u32 pointStimulus = 0;
    u32 phase = 0;

    // The path move's (when the handle holds one): its outcome, its crossing state, its waypoint
    i32 pathOutcome = -1;
    i32 pathCrossing = -1;
    Gear::Vec3 waypoint;

    // The detector: the perceived type (+0x434), the first player slot's flags and memory, whether
    // it ran this frame (+0x3CC), the target it would take
    u32 perceived = 0;
    u32 slotFlags = 0;
    f32 slotTimer = 0;
    bool detectorRun = false;
    OBJ* bestTarget = nullptr;
    f32 rage = 0;
    i32 puppetSpeedCategory = 0;  // the puppet's +0x944

    // The look-at (docs/gameplay/zombies.md 7.6): its weight (+0x950) and the target's look type (+0xB4)
    f32 lookAtWeight = 0;
    i32 lookType = -1;

    // The anti-penetration (docs/deviations.md T309): the smoothed reach (+0xAF0) and the hips' shift (+0xAFC)
    Gear::Vec3 penetrationReach;
    Gear::Vec3 penetrationShift;
    f32 maxSpeed = 0;

    // Its hits (docs/gameplay/melee.md 5.3): how many, the last one's bone (0x102668E0's hash),
    // damage after the headshot multiplier, the combo's grade, dead or knocked down, a headshot, its
    // behaviour (7, 8, 9), the generic action it played, the fall, the attacker in front; the combo
    // meter (its level and count), the effects' calls since the last read (blood, gore: recorded)
    u32 hits = 0;
    i32 boltLootCount = 0;  // BunnyActor+0xE90, inventory type 104
    i32 stuckBolts = 0;
    i32 liveBolts = 0;
    i32 visibleBolts = 0;
    bool hanging = false;
    bool ropeVisible = false;
    Gear::Vec3 firstBoltPosition;
    u32 lastHitBone = 0;
    f32 lastHitDamage = 0;
    i32 lastHitLevel = 0;
    bool lastHitDown = false;
    bool lastHitHeadshot = false;
    i32 lastHitBehaviour = 0;
    i32 lastHitGeneric = -1;
    i32 lastHitFall = 0;
    bool lastHitFront = true;
    i32 comboLevel = 0;
    u32 comboCount = 0;
    char effects[256] = {};
    i32 rainChannel = 0;  // CharacterVFX +0x338
    bool rainVisible = false;  // +0x352 after layer-5 projection
    i32 rainFxCount = 0;  // linked shoulder/head particle copies
    bool underWaterCurtain = false;  // the actor's +0x310
    WaterState water;             // its body's water (docs/gameplay/water.md 3, 5)
    bool curtainOn = false;  // CharacterVFX +0x355
    i32 curtainFxCount = 0;  // its water curtain copies
    bool finishHimEnabled = false;  // m_finishHimCallback (+0x660) offered

    // A radar jammer (+0x478) and her damage since her last teleport (+0xCBC)
    bool jammer = false;
    f32 jammerDamage = 0;

    // Its ragdoll (docs/formats/motion.md 5.3): the commands sent since the last read ("0x32(0.000)
    // 0x33(1.320)"), the puppet's flags +0x280..+0x285 (bits 1 some limp or powered, 2 idle, 4 all,
    // 8 +0x283, 0x10 +0x284, 0x20 +0x285), the actor's time dead, cheap and released; the enemy
    // manager's awake ragdolls and cap, dead and cadavers
    char ragdollCommands[128] = {};
    u32 ragdollFlags = 0;
    f32 timeDead = 0;
    bool cheap = false;
    bool released = false;
    bool decaying = false;
    bool keepCadaver = false;
    f32 decayClock = 0;
    f32 decayOpacity = 0;
    f32 decayThreshold = 0;
    u32 ragdollsAwake = 0;
    u32 ragdollMax = 0;
    u32 deadCount = 0;
    u32 cadaverCount = 0;

    // Its ragdoll's bodies for ZOMBI --headless --ragdoll-slots: how many, the bits of those in mode 0 or 2
    // (the ones 0x10275F30 counts), asleep (vt+0xD8) and enabled (vt+0xE0), and the fastest of the counted
    // bodies (m/s, rad/s) and every counted body's own speeds
    u32 ragdollBodies = 0;
    u32 ragdollCountedMask = 0;
    u32 ragdollAsleepMask = 0;
    u32 ragdollEnabledMask = 0;
    f32 ragdollMaxLinear = 0;
    f32 ragdollMaxAngular = 0;

    // each counted body's speeds
    f32 ragdollBodyLinear[12] = {};
    f32 ragdollBodyAngular[12] = {};
};

// The game flow's and the level scripts' events (docs/gameplay/flow/plan.md 2: ZOMBI --headless --flow,
// --seq, --missions), in the order the gamecode made them.
struct FlowEvent {
    enum Kind : i32 {
        kEnter = 0,     // the flow entered state a (on event b)
        kExit = 1,      // the flow left state a (on event b)
        kEvent = 2,     // the flow's event a, dispatched now (b 1) or posted (b 0)
        kSequence = 3,  // object's rabbids::Sequencer_LD: sequence a complete (a -1: all of them, b 1 with m_Reinit)
        kMission = 4,   // mission a, objective b (0: the mission itself): c 1 activated, 2 validated, 3 validated in
        // silence, 4 reset, 5 completed (the update's: inactive, its validation's banner queued)
        kBanner = 5,  // the HUD's recap event: mission index a, objective index b, c its state (1 on, 2 off, 3
        // validate, 4 offToutNu); text the event, the state and the line
        kNote = 6,  // something worth a line (text)
        kLoading = 7,  // the streaming: object's rabbids::DynLoading asked for state c (a 1) or dropped it (a 0);
        // the loading manager took state c as loaded (a 2, no object)
        kDialog = 8,  // the dialogues (rabbids::DialogManager): a line plays (a 1: c its line's key, b its priority,
        // text its text), refused (a 2: c the rank asked for, b the priority), its voice over (a 0:
        // c the line), a subtitle shown (a 3, text) or hidden (a 4); a line's voice played
        // beside the manager's (a 5: c the line, text its text; Exec_DialDirectPlay); the rank to skip once (a 6, c the rank)
        kHorde = 9,  // object's rabbids::AI_Horde: wave a runs (c 1), spawns (c 2: b the enemy, text where, or
        // empty when the spawner made none), is finished (c 3); all over (a -1): the object
        // switched off (c 4) or the waves started again (c 5, m_Horde_LoopAtEnd)
        kScanner = 10,  // the scanner (docs/gameplay/scanner.md): opened (a 1), closed (a 2); object's
        // rabbids::ScannerPickable focused (a 3, b its type, c its state) or in state c (a 4, b
        // its type); object's door armed for the Prepper's hack (a 5) or hacked (a 6)
        kMusic = 11,  // the music (rabbids::MusicManager): music a asked for with priority b (c 0 refused, 1
        // started), a stop (c 2 the silence started, 3 refused; a the music playing);
        // object's rabbids::MusicPlayer: its start tests passed (c 4, b its delay in ms), it
        // asks for music a with priority b (c 5), its stop tests passed (c 6)
        kDrop = 12,  // the items' drop (rabbids::ItemsDropManager): object's zombie registered (a 1, b 1 a
        // special one); the need b decided for c zombies (a 2); object's zombie given c of type
        // b (a 3)
        kMinimap = 13,  // the minimap (docs/gameplay/minimap.md): object's floor added (a 1, b its ID) or out (a 2);
        // the player's floor now object's (a 3, b its ID, c its index); object rendered (a 4, b 1)
        // or not (b 0); object on a list (a 5, b the list: 0 objectives, 1 dangers, 2 area
        // texts, 3 sonar, c 1 on, 0 off); object's marker of kind b on (a 6, c 1) or off (c 0);
        // the sonar's cycle b started (a 7, c 1) or ended (c 0); object's sonar dot of frame b
        // (a 8); the sonar's sound b (a 9); the floors' indicator sent with b IDs and the player's
        // rank c, or reset (c −1) (a 11); exit b at object (a 12); the minimap visible (a 13, b 1)
        // or hidden (b 0)
        kRessource = 14,  // the resources (rabbids::RessourcesManager, docs/gameplay/loot.md 8): dealt, b lost
        // weapons and c items (a 1), or without the chest (a 2, a death's or a reroll's
        // deal; the update's retries aren't recorded); one of type b (count c) taken off the
        // lists (a 3), area b scanned (a 4); object's spawner given a weapon of type b (a 5)
        // or c of type b (a 6)
    };

    i32 kind = 0;
    i32 a = 0;
    i32 b = 0;
    i32 c = 0;
    OBJ* object = nullptr;
    char text[96] = {};
};

// A tools-only raw inventory fixture, retained for isolated inventory checks. A direct-start
// profile now goes through profileSelect and the mirrored SaveManager.
struct InventoryStateInfo {
    i32 nbSlot = 0;
    i32 nbHolster = 0;
    u32 hotkeys = 0xFFFFFFFF;  // all bits set (the unset value)
    i32 itemCount = 0;
    struct Item {
        i32 type = -1;
        i32 count = 0;
        i32 countMax = 0;
    } items[30];
    i32 currentItem = -1;
};

// The player's inventory as the tools show it (docs/gameplay/inventory.md 2): the application's
// slots and state (rabbids::AppInventory), the Inventory's item instances.
struct InventoryInfo {
    bool present = false;  // an Inventory with its application
    i32 nbSlot = 0;
    i32 equipped = -1;
    i32 currentType = -1;
    i32 currentSlot = -1;
    i32 emptySlots = 0;
    bool naked = false;
    bool backpack = false;
    struct Slot {
        i32 type = -1;
        i32 count = 0;
        i32 countMax = 0;
    } slots[30];
    i32 itemCount = 0;
    struct Item {
        i32 type = -1;
        OBJ* object = nullptr;  // the pickup's copy (null once gone)
    } items[64];
};

// The GamePad applications' manager's state (ZOMBI --headless --drc): its readiness, the current
// application, the game player's Prepper pad level, the controller's action set, the GamePad's
// screen shown, the backpack and the Prepper pad, the player's behaviour 0x43 running, the
// inventory's events (+0x6E0) and the quest items' entries
struct DrcInfo {
    bool present = false;
    bool ready = false;
    bool display = false;
    bool backpack = false;
    bool prepperPad = false;
    bool searching = false;

    // the keyboard input's mouse hold (+0x428, rabbids::PlayerManager::mouseHeld)
    bool mouseHeld = false;

    // the controller's touch (+0x33A8 flags, +0x29, +0x2C68) and its pointer shown (+0x33A4)
    u32 touchFlags = 0;
    bool touchDown = false;
    bool pointerShown = false;
    u32 zonesUsed = 0;  // the controller's touch zones in use (of 128)
    f32 touchX = 0;
    f32 touchY = 0;

    // the inventory application's screen: its selection (+0x878), the dragged entry (+0x854, from
    // the loot +0x85C), the quick slots (+0x894) and the trash shown (+0x920)
    i32 selection = -1;
    i32 dragged = -1;
    bool draggedLoot = false;
    bool trashShown = false;
    i32 hotkeys[4] = {-1, -1, -1, -1};
    i32 current = -1;
    i32 level = 0;
    i32 actionSet = 0;
    u32 events = 0;

    // the GamePad tutorials' states (+0x6C4..+0x6D4)
    i32 tutorials[5] = {};

    // Read-only lock minigame state for --drc.
    i32 pickingPin = -1;
    i32 keypadDigits = -1;
    f32 pickingGoal = 0;

    // The pick's angle (+0x1F4), the current pin's tolerance (goal -/+) and the mouse/stick blend (+0x1E8), for --drc
    f32 pickingAngle = 0;
    f32 pickingTolerance = 0;
    f32 pickingBlend = 0;
    bool keypadAccepted = false;
    struct Entry {
        i32 type = -1;
        i32 count = 0;
    } quest[19];
};

// The game player 0's score (+0x458), kills (+0x450), the profile's deaths it was given (+0x454) and the
// six weapon handling categories' kills (+0x00..+0x14): ZOMBI --headless --score
struct PlayerScore {
    bool present = false;
    u32 score = 0;
    u32 kills = 0;
    u32 deaths = 0;
    i32 xp[6] = {};
};

// The workbench (docs/gameplay/workbench.md; ZOMBI --headless --workbench NAME): the bench object's
// rabbids::GPE_Workbench (on +0x2A1, +0x2A0, its callback's prompt shown), the GamePad's workbench
// application (26: on, the close asked +0x17A, the current weapon +0xF4, the selected kit +0x1F8, the
// popup +0x190 and its choice +0x194, the strip's weapon +0x318; each listed weapon's type and its fire
// power's, firing speed's, precision's and capacity's states; each kit's index, icon, count, type and
// availability), and the weapon in hand: its type, its six perks' bits (bit i the perk i on), its
// damage (+0x1D4), timer (+0x1B0), opening angles (+0x5D0, +0x5D4), capacity (+0x4B0) and clip (+0x4B4)
struct WorkbenchInfo {
    bool bench = false;
    bool benchOn = false;
    bool benchEnded = false;
    bool prompt = false;
    bool present = false;
    bool on = false;
    bool closeAsked = false;
    bool popup = false;
    i32 current = 0;
    i32 kitSelected = 0;
    i32 popupChoice = 0;
    i32 carousel = 0;
    i32 weapons = 0;
    struct Weapon {
        i32 type = -1;
        i32 states[4] = {};
    } weapon[13];
    i32 kits = 0;
    struct Kit {
        i32 index = 0;
        i32 icon = 0;
        i32 count = 0;
        i32 type = 0;
        bool available = false;
    } kit[4];
    i32 handType = -1;
    u32 handPerks = 0;
    f32 handDamage = 0;
    f32 handTimer = 0;
    f32 handAngleIdle = 0;
    f32 handAngleMove = 0;
    i32 handCapacity = 0;
    i32 handClip = 0;
};

// The GamePad's macro map (rabbids::APPMacroMap, the DRC manager's application 24): its travel
// (+0x8B4), quick view (+0x8B5), travel chosen (+0x8B6), popup (+0x8AC) and its choice (+0x19C),
// current place (+0x7B0), selection (+0x8BC), destination (+0x1444), scroll (+0x75C, +0x760), the
// shelter (+0x7B4) and a bit per level of its visited, sewer and shelter flags (+0x1B4, +0x1CC,
// +0x1D4 + 0x40 x level); ZOMBI --headless --macro-map
struct MacroMapInfo {
    bool present = false;
    bool travel = false;
    bool quickView = false;
    bool travelling = false;
    bool popup = false;
    i32 currentPlace = -1;
    i32 selection = -1;
    i32 destination = -1;
    i32 popupChoice = 0;
    i32 shelter = 0;
    u32 visited = 0;
    u32 sewers = 0;
    u32 shelters = 0;
    f32 scrollX = 0;
    f32 scrollY = 0;
};

// The Safe House CCTV application (rabbids::APP_CCTV, the DRC manager's application 27): its open state, the
// category filter (+0x158: -1 the summary, 0 guns, 1 ammunition, 2 supplies, 4 the Letters of Dee), the ward
// (+0x14C), the selected row (+0x160), the popup's row (+0x15C) and the frame of each category's picto
// (1 lit, 2 off) in the order all, guns, ammunition, supplies, Letters of Dee; ZOMBI --headless --cctv
struct CctvInfo {
    bool present = false;
    bool on = false;
    bool lettersUnlocked = false;
    i32 category = -1;
    i32 ward = 0;
    i32 row = 0;
    i32 popup = -1;
    i32 pictoFrames[5] = {0, 0, 0, 0, 0};
};

struct WeatherInfo {
    bool present = false;
    bool covered = false;
    i32 target = 0;
    f32 value = 0;
    i32 outsideObjects = 0;
    i32 insideObjects = 0;
    f32 cone = 0;
    f32 inside = 0;
    u32 cameraRainSerial = 0;
    bool cameraRainRendered = false;
    i32 cameraRainActiveLayers = 0;
    u32 cameraRainGroups = 0;
    u32 onLensEmitterMask = 0;
    f32 coneLightAlpha = 0;
    f32 coneHeavyAlpha = 0;

    // The DRC cone: its gate (+0x11C), rendered, its active layers and its scale
    bool drcGate = false;
    bool drcRendered = false;
    i32 drcActiveLayers = 0;
    f32 drcScale = 0;

    // The player's active third-person puppet (a scope's, a loot's): its FX items running (bit i)
    // and the effects each keeps; -1 without one
    i32 thirdFxRunning = -1;
    i32 thirdFxKept[3] = {0, 0, 0};
};

// The player's objects: the actor (PC_Actor.obj's copy), the first-person puppet (the survivor
// template's copy with the fixed part's modifiers) and the camera (CineCAM_mesh.obj's copy).
struct PlayerObjects {
    OBJ* actor = nullptr;
    OBJ* puppet = nullptr;
    OBJ* camera = nullptr;
};

// A snap-vector case (tools/aim_snap_golden.py): the data rabbids::AimingHelper's snap (0x102B2750) reads
struct AimSnapCase {
    i32 view = 0;  // the engine view the CAM_* calls ask about
    f32 point[2] = {0.5f, 0.5f};  // the crosshair on the screen
    f32 offsets[2] = {0, 0};  // m_ShapeSnapBoneOffSet
    u32 boneId[4] = {};  // m_ShapeSnapBoneId (0: none)
    f32 boneFactor[4] = {};  // m_ShapeSnapBoneFactor
    Gear::Vec3 bonePosition[4];  // the bones' positions in the object's frame
    Gear::Mat4 frame;  // the object's matrix (vt+0x3C)
};

// Tools-only resolved identity across the player's two puppets and the last survivor's body.
struct SurvivorLook {
    u32 index = 0;
    u32 voiceBank = 0;
    u32 boundVoiceObject = 0;  // tools: SoundBankObject currently supplying puppet kit ranks 0/1
    i32 voiceIndex = 0;
    i32 family = 0;
    i32 outfit = 0;
    i32 headId = 0;
    i32 accessoryId = 0;
    i32 skinSet = 0;
    i32 skinColor = 0;
    OBJ* first = nullptr;
    OBJ* arms = nullptr;

    // The first-person puppet's own picks (its Shape_Manager's +0x64, +0x6C), its skin set's head
    // material (+8, -1 without a set) and the colour manager's RGBA for the skin colour (0 for none):
    // what 0x1027A0C0 colours its body parts 2 and 4 with
    i32 firstSkinSet = 0;
    i32 firstSkinColor = 0;
    i32 firstSkinHead = -1;
    u32 firstSkinRgba = 0;
    OBJ* third = nullptr;
    OBJ* head = nullptr;
    OBJ* accessory = nullptr;
    OBJ* upper = nullptr;
    OBJ* lower = nullptr;
    bool corpseInfected = false;
    OBJ* corpse = nullptr;
    OBJ* corpseHead = nullptr;
    OBJ* corpseAccessory = nullptr;
    OBJ* corpseUpper = nullptr;
    OBJ* corpseLower = nullptr;
    i32 corpseHeadId = 0;
    i32 corpseSkinSet = 0;
    i32 corpseSkinColor = 0;
    OBJ* corpseBag = nullptr;
    OBJ* corpseTorch = nullptr;
    bool corpseBagVisible = false;
    bool corpseTorchVisible = false;
    i32 corpseBagLevel = -1;

    // The cinematic survivor (the player manager's CinePj_Survivor, 0x102D9470): its head and
    // accessory, its backpack part (body part 8) and the last size 0x102DCDC0 was asked for
    OBJ* cine = nullptr;
    OBJ* cineHead = nullptr;
    OBJ* cineAccessory = nullptr;
    OBJ* cineBag = nullptr;
    OBJ* cineUpper = nullptr;  // its body parts 4 and 2 (the upper and lower body)
    OBJ* cineLower = nullptr;
    bool cineBagVisible = false;
    i32 cineBagLevel = -1;
    i32 cineHeadId = 0;
};

struct MountedWeaponState {
    i32 ammunition = 0;
    f32 heat = 0;
    bool occupied = false;
    bool canFire = false;
    bool enterEnabled = false;
    bool exitEnabled = false;
    Gear::Vec3 point{};
    Gear::Vec3 direction{};
    f32 range = 0;
    f32 angle = 0;
    f32 allowedAngle = 0;
    u32 interactionType = 0;
};

struct LadderState {
    i32 type = -1;
    bool bottomEnabled = false;
    bool topReach = false;
};

struct C4State {
    bool exploded = false;
    bool available = false;
    bool prompt = false;
    f32 countdown = -1;
    OBJ* charge = nullptr;
};

struct MineState {
    i32 state = 0;
    bool playerSafe = false;
    bool pickup = false;
    f32 fuse = 0;
    u32 pafRecords = 0;  // the paf listeners' records that name this mine (one after the world's reinit, T94)
};

// A rabbids::GPE_Destructible_Gen's state (ZOMBI --headless --destructibles; docs/gameplay/throwables.md
// 10): its health (+0x1CC of +0x1C8), its machine (+0x6D8: 0 idle, 1 hit, 2 destruction, 3
// removal), the flags (paffed +0x6B4, depleted +0x6B5, destroyed +0x6B6, destruction feedback
// +0x6B7, first hit +0x6CC, removal after the action +0x6C4), the leak's (+0x6C8), the hit's
// (+0x6C0) and the destruction delay's (+0x1D0) timers, its idle and impact copies, its reaction
// (m_ReactPafType)
struct DestructibleState {
    f32 health = 0;
    f32 totalHealth = 0;
    i32 state = 0;
    bool paffed = false;
    bool depleted = false;
    bool destroyed = false;
    bool feedback = false;
    bool firstHit = false;
    bool removeAfterAction = false;
    f32 leakTimer = 0;
    f32 hitTimer = -1;
    f32 delay = 0;
    i32 copies = 0;
    i32 reactType = -1;
};

// A rabbids::Effect_Explosion's state (ZOMBI --headless --explosions): its machine's leaf state (6
// waiting to start, 7 the molotov's falling fire, 8 the zone's life, 9 its end), the weapon type,
// the wait (+0x214, +0x21C), the falling copy's position (+0x268), the zone's size (+0x240),
// the persistent duration's clock (+0x168) and its copies (+0x22C)
struct ExplosionState {
    i32 state = -1;
    i32 weaponType = 0;
    f32 wait = 0;
    f32 waitElapsed = 0;
    bool falling = false;
    Gear::Vec3 fallingPosition;
    f32 zoneSize = 0;
    f32 life = 0;
    i32 copies = 0;
};

class RabbidsTools {
public:
    // A test switch (docs/deviations.md 7): the game flow's start (state 0x13, 0x1019D320) places
    // player 0 with its feet at this matrix's position, facing its sight (Y), instead of at the level
    // manager's player spawn (ZOMBI --headless --start, ZOMBI --play-start), and the set-up makes the
    // player even in a state whose worlds have no rabbids::MapOverwriter (which the game needs to
    // make one); null: the game's. Set before the session's first frame.
    virtual void playerStartSet(const Gear::Mat4* start) = 0;

    // The game flow's current (leaf) state (Rabbids/Flow/GameFlow/GameFlow.h: 0x14 in play), -1 without the
    // universe.
    virtual i32 flowStateGet() = 0;

    // The developer features (ZD_DEBUG, docs/debug_features.md). The DLL's developer menus draw with a
    // text printer the retail game never sets (DAT_10397C88); the window draws the last frame's lines.
    // Opens the developer pause (the game flow's event 0xE, which nothing in retail posts): false
    // outside play and the pause
    virtual bool debugMenuOpen() = 0;

    // A key the window saw while the menus are up: a DebugInput button (Rabbids/UserInterface/Menus/Developer)
    virtual void debugMenuKey(i32 button) = 0;

    // Whether a developer menu holds the screen
    virtual bool debugMenuActive() = 0;

    // The text printed in the last frame, at most `max` lines into `out`; how many
    virtual i32 debugTextGet(struct DebugTextLineReport* out, i32 max) = 0;

    // The rows of the Cheat page and the Debug pages by name (ZD_CONSOLE): their list into `out` (at most `max`; how
    // many) and the press of one, as the page's own confirm runs it (Rabbids/UserInterface/Menus/DeveloperRows.h):
    // `value` null presses once, "on" / "off", a level or a difficulty's name presses until the row reads it.
    // `answer` (a text of `answerSize` bytes) says the row's label and value after, or why it wasn't pressed.
    // Tools only: nothing in the shipped game calls these (docs/deviations.md T381)
    virtual i32 developerRowsGet(struct DeveloperRowReport* out, i32 max) = 0;
    virtual bool developerRowPress(const char* group, const char* word, const char* value, char* answer,
                                   i32 answerSize) = 0;

    // Headless save checks: a slot read before the session's first frame, and the bed's normal
    // callback path at a scripted frame. These calls are tools-only; the game uses its menu and
    // interactive-object manager.
    // Direct-start tools run the retail user/global initialization before opening a world.
    virtual void saveServiceStart() = 0;
    virtual void saveServiceStep() = 0;
    virtual bool saveServiceReady() = 0;
    virtual bool saveContinue(u32 slot) = 0;

    // The current profile's difficulty (the save manager's easyMode, "Chicken", and survivorMode: what the
    // game flow's bytes +0xAFD / +0xAFE are). False without a profile.
    virtual bool saveDifficultyGet(bool* easy, bool* survivor) = 0;
    virtual void testSurvivalSet(bool on) = 0;

    // The menu's Chicken choice (the profile's easyMode, 0x101BE870) before the first set-up
    virtual void testChickenSet(bool on) = 0;

    // The new profile with a world record of map `map` marking a sequencer's sequence done, as a
    // save made after that sequence holds it (rabbids_save::SequencerLD's details)
    // (`index` 0xFFFFFFFF: the whole sequencer complete, the record 0x10248D30 writes for it)
    virtual void testSequenceDone(i32 map, u32 sequencerKey, u32 index) = 0;

    // ... and an ActivatorEvent with m_Save marked done (rabbids_save::ActivatorEvent)
    virtual void testActivatorDone(i32 map, u32 eventKey) = 0;

    // ... and the mission manager's +0xB4 (the pad's player data, which Exec_ValidateMissionObjective
    // needs, 0x10023F50) taken, as the session's first play frame leaves it (0x102E8B50; only the
    // constructor, 0x102E5970, clears it): a direct start standing in for an arrival after a level's
    // play. After the kit's load
    virtual void testMissionPlayerTake() = 0;

    // Tools-only area round-trip fixture: SynchroLoading::load's snapshot and
    // level-change calls (0x101B46E0), with its no-ellipse mode 6.
    virtual bool testAreaChange(u32 state, i32 mapId) = 0;

    // Ours (co-op): the host's frame's call to the session's link once a frame (CoopLink::frame)
    virtual void coopFrame(f32 dt) = 0;
    virtual bool bedUse(u32 objectKey) = 0;

    // Focused death check: hand the spawned previous survivor's loot to the inventory, as the
    // corpse callback does (John Doe immediately; a real survivor after the GamePad loot UI).
    virtual i32 playerZombieLootTake() = 0;

    // Test fixture for torch-dependent regressions: the shipped new-game profile begins with
    // battery 0, while these cases need the lit, full-battery state reached later in M01.
    virtual void torchFull() = 0;

    // The game flow's and the level scripts' events since the last call, at most `max` into `out`;
    // how many (the rest dropped).
    virtual i32 flowEventsGet(FlowEvent* out, i32 max) = 0;

    // A test switch (docs/deviations.md 7): a level script's mission exec, for a step the engine can't
    // run yet (ZOMBI --headless --mission): action 0 activates the objective (Exec_ActivateMissionObjective's
    // 0x1001E570), 1 validates it (0x10023F50), 2 validates the mission in silence (0x10023EE0), 3 the
    // objective in silence (0x10023FF0), 4 resets the mission (0x10021EC0); the method's result.
    virtual bool missionAct(i32 action, i32 mission, i32 objective) = 0;

    // A test switch (docs/deviations.md 7): the universe's subtitles option (+0x10D5) as the options
    // menu's item 7 toggles it (ZOMBI --headless --subtitles: shown); false without the universe
    virtual bool subtitlesShow(bool show) = 0;

    // The viewer's teleport: as the game flow's start places the player, and the DYN stopped (no
    // fall speed carried over).
    virtual void playerTeleport(const Gear::Mat4* to) = 0;
    virtual bool playerSpawned() = 0;
    virtual PlayerObjects playerObjectsGet() = 0;
    virtual SurvivorLook survivorLookGet() = 0;

    // A test switch: the aim assist's snap vector (rabbids::AimingHelper, 0x102B2750) on the case's data, through
    // the engine's views (cam::View, set by the caller): yaw in out[0], pitch in out[1] (ZOMBI --headless
    // --check-aim-snap)
    virtual void aimSnapVector(const AimSnapCase& snapCase, f32 out[2]) = 0;

    // An action held in the last frame, through Mng_Player's keyboard table (docs/player.md, PC
    // controls: 31 is the torch).
    virtual bool actionHeld(u32 action) = 0;
    virtual PlayerState playerStateGet() = 0;

    // The doors in the players list's doors (they enter it on their first update), at most `max`
    // into `out`; how many.
    virtual i32 doorsGet(DoorState* out, i32 max) = 0;

    // The commodes of those doors, at most `max` into `out`; how many.
    virtual i32 commodesGet(CommodeState* out, i32 max) = 0;

    // The loot containers whose objects' names the caller filters, at most `max` into `out`; how
    // many. With `looting`, the inventory application's looting (+0x9C4) and its loot entries' count
    // (+0x130) and first eight {type, count, countMax} (+0x490's)
    virtual i32 lootsGet(LootState* out, i32 max, bool* looting, i32* lootCount, i32 (*entries)[3]) = 0;

    // The pickups (the level's and the copies, the inventory's item instances among them), at most
    // `max` into `out`; how many.
    virtual i32 pickupsGet(PickupState* out, i32 max) = 0;

    // The second of the local time the gamecode reads (the characters manager's reset reseeds its
    // random generator with it, Rabbids/Library/MsvcRuntime.h): fixed so a run is reproducible, or -1 for the
    // clock's. Before the kit's managers are loaded.
    virtual void localSecondSet(i32 second) = 0;

    // The zombie spawners in the order they were made (their objects loaded), at most `max` into
    // `out`; how many.
    virtual i32 zombiesGet(ZombieState* out, i32 max) = 0;

    // The previous survivors' zombies (rabbids::PlayerZombieSpawner's: John Doe in the first game),
    // the spawner field their spawner's object; how many.
    virtual i32 playerZombiesGet(ZombieState* out, i32 max) = 0;

    // A paf of `type` and `damage` sent to the player (its first-person puppet's rank-0 modifier,
    // from no sender, at its feet, along its sight: what a zombie's would be, without the zombie)
    // `f2C`: the paf's +0x2C (the vomit screen instead of the hit screen); `fromDegrees` where it comes
    // from: 0 in front of the player, 90 on its right, 180 behind, 3 m away (the paf's position there,
    // its direction toward the player); NaN: from the player's own position along its sight
    virtual void playerPafSend(u32 type, f32 damage, i32 f2C, f32 fromDegrees) = 0;

    // A paf of `type`, `damage` and `weaponType` sent from the player to the living zombie nearest to it
    // (its body's rank-0 modifier, along the player's sight, at the body's head), with one body-part
    // record of kind 1 and part `part` (none when −1): a test switch standing in for a weapon's
    // hit (ZOMBI --headless --zpaf). False without a zombie.
    virtual bool zombiePafSend(u32 type, f32 damage, i32 weaponType, i32 part) = 0;

    // The reset of the living zombie nearest to the player (its actor's vt+0x10, 0x1009B940), which the
    // DLL runs when an object is made and again when a world is reinitialised, never on a zombie that
    // is playing: a test switch (ZOMBI --headless --zreset). `text` gets the special flags (explosive,
    // spitter, super, evolved, screamer, armour, doctor, rage, hit, the phases' loop) before and after.
    // False without a zombie.
    virtual bool zombieReset(char* text, i32 size) = 0;

    // Every loot container's callbacks' saved actions and points (at most `max` into `out`; how many):
    // ZOMBI --headless --loot-callbacks
    virtual i32 lootCallbacksGet(LootCallbackState* out, i32 max) = 0;

    // The former survivor's zombie's name tag (the first one that has made it) into `text`: its index, name,
    // score, whether its element shows, and where it is (ZOMBI --headless --gamertag); false without one
    virtual bool gamerTagGet(char* text, i32 size) = 0;

    // A paf of `type`, `damage` and `weaponType` sent from the player to an object's rank-0
    // modifier, at the object's position along the player's sight, with no body-part record: a
    // test switch standing in for a hit on a prop (ZOMBI --headless --opaf). False without the player or
    // the modifier.
    virtual bool objectPafSend(OBJ* object, u32 type, f32 damage, i32 weaponType, i32 part = -1) = 0;

    // The pafs sent since the last call, at most `max` into `out`; how many (the rest dropped).
    virtual i32 pafsGet(PafInfo* out, i32 max) = 0;

    // A weapon given to the player: a copy of the weapon entity's template (an object key, e.g.
    // WPN_BaseballBat_Entity.obj) selected and taken out, standing in for the pickup and the
    // inventory (docs/deviations.md 7); its clip `clip` rounds (−1: full, as the template's) and
    // `reserve` rounds of its type's ammunition in a stand-in for the inventory's reserve. False
    // when it isn't a weapon.
    virtual bool playerWeaponGive(u32 entityKey, i32 clip, i32 reserve) = 0;

    // The game material under the player's actor (its ground ray, Actor +0x2B8; -1 for none) and the
    // radius of its noise stimulus (the InterestManager's type 0x10 of its object; -1 without one)
    virtual void playerSurfaceGet(i32* material, f32* noiseRadius) = 0;

    // The stimuli the weapons' shots emitted since the last call, at most `max`; how many.
    virtual i32 stimuliGet(StimulusInfo* out, i32 max) = 0;

    // The fire-arms' presses and shots since the last call, at most `max`; how many.
    virtual i32 shotsGet(ShotInfo* out, i32 max) = 0;

    // The bullets' launches and impacts since the last call, at most `max`; how many.
    virtual i32 bulletsGet(BulletInfo* out, i32 max) = 0;

    // The effects' events since the last call (Rabbids/Effects/CharacterVFX.h), at most `max` into `out`; how
    // many (the rest dropped).
    virtual i32 goreEventsGet(GoreEvent* out, i32 max) = 0;

    // Tools: the triggers of the sequencer on `object` run once, the activation tests (`execution` false)
    // or the executions, of sequence `sequence` (-1: every incomplete one), whatever the sequence waits
    // on and whether the sequencer applies (ZD_TRIGGER_TRACE prints their results); how many returned
    // non-zero, -1 when the object has no sequencer
    virtual i32 sequencerTriggersRun(OBJ* object, i32 sequence, bool execution) = 0;

    // The omniscience (the detector's vt+0x150 with mode 1, for good: every live player detected)
    // set on the living zombie of a spawner, as a script would set it (ZOMBI --headless --omniscient): a
    // test switch to send a zombie after the player through doors and links. False without one.
    virtual bool zombieOmniscientSet(OBJ* spawner) = 0;
    virtual bool zombieSpawnerEvolvedSet(OBJ* spawner) = 0;  // tool-only check setup

    // Tool-only check setup (ZOMBI --headless --zroam): the spawner's next zombie takes this m_RoamingRadius
    // (before it spawns; false once it has one), so a check can keep a roaming zombie where it spawns
    virtual bool zombieSpawnerRoamingRadiusSet(OBJ* spawner, f32 radius) = 0;

    // Tool-only check setup (ZOMBI --headless --zitem): the spawner's next zombie is given this item in its loot
    // (m_ItemPolicy 1 and an m_Items entry), so a check can loot a body that would carry nothing
    virtual bool zombieSpawnerItemAdd(OBJ* spawner, i32 type, i32 count) = 0;

    // A material animation channel (the group of a sub-material library's layers, docs/gameplay/
    // gore.md 7.1) switched on or off on a target, as the gamecode switches it: target 0 the living
    // zombie nearest the player and 2 the first-person arms through their puppet's Shape_Manager's
    // channel calls (Rabbids/Puppet/Outfits/Shape_Manager.h: all regions, 0x7F, as the decay's start; region 4, as the
    // player's close headshot, 0x100DC660), 1 the weapon in use through the helper 0x1005C470 (its
    // weapon puppet's first visual, as 0x100DC660 does); switched on, the clock restarts (param 0x1C =
    // 0). A test switch standing in for the gore's calls (ZOMBI --headless --matanim; docs/deviations.md 7).
    // How many levels (entries) it reached; -1 without the target.
    virtual i32 matAnimChannelSet(i32 target, i32 channel, bool on) = 0;

    // On the target the last set switched, while its channel is on: its clock, threshold and opacity
    // (MATANIM_GetFloat 0x1C, 0x1D, 0x1E) of the first level that's on of an object that renders, as
    // 0x1027AB70 reads one. False without one.
    virtual bool matAnimChannelGet(f32 out[3]) = 0;

    // The weapons' head critical (0x10053AA0): its roll taken as a success (the table's draw still
    // made; its distance and the special zombies' test unchanged), a test switch standing in for a
    // lucky roll (ZOMBI --headless --crit-roll).
    virtual void criticalRollForce(bool on) = 0;

    // The save manager's current player state's inventory part, which the actor's first spawn applies
    // (0x100E2BD0 → 0x101BE380 → the load 0x101F9610); null: none (the inventory as its reset left it).
    // Before the spawn; a later SaveManager restore can replace this raw fixture.
    virtual void inventoryStateSet(const InventoryStateInfo* state) = 0;

    // Tools-only direct-start profile choice. Install it in the SaveManager before the
    // loading-end restore, so its inventory, torch and actor state agree.
    virtual bool profileSelect(bool rebirth) = 0;

    // An item given as a script's Exec_InventoryAddItem gives it (0x10020C60: the fit, 0x1024A290,
    // then 0x1024A1C0(type, count, −1, 1): the loot popup's line, the slots, a weapon taken out when
    // nothing is equipped): the host's test hook. False without the player's
    // inventory or when it doesn't fit
    virtual bool inventoryItemGive(i32 type, i32 count, i32 countMax = -1) = 0;

    // The game player's Prepper pad level, as a script's ExecDRCUpgrade sets it (0x1001E300 ->
    // 0x1019A820): ZOMBI --headless --drc-level, a test switch standing in for the save's player state (the
    // scanner needs 2). False without the game player
    virtual bool drcLevelSet(i32 level) = 0;
    virtual InventoryInfo inventoryGet() = 0;

    // The GamePad applications' manager's state (ZOMBI --headless --drc)
    virtual DrcInfo drcGet() = 0;
    virtual PlayerScore playerScoreGet() = 0;
    virtual MacroMapInfo macroMapGet() = 0;

    // The CCTV application's state (CctvInfo; ZOMBI --headless --cctv)
    virtual CctvInfo cctvGet() = 0;

    // The workbench's state (WorkbenchInfo) with the bench of that level object (0: none)
    virtual WorkbenchInfo workbenchGet(u32 benchKey) = 0;

    // A shortcut (the game manager's m_ShortcutMap item of that m_ShortcutId) discovered as a manhole's
    // unlock discovers it (0x101B38D0): ZOMBI --headless --shortcut, a test switch standing in for the save's
    // shortcuts. False without the game manager
    virtual bool shortcutDiscover(i32 shortcutId) = 0;

    // Tools-only weather probe and a script-equivalent state change for deterministic checks.
    // The change uses WeatherManager's Exec_Light/Heavy/StopWeather bodies.
    virtual WeatherInfo weatherGet() = 0;
    virtual bool weatherSet(i32 target) = 0;

    // Tools only: inspect the mine state without changing its machine.
    virtual bool mountedWeaponGet(OBJ* object, MountedWeaponState* out) = 0;
    virtual bool ladderGet(OBJ* object, LadderState* out) = 0;
    virtual bool c4Get(OBJ* object, C4State* out) = 0;
    virtual bool mineGet(OBJ* object, MineState* out) = 0;

    // Tools only: a generic destructible's and an explosion effect's state, nothing changed.
    virtual bool destructibleGet(OBJ* object, DestructibleState* out) = 0;
    virtual bool explosionGet(OBJ* object, ExplosionState* out) = 0;

    // The resources manager's lists (the lost weapons, then the local items), at most `max` into
    // `out`, and its scanned areas (at most `maxAreas` into `areas`, their count in `scanned`); how
    // many entries, -1 without the manager; whether it has dealt (+0xC8) in `dealt`, the macro map's
    // current place (+0x7B0, the area a resource is taken in; -1 without the macro map) in `place`
    virtual i32 ressourcesGet(RessourceState* out, i32 max, i32* areas, i32 maxAreas, i32* scanned, bool* dealt,
                              i32* place) = 0;

    // Inspect an actor after its spawner has released it on death (headless --corpses).
    virtual bool zombieInspect(OBJ* object, ZombieState* out) = 0;

    // Tools: a script call (a method of an AI class, ai::Trigger's binding 0x6DBA50 and 0x102FE760) made by hand:
    // `object`'s `rank`th AI instance of the class `className` ("rabbids::AI_Mover"), its method `method`
    // ("Exec_Move") called with the 0x8C-byte stock an SCR call passes (0x6688B0) whose first word is
    // `argument`, whose second word is `argument1` (the methods with two parameters, such as
    // Test_DRCApplicationActive's player and application type) and whose object word at +0x28 names
    // `stockObject` (null: none; Test_ObjectIsScannerFocused's m_ObjectToScan). The method's result; -2 without
    // the instance, -3 without the method.
    virtual i32 scriptMethodCall(OBJ* object, const char* className, i32 rank, const char* method, u32 argument,
                                 u32 argument1, OBJ* stockObject) = 0;

protected:
    ~RabbidsTools() = default;
};

// The export (extern "C" in the library): the tools interface.
using RabbidsToolsGetFn = RabbidsTools* (*)();
constexpr const char* kRabbidsToolsGet = "rabbidsToolsGet";
