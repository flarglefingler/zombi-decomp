#pragma once

#include <cmath>
#include <string>
#include <tuple>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "Gear/Types.h"

// What this header itself needs ends above. The headless tool's other files (Headless*.cpp) include only HeadlessRun.h,
// and take from here the engine headers they use: each of those below was tried out and some file needs it
#include <fstream>

#include "Actions/ActionModifier.h"
#include "Actions/Tree/NodeAction.h"
#include "Actions/Tree/NodeBlend.h"
#include "Bink/Binkw32.h"
#include "CollisionObject/COB.h"
#include "Dynamics/DynamicsModifier.h"
#include "Gear/Perf.h"
#include "K3D/GpuSprite/ShapeSpriteGen.h"
#include "K3D/Visual/VisualModifier.h"
#include "Math/Matrices.h"
#include "Motion/PhysicsEntity.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SoundWorld.h"
#include "Strings/StringSystem.h"
#include "Tables/TableModifier.h"
#include "Tools/Play/Checks.h"
#include "Tools/Play/CoopLaunch.h"
#include "Tools/Play/InputScript.h"
#include "Tools/Play/MotionListing.h"
#include "Tools/Play/NavigationListing.h"
#include "Tools/Play/PlayerSession.h"

// The options of ZOMBI --headless (the list is the comment at the top of PlayerTool.cpp): what the command line asks for, with
// the defaults of a plain run. HeadlessRun (HeadlessRun.h) holds a run of the tool on top of them.
namespace Host::Tools {

struct HeadlessOptions {
    std::vector<u32> worlds;
    bool frontEndProbe = false;  // trace the retail no-state boot through the flow
    bool frontEndOptionsProbe = false;
    bool frontEndRemapProbe = false;
    bool frontEndIdleProbe = false;
    u32 frontEndViewEvery = 0;  // --front-end-view N: the window's view every N frames
    bool frontEndMouseProbe = false;
    bool frontEndSkipProbe = false;
    std::string frontEndInput;  // --front-end-input: a scripted input (Tools/Play/InputScript.h) from the boot
    u32 frontEndFrames = 300;
    std::string script = "120 W";
    f32 fps = 60;

    // --dt-jitter SEED,MIN_MS,MAX_MS[,FIRST,LAST]: a test switch for live-play frame times: from frame FIRST to LAST
    // (default: every frame) the dt each frame runs with is a draw between MIN and MAX milliseconds
    // (docs/gameplay/loot.md 10); the scripts' frame numbers and the printed times stay the fixed rate's
    u32 jitterSeed = 0;
    f32 jitterMin = 0, jitterMax = 0;
    u32 jitterFirst = 0, jitterLast = ~0u;
    int every = 1;
    bool noCollision = false;
    bool torch = false;
    bool cinematicLog = false;  // --cinematic-locks
    bool lights = false;
    bool torchFull = false;  // test fixture after the shipped zero-battery new-game profile
    bool withSound = false;
    std::string aimSnapGolden;  // --check-aim-snap: the golden file of tools/aim_snap_golden.py
    bool kitTriggers = false;  // --kit-triggers: the sound kits' trigger methods against the registered ones
    bool soundFilters = false;  // --sound-filters
    bool soundMute = false;  // --sound-mute
    bool soundBuses = false;  // --sound-buses: compare the live SFX and voice routes
    bool soundAux = false;  // --sound-aux: the aux slots' effects and the aux sends of the live voices

    // --sound-mix: the buses the dialogue ducking (SMX_DIALOG_Ducking) lowers, and its trigger
    bool soundMix = false;
    std::string soundWav;  // --sound-wav: the frame audio, outside the repository
    std::string soundProbeSet;  // --sound-probe SET,x,y,z: repeat a positioned source for door checks
    Gear::Vec3 soundProbePosition;
    u32 soundProbeEvery = 120;
    bool breath = false;
    bool switches = false;  // --switches: the enemy manager's sound switches (MC_State, Weapon_Level)
    bool anim = false;
    i64 animSignalList = -1;  // --anim-signals LIST: with --anim, the action kit's live signals of that list each frame
    bool interact = false;
    bool renderParamsLog = false;  // --render-params: each parameter group's block and cross-fade as it changes
    u32 renderParamsBlend = 0;  // --render-params-blend MASK: those groups' blend factor every frame
    bool reports = false;  // --reports: the puppet DYN's spheres and kept contact reports
    bool playerZombieRows = false;  // --player-zombie: the previous survivor's zombie (John Doe)
    bool hud = false;
    bool debugTextLog = false;  // --debug-text: the developer features' text (ZD_DEBUG), when it changes
    bool doors = false;
    std::string skinPlacementFilter;  // --skin-placement NAME: actual skinned draw transform
    bool navActors = false;  // --nav-actors: moving mesh frames, projection and path points
    std::string placementFilter;  // --placement NAME: world matrix of a placed child through an opening door
    bool objectTransform = false;  // --object-transform NAME adds matrix axis lengths
    bool objectDyn = false;  // --object-dyn NAME adds the DYN's flags (+0x308)

    // --object-activity NAME adds the object pass's activity (0x602FE0): control bit 0x40000, +0x10000, its sectors
    bool objectActivity = false;
    bool objectMatrix = false;  // --object-matrix NAME adds the matching objects' X axis, sight and banking
    std::string objectStateFilter;  // --object-state NAME[,NAME...]: effective apply/render state of live objects
    std::string faunaFilter;  // --fauna NAME: the animals' (rabbids::GPE_Raven) action, signals and position
    bool commodes = false;
    std::string lootFilter;  // --loot NAME
    std::string lootCallbacksFilter;  // --loot-callbacks NAME: the containers' callbacks' saved actions and points
    bool gamerTag = false;  // --gamertag: the former survivor's name tag (one line per change)
    bool pickups = false;
    std::string pickupFilter;  // --pickups NAME
    bool loot = false;
    bool fields = false;
    bool soundSources = false;
    bool soundVoices = false;  // --sound-voices: every live instance and its voices, each --every frames

    // --sound-keyed: a line whenever the propagation's keyed probes (or those waiting) change in number
    bool soundKeyed = false;
    bool zombies = false;
    bool outfits = false;  // --outfits
    bool lookRows = false;
    bool penetrationRows = false;  // --penetration: each zombie's anti-penetration reach and shift
    std::string zombieFilter;
    std::string omniscientFilter;  // --omniscient NAME: the spawners' zombies made omniscient once they live
    bool melee = false;
    bool gore = false;
    bool boneReads = false;
    bool corpseAttachments = false;  // --corpse-attachments: retained bolts and hanging rope
    bool corpseBehaviours = false;  // --corpse-behaviours: the dead actors' behaviour lists and brain states
    bool corpseRain = false;  // --corpse-rain: the dead actors' rain channel and linked rain copies
    bool corpseRows = false;  // --corpses: actors retained after their spawners report death

    bool ragdollBodiesToo = false;  // --ragdoll-bodies: --ragdoll-slots with every counted body's speed
    bool ragdollSlots = false;  // --ragdoll-slots: the enemy manager's ragdoll count, each ragdoll's bodies asleep
    bool c4Rows = false;
    bool ladderRows = false;
    bool mountedRows = false;
    bool motionRows = false, motionZombies = false, mineRows = false, pafRows = false, destructibleRows = false,
         explosionRows = false;
    std::string motionFilter;
    bool motionSupportRows = false;
    std::string motionSupportFilter;
    u32 pafType = 0;
    f32 pafDamage = 0, pafPeriod = 0;
    i32 pafF2C = 0;  // --paf's optional 4th: the paf's +0x2C (the vomit screen)

    // --paf's optional 5th: where it comes from, degrees (0 front, 90 right, 180 behind)
    f32 pafFrom = NAN;
    u32 pafCount = 0;  // --paf-count N: stop after N scripted player hits (0: unlimited)

    // --zplace name,x,y,z,yawDeg (any number): spawners moved before they spawn
    struct ZPlace {
        std::string name;
        Gear::Vec3 pos;
        f32 yaw = 0;
    };

    std::vector<ZPlace> zplaces;
    std::vector<std::string> zapplies;  // --zapply NAME (any number): spawners started as a script would
    std::vector<std::string> zevolved;  // --zevolved NAME: make a matching spawner's next zombie evolved

    struct ZRoam {
        std::string name;
        f32 radius = 0;
    };

    std::vector<ZRoam> zroams;  // --zroam NAME,RADIUS: a matching spawner's next zombie takes that m_RoamingRadius
    struct ZItem {
        std::string name;
        i32 type = 0, count = 1;
    };

    std::vector<ZItem> zitems;  // --zitem NAME,TYPE,COUNT: a matching spawner's next zombie carries that item

    // --zpaf type,damage,weaponType,part,start,period,count (any number)
    struct ZPaf {
        u32 type = 0;
        f32 damage = 0, start = 0, period = 0;
        i32 weapon = -1, part = -1, count = 0;
    };

    std::vector<ZPaf> zpafs;

    // --zreset START: the nearest zombie's reset at START s, its flags before and after printed
    std::vector<f32> zresets;

    // --opaf NAME,type,damage,weaponType,start: a paf to the first live object of that name (or key)
    struct OPaf {
        std::string name;
        u32 type = 0;
        f32 damage = 0, start = 0;
        i32 weapon = -1, part = -1;
    };

    std::vector<OPaf> opafs;
    std::string give;

    // --ray / --ray-eye: probe rays through the engine's physics::Interface after a frame (the
    // bullet's mask 0x50801 and 3 hits by default)
    // The collision mask a ray is cast with when the option gives none: the bullet's (0x50801); and its hit count
    static constexpr i32 kBulletRayMask = 0x50801;
    static constexpr i32 kDefaultRayMaxHits = 3;

    struct Probe {
        u32 frame = 0;
        bool eye = false;
        Gear::Vec3 origin, delta;
        f32 length = 0;
        i32 mask = kBulletRayMask, max = kDefaultRayMaxHits;
    };

    std::vector<Probe> probes;

    // --matanim target,channel,on,start (any number)
    struct MatAnimSwitch {
        i32 target = -1, channel = 0, on = 0;
        f32 start = 0;
    };

    std::vector<MatAnimSwitch> matSwitches;

    // --zcmd t:id,value;...: effector commands to the --zombie's ragdoll
    struct RagdollCommand {
        f32 start = 0;
        i32 id = 0;
        f32 value = 0;
    };

    std::vector<RagdollCommand> zcmds;
    bool rumble = false;
    bool assist = false;
    i32 localSecond = 0;
    bool critRoll = false;  // --crit-roll
    std::string profile;  // --profile
    i32 continueSlot = -1;  // --continue: load a saved profile before the first game-flow frame
    bool survival = false;  // --survival: the menu's Survival profile choice
    bool chicken = false;  // --chicken: the menu's Chicken (Easy) difficulty choice
    bool opening = false;  // --opening: the run keeps the M01 opening
    bool generator = false;  // --generator: the direct start begins past M01's generator too

    // --seq-done MAP,NAME[,SEQUENCE]: a sequencer's record complete (or a sequence's bit)
    std::vector<std::tuple<i32, std::string, u32>> sequencersDone;
    struct BedUse {
        std::string name;
        f32 start = 0;
    };

    std::vector<BedUse> bedUses;
    std::vector<f32> zombieLootTimes;  // --loot-zombie T: corpse callback's item handover
    bool inventoryLog = false;  // --inventory
    bool surfaceLog = false;  // --surface
    bool drcLog = false;  // --drc
    bool scoreLog = false;  // --score
    bool mouseLog = false;  // --mouse
    bool mouseZones = false;  // --mouse-zones: --mouse with the controller's touch zones in use
    bool displaysLog = false;  // --displays
    bool firePlayersLog = false;  // --fire-players

    struct ItemGive {
        i32 type = -1, count = 1, countMax = -1;
        u32 frame = 0;
    };

    std::vector<ItemGive> itemGives;  // --give-item
    std::vector<ItemGive> drcLevels;  // --drc-level level,frame (the type the level)
    std::vector<ItemGive> shortcuts;  // --shortcut id,frame (the type the shortcut's id)
    bool macroMapLog = false;  // --macro-map
    bool cctvLog = false;  // --cctv
    std::string workbenchName;  // --workbench
    bool haveStart = false;
    f32 startX = 0, startY = 0, startZ = 0, startYaw = 0;
    u32 bootState = 0;  // the level state the boot loads (--wog's), the loader's current state
    bool flowLog = false;  // --flow: the game flow's states and events
    bool survivorLook = false;
    bool survivorVisuals = false;
    bool armsLog = false;
    bool frontEndOpeningProbe = false;
    bool seqLog = false;  // --seq: the level scripts' sequences as they complete
    bool missionLog = false;  // --missions: the missions' changes and the HUD's recap banners
    bool dialogLog = false;  // --dialogs: the dialogues' lines, their voices' ends and the subtitles

    // --scanner: the scanner's opening and closing, its focus, the pickables' states, the hacks
    bool scannerLog = false;

    // --scanner-channels: which list each Virucide-lit zombie came from, at the open and close
    bool scannerChannels = false;
    bool musicLog = false;  // --music: the music's requests, its changes and its voices (implies --sound)
    bool minimapLog = false;  // --minimap: the minimap's floors, the ghosts it renders and its lists
    bool minimapLag = false;  // --minimap-lag: the icons against the drawn plan (HeadlessMinimapLag.cpp)
    bool dropLog = false;  // --drops: the zombies' items' drop (registrations, decisions, items given)
    bool ressLog = false;  // --ressources: the resources manager's deals, its lists, what the spawners get
    bool videoLog = false;  // --videos: active video targets and decoded frame times on each row
    bool viewLog = false;  // --view: view 0's sight on each row
    bool nameTagPlaces =
        false;  // --name-tag-places: each co-op name tag's place in five windows, ours and the game's (ours)
    bool weatherLog = false;  // --weather: state, blend and the two global SLib parameters
    std::string soundWatch;  // --sound-watch: live instances of one sound set
    bool shakeLog = false;  // --shakes: the camera action list and the camera kit's action, on change
    bool scriptMethods = false;  // --script-methods: the gamecode's registered script methods, then exit
    bool scriptClasses = false;  // --script-classes: the gamecode's registered classes, then exit
    i32 shakeLast[3] = {0, 0, -2};
    i32 hitFeedbackLast[4] = {0, 0, 0, 0};  // --shakes: the hit marks, their copies, the vomit flag and time (ms)

    // --sound-spans: the frames at which each named set starts and stops being heard (its live
    // instance count's changes), so a check can tell that two voices overlapped
    struct SoundSpan {
        std::string set;
        size_t live = 0;
    };

    std::vector<SoundSpan> soundSpans;
    std::string particleFilter;  // --particles: PAR objects matching this name
    bool splashLog = false;  // --splashes: the shape sprite generators' subsystems and the GPU sprite packs
    bool waterLog = false;  // --water: the player's (and with --zombies each zombie's) water

    struct WeatherSet {
        i32 target = 0;
        f32 start = 0;
    };

    std::vector<WeatherSet> weatherSets;
    bool subtitles = false;  // --subtitles: the subtitles option on (a test switch)

    // --mission ACTION,M,O,T (any number): a mission exec at T seconds, before the frame (a test switch)
    struct MissionAct {
        i32 action = 0, mission = 0, objective = 0;
        f32 start = 0;
    };

    std::vector<MissionAct> missionActs;

    // --custom-bits NAME,set,clear,T (any number): a level object's custom bits at T seconds, before the
    // frame (a test switch)
    struct CustomBitsSet {
        std::string name;
        u32 set = 0, clear = 0;
        f32 start = 0;
    };

    std::vector<CustomBitsSet> customBits;

    // --mdf-active OBJECT,CLASS,RANK,ON,T (any number): a level object's modifier of that component class
    // and rank switched on or off at T seconds, before the frame, as Exec_MdfActive switches one (a test
    // switch: a cinematic's stop exec, rabbids::ActivatorEvent's, which isn't mirrored); OBJECT a name
    // or a hex key (several objects share a name)
    struct MdfActive {
        std::string object;
        i32 type = 0, rank = 0, on = 0;
        f32 start = 0;
    };

    std::vector<MdfActive> mdfActives;

    // --zone-pairs OBJECT[,OBJECT...] (docs/formats/census.md 4): each frame the listed objects' zones' pairs
    std::vector<std::string> zonePairObjects;
    struct ObjectApply {
        std::string object;
        i32 on = 0;
        f32 start = 0;
    };

    // --eval-triggers OBJECT,T,PERIOD[,EXEC[,SEQUENCE]]: a sequencer's activation (or execution) triggers run from T every PERIOD seconds
    struct EvalTriggers {
        std::string object;
        f32 start = 0, period = 0;
        i32 execution = 0, sequence = -1;
    };

    std::vector<EvalTriggers> evalTriggers;
    std::vector<ObjectApply> objectApplies;

    // --call OBJECT,CLASS,RANK,METHOD,ARG,T[,PERIOD] (any number): a script method of the level object's RANKth AI instance of
    // CLASS called by hand at T seconds, before the frame (and every PERIOD seconds after), with the 0x8C-byte stock of
    // an SCR call whose first word is ARG: `--call AI_Mover_Pursuer,rabbids::AI_Mover,0,Exec_Move,1,2`
    struct ScriptCall {
        std::string object, className, method;
        i32 rank = 0;
        u32 argument = 0, argument1 = 0;
        std::string stockObject;
        f32 start = 0, period = 0;
    };

    std::vector<ScriptCall> scriptCalls;

    // --teleport T,x,y,z,yawDeg (any number): the player placed there at T seconds, before the frame,
    // as ZOMBI's teleport (the feet at the point, the sight at the yaw): a test switch for a run
    // through a level's trigger zones in order
    struct Teleport {
        f32 start = 0, x = 0, y = 0, z = 0, yaw = 0;
    };

    std::vector<Teleport> teleports;

    // --console FRAME,TEXT (any number): a line of the developer console (ZD_CONSOLE, Host/Console; docs/after-finishing/dev-console.md)
    // run before that frame, as if typed and entered. A test switch of the tools: the console is ours and needs ZD_CONSOLE
    struct ConsoleLine {
        u32 frame = 0;
        std::string text;
    };

    std::vector<ConsoleLine> consoleLines;

    // A co-op session (docs/after-finishing/coop.md 5.7), ours: --coop-host PORT[,NAME] (PORT 0 picks one, printed as
    // `coop listening port=N`) or --coop-join ADDRESS:PORT[,NAME]; --coop-sim latency_ms=..,jitter_ms=..,loss=..,seed=..
    // puts the simulated link under the session; --coop-pace runs the frames in real time (two processes then play
    // side by side). The run waits for the handshake before the first frame.
    CoopLaunch coopLaunch;  // (Tools/Play/CoopLaunch.h)
    bool coopPace = false;
    // The menu's co-op lobby (coop.md 12.25), ours: --coop-port N, the port its HOST A GAME listens on (the default's
    // coop::kDefaultPort; a check runs side by side with others); --coop-build-id N, a build id of the test's in place of
    // the build's own (a mismatch refused). The front end's frames are paced too with --coop-pace.
    u16 coopPort = 0;
    u64 coopBuildId = 0;
    std::string coopClipboard;  // --coop-clipboard: the text a typed line's Ctrl+V pastes (a test's clipboard)
    struct AreaChange {
        u32 state = 0;
        i32 map = 0;
        f32 time = 0;
    };

    std::vector<AreaChange> areaChanges;

    // Reads argv[2..]: the options in the order given. Returns -1 to go on with the run, or the exit code (2 for an option that
    // is wrong, 0 for --crt-rand, which only prints)
    int parse(int argc, char** argv, const LyN::BigFile::Library& library);
};

}  // namespace Host::Tools
