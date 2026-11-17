// ZOMBI --headless <Data dir> [--wog <level state> | world key hex...] [--input <script>] [--fps 60] [--every N]

#include "Gear/Logging/DebugSwitches.h"
//           [--start x,y,z,yawDeg] [--opening] [--generator] [--no-collision] [--torch] [--sound] [--breath] [--switches] [--anim] [--fields]
//           [--zombies] [--zombie NAME] [--zreset S] [--outfits] [--omniscient NAME] [--local-second N] [--interact] [--doors] [--commodes] [--hud] [--melee] [--rumble] [--assist]
//           [--paf type,damage,period] [--give NAME[,clip,reserve]] [--zplace NAME,x,y,z,yawDeg] [--zapply NAME] [--gore] [--ray ...] [--ray-eye ...]
//           [--matanim target,channel,on,start] [--profile rebirth|new] [--inventory] [--drc] [--give-item type,count[,frame[,capacityMax]]]
//           [--drc-level level,frame] [--scanner] [--scanner-channels] [--view] [--mouse] [--displays] [--fire-players] [--macro-map] [--cctv] [--shortcut id,frame]
//           [--workbench NAME]
//           [--splashes] [--particles name] [--sound-watch set] [--sound-spans set[,set...]] [--shakes]
//           [--script-methods] [--script-classes]
//           [--flow] [--seq] [--missions] [--mission ACTION,M,O,T] [--custom-bits NAME,set,clear,T]
//           [--continue SLOT] [--bed-use NAME,T] [--survival] [--chicken] [--loot-zombie T] [--torch-full]
//           [--teleport T,x,y,z,yawDeg] [--dialogs] [--subtitles] [--loot NAME]
//           [--weather] [--weather-set STATE,T] [--render-params] [--render-params-blend MASK] [--drops] [--pickups NAME] [--water]
//           [--ressources] [--score] [--arms]
//
// Runs the player controller without a window: spawns it at Player_Start_LD (or at the origin
// when no world has one, or at --start: the feet and the sight's yaw, degrees from +X), plays the
// input script (Tools/Play/InputScript.h) at a fixed frame rate and prints the state every N frames:
// the behaviour, the gait, the speed the DYN moves at, the feet, the eye, the view's yaw and pitch,
// the stamina, the field of view, the run roll, what the view moved (mv*), and the ground state
// (gnd: a DYN ground report this frame; gt: the ground timer +0x234; air: the air time +0x734;
// land: the landing curves' time +0x728, −1 when none); --torch adds a line with the torch: on,
// the high beam, the battery, the intensity factor, and the multipliers of the light items its
// object has registered for the renderer, in component order; --sound plays the gamecode's sounds
// in a sound system without a device (its audio pulled and dropped every frame, so the sounds play
// out and end) and prints each one it starts ("frame sound set level"); --sound-filters (implies
// --sound) adds, after the frame's sound update, the user inserts' low-pass of each sound started
// that frame (a zombie's helmet, instance parameter 10, muffles its voice: docs/formats/sound.md);
// --sound-mute (implies --sound) follows each sound whose set asks for propagation for its first 20
// frames: its level and low-pass (a new probe mutes its voice until its first cutoff: docs/formats/sound.md);
// --switches (implies --sound) adds a line per row with the enemy manager's sound switches, MC_State and
// Weapon_Level (docs/gameplay/zombies.md 5.9).
// --breath (implies --sound) adds a line per row with the stamina's low flag, the actor's breath
// list (its item, whether it plays, its instance parameter 5), the Stamina and MC_State switches,
// the wall bump's latch and the breath's voices (level and wave), and a line whenever the breath
// list's item, instance or playing state changes (docs/player.md, Stamina and breathing);
// --anim adds a line with the puppet's animation (docs/formats/animation.md): the action it asked
// for and the speed its weights use, its action tree (A<action>[ratio, item tree ratio, variables]
// and B<r>(new, old) for a crossfade), CamProp1 in the object's space (its position and forward
// axis, after the IK's pitch) and the job's leaves (track list:time) and branches
// (left:right:α), for comparing with the Python reader.
// --water adds a line per row with the first-person puppet's water (docs/gameplay/water.md 3: in
// water, deep, the depth under the surface, the surface's level, its material, the ripples held)
// and the behaviours; with --zombies each shown zombie's too.
// --view adds a line with view 0's sight (what the TV shows: the player camera's, or the GamePad
// application's camera that took its place): its yaw and pitch, degrees.
// --doors also prints, at each door's stop, how many objects its zone held and how many stuck actors
// it placed beside it (0x10152730).
// --fields (implies --sound) runs the level's sound world (its sound fields and emitters, heard at
// the eye) with the gamecode's doors setting their binds' open levels, and prints a line whenever a
// field's layer changes: its state, its area or bind with the two sides, the progression through the
// bind, the bind's open level and the two sides' bed levels (docs/gpe/doors.md 9.2).
// --zombies lists the zombie spawners the level loaded (rabbids::AI_Spawner_Template: whether its
// object applies, its delay, its zombie type), prints a line when a spawner's status changes (the
// zombie it made: its actor and body, the characters manager's picks, the ranks, the health, the
// enemy manager's registration) and, on each printed row, each zombie's state (its body's position
// and sight, the action wanted and the one its node plays, the category, the ground timer, the
// speed, the health) with a brain line (its state, its behaviour, flags and the manager's list, the
// target, the point and its stimulus, the scripted phase, the path move, the detector, the rage,
// the speed category). docs/gameplay/zombies.md. --zombie NAME (implies --zombies) keeps the lines
// of the spawners whose object's name contains NAME.
// --outfits (implies --zombies) adds a line when a spawner's zombie appears (alive, or lying dead) with the rest of its
// body's look (the Shape_Manager's picks, docs/gameplay/zombies.md 7.7): its outfit's object, the
// head's skin set and colour, the upper and lower bodies' materials and colours, the hat shown.
// --zplace NAME,x,y,z,yawDeg (implies --zombies; any number) moves the spawners whose object's
// name contains NAME there before the first frame, so their zombies spawn there: a test switch
// (docs/deviations.md 7).
// --zapply NAME (implies --zombies; any number) applies and renders the spawners whose object's name
// contains NAME before the first frame (after --zplace), as a script starts a spawner that waits
// for it (docs/gameplay/zombies.md 3.1), so it spawns once its delay is over: a test switch
// (docs/deviations.md 7).
// --zroam NAME,RADIUS (implies --zombies; any number) gives the next zombie of the spawners whose object's
// name contains NAME that m_RoamingRadius before the first frame (0: it stays where it spawns, as a player
// holding the scanner on a roaming zombie would follow it): a test switch (docs/deviations.md 7).
// --zitem NAME,TYPE,COUNT (implies --zombies; any number) gives the next zombie of the spawners whose object's name
// contains NAME that item in its loot (m_ItemPolicy 1 and an m_Items entry, 6.1 of docs/gameplay/loot.md) before the
// first frame, so a check can loot a body: a test switch (docs/deviations.md 7).
// --omniscient NAME makes the living zombie of each spawner whose object's name contains NAME
// omniscient once it has spawned (a line when it's done), as a script would, so it comes after the
// player through the navigation links and doors: a test switch (docs/deviations.md 7).
// --look (implies --zombies) adds a line per zombie row with its look-at (docs/gameplay/zombies.md
// 7.6): the weight, the target's look type, the Head bone's sight in the body's space and its yaw
// (degrees, left positive), and its brain target's bearing from the body's sight.
// --crit-roll takes the weapons' head critical's roll (0x10053AA0) as a success: a test switch for
// the critical's rules (who it reaches) without hunting a lucky seed.
// --local-second N: the local time's second the gamecode reads (the characters manager's reseed of
// its random numbers, so the zombies' looks); 0 by default, -1 the clock's.
// --melee (docs/gameplay/melee.md) adds a line per row with the player's health, its maximum, dead,
// the heartbeat list's item and the behaviours, a line per paf the gamecode sends (its target,
// type, damage, impulse, position, direction, weapon type, body part, normal, material, sender)
// and, with --zombies, a line per zombie row with its hits (the damage, bone, headshot and combo
// grade of the last); with a weapon in use, a line per row with its puppet as the engine plays it
// (its action, whether its visual draws with its own skeleton, the bone furthest from the bind
// pose: docs/gameplay/firearms.md 10.4); with a fire-arm in use, a line per row with its clip, reserve, the reload's
// blocking flags and request, handling level and recoil, and for each press its
// aim ray, cone, draws and bullet ray with its hit records, and for each shot its paf records
// (docs/gameplay/firearms.md 4). --paf type,damage,period (implies --melee) sends the player a paf of that
// type and damage every period seconds, from no sender: a test switch, not the game's. --give NAME
// gives the player the weapon entity NAME (e.g. WPN_BaseballBat_Entity) at the spawn, selected and
// taken out: a tools' stand-in for the pickup (docs/deviations.md 7); NAME,clip,reserve sets its
// clip and its ammunition's reserve in the inventory's slots after it (none by default).
// --profile rebirth|new loads the save's player state into the inventory at the spawn, as the actor's
// spawn applies the save manager's (docs/gameplay/inventory.md 3.3; a tools stand-in, docs/deviations.md
// T71): the rebirth's m_RebirthState (the bat out, the Browning with 6), the new game's m_DefaultProfile.
// --survival chooses the new profile's Survival mode before the first set-up (the unmirrored menu's
// selection); --chicken its Chicken (Easy) difficulty, the menu's other choice (0x101BE870): the
// zombies' health and punches and the player's stamina take their Easy values (docs/gameplay/zombies.md
// 2.4). --loot-zombie T invokes the previous-survivor corpse's item handover at T seconds for
// a focused check without the GamePad loot screen (gameplay/flow/death.md, T88).
// A run (without --continue) begins past the M01 opening, as a save made after it would
// (docs/engine.md, Direct starts): the first-survival wake-up doesn't play and John Doe's
// Browning cinematic is done. --opening keeps the new game's opening (the wake-up and its teleport
// into the bed) for the runs that test it.
// --loot NAME prints, when it changes, each loot container (rabbids::AI_InteractiveObjectCallback)
// whose object's name contains NAME ("-" every one): its position, type, whether its AI modifier
// applies, its enter and exit callbacks' enable and use, its parts' motion, open, whether the
// inventory loots it and its items (type:count); and the inventory application's looting with its
// loot entries (type:count/countMax) (docs/gameplay/loot.md).
// --pickups NAME prints, when it changes, each pickup (rabbids::PickableObject) whose object's name
// contains NAME ("-" every one): a copy's mark, its position, X axis, inventory type, count and
// maximum, picked and applied; and "gone" when it's no longer there (docs/gameplay/inventory.md 7.3).
// --drops prints the zombies' items' drop (rabbids::ItemsDropManager): each zombie that registers,
// each decision (the need, the zombies' count) and each item given (type:quantity) (loot.md 6.1).
// --ressources prints the resources manager's (rabbids::RessourcesManager, loot.md 8) deals, the
// resources taken off its lists, the areas scanned and each item a spawner is given, and its lists
// when they change: the lost weapons (type@area), each map's items (type:quantity@area), the scanned
// areas.
// --inventory prints the inventory at the spawn and whenever it changes (the slots in use, the equipped
// slot, the current type and its slot, naked, the backpack, every non-empty slot as slot:type
// count/countMax, the item instances' types). --give-item type,count[,frame[,capacityMax]] (any number) gives an item
// before that frame (0 by default) as a script's Exec_InventoryAddItem does (Abi/Inspection.h).
// --workbench NAME prints the workbench whenever its state changes (docs/gameplay/workbench.md): the
// bench object NAME's rabbids::GPE_Workbench (on, its use ended, its prompt offered), the GamePad's
// workbench application (on, the close asked, the current weapon, the selected kit, the popup and its
// choice, the strip's weapon; each weapon as type:states, the fire power's, firing speed's,
// precision's and capacity's, 1 available, 2 can't, 3 on, 4 being fitted; each kit as
// index:type count available), and the weapon in hand (its type, its perks' bits, its damage, timer,
// opening angles, capacity and clip).
// --cctv prints the Safe House CCTV application (27) whenever its state changes: open, the Letters of Dee
// unlocked, the category filter (-1 the summary, 0 guns, 1 ammunition, 2 supplies, 4 the Letters of Dee), the
// ward, the row, the popup, and the frames of the five pictos (docs/gameplay/flow/macro_map.md 9).
// --macro-map prints the GamePad's macro map (application 24) whenever its state changes: travel,
// quick view, travel chosen, the popup and its choice, the current place, the selection, the
// destination, the levels' visited, sewer and shelter flags (a bit each), the shelter and the scroll
// (docs/gameplay/flow/macro_map.md). --shortcut id,frame (any number)
// discovers the game manager's shortcut of that m_ShortcutId before that frame, as a manhole's
// unlock does (0x101B38D0): a test switch standing in for the save's shortcuts (docs/deviations.md 7).
// --ray F,ox,oy,oz,dx,dy,dz[,mask,max] casts a probe ray through the engine's physics::Interface
// after frame F (world 0, the player's first-person puppet ignored; the bullet's mask 0x50801 and
// 3 hits by default) and prints its hits (distance, position, normal, object, body kind and part,
// sound id, game material); --ray-eye F,length[,mask,max] from the view's eye along the view.
// --hud prints every event the gamecode sends FIRe's movies, as it's sent ("frame time hud player
// name(arguments)", "no movie" when the player has none): the key names and the platform at the
// start, the HUD's active text, the gauges' events (docs/formats/fire.md 7); and every change of a
// movie element's property the gamecode sets ("frame time hud player element.property = value",
// "refused" when FIRe didn't take it): the health bar, the gauges, the crosshairs, the hit screen.
// An event to a GamePad's movie (players 1, 2, 5, 7) repeating its player's last isn't printed again.
// --fire-players prints FIRe's drawn players whenever they change ("frame time fire players MASK", bit n
// player n: the game flow's mask, 0x101A0990; the HUD is player 4, 0x240 a cinematic's or a video's).
// --rumble prints each motor pulse that would be sent to the XInput pad (16-bit force, milliseconds).
// --gore (docs/gameplay/gore.md 13) prints the effects as the gamecode makes them: a line per effect
// object spawned ("gore spawn fxN template by object bone pos X Y Z": its template, the object of
// the puppet that spawned it, the bone it's linked to and its matrix), per state change of an
// effect object's rabbids::SFX_ParticuleAutoDestroy ("gore fxN state from -> to": 5 stopped, 4
// waiting to start, 3 alive, 2 decaying, 1 ending, 0 done) and per destruction ("gore fxN
// destroyed"); fxN numbers the effect objects in the order they were spawned. A hit's wound
// ("gore wound channel C region R by OBJECT bone B rank K size S roll R texture T at X Y Z dir D
// entries N": CharacterVFX's call 0x10271400 and how many of the Shape_Manager's entries it reached),
// and every change of a run-time item's Projector layer's projections, as the frame's render update
// left them ("gore projections OBJECT MTA layer L count C last S", then a line per slot with its
// texture, bone rank and the projector's origin and direction in the world).
// --bone-reads prints on each row how many bone reads the gamecode's SKL natives have made (skl::Modifier::bone)
// and how many of them found the pose before the last update (gore.md 7.2: the skeleton's two buffers).
// --motion-support [NAME] prints on each row every dynamic MOTION body of the run-time objects (as
// --motion picks them) with the gap under its box to what the library's rays meet below it, FLOAT
// past 2 cm (Tools/Play/motion_listing.h).
// --c4, --mounted and --ladders inspect the live save-producing interactions without changing them.
// --area-change WOG,MAP,T invokes the snapshot/loading request at T seconds for round-trip checks.
// --sound-wav /tmp/check.wav writes the game's mixed audio during this scripted run for listening;
// --sound-probe SET,x,y,z repeats a positioned set every 120 frames (or --sound-probe-every N)
// so a door's closed/open filter can be compared with the same source. Keep WAVs outside the repo.
// --motion [NAME] prints on each row every MOTION body of the run-time objects (those whose object's
// name contains NAME): its object, MOTION modifier and index, kind and move state, its first shape's
// group, its position, and for a bone-linked body the largest difference between its matrix and its
// bone's world matrix (docs/formats/motion.md 11, package 1).
// --arms prints, whenever it changes, how the first-person arms hold what's in hand (docs/player.md,
// The weapon in hand's kit and depth range): the weapon in use, how many of the puppet's action
// slots 20..100 are its own kit's (the unarmed actions) and how many the weapon's ID-5 kit's (the
// kit merge, 0x10074960), and how many of the arms' and of the weapon puppet's visuals have the
// first-person depth range (draw mask 0x100, vt+0x14C).
// --matanim target,channel,on,start (any number; docs/formats/material.md, Material animation instances): at
// `start` seconds, before the frame, a material animation channel switched on (1) or off (0) on a
// target's visuals through the gamecode's helper (Abi/Inspection.h matAnimChannelSet: target `zombie`, the
// living zombie nearest the player, `weapon`, the weapon in use, or `arms`, the first-person arms; on,
// the levels' clocks restart), a
// line with how many levels matched; then, from the first switch on, a line every frame with the
// clock, threshold and opacity of the last switch's first level that's on (MATANIM_GetFloat 0x1C, 0x1D,
// 0x1E), as the frame left them (none while every level is off). A test switch
// (docs/deviations.md 7).
// For checking the controller's numbers
// (docs/player.md) without rendering. The player is the gamecode library's (librabbids.dylib,
// in ZOMBI.app's Contents/Frameworks), run through the engine (Tools/Play/PlayerSession.h).

#include <algorithm>
#include <unordered_map>
#include <bit>
#include <functional>
#include <fstream>
#include <map>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "Actions/ActionModifier.h"
#include "Actions/Tree/NodeAction.h"
#include "Actions/Tree/NodeBlend.h"
#include "Actions/Tree/NodeItem.h"
#include "CollisionObject/COB.h"
#include "Camera/View.h"
#include "Bink/BinkStream.h"
#include "Tools/Play/aim_snap_check.h"
#include "Tools/Play/kit_triggers.h"
#include "Tools/Play/motion_listing.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/PhysicsEntity.h"
#include "Objects/GameObject.h"
#include "Particles/ParticleModifier.h"
#include "Gear/Math/CrtRand.h"
#include "Gear/Logging/Log.h"
#include "K3D/GpuSprite/shape_sprite_gen_modifier.h"
#include "K3D/Scene.h"
#include "K3D/Visual/visual_modifier.h"
#include "Math/matrix.h"
#include "Skeleton/SkeletonModifier.h"
#include "Tables/TableModifier.h"
#include "Dynamics/Dyn.h"
#include "Dynamics/DynamicsModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Strings/StringSystem.h"
#include "Sound/SoundWorld.h"
#include "SaveGame/SaveImplementation.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Tools/Play/InputScript.h"
#include "Tools/Play/PlayerSession.h"
#include "Tools/navigation_listing.h"
#include "Tools/Play/PlayerTool.h"
#include "Gear/Perf.h"
#include "World/WorldGroup.h"

int headlessMain(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(
            stderr,
            "usage: ZOMBI --headless [<Data dir>] [--wog <level state> | world keys] [--input <script>] "
            "[--fps 60] [--every N] [--start x,y,z,yawDeg] [--no-collision] [--torch] [--sound] [--breath] "
            "[--anim] [--fields] [--sound-sources] [--interact] [--reports] [--player-zombie] [--doors] [--commodes] [--zombies] [--zombie NAME] [--zreset S] [--omniscient NAME] [--crit-roll] [--look] [--hud] [--melee] "
            "[--paf type,damage,period] [--give NAME[,clip,reserve]] [--gore]\n");

        return 2;
    }

    LyN::BigFile::Library lib(argv[1]);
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
    struct Probe {
        u32 frame = 0;
        bool eye = false;
        Gear::Vec3 origin, delta;
        f32 length = 0;
        i32 mask = 0x50801, max = 3;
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
    bool dropLog = false;  // --drops: the zombies' items' drop (registrations, decisions, items given)
    bool ressLog = false;  // --ressources: the resources manager's deals, its lists, what the spawners get
    bool videoLog = false;  // --videos: active video targets and decoded frame times on each row
    bool viewLog = false;  // --view: view 0's sight on each row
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
    struct AreaChange {
        u32 state = 0;
        i32 map = 0;
        f32 time = 0;
    };

    std::vector<AreaChange> areaChanges;
    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--wog") {
            const std::string name = value();
            const u32 key = lib.keyByName(name + ".wog");
            if (!key) {
                std::fprintf(stderr, "no level state %s\n", name.c_str());
                return 2;
            }

            const auto w = LyN::World::worldsToLoad(lib, key);
            worlds.insert(worlds.end(), w.begin(), w.end());
            if (!bootState) bootState = key;
        } else if (a == "--flow") {
            flowLog = true;
        } else if (a == "--survivor-look") {
            survivorLook = true;
        } else if (a == "--survivor-visuals") {
            survivorVisuals = true;
        } else if (a == "--arms") {
            armsLog = true;
        } else if (a == "--seq") {
            seqLog = true;
        } else if (a == "--missions") {
            missionLog = true;
        } else if (a == "--dialogs") {
            dialogLog = true;
        } else if (a == "--scanner") {
            scannerLog = true;
        } else if (a == "--scanner-channels") {
            scannerLog = true;

            scannerChannels = true;
        } else if (a == "--minimap") {
            minimapLog = true;
        } else if (a == "--music") {
            musicLog = true;
        } else if (a == "--drops") {
            dropLog = true;
        } else if (a == "--ressources") {
            ressLog = true;
        } else if (a == "--videos") {
            videoLog = true;
        } else if (a == "--view") {
            viewLog = true;
        } else if (a == "--water") {
            waterLog = true;
        } else if (a == "--weather") {
            weatherLog = true;
        } else if (a == "--script-methods") {
            scriptMethods = true;
        } else if (a == "--script-classes") {
            scriptClasses = true;
        } else if (a == "--shakes") {
            shakeLog = true;
        } else if (a == "--sound-watch") {
            soundWatch = value();

            withSound = true;
        } else if (a == "--sound-spans") {
            std::string list = value();
            for (size_t from = 0; from <= list.size();) {
                const size_t comma = std::min(list.find(',', from), list.size());
                if (comma > from) soundSpans.push_back({list.substr(from, comma - from), 0});
                from = comma + 1;
            }

            withSound = true;
        } else if (a == "--particles") {
            particleFilter = value();
        } else if (a == "--splashes") {
            splashLog = true;
        } else if (a == "--weather-set") {
            WeatherSet w;
            if (std::sscanf(value().c_str(), "%d,%f", &w.target, &w.start) != 2 || w.target < 0 || w.target > 2) {
                std::fprintf(stderr, "--weather-set needs STATE,T (STATE 0 dry, 1 light, 2 heavy)\n");
                return 2;
            }

            weatherSets.push_back(w);
        } else if (a == "--subtitles") {
            subtitles = true;
        } else if (a == "--mission") {
            static const char* const kActions[] = {"activate", "validate", "silence", "osilence", "reset"};
            char action[16] = {};
            MissionAct m;

            m.action = -1;
            if (std::sscanf(value().c_str(), "%15[a-z],%d,%d,%f", action, &m.mission, &m.objective, &m.start) == 4)
                for (i32 k = 0; k < 5; k++)
                    if (std::string(action) == kActions[k]) m.action = k;
            if (m.action < 0) {
                std::fprintf(
                    stderr,
                    "--mission needs ACTION,M,O,T (activate, validate, silence, osilence or reset; e.g. validate,1,1,2)\n");
                return 2;
            }

            missionActs.push_back(m);
        } else if (a == "--custom-bits") {
            const std::string v = value();
            const size_t comma = v.find(',');
            CustomBitsSet c;

            if (comma == std::string::npos ||
                std::sscanf(v.c_str() + comma + 1, "%i,%i,%f", reinterpret_cast<i32*>(&c.set),
                            reinterpret_cast<i32*>(&c.clear), &c.start) != 3) {
                std::fprintf(stderr, "--custom-bits needs NAME,set,clear,T (e.g. GPE_Generator,1,0,2)\n");
                return 2;
            }

            c.name = v.substr(0, comma);
            customBits.push_back(c);
        } else if (a == "--mdf-active") {
            const std::string v = value();
            const size_t comma = v.find(',');
            MdfActive m;

            if (comma == std::string::npos ||
                std::sscanf(v.c_str() + comma + 1, "%i,%i,%i,%f", &m.type, &m.rank, &m.on, &m.start) != 4) {
                std::fprintf(stderr, "--mdf-active needs OBJECT,CLASS,RANK,ON,T (e.g. 0xADD19835,0x45,1,1,2)\n");
                return 2;
            }

            m.object = v.substr(0, comma);
            mdfActives.push_back(m);
        } else if (a == "--zone-pairs") {
            const std::string v = value();
            for (size_t from = 0, to; from <= v.size(); from = to + 1) {
                to = v.find(',', from);
                if (to == std::string::npos) to = v.size();
                zonePairObjects.push_back(v.substr(from, to - from));
            }
        } else if (a == "--eval-triggers") {
            const std::string v = value();
            const size_t comma = v.find(',');
            EvalTriggers item;

            if (comma == std::string::npos ||
                std::sscanf(v.c_str() + comma + 1, "%f,%f,%d,%d", &item.start, &item.period, &item.execution,
                            &item.sequence) < 2 ||
                item.period <= 0.0f) {
                std::fprintf(stderr, "--eval-triggers needs OBJECT,T,PERIOD[,EXEC[,SEQUENCE]]\n");
                return 2;
            }

            item.object = v.substr(0, comma);
            evalTriggers.push_back(std::move(item));
        } else if (a == "--obj-apply") {
            const std::string v = value();
            const size_t comma = v.find(',');
            ObjectApply item;

            if (comma == std::string::npos || std::sscanf(v.c_str() + comma + 1, "%d,%f", &item.on, &item.start) != 2) {
                std::fprintf(stderr, "--obj-apply needs OBJECT,ON,T\n");
                return 2;
            }

            item.object = v.substr(0, comma);
            objectApplies.push_back(std::move(item));
        } else if (a == "--area-change") {
            const std::string spec = value();
            const size_t comma = spec.find(',');
            AreaChange change;

            if (comma == std::string::npos ||
                std::sscanf(spec.c_str() + comma + 1, "%i,%f", &change.map, &change.time) != 2) {
                std::fprintf(stderr, "--area-change needs WOG,MAP_ID,T\n");
                return 2;
            }

            change.state = lib.keyByName(spec.substr(0, comma) + ".wog");
            if (!change.state) {
                std::fprintf(stderr, "--area-change: unknown level state\n");
                return 2;
            }

            areaChanges.push_back(change);
        } else if (a == "--teleport") {
            Teleport t;
            if (std::sscanf(value().c_str(), "%f,%f,%f,%f,%f", &t.start, &t.x, &t.y, &t.z, &t.yaw) != 5) {
                std::fprintf(stderr, "--teleport needs T,x,y,z,yawDeg (e.g. 2,46.32,-18.7,1.73,180)\n");
                return 2;
            }

            teleports.push_back(t);
        } else if (a == "--input") {
            script = value();
        } else if (a == "--fps") {
            fps = f32(std::atof(value().c_str()));
        } else if (a == "--dt-jitter") {
            unsigned seed = 0, first = 0, last = ~0u;
            float lo = 0, hi = 0;
            if (std::sscanf(value().c_str(), "%u,%f,%f,%u,%u", &seed, &lo, &hi, &first, &last) < 3) {
                std::fprintf(stderr, "--dt-jitter needs SEED,MIN_MS,MAX_MS[,FIRST,LAST]\n");
                return 2;
            }

            jitterSeed = seed ? seed : 1;
            jitterMin = lo;
            jitterMax = hi;
            jitterFirst = first;
            jitterLast = last;
        } else if (a == "--no-collision") {
            noCollision = true;
        } else if (a == "--anim") {
            anim = true;
        } else if (a == "--anim-signals") {
            animSignalList = std::atoll(value().c_str());
        } else if (a == "--doors") {
            doors = true;
        } else if (a == "--skin-placement") {
            skinPlacementFilter = value();
        } else if (a == "--nav-actors") {
            navActors = true;
        } else if (a == "--placement") {
            placementFilter = value();
        } else if (a == "--call") {
            const std::string v = value();
            ScriptCall item;
            std::vector<std::string> parts;

            for (size_t from = 0, to; from <= v.size(); from = to + 1) {
                to = v.find(',', from);
                if (to == std::string::npos) to = v.size();
                parts.push_back(v.substr(from, to - from));
            }

            if (parts.size() < 6 || parts.size() > 7) {
                std::fprintf(stderr, "--call needs OBJECT,CLASS,RANK,METHOD,ARG,T[,PERIOD]\n");
                return 2;
            }

            item.object = parts[0];
            item.className = parts[1];
            item.rank = std::atoi(parts[2].c_str());
            item.method = parts[3];

            // ARG is the stock's first word, or two words as W0:W1, with an object at +0x28 as ...@OBJECT
            std::string arg = parts[4];
            if (const size_t at = arg.find('@'); at != std::string::npos) {
                item.stockObject = arg.substr(at + 1);
                arg.resize(at);
            }

            item.argument = u32(std::strtoul(arg.c_str(), nullptr, 0));
            if (const size_t colon = arg.find(':'); colon != std::string::npos)
                item.argument1 = u32(std::strtoul(arg.c_str() + colon + 1, nullptr, 0));
            item.start = std::strtof(parts[5].c_str(), nullptr);
            if (parts.size() == 7) item.period = std::strtof(parts[6].c_str(), nullptr);
            scriptCalls.push_back(std::move(item));
        } else if (a == "--object-matrix") {
            objectMatrix = true;
            objectStateFilter = value();
        } else if (a == "--object-transform") {
            objectTransform = true;
            objectStateFilter = value();
        } else if (a == "--object-activity") {
            objectActivity = true;

            objectStateFilter = value();
        } else if (a == "--object-dyn") {
            objectDyn = true;
            objectStateFilter = value();
        } else if (a == "--fauna") {
            faunaFilter = value();
        } else if (a == "--object-state") {
            objectStateFilter = value();
        } else if (a == "--commodes") {
            commodes = true;
        } else if (a == "--loot-callbacks" && i + 1 < argc) {
            lootCallbacksFilter = argv[++i];
        } else if (a == "--gamertag") {
            gamerTag = true;
        } else if (a == "--loot" && i + 1 < argc) {
            loot = true;

            lootFilter = argv[++i];
        } else if (a == "--pickups" && i + 1 < argc) {
            pickups = true;
            pickupFilter = argv[++i];
        } else if (a == "--fields") {
            fields = withSound = true;
        } else if (a == "--sound-sources") {
            soundSources = fields = withSound = true;
        } else if (a == "--sound-voices") {
            soundVoices = fields = withSound = true;
        } else if (a == "--sound-mix") {
            soundMix = fields = withSound = true;  // (the kit that ducks is stepped by the sound world)
        } else if (a == "--sound-buses") {
            soundBuses = withSound = true;
        } else if (a == "--zombies") {
            zombies = true;
        } else if (a == "--corpse-attachments") {
            corpseAttachments = true;
        } else if (a == "--corpse-behaviours") {
            corpseBehaviours = true;
        } else if (a == "--corpse-rain") {
            corpseRain = true;
        } else if (a == "--corpses") {
            corpseRows = true;
        } else if (a == "--ragdoll-slots") {
            ragdollSlots = true;
        } else if (a == "--ragdoll-bodies") {
            ragdollSlots = ragdollBodiesToo = true;
        } else if (a == "--outfits") {
            zombies = outfits = true;
        } else if (a == "--zombie") {
            zombies = true;

            zombieFilter = value();
        } else if (a == "--omniscient") {
            omniscientFilter = value();
        } else if (a == "--look") {
            zombies = lookRows = true;
        } else if (a == "--penetration") {
            zombies = penetrationRows = true;
        } else if (a == "--melee") {
            melee = true;
        } else if (a == "--bone-reads") {
            boneReads = true;
        } else if (a == "--gore") {
            gore = true;
        } else if (a == "--motion-support") {
            motionSupportRows = true;

            if (i + 1 < argc && argv[i + 1][0] != '-') motionSupportFilter = argv[++i];
        } else if (a == "--mounted") {
            mountedRows = true;
        } else if (a == "--ladders") {
            ladderRows = true;
        } else if (a == "--c4") {
            c4Rows = true;
        } else if (a == "--mines") {
            mineRows = true;
        } else if (a == "--paf-records") {
            pafRows = true;  // with --mines: the paf listener records each mine has (docs/formats/world.md, loader)
        } else if (a == "--destructibles") {
            destructibleRows = true;
        } else if (a == "--explosions") {
            explosionRows = true;
        } else if (a == "--motion") {
            motionRows = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') motionFilter = argv[++i];

            // `zombie`: the --zombie-filtered zombies' bodies (their puppets')
            if (motionFilter == "zombie") motionZombies = true, motionFilter.clear();
        } else if (a == "--give") {
            give = value();
        } else if (a == "--paf") {
            if (std::sscanf(value().c_str(), "%i,%f,%f,%i,%f", reinterpret_cast<int*>(&pafType), &pafDamage, &pafPeriod,
                            &pafF2C, &pafFrom) < 3 ||
                !(0.0f < pafPeriod)) {
                std::fprintf(stderr, "--paf needs type,damage,period[,f2C[,fromDegrees]] (e.g. 0x1008001,20,2)\n");
                return 2;
            }

            melee = true;
        } else if (a == "--paf-count") {
            pafCount = u32(std::strtoul(value().c_str(), nullptr, 0));
        } else if (a == "--ray" || a == "--ray-eye") {
            // A probe ray after a frame: --ray F,ox,oy,oz,dx,dy,dz[,mask,max] (a segment) or
            // --ray-eye F,length[,mask,max] (from the view's eye along it)
            Probe pr;
            pr.eye = a == "--ray-eye";
            const std::string v = value();
            int n = pr.eye ? std::sscanf(v.c_str(), "%u,%f,%i,%i", &pr.frame, &pr.length, &pr.mask, &pr.max)
                           : std::sscanf(v.c_str(), "%u,%f,%f,%f,%f,%f,%f,%i,%i", &pr.frame, &pr.origin.x, &pr.origin.y,
                                         &pr.origin.z, &pr.delta.x, &pr.delta.y, &pr.delta.z, &pr.mask, &pr.max);

            if (n < (pr.eye ? 2 : 7)) {
                std::fprintf(stderr, "--ray needs F,ox,oy,oz,dx,dy,dz[,mask,max]; --ray-eye F,length[,mask,max]\n");
                return 2;
            }

            probes.push_back(pr);
        } else if (a == "--zpaf") {
            ZPaf z;
            if (std::sscanf(value().c_str(), "%i,%f,%i,%i,%f,%f,%i", reinterpret_cast<int*>(&z.type), &z.damage,
                            &z.weapon, &z.part, &z.start, &z.period, &z.count) != 7 ||
                z.count < 1) {
                std::fprintf(
                    stderr,
                    "--zpaf needs type,damage,weaponType,part,start,period,count (e.g. 0x100032,65,6,6,3,0.5,4)\n");
                return 2;
            }

            zpafs.push_back(z);
            melee = true;
        } else if (a == "--zreset") {
            zresets.push_back(f32(std::atof(value().c_str())));
        } else if (a == "--opaf") {
            const std::string v = value();
            const size_t comma = v.find(',');
            OPaf o;

            if (comma == std::string::npos ||
                std::sscanf(v.c_str() + comma + 1, "%i,%f,%i,%f,%i", reinterpret_cast<int*>(&o.type), &o.damage,
                            &o.weapon, &o.start, &o.part) < 4) {
                std::fprintf(
                    stderr, "--opaf needs NAME,type,damage,weaponType,start (e.g. PFB_GPE_GazTank.obj,0x101,77,1,2)\n");
                return 2;
            }

            o.name = v.substr(0, comma);
            opafs.push_back(o);
            melee = true;
        } else if (a == "--zplace") {
            const std::string v = value();
            const size_t comma = v.find(',');
            ZPlace zp;

            if (comma == std::string::npos ||
                std::sscanf(v.c_str() + comma + 1, "%f,%f,%f,%f", &zp.pos.x, &zp.pos.y, &zp.pos.z, &zp.yaw) != 4) {
                std::fprintf(stderr, "--zplace needs name,x,y,z,yawDeg (e.g. Roaming_01,3.99,1.2,55.5,90)\n");
                return 2;
            }

            zp.name = v.substr(0, comma);
            zplaces.push_back(zp);
            zombies = true;
        } else if (a == "--zapply") {
            zapplies.push_back(value());
            zombies = true;
        } else if (a == "--zevolved") {
            zevolved.push_back(value());
            zombies = true;
        } else if (a == "--zroam") {
            const std::string v = value();
            const size_t comma = v.find(',');
            ZRoam zr;

            if (comma == std::string::npos || std::sscanf(v.c_str() + comma + 1, "%f", &zr.radius) != 1) {
                std::fprintf(stderr, "--zroam needs name,radius (e.g. SPW_ZombieAScanner,0)\n");
                return 2;
            }

            zr.name = v.substr(0, comma);
            zroams.push_back(zr);
            zombies = true;
        } else if (a == "--zitem") {
            const std::string v = value();
            const size_t comma = v.find(',');
            ZItem zi;

            if (comma == std::string::npos || std::sscanf(v.c_str() + comma + 1, "%i,%i", &zi.type, &zi.count) != 2) {
                std::fprintf(stderr, "--zitem needs name,type,count (e.g. AscShaft_A1_4,101,3)\n");
                return 2;
            }

            zi.name = v.substr(0, comma);
            zitems.push_back(zi);
            zombies = true;
        } else if (a == "--matanim") {
            char target[16] = {};
            MatAnimSwitch ms;
            if (std::sscanf(value().c_str(), "%15[a-z],%i,%i,%f", target, &ms.channel, &ms.on, &ms.start) != 4 ||
                (std::string(target) != "zombie" && std::string(target) != "weapon" && std::string(target) != "arms")) {
                std::fprintf(
                    stderr,
                    "--matanim needs target,channel,on,start (target zombie, weapon or arms; e.g. zombie,0xB,1,2)\n");
                return 2;
            }

            ms.target = std::string(target) == "zombie" ? 0 : std::string(target) == "weapon" ? 1 : 2;
            matSwitches.push_back(ms);
        } else if (a == "--zcmd") {
            // t:id,value entries separated by ';' (t in seconds)
            const std::string list = value();
            size_t at = 0;
            while (at < list.size()) {
                const size_t end = std::min(list.find(';', at), list.size());
                RagdollCommand c;
                if (std::sscanf(list.substr(at, end - at).c_str(), "%f:%i,%f", &c.start, &c.id, &c.value) != 3) {
                    std::fprintf(stderr,
                                 "--zcmd needs t:id,value entries separated by ';' (e.g. 2:0x32,0;2:0x33,1.5)\n");
                    return 2;
                }

                zcmds.push_back(c);
                at = end + 1;
            }
        } else if (a == "--local-second") {
            localSecond = std::atoi(value().c_str());
        } else if (a == "--crit-roll") {
            critRoll = true;
        } else if (a == "--profile") {
            profile = value();
        } else if (a == "--continue") {
            continueSlot = std::atoi(value().c_str());
        } else if (a == "--survival") {
            survival = true;
        } else if (a == "--chicken") {
            chicken = true;
        } else if (a == "--opening") {
            opening = true;
        } else if (a == "--generator") {
            generator = true;
        } else if (a == "--seq-done") {
            const std::string v = value();

            const size_t comma = v.find(',');
            if (comma == std::string::npos || !std::atoi(v.c_str())) {
                std::fprintf(stderr, "--seq-done needs MAP,OBJECT[,SEQUENCE]\n");
                return 2;
            }

            std::string name = v.substr(comma + 1);
            u32 sequence = 0xFFFFFFFFu;
            if (const size_t second = name.find(','); second != std::string::npos) {
                sequence = u32(std::strtoul(name.c_str() + second + 1, nullptr, 10));
                name.resize(second);
            }

            sequencersDone.emplace_back(std::atoi(v.c_str()), std::move(name), sequence);
        } else if (a == "--bed-use") {
            const std::string spec = value();
            const size_t comma = spec.find(',');
            BedUse b;

            if (comma == std::string::npos || std::sscanf(spec.c_str() + comma + 1, "%f", &b.start) != 1) {
                std::fprintf(stderr, "--bed-use needs NAME,T\n");
                return 2;
            }

            b.name = spec.substr(0, comma);
            bedUses.push_back(std::move(b));
        } else if (a == "--loot-zombie") {
            zombieLootTimes.push_back(std::strtof(value().c_str(), nullptr));
        } else if (a == "--surface") {
            surfaceLog = true;
        } else if (a == "--inventory") {
            inventoryLog = true;
        } else if (a == "--mouse") {
            mouseLog = true;
        } else if (a == "--mouse-zones") {
            mouseLog = mouseZones = true;
        } else if (a == "--displays") {
            displaysLog = true;
        } else if (a == "--fire-players") {
            firePlayersLog = true;
        } else if (a == "--score") {
            scoreLog = true;
        } else if (a == "--drc") {
            drcLog = true;
        } else if (a == "--drc-level") {
            ItemGive g;

            std::sscanf(value().c_str(), "%d,%u", &g.type, &g.frame);
            drcLevels.push_back(g);
        } else if (a == "--shortcut") {
            ItemGive g;
            std::sscanf(value().c_str(), "%d,%u", &g.type, &g.frame);
            shortcuts.push_back(g);
        } else if (a == "--macro-map") {
            macroMapLog = true;
        } else if (a == "--cctv") {
            cctvLog = true;
        } else if (a == "--workbench") {
            workbenchName = value();
        } else if (a == "--give-item") {
            ItemGive g;
            std::sscanf(value().c_str(), "%d,%d,%u,%d", &g.type, &g.count, &g.frame, &g.countMax);

            itemGives.push_back(g);
        } else if (a == "--render-params-blend") {
            renderParamsBlend = u32(std::strtoul(value().c_str(), nullptr, 0));
            renderParamsLog = true;
        } else if (a == "--render-params") {
            renderParamsLog = true;
        } else if (a == "--interact") {
            interact = true;
        } else if (a == "--reports") {
            reports = true;
        } else if (a == "--player-zombie") {
            playerZombieRows = true;
        } else if (a == "--hud") {
            hud = true;
        } else if (a == "--debug-text") {
            debugTextLog = true;
        } else if (a == "--rumble") {
            rumble = true;
        } else if (a == "--assist") {
            assist = true;
        } else if (a == "--cinematic-locks") {
            cinematicLog = true;
        } else if (a == "--torch") {
            torch = true;
        } else if (a == "--lights") {
            lights = true;
        } else if (a == "--torch-full") {
            torchFull = true;
        } else if (a == "--kit-triggers") {
            kitTriggers = true;
        } else if (a == "--check-aim-snap") {
            aimSnapGolden = value();
        } else if (a == "--crt-rand") {
            // The first N draws of the game thread's C runtime rand() the gamecode shares with the
            // engine (Gear/Math/CrtRand.h; tools/check_crt_rand.py), then exit
            const int count = std::atoi(value().c_str());
            for (int i = 0; i < count; i++) std::printf("crt-rand %d %d\n", i, Gear::crtRand().next());

            return 0;
        } else if (a == "--sound") {
            withSound = true;
        } else if (a == "--sound-keyed") {
            soundKeyed = withSound = true;
        } else if (a == "--sound-filters") {
            soundFilters = withSound = true;
        } else if (a == "--sound-mute") {
            soundMute = withSound = true;
        } else if (a == "--sound-wav") {
            soundWav = value();
            withSound = true;
        } else if (a == "--sound-probe") {
            const std::string arg = value();
            const size_t comma = arg.find(',');
            if (comma == std::string::npos || std::sscanf(arg.c_str() + comma + 1, "%f,%f,%f", &soundProbePosition.x,
                                                          &soundProbePosition.y, &soundProbePosition.z) != 3) {
                std::fprintf(stderr, "--sound-probe needs SET,x,y,z\n");
                return 2;
            }

            soundProbeSet = arg.substr(0, comma);
            withSound = true;
        } else if (a == "--sound-probe-every") {
            soundProbeEvery = std::max(1, std::atoi(value().c_str()));
        } else if (a == "--breath") {
            breath = withSound = true;
        } else if (a == "--switches") {
            switches = withSound = true;
        } else if (a == "--start") {
            if (std::sscanf(value().c_str(), "%f,%f,%f,%f", &startX, &startY, &startZ, &startYaw) != 4) {
                std::fprintf(stderr, "--start needs x,y,z,yawDeg\n");
                return 2;
            }

            haveStart = true;
        } else if (a == "--front-end-probe") {
            frontEndProbe = true;
        } else if (a == "--front-end-opening-probe") {
            frontEndProbe = frontEndOpeningProbe = true;
            frontEndFrames = 11400;
        } else if (a == "--front-end-options-probe") {
            frontEndProbe = true;
            frontEndOptionsProbe = true;
        } else if (a == "--front-end-remap-probe") {
            frontEndProbe = true;
            frontEndRemapProbe = true;
        } else if (a == "--front-end-idle-probe") {
            frontEndProbe = true;
            frontEndIdleProbe = true;
            frontEndFrames = 440;
        } else if (a == "--front-end-mouse-probe") {
            frontEndProbe = true;

            frontEndMouseProbe = true;
        } else if (a == "--front-end-skip-probe") {
            frontEndProbe = true;
            frontEndSkipProbe = true;
            frontEndFrames = 600;
        } else if (a == "--front-end-input") {
            frontEndProbe = true;
            frontEndInput = value();
        } else if (a == "--front-end-frames") {
            frontEndFrames = std::max(1, std::atoi(value().c_str()));
        } else if (a == "--front-end-view") {
            frontEndViewEvery = u32(std::max(1, std::atoi(value().c_str())));
        } else if (a == "--every") {
            every = std::max(1, std::atoi(value().c_str()));
        } else {
            worlds.push_back(u32(std::strtoul(a.c_str(), nullptr, 16)));
        }
    }

    // A continue is selected before the world load. The front end's continue path reads the
    // profile's saved WOG (0x101BE4F0, PlayerState.loadedWog) to choose that level state.
    if (continueSlot >= 0 && !bootState) {
        LyN::SaveGame::SaveImplementation files;
        std::vector<u8> payload;
        if (!files.read(("ZombiU_data_" + std::to_string(continueSlot)).c_str(), payload, 2)) {
            std::fprintf(stderr, "--continue: slot %d is missing or invalid\n", continueSlot);
            return 2;
        }

        try {
            const auto root = reflx::decodeNode(payload);
            const reflx::View profile({}, &root, {}, nullptr);
            bootState = profile.structField("player").structField("state").keyField("loadedWog").value_or(0);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "--continue: %s\n", e.what());
            return 2;
        }

        if (!bootState) {
            std::fprintf(stderr, "--continue: slot %d has no resume level\n", continueSlot);
            return 2;
        }

        worlds = LyN::World::worldsToLoad(lib, bootState);
    }

    // The level's collision objects, which the player's DYN walks on (--no-collision: none)
    LyN::K3D::Assets assets(lib);
    const LyN::K3D::Scene scene = LyN::K3D::buildScene(assets, worlds);
    LyN::CollisionObject::World collision = LyN::CollisionObject::buildWorld(lib, scene.collisionObjects);

    // Keep the borrowed sound interfaces alive through the session's object
    // teardown: Entity::puppetRelease (0x1025C270) stops sounds through
    // 0x10274490 / 0x10274FB0 while Objects::flush runs.
    std::unique_ptr<LyN::Sound::System> sound;
    std::unique_ptr<LyN::Sound::SoundWorld> soundWorld;
    Host::Tools::PlayerSession player(lib, noCollision ? nullptr : &collision, true);

    if (kitTriggers) return Host::Tools::kitTriggerCensus(lib, player);
    if (!aimSnapGolden.empty()) return Host::Tools::aimSnapCheck(player, aimSnapGolden);
    player.setDeterministicRun(true);
    player.setSectors(&scene.sectors);
    player.setLevelRenderParams(scene.renderParams);
    player.setLevelObjects(&scene.aiObjects, &scene.placedObjects, &scene.zoneObjects, &scene.autoEventObjects);
    player.loadNavigation(worlds);
    player.setLevelMotion(lib, scene.motionObjects);
    if (scriptMethods) {
        // What tools/level_scripts.py --methods --registered compares the data's calls with
        std::vector<std::string> lines;
        for (const auto& [classHash, methods] : player.objects().classes().methods())
            for (const auto& [methodHash, method] : methods)
                lines.push_back(Gear::format("script method %08X %08X %s", classHash, methodHash, method->name));
        std::sort(lines.begin(), lines.end());
        for (const std::string& line : lines) std::printf("%s\n", line.c_str());

        return 0;
    }

    if (scriptClasses) {
        // What tools/level_scripts.py --classes compares the data's AI classes with
        std::vector<std::string> lines;
        for (const auto& [classHash, name] : player.objects().classes().classNames())
            lines.push_back(Gear::format("script class %08X %s", classHash, name.c_str()));
        std::sort(lines.begin(), lines.end());
        for (const std::string& line : lines) std::printf("%s\n", line.c_str());

        return 0;
    }

    // --music alone plays the sounds without printing the gamecode's (their Material column reads a
    // switch by an owner's address, which a run can reuse)
    const bool soundStarts = withSound;

    // the starts waiting to be named (SA-035)
    std::vector<std::pair<LyN::Sound::System::InstanceId, std::string>> soundStartLines;
    withSound = withSound || musicLog;

    // --sound: the gamecode's sounds play in a sound system without a device (the torch's On / Off)
    if (withSound) {
        sound = std::make_unique<LyN::Sound::System>(lib, argv[1], false);
        sound->setPropagationInterfaces(&player.physics(), &player.navigation());
        player.setSound(sound.get());
    }

    // --fields: the level's sound world, whose binds the doors open and close
    if (fields || musicLog) {
        soundWorld = std::make_unique<LyN::Sound::SoundWorld>(*sound, scene);
        player.setSoundWorld(soundWorld.get());
    }

    // The loader commit keeps sound players for retained objects and stops the
    // dropped worlds' players (0x610FD0 -> 0x60EC90 -> 0x6311A0).
    player.setLevelChanged([&](const LyN::K3D::Scene& s, LyN::CollisionObject::World&) {
        if (!soundWorld) return;
        auto next = std::make_unique<LyN::Sound::SoundWorld>(*sound, s);
        next->takeRetainedFrom(*soundWorld);
        soundWorld = std::move(next);
        soundWorld->activate();
        player.setSoundWorld(soundWorld.get());
    });

    player.setLocalSecond(localSecond);
    if (critRoll) player.criticalRollForce(true);

    // getTimer from the engine's clock, so the movies' tweens repeat (docs/deviations.md T33)
    player.fireUseEngineClock(true);
    const f32 dt = 1.0f / fps;
    if (frontEndProbe) {
        // --front-end-input: the script's steps, one input a frame; it also logs the list's other
        // events and the menu pointer's draws (the STR glyph 0x10009A60 submits)
        std::vector<LyN::Input::Input> scripted;
        if (!frontEndInput.empty()) {
            try {
                for (const Host::Tools::InputStep& step : Host::Tools::loadInputScript(frontEndInput))
                    for (u32 i = 0; i < step.frames; ++i) scripted.push_back(step.input);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "--front-end-input: %s\n", e.what());
                return 2;
            }
        }

        const bool verbose = !frontEndInput.empty();
        player.setFireEventLog(
            [verbose](u32 fp, const std::string& name, const std::vector<std::string>& args, bool sent) {
                const bool extra = verbose && (name == "displayScrollEvent" || name == "displayKeymappingEvent" ||
                                               name == "displayTitleEvent" || name == "displayCreditsEvent" ||
                                               name == "displayLoadingScreenEvent" ||
                                               name == "displayControlsLayoutEvent" || name == "resetSoloMultiEvent");

                if (!extra && name != "displayStartScreenEvent" && name != "displaySoloMultiEvent" &&
                    name != "displaySoloMultiScrollbarEvent" && name != "displaySoloMultiGammaPicEvent" &&
                    name != "displaySaveScreenEvent" && name != "SetMainMenuPopupEvent")
                    return;
                std::printf("front hud %u %s %s", fp, name.c_str(), sent ? "sent" : "no movie");
                for (const auto& arg : args) std::printf(" |%s", arg.c_str());
                std::printf("\n");
            });
        player.startFrontEnd();
        i32 previous = player.flowState();
        bool openingDoorPlaced = false;
        u32 openingDoorFrame = 0;
        bool openingPadPlaced = false;
        u32 generatorFrame = 0;

        // CP02: three of the Safe House's lights the generator's events switch (CineEVT_M01_LumOff
        // and CineEVT_M01_GenOn's SCR tracks, OBJ_ControlRenderSet on their targets): an omni light,
        // a self-illuminated mesh and the ceiling's unlit mesh; their render bits as the scene's
        // light and visual visibility read them (wor::Objects::placements). (Keys: other levels have
        // objects of the same names.)
        const std::array<u32, 3> openingLights{0x68063D2D, 0x68063D35, 0x7DD15784};
        auto openingLightsRendered = [&] {
            std::array<i32, 3> on{-1, -1, -1};
            for (const LyN::K3D::ObjectPlacement& p : player.objects().placements())
                for (size_t i = 0; i < openingLights.size(); ++i)
                    if (p.objectKey == openingLights[i]) on[i] = p.lightsVisible ? 1 : 0;

            return on;
        };

        std::array<i32, 3> lightsBefore{-1, -1, -1}, lightsAfter{-1, -1, -1};
        bool skipVideoBefore = false, skipVideoClosed = false, skipPlayable = false;
        std::printf("front end frame 0 state %#x\n", previous);
        std::array<f32, 3> pointerShown{-1, -1, 0};

        // --front-end-input with --sound: the started sounds, to log when each ends (a stop's or its own)
        std::vector<std::pair<LyN::Sound::System::InstanceId, std::string>> soundsLive;
        std::vector<LyN::Sound::System::InstanceId> soundsUnnamed;  // the plays whose start (SA-035) has not come yet
        bool quitShown = false;

        for (u32 frame = 1; frame <= frontEndFrames; ++frame) {
            LyN::Input::Input input;
            if (frontEndOpeningProbe && !openingDoorPlaced && player.flowState() == 0x14 &&
                player.levelState() == 0xADD199BF) {
                Gear::Mat4 m = Gear::Mat4::identity();
                m.at(0, 0) = -1;
                m.at(1, 0) = 0;
                m.at(0, 1) = 0;
                m.at(1, 1) = -1;
                m.at(0, 3) = -21.87f;
                m.at(1, 3) = -37.3f;
                m.at(2, 3) = -40.1f;
                player.teleport(m);
                openingDoorPlaced = true;
                openingDoorFrame = frame;
                std::printf("front opening placed frame %u\n", frame);
            }

            if (frontEndOpeningProbe && openingDoorPlaced && frame == openingDoorFrame + 30) input.vk[0x45] = true;
            if (frontEndOpeningProbe && !openingPadPlaced && frame == 9999 && player.levelState() == 0xADD190F0) {
                Gear::Mat4 m = Gear::Mat4::identity();
                m.at(0, 0) = 1;
                m.at(1, 0) = 0;
                m.at(0, 1) = 0;
                m.at(1, 1) = 1;
                m.at(0, 3) = -77.06f;
                m.at(1, 3) = 6.9f;
                m.at(2, 3) = 57.92f;
                player.teleport(m);
                openingPadPlaced = true;
                std::printf("front pad placed frame %u\n", frame);
            }

            // The wake-up's activator locks the actions (0x10288D60) until about frame 10180
            if (frontEndOpeningProbe && openingPadPlaced && frame == 10200) input.vk[0x45] = true;

            // The generator (GPE_Generator's panel), once its objective (M01 o2) is active: placed in
            // front of it 30 frames later, E 30 frames after that
            if (frontEndOpeningProbe && generatorFrame && frame == generatorFrame) {
                Gear::Mat4 m = Gear::Mat4::identity();
                m.at(0, 0) = 0;
                m.at(1, 0) = 1;
                m.at(0, 1) = -1;
                m.at(1, 1) = 0;
                m.at(0, 3) = -94.6f;
                m.at(1, 3) = -7.3f;
                m.at(2, 3) = 57.92f;
                player.teleport(m);
                std::printf("front generator placed frame %u\n", frame);
            }

            if (frontEndOpeningProbe && generatorFrame && frame == generatorFrame + 30) input.vk[0x45] = true;

            // 0x1019F440: a Return key at the start screen.
            if (!scripted.empty()) {
                if (frame <= scripted.size()) input = scripted[frame - 1];
            } else if (frontEndMouseProbe) {
                input.vk[0x0D] = frame == 30;
                input.pointerX = .15f;
                input.pointerY = .40f;
                input.mouseX = frame == 50 ? 1.f : 0.f;
                input.mouseButtons = frame == 65 ? 1 : 0;
            } else if (frontEndRemapProbe) {
                // PC options -> keyboard -> remap -> replace Move Forward's
                // default W with P (0x101A8850 / 0x101B0950).
                input.vk[0x0D] = frame == 30 || frame == 65 || frame == 110 || frame == 160 || frame == 180;
                input.vk[0x28] = frame == 50 || frame == 80 || frame == 95 || frame == 130 || frame == 145;
                input.vk[0x50] = frame == 200;
                input.vk[0x1B] = frame == 215 || frame == 230;
            } else if (frontEndIdleProbe) {
                input.vk[0x0D] = frame == 30 || frame == 60;
            } else if (frontEndOptionsProbe) {
                // The menu's 0.7 s selection transition must finish before
                // the next page takes input (0x101ADD70, +0x220).
                input.vk[0x0D] = frame == 30 || frame == 65 || frame == 135;
                input.vk[0x28] =
                    frame == 50 || frame == 120 || frame == 124 || frame == 128 || frame == 190 || frame == 194;
                input.vk[0x27] = frame == 210;
                input.vk[0x1B] = frame == 230 || frame == 285;
            } else if (frontEndOpeningProbe) {
                input.vk[0x0D] = frame == 30 || frame == 60 || frame == 120 || frame == 160;
            } else if (frontEndSkipProbe) {
                input.vk[0x0D] = frame == 30 || frame == 60 || frame == 120 || frame == 160 || frame == 300;
            } else {
                input.vk[0x0D] =
                    frame == 30 || frame == 60 || (!Gear::switchGet("ZD_FRONT_HOLD") && (frame == 120 || frame == 160));
            }

            player.frontEndFrame(dt, input);
            if (verbose) {
                // The pointer's glyph (0x10009A60's STR_DisplayViewport_W): when it appears, moves or
                // goes (its entry, time 1e-5 s, expired in this frame's count and drawn once more)
                const LyN::Strings::Entry* glyph = nullptr;
                for (const LyN::Strings::Entry& e : LyN::Strings::system().entries())
                    if ((e.displayed || e.expiring) && e.text == u"/FFFFFFFF/+") glyph = &e;
                const std::array<f32, 3> at = glyph ? glyph->position : std::array<f32, 3>{-1, -1, 0};
                if (at != pointerShown) {
                    if (glyph)
                        std::printf("front pointer frame %u at %.3f %.3f\n", frame, at[0], at[1]);
                    else
                        std::printf("front pointer frame %u hidden\n", frame);
                    pointerShown = at;
                }
            }

            if (frontEndSkipProbe && (frame == 299 || frame == 300 || frame == 400)) {
                const size_t videos = player.eventVideoFrames().size();
                const i32 flow = player.flowState();
                const i32 behaviour = player.state().behaviour;

                std::printf("front skip frame %u state %#x videos %zu behaviour %#x\n", frame, flow, videos, behaviour);
                if (frame == 299) skipVideoBefore = videos == 1 && flow == 0xE;
                if (frame == 300) skipVideoClosed = videos == 0;
                if (frame == 400) skipPlayable = videos == 0 && flow == 0x14 && behaviour != 0;
            }

            if (frontEndOpeningProbe && (frame == 9999 || frame == 10201 || frame == 10700)) {
                const DrcInfo drc = player.drc();
                const InventoryInfo inv = player.inventory();
                std::printf("front pad frame %u drc level %d prepper %d inventory %d\n", frame, drc.level,
                            drc.prepperPad, inv.itemCount);
                for (i32 i = 0; i < inv.itemCount; ++i) std::printf("front item %d %d\n", i, inv.items[i].type);
            }

            if (frontEndOpeningProbe)
                for (const FlowEvent& e : player.flowEvents()) {
                    if (e.kind == FlowEvent::kMission || e.kind == FlowEvent::kSequence || e.kind == FlowEvent::kNote ||
                        e.kind == FlowEvent::kDialog)
                        std::printf("front opening frame %u event %d %d %d %d %s\n", frame, e.kind, e.a, e.b, e.c,
                                    e.text);
                    if (e.kind == FlowEvent::kMission && e.a == 1 && e.b == 2 && e.c == 1 && !generatorFrame)
                        generatorFrame = frame + 30;
                }
            if (frontEndOpeningProbe && player.levelState() == 0xADD190F0 &&
                (frame == 10199 ||
                 (generatorFrame && (frame == generatorFrame - 1 || frame == generatorFrame + 600)))) {
                const std::array<i32, 3> on = openingLightsRendered();
                std::printf("front lights frame %u", frame);
                for (size_t i = 0; i < openingLights.size(); ++i)
                    std::printf(" %s %d", lib.nameOf(openingLights[i]).c_str(), on[i]);
                std::printf("\n");
                if (frame == generatorFrame - 1) lightsBefore = on;
                if (frame == generatorFrame + 600) lightsAfter = on;
            }

            if (frontEndViewEvery && frame % frontEndViewEvery == 0) {
                // The window's view (cam::windowView) as the views manager left it: whether a camera
                // owns it, its position and sight
                const i32 w = LyN::Camera::windowView();
                if (const LyN::Camera::View* view = LyN::Camera::view(u32(w)))
                    std::printf("front view frame %u view %d camera %d position %.3f %.3f %.3f sight %.3f %.3f %.3f\n",
                                frame, w, int(view->hasCamera), view->matrix.at(0, 3), view->matrix.at(1, 3),
                                view->matrix.at(2, 3), view->matrix.at(0, 1), view->matrix.at(1, 1),
                                view->matrix.at(2, 1));
                else
                    std::printf("front view frame %u view %d none\n", frame, w);
            }

            if (frontEndIdleProbe && (frame == 260 || frame == 320 || frame == 380 || frame == 440)) {
                if (const LyN::Camera::View* view = LyN::Camera::view(0))
                    std::printf("front idle camera frame %u position %.4f %.4f %.4f sight %.4f %.4f %.4f\n", frame,
                                view->matrix.at(0, 3), view->matrix.at(1, 3), view->matrix.at(2, 3),
                                view->matrix.at(0, 1), view->matrix.at(1, 1), view->matrix.at(2, 1));
            }

            if (sound) {
                for (LyN::Sound::System::InstanceId id : player.takeStartedSounds()) soundsUnnamed.push_back(id);
                sound->update(dt);

                // (a deferred play is named once its start came, after its update and its delay)
                for (auto it = soundsUnnamed.begin(); it != soundsUnnamed.end();) {
                    if (sound->pending(*it)) {
                        ++it;
                        continue;
                    }

                    const std::string what = sound->describe(*it);
                    if (!what.empty() || sound->playing(*it)) {
                        std::printf("front sound frame %u %s\n", frame, what.c_str());
                        if (verbose) soundsLive.emplace_back(*it, what.substr(0, what.find(' ')));
                    }

                    it = soundsUnnamed.erase(it);
                }

                for (auto it = soundsLive.begin(); it != soundsLive.end();) {
                    if (sound->playing(it->first)) {
                        ++it;
                        continue;
                    }

                    std::printf("front sound frame %u ends %s\n", frame, it->second.c_str());
                    it = soundsLive.erase(it);
                }

                std::vector<f32> pcm(u32(std::lround(f32(sound->outputRate()) * dt)) * 2);
                sound->render(pcm.data(), u32(pcm.size() / 2));
            }

            if (verbose && player.quitRequested() && !quitShown) {  // the display's quit (vt+0x48)
                std::printf("front quit frame %u\n", frame);
                quitShown = true;
            }

            const i32 state = player.flowState();
            if (state != previous) {
                std::printf("front end frame %u state %#x level %08X fire0 %zu fire1 %zu\n", frame, state,
                            player.levelState(), player.fireDrawn(0).size(), player.fireDrawn(1).size());
                previous = state;
            }
        }

        if (frontEndOpeningProbe) {
            const DrcInfo drc = player.drc();
            if (player.levelState() != 0xADD190F0 || drc.level != 2 || !drc.prepperPad) {
                std::fprintf(stderr, "front opening: M00-to-M01 / Prepper Pad check failed (level %08X, Pad %d/%d)\n",
                             player.levelState(), drc.level, drc.prepperPad);
                return 1;
            }

            // Dark until the generator (the lights off, the unlit ceiling shown), lit after it
            if (lightsBefore != std::array<i32, 3>{0, 0, 1} || lightsAfter != std::array<i32, 3>{1, 1, 0}) {
                std::fprintf(stderr, "front opening: the Safe House's generator lighting check failed\n");
                return 1;
            }
        }

        if (frontEndSkipProbe && !(skipVideoBefore && skipVideoClosed && skipPlayable)) {
            std::fprintf(stderr, "front skip: video closure or playable-state check failed\n");
            return 1;
        }

        return 0;
    }

    u32 hudFrame = 0;  // the frame being run (0: the start)
    if (rumble)
        player.setPadRumbleOutput([&](i32 pad, u16 low, u16 high, u32 ms) {
            std::printf("%6u %7.3f rumble pad %d low %u high %u duration_ms %u\n", hudFrame, hudFrame * dt, pad, low,
                        high, ms);
        });

    // The GamePad's movies (FIRe's players 1, 2, 5 and 7: the applications' screens, docs/formats/
    // fire.md 3): an event repeated as that event was last sent to the same player isn't printed
    // again (the inventory's screen sends setSlotPositionEvent and displayItemInfoEvent every frame)
    auto gamePadMovie = [](u32 fp) { return fp == 1 || fp == 2 || fp == 5 || fp == 7; };
    std::map<std::string, std::string> gamePadLast;
    if (hud)
        player.setFireEventLog([&](u32 fp, const std::string& name, const std::vector<std::string>& args, bool sent) {
            std::string list;
            for (const std::string& x : args) list += (list.empty() ? "\"" : ", \"") + x + "\"";
            if (gamePadMovie(fp)) {
                const std::string key = std::to_string(fp) + " " + name;
                auto it = gamePadLast.find(key);
                if (it != gamePadLast.end() && it->second == list) return;
                gamePadLast[key] = list;
            }

            std::printf("%6u %7.3f hud %u %s(%s)%s\n", hudFrame, hudFrame * dt, fp, name.c_str(), list.c_str(),
                        sent ? "" : " no movie");
        });

    // --hud: the movie elements' properties the gamecode sets, each when its value (or whether FIRe
    // took it) changes ("frame time hud player element.property = value", "refused" when it didn't)
    std::map<std::string, std::string> elementLast;
    if (hud)
        player.setFireElementLog(
            [&](u32 fp, const std::string& el, const std::string& prop, const std::string& value, bool taken) {
                const std::string key = std::to_string(fp) + " " + el + " " + prop;
                const std::string v = value + (taken ? "" : " refused");
                auto it = elementLast.find(key);

                if (it != elementLast.end() && it->second == v) return;
                elementLast[key] = v;
                std::printf("%6u %7.3f hud %u %s.%s = %s\n", hudFrame, hudFrame * dt, fp, el.c_str(), prop.c_str(),
                            v.c_str());
            });

    // The logs off before their maps go: the session's teardown frees the gamecode's HUD elements,
    // whose removal hides their clips (fire::Interface::movieElementRemove) through the log
    struct FireLogsOff {
        Host::Tools::PlayerSession& session;
        ~FireLogsOff() {
            session.setFireEventLog({});
            session.setFireElementLog({});
        }
    } fireLogsOff{player};

    // --flow: the game flow's states and events as they happen; --seq: the sequencers' sequences as they
    // complete (each the sequencer's object and the sequence's index; -1: all of them, rearmed with m_Reinit)
    auto flowText = [&](const FlowEvent& e) -> std::string {
        switch (e.kind) {
            case FlowEvent::kEnter:
                return flowLog ? Gear::format("flow enter %#x (event %#x)", e.a, e.b) : "";
            case FlowEvent::kExit:
                return flowLog ? Gear::format("flow exit %#x (event %#x)", e.a, e.b) : "";
            case FlowEvent::kEvent:
                return flowLog ? Gear::format("flow event %#x %s", e.a, e.b ? "dispatched" : "posted") : "";
            case FlowEvent::kNote:
                return flowLog ? Gear::format("flow %s", e.text) : "";
            case FlowEvent::kMission: {
                if (!missionLog) return "";
                static const char* const kWhat[] = {"?",     "activated", "validated", "validated in silence",
                                                    "reset", "completed"};
                const char* what = kWhat[e.c >= 1 && e.c <= 5 ? e.c : 0];
                if (e.b == 0) return Gear::format("mission %d %s", e.a, what);
                return Gear::format("mission %d objective %d %s", e.a, e.b, what);
            }
            case FlowEvent::kBanner:
                return missionLog ? Gear::format("banner %s", e.text) : "";
            case FlowEvent::kLoading: {
                if (!flowLog) return "";
                const std::string state = lib.nameOf(u32(e.c));
                if (e.a == 2) return Gear::format("loading %s loaded", state.c_str());
                const std::string name =
                    e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
                return Gear::format("loading %s %s %s", name.c_str(), e.a ? "asks for" : "drops", state.c_str());
            }
            case FlowEvent::kDialog: {
                if (!dialogLog) return "";
                const std::string line = lib.nameOf(u32(e.c));
                switch (e.a) {
                    case 1:
                        return Gear::format("dialog %s plays (priority %d): %s", line.c_str(), e.b, e.text);
                    case 2:
                        return Gear::format("dialog rank %d refused (priority %d)", e.c, e.b);
                    case 0:
                        return Gear::format("dialog %s over", line.c_str());
                    case 3:
                        return Gear::format("subtitle shown: %s", e.text);
                    case 4:
                        return "subtitle hidden";
                    case 5:
                        return Gear::format("dialog %s plays direct: %s", line.c_str(), e.text);
                    case 6:
                        return Gear::format("dialog rank %d skipped once", e.c);
                    default:
                        return "";
                }
            }
            case FlowEvent::kHorde: {
                if (!seqLog) return "";
                const std::string name =
                    e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
                switch (e.c) {
                    case 1:
                        return Gear::format("horde %s wave %d runs", name.c_str(), e.a);
                    case 2:
                        if (!e.text[0])
                            return Gear::format("horde %s wave %d enemy %d: the spawner made none", name.c_str(), e.a,
                                                e.b);
                        return Gear::format("horde %s wave %d enemy %d spawns at %s", name.c_str(), e.a, e.b, e.text);
                    case 3:
                        return Gear::format("horde %s wave %d finished", name.c_str(), e.a);
                    case 4:
                        return Gear::format("horde %s over, switched off", name.c_str());
                    case 5:
                        return Gear::format("horde %s over, its waves again", name.c_str());
                    default:
                        return "";
                }
            }
            case FlowEvent::kScanner: {
                if (!scannerLog) return "";
                const std::string name =
                    e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
                switch (e.a) {
                    case 1:
                        return "scanner opened";
                    case 2:
                        return "scanner closed";
                    case 3:
                        return Gear::format("scanner focus %s (type %#x, state %d)", name.c_str(), e.b, e.c);
                    case 4:
                        return Gear::format("scanner %s (type %#x) state %d", name.c_str(), e.b, e.c);
                    case 5:
                        return Gear::format("scanner %s hack armed", name.c_str());
                    case 6:
                        return Gear::format("scanner %s hacked", name.c_str());
                    case 7:
                        return Gear::format("scanner %s lit green (%s)", name.c_str(), e.b ? "analysed" : "opening");
                    case 8:
                        return Gear::format("zombie %s carries the virucide (%s)", name.c_str(),
                                            e.b ? "its policy" : "the roll");
                    case 12:
                        return Gear::format("scanner marker on the TV %s: %s", e.b ? "on" : "off", name.c_str());
                    // --scanner-channels: the Virucide channels of a zombie from the enemy manager's alive (0), dead (1)
                    // or cadaver (2) list, lit by the opening (11), cleared (9) or left lit (10) by the closing
                    case 9:
                    case 10:
                    case 11: {
                        if (!scannerChannels) return "";
                        static const char* lists[] = {"alive", "dead", "cadaver"};
                        const char* what = e.a == 11  ? "lit by the opening"
                                           : e.a == 9 ? "cleared by the close"
                                                      : "left lit by the close";
                        return Gear::format("scanner virucide %s: %s (%s list)", name.c_str(), what,
                                            lists[e.b < 0 || e.b > 2 ? 0 : e.b]);
                    }
                    default:
                        return "";
                }
            }
            case FlowEvent::kMinimap: {
                if (!minimapLog) return "";
                const std::string name =
                    e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
                static const char* lists[] = {"objectives", "dangers", "area texts", "sonar"};
                switch (e.a) {
                    case 1:
                        return Gear::format("minimap floor %d added: %s", e.b, name.c_str());
                    case 2:
                        return Gear::format("minimap floor %d out: %s", e.b, name.c_str());
                    case 3:
                        return Gear::format("minimap the player's floor %d (index %d): %s", e.b, e.c, name.c_str());
                    case 4:
                        return Gear::format("minimap %s %s", name.c_str(), e.b ? "rendered" : "hidden");
                    case 5:
                        return Gear::format("minimap %s %s the %s", name.c_str(), e.c ? "on" : "off",
                                            e.b >= 0 && e.b < 4 ? lists[e.b] : "?");
                    case 6:
                        return Gear::format("minimap marker %s kind 0x%X %s", name.c_str(), e.b, e.c ? "on" : "off");
                    case 7:
                        return Gear::format("minimap sonar %s (cycle %d)", e.c ? "start" : "end", e.b);
                    case 8:
                        return Gear::format("minimap sonar dot %s frame 0x%X", name.c_str(), e.b);
                    case 9:
                        return Gear::format("minimap sonar sound %d", e.b);
                    case 11:
                        return e.c < 0
                                   ? Gear::format("minimap floors' indicator reset (%d IDs)", e.b)
                                   : Gear::format("minimap floors' indicator: %d IDs, the player's rank %d", e.b, e.c);
                    case 12:
                        return Gear::format("minimap exit %d: %s", e.b, name.c_str());
                    case 13:
                        return Gear::format("minimap %s", e.b ? "visible" : "hidden");
                    case 14:
                        return Gear::format("minimap objective %s %s by the lost items", name.c_str(),
                                            e.b ? "hidden" : "shown again");
                    default:
                        return "";
                }
            }
            case FlowEvent::kDrop: {
                if (!dropLog) return "";
                const std::string name =
                    e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
                switch (e.a) {
                    case 1:
                        return Gear::format("drop %s registered%s", name.c_str(), e.b ? " (special)" : "");
                    case 2:
                        return Gear::format("drop need %d for %d zombies", e.b, e.c);
                    case 3:
                        return Gear::format("drop %s gets %d:%d", name.c_str(), e.b, e.c);
                    default:
                        return "";
                }
            }
            case FlowEvent::kRessource: {
                if (!ressLog) return "";
                const std::string name =
                    e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
                switch (e.a) {
                    case 1:
                        return Gear::format("ressources dealt: %d lost weapons, %d items", e.b, e.c);
                    case 2:
                        return Gear::format("ressources dealt without the chest: %d items", e.c);
                    case 3:
                        return Gear::format("ressources %d:%d taken", e.b, e.c);
                    case 4:
                        return Gear::format("ressources area %d scanned", e.b);
                    case 5:
                        return Gear::format("ressources %s gets weapon %d", name.c_str(), e.b);
                    case 6:
                        return Gear::format("ressources %s gets %d:%d", name.c_str(), e.b, e.c);
                    default:
                        return "";
                }
            }
            case FlowEvent::kSequence: {
                if (!seqLog) return "";
                const std::string name =
                    e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
                if (e.a < 0) return Gear::format("seq %s all %s", name.c_str(), e.b ? "complete, rearmed" : "complete");
                return Gear::format("seq %s %d complete", name.c_str(), e.a);
            }
            case FlowEvent::kMusic: {
                if (!musicLog) return "";
                const std::string name =
                    e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
                switch (e.c) {
                    case 0:
                        return Gear::format("music %d priority %d refused", e.a, e.b);
                    case 1:
                        return Gear::format("music %d priority %d started", e.a, e.b);
                    case 2:
                        return Gear::format("music stop: %d (priority %d) to the silence", e.a, e.b);
                    case 3:
                        return Gear::format("music stop refused: %d (priority %d)", e.a, e.b);
                    case 4:
                        return Gear::format("music player %s: start tests passed (music %d, delay %.3f s)",
                                            name.c_str(), e.a, e.b * 0.001);
                    case 5:
                        return Gear::format("music player %s asks for music %d priority %d", name.c_str(), e.a, e.b);
                    case 6:
                        return Gear::format("music player %s: stop tests passed (music %d)", name.c_str(), e.a);
                    default:
                        return "";
                }
            }
            default:
                return "";
        }
    };

    // --music: the music (Mng_Music.obj's SNL modifier) after the frame's sound update: a line when its
    // state, its entries or its instances change (each entry by its name, the music id, and its set),
    // and on the rows each of its sounds' voices (set, bus, level with its fade, snapshot weights)
    struct MusicSeen {
        i32 state = -1, current = -2, next = -2;
        LyN::Sound::System::InstanceId currSound = 0, nextSound = 0, xtraSound = 0;
    } musicSeen;

    auto musicCheck = [&](u32 frame, bool row) {
        const LyN::Sound::SnlModifier* m = player.music();
        if (!m || !sound) return;
        const LyN::Sound::SnlLink* link = m->link();
        auto entry = [&](i32 idx) -> std::string {
            if (!link || idx < 0 || size_t(idx) >= link->entries.size()) return "-";
            const LyN::Sound::SnlLink::Entry& e = link->entries[size_t(idx)];
            return Gear::format("%u (%s%s%s)", e.name, e.sound ? lib.nameOf(e.sound).c_str() : "hole",
                                e.mix ? " + " : "", e.mix ? lib.nameOf(e.mix).c_str() : "");
        };
        const MusicSeen now{m->state(),        m->currentEntry(), m->nextEntry(),
                            m->currentSound(), m->nextSound(),    m->xtraSound()};
        if (now.state != musicSeen.state || now.current != musicSeen.current || now.next != musicSeen.next ||
            now.currSound != musicSeen.currSound || now.nextSound != musicSeen.nextSound ||
            now.xtraSound != musicSeen.xtraSound) {
            std::printf("%6u %7.3f music state %d current %s next %s clock %.3f sounds %u %u stinger %u\n", frame,
                        frame * dt, now.state, entry(now.current).c_str(), entry(now.next).c_str(), m->clock(),
                        now.currSound, now.nextSound, now.xtraSound);
            musicSeen = now;
        }

        if (!row) return;
        for (const auto& [what, id] : {std::pair<const char*, LyN::Sound::System::InstanceId>{"current", now.currSound},
                                       {"next", now.nextSound},
                                       {"stinger", now.xtraSound}}) {
            if (!id) continue;
            for (const auto& v : sound->voices(id)) {
                if (v.snapshot)
                    std::printf("%6u %7.3f music %s snapshot %s weight %.3f\n", frame, frame * dt, what,
                                lib.nameOf(v.setKey).c_str(), v.weight);
                else
                    std::printf("%6u %7.3f music %s voice %s bus %u level %d mB\n", frame, frame * dt, what,
                                lib.nameOf(v.setKey).c_str(), v.bus, v.level);
            }
        }
    };

    // (the play's frames numbered from 0)
    // (a music line the previous frame printed too isn't printed again: a persistent player asks for
    // its music every frame)
    std::set<std::string> musicLines, musicLinesBefore;
    auto musicRepeat = [&](const FlowEvent& e, const std::string& t) {
        if (e.kind != FlowEvent::kMusic) return false;
        musicLines.insert(t);
        return musicLinesBefore.count(t) != 0;
    };

    auto musicFrameEnd = [&] {
        musicLinesBefore = std::move(musicLines);
        musicLines.clear();
    };

    auto printFlow = [&](i32 frame) {
        if (!flowLog && !seqLog && !missionLog && !dialogLog && !scannerLog && !musicLog && !minimapLog && !dropLog &&
            !ressLog)
            return;
        for (const FlowEvent& e : player.flowEvents()) {
            const std::string t = flowText(e);
            if (!t.empty() && !musicRepeat(e, t)) std::printf("%6d %s\n", frame, t.c_str());
        }

        musicFrameEnd();
    };

    // The level state the boot loaded (a world list: its first world, [I] the boot's .wol)
    player.setLevelState(bootState ? bootState : (worlds.empty() ? 0 : worlds.front()), worlds);
    std::optional<Gear::Mat4> start;
    if (haveStart) {
        // --start: the feet at the point, the sight (Y) at the yaw, Z up (the test switch: the game
        // flow's start places the player there)
        const f32 c = std::cos(startYaw * 0.017453292f), sn = std::sin(startYaw * 0.017453292f);
        Gear::Mat4 m = Gear::Mat4::identity();
        const Gear::Vec3 axes[3] = {{sn, -c, 0}, {c, sn, 0}, {0, 0, 1}};

        for (int col = 0; col < 3; col++) {
            m.at(0, col) = axes[col].x;
            m.at(1, col) = axes[col].y;
            m.at(2, col) = axes[col].z;
        }

        m.at(0, 3) = startX;
        m.at(1, 3) = startY;
        m.at(2, 3) = startZ;
        start = m;
    }

    // The session: the direct start, loading, the set-up, the start, until play (the player at the
    // level manager's spawn, the state's MapOverwriter_PlayerStart, or --start's)
    // (the session's start's frames numbered from the boot: B0 its init, B1... its frames)
    auto printBoot = [&](u32 frame) {
        if (!flowLog && !seqLog && !missionLog && !dialogLog && !scannerLog && !musicLog && !minimapLog && !dropLog &&
            !ressLog)
            return;
        for (const FlowEvent& e : player.flowEvents()) {
            const std::string t = flowText(e);
            if (!t.empty() && !musicRepeat(e, t)) std::printf("    B%u %s\n", frame, t.c_str());
        }

        musicFrameEnd();
    };

    // The direct-start fixture (docs/engine.md, Direct starts)
    const bool pastOpening = !opening && continueSlot < 0;
    if (pastOpening) player.openingDoneSet();
    if (pastOpening && generator) player.generatorDoneSet();
    if (pastOpening)
        for (const auto& [map, name, sequence] : sequencersDone) player.sequencerDoneSet(map, name, sequence);
    if (continueSlot >= 0) player.saveContinueSet(u32(continueSlot));
    player.startSession(start ? &*start : nullptr);
    if (continueSlot >= 0 && player.saveContinueSucceeded()) {
        std::printf("save: continued slot %d\n", continueSlot);
    }

    // --subtitles: the option as the options menu's item 7 sets it (a test switch)
    if (subtitles && !player.subtitlesShow(true)) std::fprintf(stderr, "--subtitles: no universe\n");

    // --profile: the save's state the spawn loads into the inventory
    if (!profile.empty() && !player.inventoryProfile(lib, profile)) {
        std::fprintf(stderr, "--profile: %s isn't rebirth or new\n", profile.c_str());
        return 2;
    }

    if (survival) player.testSurvivalSet(true);
    if (chicken) player.testChickenSet(true);

    // Again after the profile fixtures, which make the new profile again
    if (pastOpening) player.openingDone();

    // The profile's difficulty is printed when it isn't Normal (--chicken, a continued Chicken game)
    if (bool easy = false, survivor = false; player.difficultyGet(&easy, &survivor) && easy)
        std::printf("save: difficulty Chicken (easyMode)\n");

    // --zplace: the spawners moved before the session's first frame (a test switch)
    for (const ZPlace& zp : zplaces)
        std::printf("zplace %s at %.3f,%.3f,%.3f yaw %.1f: %d spawner(s)\n", zp.name.c_str(), zp.pos.x, zp.pos.y,
                    zp.pos.z, zp.yaw, player.spawnerPlace(lib, zp.name, zp.pos, zp.yaw));

    // --zevolved: the spawners' next zombie evolved, and --zapply: the spawners started as a script would,
    // before the session's first frame (test switches)
    for (const std::string& name : zevolved)
        std::printf("zevolved %s: %d spawner(s)\n", name.c_str(), player.spawnerEvolved(lib, name));
    for (const ZRoam& zr : zroams)
        std::printf("zroam %s %.2f: %d spawner(s)\n", zr.name.c_str(), double(zr.radius),
                    player.spawnerRoamingRadius(lib, zr.name, zr.radius));
    for (const ZItem& zi : zitems)
        std::printf("zitem %s %d x%d: %d spawner(s)\n", zi.name.c_str(), zi.type, zi.count,
                    player.spawnerItem(lib, zi.name, zi.type, zi.count));
    for (const std::string& name : zapplies)
        std::printf("zapply %s: %d spawner(s)\n", name.c_str(), player.spawnerApply(lib, name));

    // --drc: a line whenever the GamePad applications' manager's state changes
    std::string drcLast;

    // --score: a line whenever the game player 0's score, kills, deaths or weapon kills change
    std::string scoreLast;
    auto scoreCheck = [&](u32 frame) {
        if (!scoreLog) return;
        const PlayerScore p = player.score();
        std::string line = "none";
        if (p.present)
            line = Gear::format("score %u kills %u deaths %u xp %d %d %d %d %d %d", p.score, p.kills, p.deaths, p.xp[0],
                                p.xp[1], p.xp[2], p.xp[3], p.xp[4], p.xp[5]);
        if (line == scoreLast) return;
        scoreLast = line;
        std::printf("%6u %7.3f player %s\n", frame, frame * dt, line.c_str());
    };

    auto drcCheck = [&](u32 frame) {
        if (!drcLog) return;
        const DrcInfo d = player.drc();
        std::string line = "none";
        if (d.present) {
            line = Gear::format(
                "ready %d current %d level %d set %d display %d backpack %d pad %d 0x43 %d events %X | quest",
                int(d.ready), d.current, d.level, d.actionSet, int(d.display), int(d.backpack), int(d.prepperPad),
                int(d.searching), d.events);
            for (int i = 0; i < 19; i++)
                if (d.quest[i].type != -1) line += Gear::format(" %d:%d/%d", i, d.quest[i].type, d.quest[i].count);
        }

        // The GamePad tutorials' states (+0x6C4..+0x6D4), when any isn't 0
        if (d.present && (d.tutorials[0] | d.tutorials[1] | d.tutorials[2] | d.tutorials[3] | d.tutorials[4]))
            line += Gear::format(" | tutorials %d %d %d %d %d", d.tutorials[0], d.tutorials[1], d.tutorials[2],
                                 d.tutorials[3], d.tutorials[4]);
        if (d.pickingPin >= 0)
            line += Gear::format(" | lockpick pin %d goal %.5f angle %.5f tol %.5f blend %.3f", d.pickingPin,
                                 d.pickingGoal, d.pickingAngle, d.pickingTolerance, d.pickingBlend);
        if (d.keypadDigits >= 0)
            line += Gear::format(" | keypad digits %d accepted %d", d.keypadDigits, int(d.keypadAccepted));
        if (line == drcLast) return;
        drcLast = line;
        std::printf("%6u %7.3f drc %s\n", frame, frame * dt, line.c_str());
    };

    // --cctv: a line whenever the CCTV application's (27) state changes: open, filter, ward, row, popup, and
    // the pictos' frames (all, guns, ammunition, supplies, Letters of Dee; 1 lit, 2 off)
    std::string cctvLast;
    auto cctvCheck = [&](u32 frame) {
        if (!cctvLog) return;
        const CctvInfo c = player.cctv();
        const std::string line =
            !c.present
                ? std::string("none")
                : Gear::format("on %d letters %d | filter %d ward %d row %d popup %d | pictos %d %d %d %d %d",
                               int(c.on), int(c.lettersUnlocked), c.category, c.ward, c.row, c.popup, c.pictoFrames[0],
                               c.pictoFrames[1], c.pictoFrames[2], c.pictoFrames[3], c.pictoFrames[4]);

        if (line == cctvLast) return;
        cctvLast = line;
        std::printf("%6u %7.3f cctv %s\n", frame, frame * dt, line.c_str());
    };

    // --macro-map: a line whenever the GamePad's macro map's state changes
    std::string macroMapLast;
    auto macroMapCheck = [&](u32 frame) {
        if (!macroMapLog) return;
        const MacroMapInfo m = player.macroMap();
        const std::string line =
            !m.present ? std::string("none")
                       : Gear::format("travel %d quick %d travelling %d popup %d choice %d | place %d sel %d dest %d | "
                                      "visited %05X sewers %05X shelters %05X shelter %d | scroll %.1f %.1f",
                                      int(m.travel), int(m.quickView), int(m.travelling), int(m.popup), m.popupChoice,
                                      m.currentPlace, m.selection, m.destination, m.visited, m.sewers, m.shelters,
                                      m.shelter, m.scrollX, m.scrollY);

        if (line == macroMapLast) return;
        macroMapLast = line;
        std::printf("%6u %7.3f macro map %s\n", frame, frame * dt, line.c_str());
    };

    // --workbench: a line whenever the workbench's state changes
    std::string workbenchLast;
    const u32 workbenchKey = workbenchName.empty() ? 0 : lib.keyByName(workbenchName + ".obj");
    auto workbenchCheck = [&](u32 frame) {
        if (workbenchName.empty()) return;
        const WorkbenchInfo w = player.workbench(workbenchKey);
        std::string line =
            Gear::format("bench %d on %d ended %d prompt %d | app %d on %d close %d cur %d kit %d popup %d "
                         "choice %d strip %d | weapons",
                         int(w.bench), int(w.benchOn), int(w.benchEnded), int(w.prompt), int(w.present), int(w.on),
                         int(w.closeAsked), w.current, w.kitSelected, int(w.popup), w.popupChoice, w.carousel);

        for (i32 i = 0; i < w.weapons; i++)
            line += Gear::format(" %d:%d%d%d%d", w.weapon[i].type, w.weapon[i].states[0], w.weapon[i].states[1],
                                 w.weapon[i].states[2], w.weapon[i].states[3]);
        line += " | kits";
        for (i32 i = 0; i < w.kits; i++)
            line +=
                Gear::format(" %d:%X %d %d", w.kit[i].index, w.kit[i].type, w.kit[i].count, int(w.kit[i].available));
        line += Gear::format(" | hand %d perks %02X damage %.1f timer %.3f angles %.2f %.2f capacity %d clip %d",
                             w.handType, w.handPerks, w.handDamage, w.handTimer, w.handAngleIdle, w.handAngleMove,
                             w.handCapacity, w.handClip);
        if (line == workbenchLast) return;
        workbenchLast = line;
        std::printf("%6u %7.3f workbench %s\n", frame, frame * dt, line.c_str());
    };

    // --mouse: a line whenever the keyboard input's mouse hold (+0x428), the cursor's recentring
    // (0x10004500 this frame: the host's capture), the controller's touch and pointer, or the
    // inventory screen's selection, dragged entry, trash and quick slots change (--mouse-zones adds the
    // touch zones in use)
    std::string mouseLast;
    auto mouseCheck = [&](u32 frame) {
        if (!mouseLog) return;
        const DrcInfo d = player.drc();
        std::string line = Gear::format(
            "held %d centred %d touch %X down %d at %.3f %.3f pointer %d | sel %d drag %d%s trash %d hk %d %d %d %d",
            int(d.mouseHeld), int(player.cursorCentredTake()), d.touchFlags, int(d.touchDown), d.touchX, d.touchY,
            int(d.pointerShown), d.selection, d.dragged, d.draggedLoot ? "L" : "", int(d.trashShown), d.hotkeys[0],
            d.hotkeys[1], d.hotkeys[2], d.hotkeys[3]);

        // --mouse-zones: of 128 (all taken: no UI answers)
        if (mouseZones) line += Gear::format(" | zones %u", d.zonesUsed);
        if (line == mouseLast) return;
        mouseLast = line;
        std::printf("%6u %7.3f mouse %s\n", frame, frame * dt, line.c_str());
    };

    // --displays: a line whenever the views the TV shows change (0x63BD40: a view without flag 0x80
    // makes a display entry, one with 0x800 or 0x1000 renders to the GamePad's buffer): each shown
    // view's index, rectangle and whether it has a camera
    std::string displaysLast;
    auto displaysCheck = [&](u32 frame) {
        if (!displaysLog) return;
        std::string line;
        for (u32 v = 0; v < 4; v++) {
            const LyN::Camera::View* view = LyN::Camera::view(v);
            if (!view || (view->flags & 0x80) || (view->flags & 0x1800)) continue;
            line += Gear::format(" %u (%.4f %.4f %.4f %.4f) camera %d", v, view->rect[0], view->rect[1], view->rect[2],
                                 view->rect[3], int(view->hasCamera));
        }

        if (line == displaysLast) return;
        displaysLast = line;
        std::printf("%6u %7.3f displays%s\n", frame, frame * dt, line.c_str());
    };

    u32 cinematicLogLast = ~0u;  // --cinematic-locks

    // --fire-players: a line whenever FIRe's drawn players change
    u32 firePlayersLast = ~0u;
    auto firePlayersCheck = [&](u32 frame) {
        if (!firePlayersLog) return;
        const u32 mask = player.fireDrawnMask();
        if (mask == firePlayersLast) return;
        firePlayersLast = mask;
        std::printf("%6u %7.3f fire players %03X\n", frame, frame * dt, mask);
    };

    // --inventory: a line whenever the inventory changes
    std::string inventoryLast;
    auto inventoryCheck = [&](u32 frame) {
        if (!inventoryLog) return;
        const InventoryInfo inv = player.inventory();
        std::string line;
        char buf[96];

        if (!inv.present) {
            line = "none";
        } else {
            std::snprintf(buf, sizeof buf, "nb %d eq %d cur %d (%d) empty %d naked %d backpack %d |", inv.nbSlot,
                          inv.equipped, inv.currentType, inv.currentSlot, inv.emptySlots, int(inv.naked),
                          int(inv.backpack));
            line = buf;
            for (int i = 0; i < 30; i++) {
                if (inv.slots[i].type == -1) continue;
                std::snprintf(buf, sizeof buf, " %d:%d %d/%d", i, inv.slots[i].type, inv.slots[i].count,
                              inv.slots[i].countMax);
                line += buf;
            }

            line += " | items";
            for (int i = 0; i < inv.itemCount; i++) {
                std::snprintf(buf, sizeof buf, " %d%s", inv.items[i].type, inv.items[i].object ? "" : "(gone)");
                line += buf;
            }
        }

        if (line == inventoryLast) return;
        inventoryLast = line;
        std::printf("%6u %7.3f inventory %s\n", frame, frame * dt, line.c_str());
    };

    const std::vector<Host::Tools::InputStep> steps = Host::Tools::loadInputScript(script);

    // speed: the DYN's speed after the frame. The mv columns are what the view saw this frame:
    // the feet's horizontal move per second, along the camera's right (mvLat) and view (mvFwd)
    // axes, and its direction from the view (mvDeg, positive to the right).
    std::printf("%6s %7s %3s %4s %7s %8s %8s %8s %8s %8s %8s %8s %7s %7s %6s %6s %7s %7s %7s %7s %7s %3s %6s %6s %6s\n",
                "frame", "t", "beh", "gait", "speed", "feet.x", "feet.y", "feet.z", "eye.x", "eye.y", "eye.z", "eyeH",
                "yaw", "pitch", "stam", "fov", "roll", "mv", "mvLat", "mvFwd", "mvDeg", "gnd", "gt", "air", "land");
    auto feetOf = [&] {
        const Gear::Mat4& m = player.puppetMatrix();
        return Gear::Vec3{m.at(0, 3), m.at(1, 3), m.at(2, 3)};
    };

    Gear::Vec3 lastFeet;  // (from the play's start)
    u32 lastFrame = 0;

    // --reports: a DYN's spheres (on or off: ZDM flag 2) and the kept reports of its last apply,
    // oldest first, with the collision object each came from
    auto dynReports = [&](const LyN::Dynamics::Dyn& d) {
        std::string zdms;
        for (size_t i = 0; i < d.zdmCount(); i++) zdms += (d.zdm(i).flags & 2) ? '-' : char('0' + i);
        std::printf("%6s reports zdm [%s] passes %u%s\n", "", zdms.c_str(), d.lastIterations(),
                    (d.flags() & LyN::Dynamics::flag::IterationsExhausted) ? " exhausted" : "");
        for (const LyN::Dynamics::Dyn::Report* r : d.keptReports()) {
            const auto* inst = static_cast<const LyN::CollisionObject::Instance*>(r->cob);
            std::printf("%6s report %s zdm %u %s (%08X) tri %u/%u n %.4f %.4f %.4f at %.4f %.4f %.4f%s\n", "",
                        (r->flags & LyN::Dynamics::kGround) ? "ground" : "wall", r->zdm,
                        inst ? inst->name.c_str() : "?", inst ? inst->objectKey : 0, r->element, r->triangle,
                        r->triangleNormal.x, r->triangleNormal.y, r->triangleNormal.z, r->point.x, r->point.y,
                        r->point.z, (r->flags & LyN::Dynamics::contact::Embedded) ? " embedded" : "");
        }
    };

    auto print = [&](u32 frame) {
        if (!player.puppetObject()) {  // the session's player gone (back to the front end): the window's view
            const LyN::Camera::View* view = LyN::Camera::view(u32(LyN::Camera::windowView()));
            if (view)
                std::printf("%6u %7.3f no player, view camera %d %.3f %.3f %.3f sight %.3f %.3f %.3f\n", frame,
                            frame * dt, int(view->hasCamera), view->matrix.at(0, 3), view->matrix.at(1, 3),
                            view->matrix.at(2, 3), view->matrix.at(0, 1), view->matrix.at(1, 1), view->matrix.at(2, 1));
            else
                std::printf("%6u %7.3f no player\n", frame, frame * dt);

            return;
        }

        const PlayerState p = player.state();
        const LyN::Dynamics::Dyn& d = player.puppetDyn();
        const Gear::Vec3 v = d.speed();
        const Gear::Vec3 feet = feetOf();
        const Gear::Mat4& cam = player.viewMatrix();
        const Gear::Vec3 eye{cam.at(0, 3), cam.at(1, 3), cam.at(2, 3)};
        const Gear::Mat4& pm = player.puppetMatrix();
        const Gear::Vec3 s{pm.at(0, 1), pm.at(1, 1), pm.at(2, 1)};
        const f32 span = dt * f32(frame > lastFrame ? frame - lastFrame : 1);
        const f32 mx = (feet.x - lastFeet.x) / span, my = (feet.y - lastFeet.y) / span;

        lastFeet = feet;
        lastFrame = frame;
        const f32 lat = mx * cam.at(0, 0) + my * cam.at(1, 0);
        const f32 fx = cam.at(0, 1), fy = cam.at(1, 1), fl = std::sqrt(fx * fx + fy * fy);
        const f32 fwd = fl > 0 ? (mx * fx + my * fy) / fl : 0.0f;
        const f32 mv = std::sqrt(mx * mx + my * my);

        std::printf(
            "%6u %7.3f %3d %4d %7.4f %8.3f %8.3f %8.3f %8.4f %8.4f %8.4f %8.4f %7.2f %7.4f %6.3f %6.3f %7.4f %7.4f %7.4f "
            "%7.4f %7.2f %3d %6.3f %6.3f %6.3f\n",
            frame, frame * dt, p.behaviour, p.gait, std::sqrt(v.x * v.x + v.y * v.y), feet.x, feet.y, feet.z, eye.x,
            eye.y, eye.z, eye.z - feet.z, std::atan2(s.y, s.x) * 57.29578f, p.pitch, p.stamina,
            player.fovY() * 57.29578f, p.roll, mv, lat, fwd, mv > 1e-4f ? std::atan2(lat, fwd) * 57.29578f : 0.0f,
            d.hasGroundReport() ? 1 : 0, p.groundTimer, p.airTime, p.landingTime);
        if (videoLog) {
            const auto videos = player.eventVideoFrames();
            std::printf("%6u videos %zu flow %#x world %08X\n", frame, videos.size(), player.flowState(),
                        player.levelState());
            for (const auto& video : videos)
                if (video.frame)
                    std::printf("%6u video target %08X display %u full %d time %.3f\n", frame, video.textureKey,
                                video.display, int(video.fullScreen), video.frame->time);
        }

        if (viewLog) {
            const f32 sx = cam.at(0, 1), sy = cam.at(1, 1), sz = cam.at(2, 1);
            std::printf("%6u view yaw %.3f pitch %.3f\n", frame, std::atan2(sy, sx) * 57.29578f,
                        std::asin(std::fmax(-1.0f, std::fmin(1.0f, sz))) * 57.29578f);

            // The scanner's pad while it renders: its position from the view's, along the view's
            // X (across), Y (ahead) and Z (up)
            if (const LyN::Objects::GameObject* pad = player.scannerPad(); pad && pad->controlRenderGet()) {
                const f32 dx = pad->matrix.m[12] - cam.m[12], dy = pad->matrix.m[13] - cam.m[13],
                          dz = pad->matrix.m[14] - cam.m[14];
                std::printf("%6u view pad across %.3f ahead %.3f up %.3f\n", frame,
                            dx * cam.m[0] + dy * cam.m[1] + dz * cam.m[2],
                            dx * cam.m[4] + dy * cam.m[5] + dz * cam.m[6],
                            dx * cam.m[8] + dy * cam.m[9] + dz * cam.m[10]);
            }
        }

        if (anim) {
            LyN::Objects::GameObject* o = player.puppetObject();
            auto* kit = o ? static_cast<LyN::Actions::Modifier*>(o->modifier(LyN::Actions::kComponent, 0)) : nullptr;
            auto* skeleton =
                o ? static_cast<LyN::Skeleton::Modifier*>(o->modifier(LyN::Skeleton::kComponent, 0)) : nullptr;

            if (kit && skeleton) {
                std::function<std::string(const LyN::Actions::Node*)> describe =
                    [&](const LyN::Actions::Node* n) -> std::string {
                    if (!n) return "-";
                    if (n->type == LyN::Actions::Node::kBlend) {
                        const auto* b = static_cast<const LyN::Actions::NodeBlend*>(n);
                        return Gear::format("B%.7g(%s,%s)", b->r,
                                            describe(n->children.size() > 0 ? n->children[0] : nullptr).c_str(),
                                            describe(n->children.size() > 1 ? n->children[1] : nullptr).c_str());
                    }
                    if (n->type != LyN::Actions::Node::kAction) return Gear::format("T%u", n->type);
                    const auto* a = static_cast<const LyN::Actions::NodeAction*>(n);
                    std::string s = Gear::format("A%d[%.7g", a->number == 0xFFFF ? -1 : int(a->number), a->ratio);
                    if (const auto* item = static_cast<const LyN::Actions::NodeItem*>(a->currentItem())) {
                        auto& itemTree = const_cast<LyN::Actions::NodeItem*>(item)->itemTree;
                        s += Gear::format(",%.7g,", itemTree.root ? itemTree.root->ratio : -1.0f);
                        for (u32 k = 0; k < 4; k++)
                            if (const LyN::Actions::TreeData::Variable* v = itemTree.variable(k))
                                s += Gear::format("%s%.7g", k ? "/" : "", std::bit_cast<f32>(v->value[0]));
                    }
                    return s + "]";
                };
                const Gear::Mat4 cp = skeleton->boneDrawn(0x9FD413BF);  // CamProp1
                std::string leaves, branches;
                for (const LyN::EdgeAnimation::Leaf& l : kit->tree().leaves)
                    leaves += Gear::format("%s%08X:%.9g", leaves.empty() ? "" : ",",
                                           kit->kit() ? kit->kit()->trackListKey(l.animation) : 0, l.time);
                for (const LyN::EdgeAnimation::Branch& b : kit->tree().branches)
                    branches += Gear::format("%s%X:%X:%.9g", branches.empty() ? "" : ",", b.left, b.right, b.alpha);
                std::printf(
                    "%6s anim act %d spd %.6f tree %s cam %.6f,%.6f,%.6f fwd %.6f,%.6f,%.6f leaves %s branches %s\n",
                    "", p.action, p.animSpeed, describe(kit->tree().root).c_str(), cp.at(0, 3), cp.at(1, 3),
                    cp.at(2, 3), cp.at(0, 1), cp.at(1, 1), cp.at(2, 1), leaves.empty() ? "-" : leaves.c_str(),
                    branches.empty() ? "-" : branches.c_str());
                if (animSignalList >= 0) {
                    // The live signals of a list: 6009 (0x1779) is the one that keeps the crouch's hips curve off
                    // (0x10075D00), which the crouch grab's three actions carry (docs/gameplay/zombies.md, the
                    // crouch-area grab's gaps)
                    const auto* live = kit->signals().list(u32(animSignalList));
                    std::printf("%6s signals %lld live %zu\n", "", static_cast<long long>(animSignalList),
                                live ? live->size() : size_t(0));
                }
            }
        }

        if (interact) {
            // The interactions: the prompt, player 0's selection, the actor's current interaction and
            // crouch area, the interaction behaviours running
            auto name = [&](OBJ* o) {
                return o ? lib.nameOf(LyN::Objects::GameObject::from(o)->key()) : std::string("-");
            };

            // and how many nodes the puppet's action tree holds and sound instances live (what an
            // interaction leaves behind, if anything)
            LyN::Objects::GameObject* po = player.puppetObject();
            auto* pk = po ? static_cast<LyN::Actions::Modifier*>(po->modifier(LyN::Actions::kComponent, 0)) : nullptr;
            std::printf("%6s interact prompt \"%s\" sel %s cur %s area %s beh [%s] nodes %zu sounds %zu\n", "",
                        p.prompt, name(p.selectedObject).c_str(), name(p.interactionObject).c_str(),
                        name(p.crouchAreaObject).c_str(), p.behaviours, pk ? pk->tree().nodeCount() : 0,
                        sound ? sound->instanceCount() : 0);
        }

        if (reports) dynReports(d);
        if (breath && sound) {
            // The breath list, the Stamina (10) and MC_State (7) switches (global: owner 0), and the
            // breath instance's voices: level (mB, with the user inserts' part) and wave
            const auto id = LyN::Sound::System::InstanceId(p.breathInstance);
            std::string voices;
            for (const LyN::Sound::System::VoiceInfo& v : sound->voices(id))
                if (!v.snapshot)
                    voices += Gear::format(" %d mB (user %d) %s", v.level, v.userVolume, lib.nameOf(v.waveKey).c_str());
            std::printf("%6s breath low %d item %d playing %d p5 %.4f Stamina %u MC_State %u bump %d%s\n", "",
                        p.staminaLow ? 1 : 0, p.breathItem, id && sound->playing(id) ? 1 : 0,
                        sound->instanceParam(id, 5), sound->switchValue(0, 10), sound->switchValue(0, 7),
                        p.wallBumped ? 1 : 0, voices.c_str());
        }

        if (switches && sound) {
            // The enemy manager's switches (global: owner 0): MC_State (7), Weapon_Level (9)
            std::printf("%6s switches MC_State %u Weapon_Level %u\n", "", sound->switchValue(0, 7),
                        sound->switchValue(0, 9));
        }

        if (melee) {
            // The health, then the weapon in use and the front kick: their machines' states, their
            // puppets' actions, the shots counted and the entities reached; aiming; the action's
            // ratio and speed (the puppet's node)
            LyN::Objects::GameObject* po = player.puppetObject();
            auto* pk = po ? static_cast<LyN::Actions::Modifier*>(po->modifier(LyN::Actions::kComponent, 0)) : nullptr;
            f32 ratio = -1.0f;

            if (pk && pk->tree().root && pk->tree().root->type == LyN::Actions::Node::kAction)
                ratio = static_cast<const LyN::Actions::NodeAction*>(pk->tree().root)->ratio;
            auto nameOf = [&](OBJ* o) {
                return o ? lib.nameOf(LyN::Objects::GameObject::from(o)->key()) : std::string("-");
            };
            std::printf(
                "%6s melee hp %.3f/%.1f dead %d heart %d beh [%s] aim %d act %d ratio %.4f speed %.4f weapon %s st %d "
                "pact %d shots %u reached %u kick st %d pact %d shots %u reached %u\n",
                "", p.health, p.maxHealth, p.dead ? 1 : 0, p.heartbeatItem, p.behaviours, p.aiming ? 1 : 0, p.action,
                ratio, p.actionSpeed, nameOf(p.weaponObject).c_str(), p.weaponState, p.weaponPuppetAction,
                p.weaponShots, p.weaponEntitiesHit, p.kickState, p.kickPuppetAction, p.kickShots, p.kickEntitiesHit);

            // The weapon in use's puppet as the engine plays it: its action tree's action and ratio
            // (as the arms' above), whether its visual draws with its own skeleton, and the bone
            // its pose moved furthest from the bind pose (its slide, magazine or bolt), in mm
            if (p.weaponPuppetObject) {
                LyN::Objects::GameObject* wo = LyN::Objects::GameObject::from(p.weaponPuppetObject);
                auto* wk = static_cast<LyN::Actions::Modifier*>(wo->modifier(LyN::Actions::kComponent, 0));
                auto* ws = static_cast<LyN::Skeleton::Modifier*>(wo->modifier(LyN::Skeleton::kComponent, 0));
                std::string tree = "-";

                if (wk && wk->tree().root && wk->tree().root->type == LyN::Actions::Node::kAction) {
                    const auto* a = static_cast<const LyN::Actions::NodeAction*>(wk->tree().root);
                    tree = Gear::format("A%d[%.4f]", a->number == 0xFFFF ? -1 : int(a->number), a->ratio);
                }

                int own = 0;
                for (const auto& m : wo->modifiers())
                    if (const auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(m.get()); v && v->skinned())
                        own = v->skinSkeleton() == ws ? 1 : v->skinSkeleton() ? 2 : own;
                std::string moved = "-";
                if (ws) {
                    const std::vector<Gear::Mat4>& owners = ws->owners();
                    const LyN::Skeleton::Skeleton& sk = ws->skeleton();
                    f32 best = 0.0f;

                    for (size_t i = 0; i < owners.size() && i < sk.invBind().size(); i++) {
                        const Gear::Mat4 bind = LyN::Math::invertAffine(sk.invBind()[i]);
                        const f32 dx = owners[i].m[12] - bind.m[12], dy = owners[i].m[13] - bind.m[13],
                                  dz = owners[i].m[14] - bind.m[14];
                        const f32 d = std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0f;

                        if (d > best + 0.05f) {
                            best = d;
                            moved = Gear::format("%s %.1f", sk.bones()[i].name.c_str(), d);
                        }
                    }
                }

                std::printf("%6s wpup %s act %d tree %s skin %s moved %s\n", "", lib.nameOf(wo->key()).c_str(),
                            p.weaponPuppetAction, tree.c_str(),
                            own == 1   ? "own"
                            : own == 2 ? "other"
                                       : "none",
                            moved.c_str());

                // The double-barrelled shotgun's shells: each one's render bit and its distance from
                // its bone (mm), then +0x374 / +0x380
                static const char* const kShell[4] = {"L", "Lfx", "R", "Rfx"};
                static const u32 kShellBone[4] = {0x78A9653F, 0x7A7BA4E8, 0x41C77FC1, 0x3EFBECB5};
                std::string shells;

                for (int i = 0; i < 4; i++) {
                    if (!p.weaponCartridges[i]) {
                        shells += Gear::format(" %s -", kShell[i]);
                        continue;
                    }

                    const LyN::Objects::GameObject* c = LyN::Objects::GameObject::from(p.weaponCartridges[i]);
                    f32 d = -1.0f;
                    if (ws) {
                        const Gear::Mat4 b = wo->matrix * ws->boneDrawn(kShellBone[i]);
                        const f32 dx = c->matrix.m[12] - b.m[12], dy = c->matrix.m[13] - b.m[13],
                                  dz = c->matrix.m[14] - b.m[14];

                        d = std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0f;
                    }

                    shells += Gear::format(" %s %d %.1f", kShell[i],
                                           (c->control & LyN::Objects::GameObject::kControlRender) ? 1 : 0, d);
                }

                if (p.weaponCartridges[0] || p.weaponCartridges[1] || p.weaponCartridges[2] || p.weaponCartridges[3])
                    std::printf("%6s shells%s shown %d %d\n", "", shells.c_str(), p.weaponCartridgeLeftShown ? 1 : 0,
                                p.weaponCartridgeRightShown ? 1 : 0);
            }

            // A fire-arm in use: its clip, reserve, the reload's flags, handling and recoil
            if (p.weaponFireArm)
                std::printf(
                    "%6s gun clip %d/%d reserve %d flags 0x%x request %d category %d level %d recoil gauge %.4f at shot "
                    "%.4f kick %.4f yaw %.4f\n",
                    "", p.weaponClip, p.weaponClipCapacity, p.weaponReserve, p.weaponFlags, p.reloadRequested ? 1 : 0,
                    p.weaponCategory, p.weaponLevel, p.recoilGauge, p.recoilGaugeAtShot, p.recoilPitch * 57.29578f,
                    p.recoilYaw * 57.29578f);
        }

        if (assist) {
            std::printf(
                "%6s assist helpers %d target %d dist %7.3f ratio %6.3f strength %7.4f blend %5.3f strafe %8.5f turn %5.3f "
                "snap %d t %5.3f rate %8.5f %8.5f look %9.6f %9.6f\n",
                "", p.assistHelpers, p.assistTarget ? 1 : 0, p.assistDistance, p.assistRatio, p.assistStrength,
                p.assistBlend, p.assistStrafe, p.assistTurnFactor, p.assistSnapOn ? 1 : 0, p.assistSnapTimer, p.yawRate,
                p.pitchRate, p.lookYaw, p.lookPitch);
        }

        if (cinematicLog) {
            // A line whenever the sequence check (0x10288D60) or the third-person puppet changes
            const u32 state = (p.cinematicLocksInputs ? 1u : 0u) | (p.thirdPerson ? 2u : 0u) | (u32(p.actionSet) << 2);
            if (state != cinematicLogLast) {
                cinematicLogLast = state;
                std::printf("%6u %7.3f cinematic locks inputs %d third person %d action set %d\n", frame, frame * dt,
                            p.cinematicLocksInputs ? 1 : 0, p.thirdPerson ? 1 : 0, p.actionSet);
            }
        }

        if (torch) {
            const std::vector<LyN::K3D::LightItem> items = player.lightItems();
            std::string lights;
            for (const LyN::K3D::LightItem& item : items)
                lights += Gear::format("%s%.3f", lights.empty() ? "" : " ", item.multiplier);
            if (!items.empty()) {
                const LyN::K3D::SceneLight& l = items.front().placed;
                lights += Gear::format(" at %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f", l.position.x, l.position.y,
                                       l.position.z, l.direction.x, l.direction.y, l.direction.z);
            }

            std::printf("%6s torch on %d high %d battery %7.3f f %6.3f lights %s\n", "", p.torchOn ? 1 : 0,
                        p.torchHighBeam ? 1 : 0, p.torchBattery, p.torchFactor, lights.empty() ? "-" : lights.c_str());
        }

        if (lights) {
            for (const LyN::K3D::LightItem& item : player.lightItems())
                std::printf("%6s light %08X %s multiplier %.3f at %.3f,%.3f,%.3f\n", "", item.placed.objectKey,
                            lib.nameOf(item.placed.objectKey).c_str(), item.multiplier, item.placed.position.x,
                            item.placed.position.y, item.placed.position.z);
        }
    };

    // --sound: the audio of a frame, at the mixer's rate (stereo)
    const u32 mixFrames = sound ? u32(std::lround(f32(sound->outputRate()) * dt)) : 0;
    std::vector<f32> mixBuffer;
    std::vector<i16> soundPcm;
    std::vector<std::pair<LyN::Sound::System::InstanceId, u32>>
        muteWatch;  // --sound-mute: the instance, its first frame
    u32 soundProbeKey = soundProbeSet.empty() ? 0 : lib.keyByName(soundProbeSet);

    if (!soundProbeSet.empty() && !soundProbeKey && soundProbeSet.find('.') == std::string::npos)
        soundProbeKey = lib.keyByName(soundProbeSet + ".set");
    if (!soundProbeSet.empty() && !soundProbeKey) {
        std::fprintf(stderr, "no sound probe set %s\n", soundProbeSet.c_str());
        return 2;
    }

    std::vector<LyN::Sound::System::InstanceId> soundProbes;

    // --breath: the breath list's last item, instance, playing state and what the instance plays
    i32 breathItem = -1, breathInstance = 0;
    bool breathPlaying = false;
    std::string breathSet;

    // and the anxious voice's list (+0xCB0) the same way
    i32 anxiousItem = -1, anxiousInstance = 0;
    bool anxiousPlaying = false;
    std::string anxiousSet;
    std::string lastInteract = "|";  // --interact: the prompt and behaviours last seen
    size_t lastKeyedProbes = size_t(-1), lastKeyedWaiting = size_t(-1);  // --sound-keyed: the counts last printed
    LyN::K3D::RenderParamsManager::View lastRenderParams;  // --render-params: the view last printed

    // --doors: each door's state, angle and progress as the last frame left them; a line whenever
    // they change (a door moving: every frame), the list itself on the first frame
    std::vector<DoorState> lastDoors;
    auto doorName = [&](OBJ* o) { return o ? lib.nameOf(LyN::Objects::GameObject::from(o)->key()) : std::string("-"); };
    auto doorLine = [&](u32 f, const DoorState& d, const char* what) {
        const Gear::Mat4& m = LyN::Objects::GameObject::from(d.object)->matrix;
        std::printf(
            "%6u %7.3f door %s %s state %d angle %.4f progress %.4f dir %+.0f enabled %d flags %05X locks %d on %X "
            "sight %.5f,%.5f\n",
            f, f * dt, what, doorName(d.object).c_str(), d.state, d.angle, d.progress, d.direction, d.enabled ? 1 : 0,
            d.flags, d.locks, d.lockedMask, m.at(0, 1), m.at(1, 1));
    };

    auto doorsCheck = [&](u32 f) {
        const std::vector<DoorState> now = player.doors();
        for (const DoorState& d : now) {
            const DoorState* before = nullptr;
            for (const DoorState& b : lastDoors)
                if (b.object == d.object) before = &b;
            if (!before) {
                const Gear::Mat4& m = LyN::Objects::GameObject::from(d.object)->matrix;
                std::printf(
                    "%6u %7.3f door listed %s at %.3f,%.3f,%.3f sight %.4f,%.4f state %d enabled %d locks %d on %X\n",
                    f, f * dt, doorName(d.object).c_str(), m.at(0, 3), m.at(1, 3), m.at(2, 3), m.at(0, 1), m.at(1, 1),
                    d.state, d.enabled ? 1 : 0, d.locks, d.lockedMask);
                if (d.keypadCode >= 0)
                    std::printf("%6u %7.3f door code %s %04d\n", f, f * dt, doorName(d.object).c_str(), d.keypadCode);
            } else if (before->state != d.state || before->angle != d.angle || before->enabled != d.enabled ||
                       before->flags != d.flags) {
                doorLine(f, d, before->state != d.state ? "state" : "moves");
            }

            // Each lock: its type, whether it is active and on, its prompt offered and its callback enabled,
            // the callback's text and the failure text (docs/gpe/doors.md 11.1); a line when the door first
            // is listed and whenever one of these changes
            for (i32 i = 0; i < d.locks && i < 4; i++) {
                const DoorState::Lock& l = d.lockInfo[i];
                if (before) {
                    const DoorState::Lock& b = before->lockInfo[i];
                    if (b.active == l.active && b.on == l.on && b.offered == l.offered && b.enabled == l.enabled &&
                        std::strcmp(b.text, l.text) == 0 && std::strcmp(b.failText, l.failText) == 0)
                        continue;
                }

                std::printf(
                    "%6u %7.3f door lock %s %d type %d active %d on %d offered %d enabled %d text \"%s\" fail \"%s\"\n",
                    f, f * dt, doorName(d.object).c_str(), i, l.type, l.active ? 1 : 0, l.on ? 1 : 0, l.offered ? 1 : 0,
                    l.enabled ? 1 : 0, l.text, l.failText);
            }

            // A stop's zone query (0x10152730): the objects in the door's zone, the stuck actors placed
            if (before && before->unstickRuns != d.unstickRuns)
                std::printf("%6u %7.3f door zone %s holds %d placed %d\n", f, f * dt, doorName(d.object).c_str(),
                            d.unstickFound, d.unstickPlaced);
        }

        lastDoors = now;
    };

    // --commodes: the doors' commodes (docs/gpe/commodes.md): listed when their door first is, then
    // a line whenever one's state or its object's position or sight changes (moving: every frame)
    struct CommodeSeen {
        CommodeState s;
        Gear::Vec3 pos, sight;
    };

    std::vector<CommodeSeen> lastCommodes;
    auto commodesCheck = [&](u32 f) {
        for (const CommodeState& c : player.commodes()) {
            Gear::Vec3 pos, sight;
            if (c.commode) {
                const Gear::Mat4& m = LyN::Objects::GameObject::from(c.commode)->matrix;
                pos = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
                sight = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
            }

            const CommodeSeen* before = nullptr;
            for (const CommodeSeen& b : lastCommodes)
                if (b.s.door == c.door) before = &b;
            const char* what =
                !before ? "listed"
                : (before->s.on != c.on || before->s.active != c.active || before->s.offered != c.offered ||
                   before->s.enabled != c.enabled || before->s.inUse != c.inUse)
                    ? "state"
                : (before->pos.x != pos.x || before->pos.y != pos.y || before->pos.z != pos.z ||
                   before->sight.x != sight.x || before->sight.y != sight.y)
                    ? "moves"
                    : nullptr;

            if (what)
                std::printf(
                    "%6u %7.3f commode %s %s of %s at %.4f,%.4f,%.4f sight %.4f,%.4f on %d active %d offered %d enabled %d "
                    "use %d\n",
                    f, f * dt, what, doorName(c.commode).c_str(), doorName(c.door).c_str(), pos.x, pos.y, pos.z,
                    sight.x, sight.y, c.on ? 1 : 0, c.active ? 1 : 0, c.offered ? 1 : 0, c.enabled ? 1 : 0,
                    c.inUse ? 1 : 0);
        }

        lastCommodes.clear();
        for (const CommodeState& c : player.commodes()) {
            CommodeSeen seen{c, {}, {}};
            if (c.commode) {
                const Gear::Mat4& m = LyN::Objects::GameObject::from(c.commode)->matrix;
                seen.pos = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
                seen.sight = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
            }

            lastCommodes.push_back(seen);
        }
    };

    // --loot: the containers' and the looting's lines as last printed
    std::map<OBJ*, std::string> lastLoot;
    std::string lastLooting;
    auto lootCheck = [&](u32 f) {
        const auto rows = player.loots();
        for (const LootState& c : rows.loots) {
            const std::string name =
                c.object ? lib.nameOf(LyN::Objects::GameObject::from(c.object)->key()) : std::string("-");
            if (lootFilter != "-" && name.find(lootFilter) == std::string::npos) continue;
            Gear::Vec3 pos, sight;
            if (c.object) {
                const Gear::Mat4& m = LyN::Objects::GameObject::from(c.object)->matrix;
                pos = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
                sight = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
            }

            char line[512];
            std::snprintf(
                line, sizeof line,
                "%s at %.3f,%.3f,%.3f sight %.3f,%.3f type %d applied %d enter %d/%d exit %d/%d parts %d open %d looted %d items",
                name.c_str(), pos.x, pos.y, pos.z, sight.x, sight.y, c.type, c.applied ? 1 : 0, c.enterOn ? 1 : 0,
                c.enterUse ? 1 : 0, c.exitOn ? 1 : 0, c.exitUse ? 1 : 0, c.parts, c.open ? 1 : 0, c.looted ? 1 : 0);
            std::string text = line;
            for (i32 i = 0; i < c.count && i < 8; i++)
                text += " " + std::to_string(c.items[i][0]) + ":" + std::to_string(c.items[i][1]);
            if (c.dialogs)
                text += " dialogs " + std::to_string(c.dialogIndex) + "/" + std::to_string(c.dialogs) +
                        (c.noMoreDialog ? " done" : "");
            if (lastLoot[c.object] != text) std::printf("%6u %7.3f loot %s\n", f, f * dt, text.c_str());
            lastLoot[c.object] = text;
        }

        std::string looting =
            "looting " + std::to_string(rows.looting ? 1 : 0) + " count " + std::to_string(rows.count) + " entries";
        for (i32 i = 0; i < 8 && i < rows.count; i++)
            looting += " " + std::to_string(rows.entries[i][0]) + ":" + std::to_string(rows.entries[i][1]) + "/" +
                       std::to_string(rows.entries[i][2]);
        if (looting != lastLooting) std::printf("%6u %7.3f loot inventory %s\n", f, f * dt, looting.c_str());
        lastLooting = looting;
    };

    // --loot-callbacks: each matching container's callbacks' saved actions and points, a line when they change
    // (docs/gameplay/zombie_actor_fields.md 6.3: the hung body's 0x1000027 / 0x1000028, m_Offset's points)
    std::map<OBJ*, std::string> lastLootCallbacks;
    auto lootCallbacksCheck = [&](u32 f) {
        for (const LootCallbackState& c : player.lootCallbacks()) {
            const std::string name =
                c.object ? lib.nameOf(LyN::Objects::GameObject::from(c.object)->key()) : std::string("-");
            if (lootCallbacksFilter != "-" && name.find(lootCallbacksFilter) == std::string::npos) continue;
            char line[256];
            std::snprintf(line, sizeof line,
                          "%s enter saved 0x%X point %.3f,%.3f,%.3f exit saved 0x%X point %.3f,%.3f,%.3f", name.c_str(),
                          c.enterSaved, double(c.enterPoint.x), double(c.enterPoint.y), double(c.enterPoint.z),
                          c.exitSaved, double(c.exitPoint.x), double(c.exitPoint.y), double(c.exitPoint.z));
            if (lastLootCallbacks[c.object] != line) std::printf("%6u %7.3f lootcb %s\n", f, f * dt, line);
            lastLootCallbacks[c.object] = line;
        }
    };

    // --gamertag: the former survivor's name tag, a line when it changes
    std::string lastGamerTag;
    auto gamerTagCheck = [&](u32 f) {
        char text[256] = {};
        if (!player.gamerTag(text, i32(sizeof(text)))) return;
        if (lastGamerTag != text) std::printf("%6u %7.3f gamertag %s\n", f, f * dt, text);
        lastGamerTag = text;
    };

    // --pickups: each pickup's line as last printed, and the ones gone
    std::map<OBJ*, std::string> lastPickup;
    auto pickupCheck = [&](u32 f) {
        std::map<OBJ*, std::string> now;
        for (const PickupState& p : player.pickups()) {
            const std::string name =
                p.object ? lib.nameOf(LyN::Objects::GameObject::from(p.object)->key()) : std::string("-");
            if (pickupFilter != "-" && name.find(pickupFilter) == std::string::npos) continue;
            Gear::Vec3 pos, x;
            if (p.object) {
                const Gear::Mat4& m = LyN::Objects::GameObject::from(p.object)->matrix;
                pos = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
                x = {m.at(0, 0), m.at(1, 0), m.at(2, 0)};
            }

            char line[384];
            std::snprintf(line, sizeof line,
                          "%s%s at %.3f,%.3f,%.3f x %.3f,%.3f,%.3f type %d count %d/%d picked %d applied %d",
                          name.c_str(), p.copy ? " (copy)" : "", pos.x, pos.y, pos.z, x.x, x.y, x.z, p.type, p.count,
                          p.countMax, p.picked ? 1 : 0, p.applied ? 1 : 0);
            now[p.object] = line;
            if (lastPickup[p.object] != line) std::printf("%6u %7.3f pickup %s\n", f, f * dt, line);
        }

        std::vector<std::string> gone;  // (sorted: the map's order is the objects' addresses)
        for (const auto& [o, text] : lastPickup)
            if (!text.empty() && !now.count(o)) gone.push_back(text);
        std::sort(gone.begin(), gone.end());
        for (const std::string& text : gone) std::printf("%6u %7.3f pickup gone %s\n", f, f * dt, text.c_str());
        lastPickup = std::move(now);
    };

    // --ressources: the manager's lists as last printed
    std::vector<std::string> lastRess;
    auto ressCheck = [&](u32 f) {
        std::vector<RessourceState> entries;
        std::vector<i32> areas;
        std::vector<std::string> now;
        bool dealt = false;
        i32 place = -1;

        if (player.ressources(entries, areas, dealt, place) && !dealt) {
            // (the update deals again each frame until it can: not printed)
            now.push_back("ressources not dealt");
        } else if (dealt) {
            std::string weapons = "ressources weapons:";
            std::map<i32, std::string> maps;
            for (const RessourceState& r : entries) {
                if (r.weapon) {
                    weapons += Gear::format(" %d@%d", r.type, r.area);
                    continue;
                }

                std::string& m = maps[r.mapId];
                if (m.empty()) m = Gear::format("ressources map %d:", r.mapId);
                m += Gear::format(" %d:%d@%d", r.type, r.qty, r.area);
            }

            now.push_back(weapons);
            for (const auto& [id, text] : maps) now.push_back(text);
            std::string scanned = "ressources scanned:";
            for (const i32 a : areas) scanned += Gear::format(" %d", a);
            now.push_back(scanned);
            now.push_back(Gear::format("ressources place %d", place));
        }

        if (now != lastRess)
            for (const std::string& line : now) std::printf("%6u %7.3f %s\n", f, f * dt, line.c_str());
        lastRess = std::move(now);
    };

    // --zombies: the spawners as the last frame left them
    std::vector<ZombieState> lastZombies;
    std::set<OBJ*> omniscientDone;
    auto objName = [&](OBJ* o) { return o ? lib.nameOf(LyN::Objects::GameObject::from(o)->key()) : std::string("-"); };

    auto visibleMaterial = [](OBJ* o, u32 sub) {
        if (!o) return std::pair<u32, u32>{0, 0};
        auto* v = dynamic_cast<LyN::K3D::VisualModifier*>(LyN::Objects::GameObject::from(o)->modifier(3, 0));
        if (!v) return std::pair<u32, u32>{0, 0};
        const LyN::K3D::VisualItem it = v->item();
        u32 key = 0;
        for (const auto& anim : it.matAnims)
            if (anim.sub == sub && !anim.layers.empty()) {
                key = anim.layers[0].mtaKey;
                break;
            }

        return std::pair<u32, u32>{key, it.instanceColor};
    };

    auto visibleExtra = [](OBJ* o) -> u32 {
        if (!o) return 0;
        auto* v = dynamic_cast<LyN::K3D::VisualModifier*>(LyN::Objects::GameObject::from(o)->modifier(3, 0));
        if (!v) return 0;
        const LyN::K3D::VisualItem it = v->item();
        return u32(std::lround(it.extra[0] * 255)) | (u32(std::lround(it.extra[1] * 255)) << 8) |
               (u32(std::lround(it.extra[2] * 255)) << 16);
    };
    std::string lastSurvivorLook;
    auto survivorLookCheck = [&](u32 f) {
        if (!survivorLook) return;
        const SurvivorLook s = player.survivorLook();
        if (!s.first && !s.third) return;
        const auto armsMaterial = visibleMaterial(s.arms, 0), headMaterial = visibleMaterial(s.head, 0),
                   upperMaterial = visibleMaterial(s.upper, 0), lowerMaterial = visibleMaterial(s.lower, 0),
                   upperCloth = visibleMaterial(s.upper, 1), lowerCloth = visibleMaterial(s.lower, 1),
                   corpseHeadMaterial = visibleMaterial(s.corpseHead, 0),
                   corpseUpperMaterial = visibleMaterial(s.corpseUpper, 0),
                   corpseUpperCloth = visibleMaterial(s.corpseUpper, 1);
        const Gear::Vec3 corpsePos = s.corpse ? s.corpse->posGet() : Gear::Vec3{};

        // The first-person puppet's table links (bone hash/id=object:tint), its own skin picks and
        // what 0x1027A0C0 would colour its body parts with
        std::string firstParts;
        if (s.first)
            if (const auto* table =
                    dynamic_cast<const LyN::Tables::Modifier*>(LyN::Objects::GameObject::from(s.first)->modifier(7, 0)))
                table->linksVisit([&](u32 channel, u32 id, const LyN::Objects::GameObject& o) {
                    auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(o.modifier(3, 0));
                    firstParts += Gear::format("%s%08X/%u=%s:%08X", firstParts.empty() ? "" : ",", channel, id,
                                               lib.nameOf(o.key()).c_str(), v ? v->item().instanceColor : 0u);
                });

        char line[2000];
        std::snprintf(
            line, sizeof line,
            "survivor %u family %d outfit %d first %s arms %s armsDraw %08X/%08X first-skin %d/%d head-mat %d rgba %08X parts %s third %s head %s head-id %d accessory %d %s skin %d/%d material %08X/%08X/%08X tint %08X/%08X/%08X cloth %08X/%08X voice %d %08X bound %08X corpse %s body %s head %s accessory %s upper %s lower %s head-id %d skin %d/%d material %08X/%08X cloth %08X bag %s visible %d level %d torch %s visible %d at %.3f,%.3f,%.3f",
            s.index, s.family, s.outfit, objName(s.first).c_str(), objName(s.arms).c_str(), armsMaterial.first,
            armsMaterial.second, s.firstSkinSet, s.firstSkinColor, s.firstSkinHead, s.firstSkinRgba,
            firstParts.empty() ? "-" : firstParts.c_str(), objName(s.third).c_str(), objName(s.head).c_str(), s.headId,
            s.accessoryId, objName(s.accessory).c_str(), s.skinSet, s.skinColor, headMaterial.first,
            upperMaterial.first, lowerMaterial.first, headMaterial.second, upperMaterial.second, lowerMaterial.second,
            upperCloth.first, lowerCloth.first, s.voiceIndex, s.voiceBank, s.boundVoiceObject,
            s.corpse ? (s.corpseInfected ? "zombie" : "human") : "-", objName(s.corpse).c_str(),
            objName(s.corpseHead).c_str(), objName(s.corpseAccessory).c_str(), objName(s.corpseUpper).c_str(),
            objName(s.corpseLower).c_str(), s.corpseHeadId, s.corpseSkinSet, s.corpseSkinColor,
            corpseHeadMaterial.first, corpseUpperMaterial.first, corpseUpperCloth.first, objName(s.corpseBag).c_str(),
            s.corpseBagVisible ? 1 : 0, s.corpseBagLevel, objName(s.corpseTorch).c_str(), s.corpseTorchVisible ? 1 : 0,
            corpsePos.x, corpsePos.y, corpsePos.z);
        if (line != lastSurvivorLook) std::printf("%6u %7.3f look %s\n", f, f * dt, line);
        lastSurvivorLook = line;
    };

    std::string lastArms;
    auto armsCheck = [&](u32 f) {
        if (!armsLog) return;
        const PlayerState p = player.state();
        const LyN::Objects::GameObject* puppet = player.puppetObject();
        const auto* kit =
            puppet ? static_cast<const LyN::Actions::Modifier*>(puppet->modifier(LyN::Actions::kComponent, 0))
                   : nullptr;

        if (!kit) return;

        // The weapon's kit the merge reads: its object's action kit of ID 5
        constexpr i32 kWeaponKitId = 5;
        constexpr u32 kFirstWeaponAction = 20, kLastWeaponAction = 100;
        const LyN::Objects::GameObject* weapon =
            p.weaponObject ? LyN::Objects::GameObject::from(p.weaponObject) : nullptr;
        const auto* weaponKit = weapon ? static_cast<const LyN::Actions::Modifier*>(
                                             weapon->modifierById(LyN::Actions::kComponent, kWeaponKitId))
                                       : nullptr;
        u32 own = 0, held = 0;

        for (u32 i = kFirstWeaponAction; i <= kLastWeaponAction; i++) {
            const LyN::Actions::Action* action = kit->table().actions[i];
            if (kit->kit() && action == kit->kit()->action(i)) own++;
            if (weaponKit && action == weaponKit->table().actions[i]) held++;
        }

        // The depth range's bit on every visual of an object
        constexpr u32 kDepthRange = 0x100;
        auto ranged = [&](const LyN::Objects::GameObject& o, u32& on, u32& all) {
            for (const auto& m : o.modifiers())
                if (const auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(m.get())) {
                    all++;
                    if (v->drawMask() & kDepthRange) on++;
                }
        };

        u32 armsOn = 0, armsAll = 0, weaponOn = 0, weaponAll = 0;
        if (const auto* table = dynamic_cast<const LyN::Tables::Modifier*>(puppet->modifier(7, 0)))
            table->linksVisit([&](u32, u32, const LyN::Objects::GameObject& o) {
                // (the weapon's puppet hangs on the same table: counted apart)
                if (!p.weaponPuppetObject || &o != LyN::Objects::GameObject::from(p.weaponPuppetObject))
                    ranged(o, armsOn, armsAll);
            });
        ranged(*puppet, armsOn, armsAll);
        if (p.weaponPuppetObject) ranged(*LyN::Objects::GameObject::from(p.weaponPuppetObject), weaponOn, weaponAll);

        const u32 slots = kLastWeaponAction - kFirstWeaponAction + 1;
        const std::string line =
            Gear::format("weapon %s kit own %u/%u held %u/%u range arms %u/%u weapon %u/%u hand-ik %s",
                         weapon ? lib.nameOf(weapon->key()).c_str() : "-", own, slots, held, slots, armsOn, armsAll,
                         weaponOn, weaponAll,
                         !p.handIkRuns         ? "none"
                         : p.handIkGap < 1e-3f ? "runs on-target"
                                               : "runs off-target");

        if (line != lastArms) std::printf("%6u %7.3f arms %s\n", f, f * dt, line.c_str());
        lastArms = line;
    };

    auto survivorVisualsCheck = [&](u32 f) {
        if (!survivorVisuals || f % u32(every) != 0) return;
        const SurvivorLook s = player.survivorLook();
        auto state = [&](const char* label, OBJ* object) {
            if (!object) return;
            const LyN::Objects::GameObject* o = LyN::Objects::GameObject::from(object);
            const Gear::Vec3 p = object->posGet();
            std::string sectors;

            for (u8 i = 0; i < o->sectors.count; ++i) sectors += (i ? "," : "") + std::to_string(o->sectors.sector[i]);
            const auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(o->modifier(3, 0));
            const LyN::K3D::VisualItem it = v ? v->item() : LyN::K3D::VisualItem{};
            std::printf(
                "%6u %7.3f visual %s %s serial %u control %08X at %.3f,%.3f,%.3f owner %s sectors %s dynamic %u sh %u\n",
                f, f * dt, label, objName(object).c_str(), o->serial, o->control, p.x, p.y, p.z,
                o->tableLink && o->tableLink->owner ? lib.nameOf(o->tableLink->owner->key()).c_str() : "-",
                sectors.c_str(), it.dynamicState, it.shData && it.shData->hasHit ? 1u : 0u);
        };

        state("first", s.first);
        state("arms", s.arms);
        state("third", s.third);
        state("head", s.head);
        state("accessory", s.accessory);
        state("upper", s.upper);
        state("lower", s.lower);
        state("corpse", s.corpse);
        state("corpseHead", s.corpseHead);
        state("corpseAccessory", s.corpseAccessory);

        if (s.cine) {
            // The cinematic survivor's modifiers in their order (component classes; a copy the
            // preview inserted, 0x631CF0's flag 0x10, isn't marked), its head and its backpack
            const LyN::Objects::GameObject* c = LyN::Objects::GameObject::from(s.cine);
            std::string classes;
            for (const auto& m : c->modifiers()) classes += Gear::format("%s%u", classes.empty() ? "" : ",", m->type());
            std::printf("%6u %7.3f cine %s control %08X modifiers %s head-id %d bag %s visible %d level %d\n", f,
                        f * dt, objName(s.cine).c_str(), c->control, classes.c_str(), s.cineHeadId,
                        objName(s.cineBag).c_str(), s.cineBagVisible ? 1 : 0, s.cineBagLevel);
            state("cine", s.cine);
            state("cineHead", s.cineHead);
            state("cineAccessory", s.cineAccessory);
            state("cineBag", s.cineBag);
            state("cineUpper", s.cineUpper);
            state("cineLower", s.cineLower);
        }

        for (const auto& object : player.objects().all()) {
            const LyN::Objects::GameObject* o = object.get();
            if (!o->duplicated || o->destroyed) continue;
            const std::string name = lib.nameOf(o->key());
            if (name.find("_FirstPlayer.obj") != std::string::npos ||
                name.find("_SecondPlayer.obj") != std::string::npos)
                state("liveHead", object.get());
        }
    };

    auto zombieShown = [&](const ZombieState& z) {
        return zombieFilter.empty() || objName(z.spawner).find(zombieFilter) != std::string::npos;
    };

    auto zombieRow = [&](u32 f, const ZombieState& z) {
        if (!zombieShown(z)) return;

        // (neck: the Neck bone in the body's space, X right, Y the sight, Z up: the pose its skeleton plays)
        Gear::Vec3 neck;
        if (z.puppet)
            if (auto* skl = static_cast<LyN::Skeleton::Modifier*>(
                    LyN::Objects::GameObject::from(z.puppet)->modifier(LyN::Skeleton::kComponent, 0)))
                neck = [&] {
                    const Gear::Mat4 m = skl->boneDrawn(0x8023796D);
                    return Gear::Vec3{m.m[12], m.m[13], m.m[14]};
                }();
        std::printf(
            "%6u %7.3f zombie %s st %d at %.4f,%.4f,%.4f sight %.5f,%.5f act %d node %d cat %d gt %.3f spd %.4f "
            "hp %.1f neck %.4f,%.4f,%.4f\n",
            f, f * dt, objName(z.spawner).c_str(), z.status, z.position.x, z.position.y, z.position.z, z.sight.x,
            z.sight.y, z.action, z.nodeAction, z.category, z.groundTimer, z.speed, z.health, neck.x, neck.y, neck.z);

        // The brain: its state, its behaviour (id, flags) and the manager's list, the target, the
        // point, the scripted phase, the path move's outcome, crossing state and waypoint, the
        // detector (perceived type, player slot 0's flags and memory, ran, best target), the rage,
        // the puppet's speed category and maximum speed
        if (lookRows && z.puppet) {
            // The Head bone's sight in the body's space (its owner matrix's Y row) and the target's
            // bearing from the body's sight, both about Z, left positive
            Gear::Vec3 head{0, 1, 0};
            if (auto* skl = static_cast<LyN::Skeleton::Modifier*>(
                    LyN::Objects::GameObject::from(z.puppet)->modifier(LyN::Skeleton::kComponent, 0))) {
                const Gear::Mat4 h = skl->boneDrawn(0x07C159A2);
                head = {h.m[4], h.m[5], h.m[6]};
            }

            f32 bearing = 0;
            if (z.target) {
                const Gear::Vec3 t = LyN::Objects::GameObject::from(z.target)->posGet();
                const f32 dx = t.x - z.position.x, dy = t.y - z.position.y;
                bearing = std::atan2(z.sight.x * dy - z.sight.y * dx, z.sight.x * dx + z.sight.y * dy) * 57.29578f;
            }

            std::printf("%6u %7.3f look %s w %.3f type %d head %.4f,%.4f,%.4f yaw %.1f tgt %.1f\n", f, f * dt,
                        objName(z.spawner).c_str(), z.lookAtWeight, z.lookType, head.x, head.y, head.z,
                        std::atan2(-head.x, head.y) * 57.29578f, bearing);
        }

        if (penetrationRows && z.puppet)
            std::printf("%6u %7.3f penetration %s reach %.4f,%.4f,%.4f shift %.4f,%.4f,%.4f\n", f, f * dt,
                        objName(z.spawner).c_str(), z.penetrationReach.x, z.penetrationReach.y, z.penetrationReach.z,
                        z.penetrationShift.x, z.penetrationShift.y, z.penetrationShift.z);
        if (z.brainState < 0) return;
        std::printf(
            "%6u %7.3f brain %s st 0x%X beh 0x%X/%03X [%s] tgt %s pt %d %.3f,%.3f,%.3f stim 0x%X phase %u path %d/%d "
            "wp %.3f,%.3f,%.3f det 0x%X slot 0x%X %.2f run %d best %s rage %.2f spdcat %d max %.3f\n",
            f, f * dt, objName(z.spawner).c_str(), u32(z.brainState), u32(z.behaviour), z.behaviourFlags, z.behaviours,
            objName(z.target).c_str(), z.pointValid ? 1 : 0, z.point.x, z.point.y, z.point.z, z.pointStimulus, z.phase,
            z.pathOutcome, z.pathCrossing, z.waypoint.x, z.waypoint.y, z.waypoint.z, z.perceived, z.slotFlags,
            z.slotTimer, z.detectorRun ? 1 : 0, objName(z.bestTarget).c_str(), z.rage, z.puppetSpeedCategory,
            z.maxSpeed);
        if (melee)
            std::printf(
                "%6u %7.3f zombie %s hits %u last dmg %.4f bone %08X headshot %d level %d down %d hp %.3f/%.1f\n", f,
                f * dt, objName(z.spawner).c_str(), z.hits, z.lastHitDamage, z.lastHitBone, z.lastHitHeadshot ? 1 : 0,
                z.lastHitLevel, z.lastHitDown ? 1 : 0, z.health, z.maxHealth);
        if (z.stuckBolts)
            std::printf("%6u %7.3f bolt %s stuck %d at %.4f,%.4f,%.4f loot type 104 count %d\n", f, f * dt,
                        objName(z.spawner).c_str(), z.stuckBolts, z.firstBoltPosition.x, z.firstBoltPosition.y,
                        z.firstBoltPosition.z, z.boltLootCount);
    };

    auto zombiesCheck = [&](u32 f) {
        const std::vector<ZombieState> now = player.zombies();
        if (lastZombies.empty()) {
            u32 applied = 0;
            for (const ZombieState& z : now) {
                applied += z.applied ? 1 : 0;
                if (!zombieShown(z)) continue;
                const Gear::Mat4& m = LyN::Objects::GameObject::from(z.spawner)->matrix;
                std::printf("%6u %7.3f spawner %s applies %d delay %.3f type %d at %.3f,%.3f,%.3f\n", f, f * dt,
                            objName(z.spawner).c_str(), z.applied ? 1 : 0, z.delay, z.zombieType, m.at(0, 3),
                            m.at(1, 3), m.at(2, 3));
            }

            std::printf("%6u %7.3f spawners %zu, %u applied\n", f, f * dt, now.size(), applied);
        }

        for (size_t i = 0; i < now.size(); i++) {
            const ZombieState& z = now[i];
            if (!zombieShown(z)) continue;
            const ZombieState* before =
                i < lastZombies.size() && lastZombies[i].spawner == z.spawner ? &lastZombies[i] : nullptr;
            const bool appliedChange = before && before->applied != z.applied;

            if (appliedChange)
                std::printf("%6u %7.3f spawner %s applies %d\n", f, f * dt, objName(z.spawner).c_str(),
                            z.applied ? 1 : 0);
            if (before && before->status == z.status) continue;
            if (!before && z.status == -1) continue;
            std::printf(
                "%6u %7.3f spawner %s status %d actor %s (%d rank %d) body %s (%d rank %d) family %d outfit %d shape %d "
                "variant %d head %d %s accessory %d hp %.1f/%.1f speedcat %d registered %d\n",
                f, f * dt, objName(z.spawner).c_str(), z.status, objName(z.actor).c_str(), z.actorApplies ? 1 : 0,
                z.actorRank, objName(z.puppet).c_str(), z.puppetApplies ? 1 : 0, z.puppetRank, z.family, z.outfit,
                z.shape, z.variant, z.head, objName(z.headObject).c_str(), z.accessory, z.health, z.maxHealth,
                z.speedCategory, z.registered ? 1 : 0);

            // A spawner that lies its zombie dead (stances 18, 23 and 32: the Tower beach's RavenOfDee corpse) has its
            // first status 1, never 0: its look is listed when it first appears
            const bool appeared = !before || before->status == -1;
            if (outfits && z.puppet && (z.status == 0 || (z.status == 1 && appeared))) {
                const auto head = visibleMaterial(z.headObject, 0), upper = visibleMaterial(z.upperObject, 0),
                           lower = visibleMaterial(z.lowerObject, 0), upperCloth = visibleMaterial(z.upperObject, 1),
                           lowerCloth = visibleMaterial(z.lowerObject, 1);

                std::printf(
                    "%6u %7.3f spawner %s outfit %s family %d outfit %d shape %d variant %d head %d skin %d/%d up %d/%d "
                    "low %d/%d accessory %d hat %d skinDraw %08X/%08X %08X/%08X %08X/%08X clothDraw %08X %08X clothTint %06X %06X parts %s %s "
                    "subs %d/%d %d/%d\n",
                    f, f * dt, objName(z.spawner).c_str(), objName(z.puppet).c_str(), z.family, z.outfit, z.shape,
                    z.variant, z.head, z.skinSet, z.skinColor, z.upBodyMat, z.upBodyColor, z.lowBodyMat, z.lowBodyColor,
                    z.accessory, z.hat ? 1 : 0, head.first, head.second, upper.first, upper.second, lower.first,
                    lower.second, upperCloth.first, lowerCloth.first, visibleExtra(z.upperObject),
                    visibleExtra(z.lowerObject), objName(z.upperObject).c_str(), objName(z.lowerObject).c_str(),
                    z.upSkinSub, z.upClothSub, z.lowSkinSub, z.lowClothSub);
            }

            if (z.puppet) {
                // The body's components in their order (class ids: 69 AI, 15 action kit, 21 DYN, ...)
                std::string mdf;
                for (const auto& m : LyN::Objects::GameObject::from(z.puppet)->modifiers())
                    mdf += Gear::format("%s%u", mdf.empty() ? "" : " ", m->type());
                std::printf("%6u %7.3f spawner %s body components %s\n", f, f * dt, objName(z.spawner).c_str(),
                            mdf.c_str());
            }

            if (z.status >= 0) zombieRow(f, z);
        }

        // --melee: a line per hit a zombie took (its behaviour, the reaction's generic action, the
        // combo's grade, dead or knocked down, the fall, the side, the bone, the damage, the health,
        // the combo meter), one when its action, category or behaviours change, and the effects'
        // calls (recorded, not mirrored)
        if (melee)
            for (size_t i = 0; i < now.size(); i++) {
                const ZombieState& z = now[i];
                if (!zombieShown(z) || z.status < 0) continue;
                const ZombieState* b =
                    i < lastZombies.size() && lastZombies[i].spawner == z.spawner ? &lastZombies[i] : nullptr;
                if (b && b->hits != z.hits)
                    std::printf(
                        "%6u %7.3f zombie %s hit %u beh %d generic 0x%X level %d down %d fall %d %s bone %08X dmg %.4f "
                        "hp %.3f combo %d/%u\n",
                        f, f * dt, objName(z.spawner).c_str(), z.hits, z.lastHitBehaviour, u32(z.lastHitGeneric),
                        z.lastHitLevel, z.lastHitDown ? 1 : 0, z.lastHitFall, z.lastHitFront ? "front" : "back",
                        z.lastHitBone, z.lastHitDamage, z.health, z.comboLevel, z.comboCount);
                if (b && b->hits != z.hits && z.jammer)
                    std::printf("%6u %7.3f zombie %s jammer damage %.3f\n", f, f * dt, objName(z.spawner).c_str(),
                                z.jammerDamage);
                if (b && (b->action != z.action || b->category != z.category ||
                          std::strcmp(b->behaviours, z.behaviours) != 0 || b->finishHimEnabled != z.finishHimEnabled))
                    std::printf(
                        "%6u %7.3f zombie %s act %d node %d cat %d beh [%s] brain 0x%X hp %.1f at %.3f,%.3f,%.3f finish %d\n",
                        f, f * dt, objName(z.spawner).c_str(), z.action, z.nodeAction, z.category, z.behaviours,
                        u32(z.brainState), z.health, z.position.x, z.position.y, z.position.z,
                        z.finishHimEnabled ? 1 : 0);
                if (z.effects[0])
                    std::printf("%6u %7.3f zombie %s effects %s\n", f, f * dt, objName(z.spawner).c_str(), z.effects);

                // The ragdoll: the commands sent, and a line when its flags, the corpse's state or
                // the enemy manager's counts change
                if (z.ragdollCommands[0] || !b || b->ragdollFlags != z.ragdollFlags || b->cheap != z.cheap ||
                    b->released != z.released || b->ragdollsAwake != z.ragdollsAwake || b->deadCount != z.deadCount ||
                    b->cadaverCount != z.cadaverCount || (b->timeDead == 0.0f) != (z.timeDead == 0.0f))
                    std::printf(
                        "%6u %7.3f zombie %s ragdoll [%s] flags 0x%02X dead %.3f cheap %d released %d awake %u/%u "
                        "dead %u cadavers %u\n",
                        f, f * dt, objName(z.spawner).c_str(), z.ragdollCommands, z.ragdollFlags, z.timeDead,
                        z.cheap ? 1 : 0, z.released ? 1 : 0, z.ragdollsAwake, z.ragdollMax, z.deadCount,
                        z.cadaverCount);
            }
        lastZombies = now;
    };

    // --fields: each field's layers as the frame's sound update left them; a line on a change
    std::vector<std::string> lastFields;
    std::vector<OBJ*> bindsSaid;
    auto fieldsCheck = [&](u32 f) {
        // Each door's binds, as its first update found them (D+0x620 / +0x624), when it first is
        // in the doors list (the entity manager spawns the doors over the first frames)
        for (const DoorState& d : player.doors()) {
            if (std::find(bindsSaid.begin(), bindsSaid.end(), d.object) != bindsSaid.end()) continue;
            bindsSaid.push_back(d.object);
            std::printf("%6u %7.3f door bind %s L0 %s L1 %s\n", f, f * dt,
                        lib.nameOf(LyN::Objects::GameObject::from(d.object)->key()).c_str(),
                        soundWorld->bindName(0, d.fieldBind[0]).c_str(),
                        soundWorld->bindName(1, d.fieldBind[1]).c_str());
        }

        const std::vector<LyN::Sound::SoundWorld::LayerReport> now = soundWorld->report();
        lastFields.resize(now.size());
        for (size_t i = 0; i < now.size(); i++) {
            const LyN::Sound::SoundWorld::LayerReport& r = now[i];
            std::string what;
            if (r.state == 2)
                what = Gear::format("bind %s %s|%s p %.4f open %.3f vol %d/%d", r.bind.c_str(), r.side0.c_str(),
                                    r.side1.c_str(), r.progression, r.open, r.volume0, r.volume1);
            else if (r.state == 1)
                what = "area " + r.area;
            else
                what = "none";
            if (what == lastFields[i]) continue;
            std::printf("%6u %7.3f field %s L%u %s\n", f, f * dt, r.field.c_str(), r.layer, what.c_str());
            lastFields[i] = what;
        }
    };

    std::vector<std::string> lastSources;
    auto sourcesCheck = [&](u32 f) {
        const std::vector<std::string> now = soundWorld->activeSources();
        if (now == lastSources) return;
        std::printf("%6u %7.3f ambient sources %zu\n", f, f * dt, now.size());
        for (const std::string& s : now) std::printf("%6u %7.3f ambient source %s\n", f, f * dt, s.c_str());
        lastSources = now;
    };

    u32 frame = 0;

    // --paf: a paf to the player every period (the first a period in), before the frame
    const u32 pafEvery = pafPeriod > 0.0f ? std::max(1u, u32(std::lround(pafPeriod / dt))) : 0;
    u32 pafSent = 0;

    // --melee: the pafs the gamecode sent this frame, one line each
    auto pafsCheck = [&](u32 f) {
        // The capsule sweep of this frame's shooting update, and the stimuli the shots emitted
        const PlayerState s = player.state();
        if (s.sweep)
            std::printf(
                "%6u %7.3f sweep axis %.4f,%.4f,%.4f r %.3f hl %.3f centre %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f len %.4f "
                "hits %d\n",
                f, f * dt, s.sweepAxis.x, s.sweepAxis.y, s.sweepAxis.z, s.sweepRadius, s.sweepHalfLength,
                s.sweepCentre.x, s.sweepCentre.y, s.sweepCentre.z, s.sweepDirection.x, s.sweepDirection.y,
                s.sweepDirection.z, s.sweepLength, s.sweepHits);

        // A fire-arm's presses (the aim ray, the cone and its two draws, the bullet's direction and
        // its ray's hits, the critical's bonus) with their hits, and its shots' paf records
        for (const ShotInfo& sh : player.shots()) {
            if (!sh.shot)
                std::printf(
                    "%6u %7.3f press from %.4f,%.4f,%.4f view %.5f,%.5f,%.5f aim point %.4f,%.4f,%.4f cone %.3f deg "
                    "draws %.5f %.5f dir %.5f,%.5f,%.5f ray hits %d critical %.1f\n",
                    f, f * dt, sh.origin.x, sh.origin.y, sh.origin.z, sh.aim.x, sh.aim.y, sh.aim.z, sh.aimPoint.x,
                    sh.aimPoint.y, sh.aimPoint.z, sh.angle, sh.tilt, sh.roll, sh.dir.x, sh.dir.y, sh.dir.z, sh.rayHits,
                    sh.criticalBonus);
            for (i32 k = 0; k < sh.count; k++) {
                const ShotRecordInfo& r = sh.records[k];
                std::printf(
                    "%6u %7.3f %s %s kind %d part %d one %d mat %d at %.4f,%.4f,%.4f normal %.4f,%.4f,%.4f order %d", f,
                    f * dt, sh.shot ? "shot record" : "press hit", objName(r.entity).c_str(), r.kind, r.part,
                    r.one ? 1 : 0, r.material, r.position.x, r.position.y, r.position.z, r.normal.x, r.normal.y,
                    r.normal.z, r.order);
                if (sh.shot) std::printf(" dist %.4f", r.distance);
                std::printf("\n");
            }
        }

        // The bullets: launched (the muzzle, the direction, the speed), their impact (where the
        // flight's first update left them; its effects with --gore)
        for (const BulletInfo& b : player.bullets()) {
            std::printf("%6u %7.3f bullet %s %s at %.4f,%.4f,%.4f dir %.5f,%.5f,%.5f speed %.1f life %.4f order %d\n",
                        f, f * dt, b.kind == 1 ? "impact" : (b.kind == 2 ? "flight" : "launch"),
                        objName(b.object).c_str(), b.position.x, b.position.y, b.position.z, b.dir.x, b.dir.y, b.dir.z,
                        b.speed, b.life, b.order);

            // A thrown item's launch velocity (the guns' is zero: no line)
            const Gear::Vec3 v = b.velocity;
            if (b.kind == 0 && (v.x != 0.0f || v.y != 0.0f || v.z != 0.0f))
                std::printf("%6u %7.3f bullet velocity %.4f,%.4f,%.4f |v| %.4f\n", f, f * dt, v.x, v.y, v.z,
                            std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
        }

        for (const StimulusInfo& st : player.stimuli())
            std::printf("%6u %7.3f stimulus type %d at %.4f,%.4f,%.4f timer %.2f radius %.2f prio %d\n", f, f * dt,
                        st.type, st.position.x, st.position.y, st.position.z, st.timer, st.radius, st.priority);
        for (const PafInfo& i : player.pafs())
            std::printf("%6u %7.3f paf to %s type 0x%X dmg %.4f imp %.3f pos %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f wt %d "
                        "part kind %d part %d normal %.4f,%.4f,%.4f mat %u from %s\n",
                        f, f * dt, objName(i.target).c_str(), i.type, i.damage, i.impulse, i.pos.x, i.pos.y, i.pos.z,
                        i.dir.x, i.dir.y, i.dir.z, i.weaponType, (i.partFlags >> 1) & 3, i.partFlags >> 3,
                        i.partNormal.x, i.partNormal.y, i.partNormal.z, i.partMaterial, objName(i.sender).c_str());
    };

    // --ray: each probe after its frame, cast as the gamecode's rays are (world 0, query context 0)
    auto probesCheck = [&](u32 f) {
        for (const Probe& pr : probes) {
            if (pr.frame != f) continue;
            Gear::Vec3 o = pr.origin, d = pr.delta;
            if (pr.eye) {
                const Gear::Mat4& cam = player.viewMatrix();
                o = {cam.at(0, 3), cam.at(1, 3), cam.at(2, 3)};
                d = Gear::Vec3{cam.at(0, 1), cam.at(1, 1), cam.at(2, 1)} * pr.length;
            }

            physics::Interface& phys = player.physics();
            physics::QueryParams* q = phys.queryParamsNew();
            physics::Ray* r = phys.rayNew();

            r->set(&o, &d);
            q->queryMaskSet(u32(pr.mask), 0);

            // (the player's first-person puppet ignored, as the weapons' rays ignore it)
            if (LyN::Objects::GameObject* self = player.puppetObject()) q->ignoreObject(self);
            r->commit();
            q->commit();
            physics::Result* res = phys.castRayWorld(0, phys.worldGet(0), r, pr.max, q);
            phys.queriesRun(0);
            const i32 n = res ? res->countGet() : 0;
            std::printf("%6u %7.3f ray from %.4f,%.4f,%.4f delta %.4f,%.4f,%.4f mask 0x%X max %d: hit %d, %d hits\n", f,
                        f * dt, o.x, o.y, o.z, d.x, d.y, d.z, pr.mask, pr.max, res && res->hasHit() ? 1 : 0, n);
            for (i32 i = 0; i < n; i++) {
                const physics::CastHit* h = res->hitGet(i);
                std::printf(
                    "%6u %7.3f ray hit %d dist %.4f at %.4f,%.4f,%.4f normal %.4f,%.4f,%.4f obj %s kind %u part %u sound %u "
                    "gmat %u\n",
                    f, f * dt, i, h->distance, h->position.x, h->position.y, h->position.z, h->normal.x, h->normal.y,
                    h->normal.z, objName(h->objectGet()).c_str(), h->bodyKindGet(), h->shapePartGet(), h->materialGet(),
                    h->gameMaterialGet());
            }

            if (res) phys.resultRelease(res);
            phys.queryParamsRelease(q);
            phys.rayRelease(r);
        }
    };

    // --gore: the effects' events of this frame, one line each
    std::unordered_map<u32, u32> effectIds;  // world object serial, not an address reused by a later effect
    u32 effectCount = 0;
    auto goreCheck = [&](u32 f) {
        for (const GoreEvent& e : player.goreEvents()) {
            auto id = [&]() -> u32 {
                auto it = effectIds.find(e.objectSerial);
                return it == effectIds.end() ? 0 : it->second;
            };
            switch (e.kind) {
                case GoreEvent::kSpawn:
                    ++effectCount;
                    if (e.objectSerial) effectIds[e.objectSerial] = effectCount;
                    std::printf("%6u %7.3f gore spawn fx%u %s by %s bone %08X pos %.4f,%.4f,%.4f X %.4f,%.4f,%.4f "
                                "Y %.4f,%.4f,%.4f Z %.4f,%.4f,%.4f\n",
                                f, f * dt, effectCount, lib.nameOf(e.templateKey).c_str(), objName(e.owner).c_str(),
                                e.bone, e.position.x, e.position.y, e.position.z, e.axisX.x, e.axisX.y, e.axisX.z,
                                e.axisY.x, e.axisY.y, e.axisY.z, e.axisZ.x, e.axisZ.y, e.axisZ.z);

                    break;
                case GoreEvent::kState:
                    std::printf("%6u %7.3f gore fx%u state %d -> %d\n", f, f * dt, id(), e.from, e.to);
                    break;
                case GoreEvent::kDestroy:
                    std::printf("%6u %7.3f gore fx%u destroyed\n", f, f * dt, id());
                    effectIds.erase(e.objectSerial);
                    break;
                case GoreEvent::kProjector:
                    std::printf(
                        "%6u %7.3f gore fx%u projector %d %s size %.4f roll %.4f near %.3f far %.3f alpha %.3f origin "
                        "%.4f,%.4f,%.4f dir %.4f,%.4f,%.4f\n",
                        f, f * dt, id(), e.projector, lib.nameOf(e.templateKey).c_str(), e.size, e.roll, e.nearPlane,
                        e.farPlane, e.alpha, e.position.x, e.position.y, e.position.z, e.axisZ.x, e.axisZ.y, e.axisZ.z);

                    break;
                case GoreEvent::kProjectorAlpha:
                    std::printf("%6u %7.3f gore fx%u projector %d alpha %.4f\n", f, f * dt, id(), e.projector, e.alpha);
                    break;
                case GoreEvent::kProjectorRelease:
                    std::printf("%6u %7.3f gore fx%u projector %d released%s\n", f, f * dt, id(), e.projector,
                                e.to ? " at once" : "");
                    break;
                case GoreEvent::kImpact:
                    // (an impact's copy is spawned before the impact's line: name it now; a new number
                    // even when the address is an earlier object's, which needn't have said it went)
                    if (e.object && e.templateKey) {
                        ++effectCount;
                        if (e.objectSerial) effectIds[e.objectSerial] = effectCount;
                    }

                    std::printf(
                        "%6u %7.3f gore impact %s fx%u material %d weapon %d at %.4f,%.4f,%.4f normal %.4f,%.4f,%.4f "
                        "count %d\n",
                        f, f * dt, e.templateKey ? lib.nameOf(e.templateKey).c_str() : "-", id(), e.material,
                        e.weaponType, e.position.x, e.position.y, e.position.z, e.axisZ.x, e.axisZ.y, e.axisZ.z,
                        e.count);

                    break;
                case GoreEvent::kRetire:
                    std::printf("%6u %7.3f gore fx%u retired (count %d)\n", f, f * dt, id(), e.count);
                    break;
                case GoreEvent::kCut:
                    std::printf("%6u %7.3f gore cut %08X by %s\n", f, f * dt, e.bone, objName(e.owner).c_str());
                    break;
                case GoreEvent::kBlood: {
                    // The player's close headshot blood: the camera's copy, the arms' and the weapon's
                    // blood switched on
                    std::string cam = "no camera blood";
                    if (e.object) {
                        ++effectCount;
                        if (e.objectSerial) effectIds[e.objectSerial] = effectCount;
                        cam = Gear::format("fx%u %s", effectCount, lib.nameOf(e.templateKey).c_str());
                    }

                    std::printf("%6u %7.3f gore blood %s, arms %s, weapon %s, reads left %d\n", f, f * dt, cam.c_str(),
                                e.count < 0 ? "none" : Gear::format("on (%d entries)", e.count).c_str(),
                                e.material < 0 ? "none" : Gear::format("on (%d levels)", e.material).c_str(), e.to);
                    break;
                }
                case GoreEvent::kBloodCamera:
                    std::printf("%6u %7.3f gore blood fx%u on %s at %.4f,%.4f,%.4f\n", f, f * dt, id(),
                                objName(e.owner).c_str(), e.position.x, e.position.y, e.position.z);
                    break;
                case GoreEvent::kBloodState:
                    std::printf("%6u %7.3f gore blood arms opacity %.4f, reads left %d -> %d%s%s\n", f, f * dt, e.alpha,
                                e.from, e.to,
                                e.count < 0 ? "" : Gear::format(", arms off (%d entries)", e.count).c_str(),
                                e.material < 0 ? "" : Gear::format(", weapon off (%d levels)", e.material).c_str());

                    break;
                case GoreEvent::kWound:
                    std::printf(
                        "%6u %7.3f gore wound channel 0x%X region %d by %s bone %08X rank %d size %.4f roll %.4f "
                        "texture %08X %s at %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f entries %d\n",
                        f, f * dt, e.channel, e.region, objName(e.owner).c_str(), e.bone, e.rank, e.size, e.roll,
                        e.templateKey, lib.nameOf(e.templateKey).c_str(), e.position.x, e.position.y, e.position.z,
                        e.axisZ.x, e.axisZ.y, e.axisZ.z, e.count);

                    break;
                default:
                    break;
            }
        }
    };

    // --gore: the run-time items' Projector layers' projections, a line when a layer's count or last
    // slot changes
    std::map<std::tuple<u32, u32, u32, u32>, std::pair<u32, i32>> projections;
    auto projectionsCheck = [&](u32 f) {
        for (const LyN::K3D::VisualItem& it : player.visualItems())
            for (const LyN::K3D::MatAnimDraw& d : it.matAnims)
                for (size_t li = 0; li < d.layers.size(); li++) {
                    const LyN::K3D::MatAnimProjectorDraw* p = d.layers[li].projector.get();
                    if (!p) continue;
                    auto& last = projections[{it.objectKey, it.viiKey, d.sub, u32(li)}];
                    if (last.first == p->count && last.second == p->lastSlot) continue;
                    last = {p->count, p->lastSlot};
                    std::printf("%6u %7.3f gore projections %s %s layer %zu count %u last %d\n", f, f * dt,
                                lib.nameOf(it.objectKey).c_str(), lib.nameOf(d.layers[li].mtaKey).c_str(), li, p->count,
                                p->lastSlot);
                    for (u32 k = 0; k < p->count && k < 4; k++) {
                        const LyN::K3D::MatAnimProjectorDraw::Slot& s = p->slots[k];
                        std::printf(
                            "%6u %7.3f gore   slot %u %08X %s rank %d origin %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f fade %.3f bone offset %.4f\n",
                            f, f * dt, k, s.texture, lib.nameOf(s.texture).c_str(), s.rank, s.origin.x, s.origin.y,
                            s.origin.z, -s.direction[0], -s.direction[1], -s.direction[2], s.fade, s.boneOffset);
                    }
                }
    };

    // After each frame: the logs of what it did, and (with `rows`, the script's frames) the rows due
    auto afterFrame = [&](u32 frame, bool rows) {
        if (rows) printFlow(i32(frame));
        if (rows && debugTextLog) {
            // The text the developer menus and displays printed in the last frame, one row per line, only
            // when it differs from the one before
            static std::string previous;
            DebugTextLineReport lines[256];
            const i32 n = player.debugTextGet(lines, 256);
            std::string text;

            for (i32 i = 0; i < n; ++i)
                text += Gear::format("%6u debug text %.2f,%.2f %08X %s\n", frame, lines[i].x, lines[i].y, lines[i].argb,
                                     lines[i].text);
            std::string key;
            for (i32 i = 0; i < n; ++i)
                key += Gear::format("%.2f,%.2f %08X %s\n", lines[i].x, lines[i].y, lines[i].argb, lines[i].text);
            if (key != previous) {
                if (n == 0) std::printf("%6u debug text (none)\n", frame);
                std::printf("%s", text.c_str());
                previous = key;
            }
        }

        if (rows && corpseRows && frame % u32(std::max(1, every)) == 0) {
            const auto corpses = player.corpses();
            std::printf("%6u %7.3f corpses %zu\n", frame, frame * dt, corpses.size());
            for (const ZombieState& corpse : corpses) {
                std::printf("%6u %7.3f corpse %s at %.3f,%.3f,%.3f apply %d/%d dead %.3f keep %d "
                            "cheap %d released %d decaying %d material %.3f/%.3f/%.3f ragdoll %02X "
                            "awake %u/%u dead %u cadavers %u effects %s\n",
                            frame, frame * dt, objName(corpse.puppet).c_str(), corpse.position.x, corpse.position.y,
                            corpse.position.z, corpse.actorApplies, corpse.puppetApplies, corpse.timeDead,
                            corpse.keepCadaver, corpse.cheap, corpse.released, corpse.decaying, corpse.decayClock,
                            corpse.decayOpacity, corpse.decayThreshold, corpse.ragdollFlags, corpse.ragdollsAwake,
                            corpse.ragdollMax, corpse.deadCount, corpse.cadaverCount, corpse.effects);
            }
        }

        if (rows && ragdollSlots) {
            // A line each frame the awake count or a ragdoll's bodies asleep change (and every `--every` frames):
            // the count and the cap, then every ragdoll with a body in mode 0 or 2 (the ones 0x10275F30 counts),
            // as #index of the world's actors: its counted, asleep and enabled bodies (bit i body i), the fastest
            // counted body (m/s, rad/s) and its time dead
            std::string line, key;
            u32 awake = 0, cap = 0, sleeping = 0, index = 0;
            for (const ZombieState& z : player.actors()) {
                ++index;
                awake = z.ragdollsAwake;
                cap = z.ragdollMax;
                if (z.ragdollCommands[0])
                    std::printf("%6u %7.3f slots cmd #%u %s awake %u/%u: %s\n", frame, frame * dt, index,
                                objName(z.puppet).c_str(), awake, cap, z.ragdollCommands);

                // (idle with no ragdoll body: nothing to say)
                if (!z.ragdollCountedMask && (z.ragdollFlags & 2)) continue;
                char one[200];
                std::snprintf(one, sizeof one, " [#%u %s fl%02X c%03X s%03X e%03X v%.2f w%.2f d%.2f p%.2f,%.2f,%.2f]",
                              index, objName(z.puppet).c_str(), z.ragdollFlags, z.ragdollCountedMask,
                              z.ragdollAsleepMask, z.ragdollEnabledMask, z.ragdollMaxLinear, z.ragdollMaxAngular,
                              z.timeDead, z.position.x, z.position.y, z.position.z);
                line += one;
                if (ragdollBodiesToo) {
                    std::string b = "   bodies";
                    for (u32 k = 0; k < z.ragdollBodies && k < 12; k++) {
                        char bb[40];
                        std::snprintf(bb, sizeof bb, " %u:%.2f/%.2f%s", k, z.ragdollBodyLinear[k],
                                      z.ragdollBodyAngular[k], (z.ragdollAsleepMask >> k) & 1 ? "z" : "");
                        b += bb;
                    }

                    line += "\n" + b;
                }

                std::snprintf(one, sizeof one, "#%u:%X:%X:%X;", index, z.ragdollFlags, z.ragdollCountedMask,
                              z.ragdollAsleepMask);
                key += one;
                if (z.ragdollAsleepMask == z.ragdollCountedMask) ++sleeping;
            }

            key = Gear::format("%u/%u;", awake, cap) + key;
            static std::string lastSlots;
            if (frame % u32(std::max(1, every)) == 0 || key != lastSlots)
                std::printf("%6u %7.3f slots awake %u/%u asleep-ragdolls %u%s\n", frame, frame * dt, awake, cap,
                            sleeping, line.c_str());
            lastSlots = key;
        }

        if (rows && corpseAttachments && frame % u32(std::max(1, every)) == 0) {
            for (const ZombieState& corpse : player.corpses()) {
                if (!corpse.hanging && !corpse.stuckBolts) continue;
                std::printf("%6u %7.3f attachments %s bolts %d live %d rendered %d loot %d hanging %d rope %d\n", frame,
                            frame * dt, objName(corpse.puppet).c_str(), corpse.stuckBolts, corpse.liveBolts,
                            corpse.visibleBolts, corpse.boltLootCount, corpse.hanging, corpse.ropeVisible);
            }
        }

        if (rows && corpseBehaviours && frame % u32(std::max(1, every)) == 0) {
            for (const ZombieState& corpse : player.corpses())
                std::printf("%6u %7.3f corpse-beh %s beh [%s] brain %#X\n", frame, frame * dt,
                            objName(corpse.puppet).c_str(), corpse.behaviours, u32(corpse.brainState));
        }

        if (rows && corpseRain && frame % u32(std::max(1, every)) == 0) {
            for (const ZombieState& corpse : player.corpses())
                std::printf("%6u %7.3f corpse-rain %s channel %d exposed %d fx %d\n", frame, frame * dt,
                            objName(corpse.puppet).c_str(), corpse.rainChannel, corpse.rainVisible ? 1 : 0,
                            corpse.rainFxCount);
        }

        inventoryCheck(frame);
        drcCheck(frame);
        scoreCheck(frame);
        macroMapCheck(frame);
        cctvCheck(frame);
        workbenchCheck(frame);
        mouseCheck(frame);
        displaysCheck(frame);
        firePlayersCheck(frame);
        if (!omniscientFilter.empty())
            for (const ZombieState& z : player.zombies()) {
                if (!z.actor || omniscientDone.count(z.spawner)) continue;
                if (objName(z.spawner).find(omniscientFilter) == std::string::npos) continue;
                if (player.zombieOmniscient(z.spawner)) {
                    omniscientDone.insert(z.spawner);
                    std::printf("%6u %7.3f zombie %s omniscient\n", frame, frame * dt, objName(z.spawner).c_str());
                }
            }
        if (!matSwitches.empty() && frame > u32(std::lround(matSwitches[0].start / dt))) {
            f32 v[3];
            if (player.matAnimChannelGet(v))
                std::printf("%6u %7.3f matanim clock %.4f threshold %.4f opacity %.4f\n", frame, frame * dt, v[0], v[1],
                            v[2]);
        }

        if (shakeLog) {
            const PlayerState shaken = player.state();
            const i32 now[3] = {shaken.shakeCount, shaken.shakeAction, shaken.cameraKitAction};
            if (now[0] != shakeLast[0] || now[1] != shakeLast[1] || now[2] != shakeLast[2])
                std::printf("%6u %7.3f shakes %d first action %d camera kit action %d\n", frame, frame * dt, now[0],
                            now[1], now[2]);
            for (int i = 0; i < 3; i++) shakeLast[i] = now[i];

            // The hit marks and the vomit screen, when one of them changes (the time in whole
            // tenths of a second)
            const i32 feedback[4] = {shaken.hitMarks, shaken.hitCopies, shaken.vomiting ? 1 : 0,
                                     i32(std::lround(shaken.vomitTime * 10.0f))};
            if (feedback[0] != hitFeedbackLast[0] || feedback[1] != hitFeedbackLast[1] ||
                feedback[2] != hitFeedbackLast[2] || (feedback[3] > 0) != (hitFeedbackLast[3] > 0))
                std::printf("%6u %7.3f hit marks %d copies %d vomit %d time %.1f\n", frame, frame * dt, feedback[0],
                            feedback[1], feedback[2], shaken.vomitTime);
            for (int i = 0; i < 4; i++) hitFeedbackLast[i] = feedback[i];
        }

        if (melee) pafsCheck(frame);
        if (!probes.empty()) probesCheck(frame);
        if (gore) {
            goreCheck(frame);
            projectionsCheck(frame);
        }

        if (boneReads && rows && frame % u32(std::max(1, every)) == 0) {
            const LyN::Skeleton::ReadStats r = LyN::Skeleton::readStats();
            std::printf("%6u %7.3f bone reads %llu older %llu\n", frame, frame * dt, (unsigned long long)r.reads,
                        (unsigned long long)r.older);
        }

        if (sound) {
            // The sounds the gamecode started this frame (with the Material switch of their kit
            // and the globals 10, the fall's height, and 11, the speed, as the frame left
            // them), then the sound system's update with the listener at the eye
            const std::vector<LyN::Sound::System::InstanceId> started = player.takeStartedSounds();

            // (a play of the game's is a deferred start, SA-035: the instance's sets are there once the update below has
            // started them, so the line names them after it; the switch value and the globals are taken now)
            for (LyN::Sound::System::InstanceId id : started)
                if (soundStarts) {
                    char tail[96];
                    std::snprintf(tail, sizeof tail, " Material %u g10 %.4f g11 %.4f",
                                  sound->switchValue(sound->owner(id), 4), sound->gameParam(10), sound->gameParam(11));
                    soundStartLines.emplace_back(id, tail);
                }
            const Gear::Mat4& cam = player.viewMatrix();
            const LyN::Sound::Listener listener{
                {cam.at(0, 3), cam.at(1, 3), cam.at(2, 3)}, {cam.at(0, 1), cam.at(1, 1), cam.at(2, 1)}, {0, 0, 1}};
            if (rows && soundProbeKey && (frame - 1) % soundProbeEvery == 0) {
                LyN::Sound::PlayParams probe;
                probe.positioned = true;
                probe.position = soundProbePosition;
                const auto id = sound->play(soundProbeKey, u32(LyN::Sound::SlibType::Set), probe);
                soundProbes.push_back(id);
                std::printf("%6u %7.3f sound probe %s at %.3f,%.3f,%.3f -> %u\n", frame, frame * dt,
                            soundProbeSet.c_str(), probe.position.x, probe.position.y, probe.position.z, id);
            }

            if (soundWorld) {
                soundWorld->update(dt, listener);  // (the fields and emitters, then the system)
            } else {
                sound->setListener(listener);
                sound->update(dt);
            }

            // (a play that waits for its start delay is named when it starts)
            for (auto it = soundStartLines.begin(); it != soundStartLines.end();) {
                if (sound->pending(it->first)) {
                    ++it;
                    continue;
                }

                // a deferred play whose sets the start refused is over with no name: no line, where the play of an
                // immediate start gave no instance
                const std::string what = sound->describe(it->first);
                if (!what.empty() || sound->playing(it->first))
                    std::printf("%6u %7.3f sound %s%s\n", frame, frame * dt, what.c_str(), it->second.c_str());
                it = soundStartLines.erase(it);
            }

            if (!soundWatch.empty() && rows && frame % u32(std::max(every, 1)) == 0) {
                const auto instances = sound->instances(lib.keyByName(soundWatch));
                std::printf("%6u %7.3f sound watch %s live %zu\n", frame, frame * dt, soundWatch.c_str(),
                            instances.size());
                for (auto id : instances)
                    for (const auto& voice : sound->voices(id))
                        if (!voice.snapshot)
                            std::printf("%6u %7.3f sound watched voice %s: %s %d mB bus %u:%d user %d low-pass %u Hz\n",
                                        frame, frame * dt, soundWatch.c_str(), lib.nameOf(voice.waveKey).c_str(),
                                        voice.level, voice.bus, sound->busLevel(voice.bus), voice.userVolume,
                                        voice.lowpass);
            }

            for (SoundSpan& span : soundSpans) {
                const size_t live = sound->instances(lib.keyByName(span.set)).size();
                if (live != span.live)
                    std::printf("%6u %7.3f sound span %s live %zu -> %zu\n", frame, frame * dt, span.set.c_str(),
                                span.live, live);
                span.live = live;
            }

            if (soundBuses && rows && frame % u32(std::max(every, 1)) == 0)
                std::printf(
                    "%6u %7.3f sound buses zombie %d zombie-fx %d player-fx %d voice %d voices %zu streams %zu\n",
                    frame, frame * dt, sound->busLevel(16), sound->busLevel(17), sound->busLevel(20),
                    sound->busLevel(36), sound->voiceCount(), sound->streamCount());
            if (soundMix && rows && frame % u32(std::max(every, 1)) == 0)
                std::printf(
                    "%6u %7.3f sound mix music %d ambience %d zombies %d gpe %d weapons %d pc %d dialogue-group %d\n",
                    frame, frame * dt, sound->busLevel(12), sound->busLevel(1), sound->busLevel(15),
                    sound->busLevel(11), sound->busLevel(27), sound->busLevel(19), sound->groupActive(35) ? 1 : 0);
            if (musicLog) musicCheck(frame, rows && frame % u32(std::max(every, 1)) == 0);

            // The frame's audio pulled from the mixer (discarded), which streams and plays the
            // voices, so the instances run their course and end as they would on a device
            mixBuffer.resize(size_t(mixFrames) * 2);
            sound->render(mixBuffer.data(), mixFrames);
            if (rows && soundProbeKey && frame % 15 == 0)
                for (auto id : soundProbes)
                    for (const auto& v : sound->voices(id))
                        if (!v.snapshot)
                            std::printf("%6u %7.3f sound probe filter %u: low-pass %u Hz\n", frame, frame * dt, id,
                                        v.lowpass);
            if (!soundWav.empty())
                for (f32 x : mixBuffer) soundPcm.push_back(i16(std::clamp(x, -1.0f, 1.0f) * 32767.0f));
            if (soundFilters)
                for (LyN::Sound::System::InstanceId id : started)
                    for (const auto& v : sound->voices(id))
                        if (!v.snapshot)
                            std::printf("%6u %7.3f sound filter %s: p10 %.0f, user low-pass %u Hz, low-pass %u Hz\n",
                                        frame, frame * dt, lib.nameOf(v.setKey).c_str(), sound->instanceParam(id, 10),
                                        v.userLowCut, v.lowpass);

            if (soundMute) {
                // A set whose filter insert asks for propagation starts muted (-10000 mB) until its probe has a cutoff
                for (LyN::Sound::System::InstanceId id : started) {
                    for (const auto& v : sound->voices(id)) {
                        const auto set = v.snapshot ? nullptr : sound->set(v.setKey);
                        const LyN::Sound::Insert* filter = set ? set->insert(LyN::Sound::Insert::kFilter) : nullptr;
                        if (filter && (filter->insertFlag & LyN::Sound::Insert::kFilterPropagation)) {
                            muteWatch.emplace_back(id, frame);
                            break;
                        }
                    }
                }

                for (auto it = muteWatch.begin(); it != muteWatch.end();) {
                    const auto voices = sound->voices(it->first);
                    if (frame - it->second >= 20 || voices.empty()) {
                        it = muteWatch.erase(it);
                        continue;
                    }

                    for (const auto& v : voices)
                        if (!v.snapshot)
                            std::printf("%6u %7.3f sound mute %s: age %u, level %d mB, low-pass %u Hz\n", frame,
                                        frame * dt, lib.nameOf(v.setKey).c_str(), frame - it->second, int(v.level),
                                        v.lowpass);
                    ++it;
                }
            }

            if (breath) {
                // The breath list after the frame and the sound system's update: a line when its
                // item or instance changes, or the instance ends (an ended one's set is the one
                // seen while it played)
                const PlayerState p = player.state();
                const auto id = LyN::Sound::System::InstanceId(p.breathInstance);
                const bool on = id && sound->playing(id);

                if (id != LyN::Sound::System::InstanceId(breathInstance)) breathSet = on ? sound->describe(id) : "-";
                if (p.breathItem != breathItem || p.breathInstance != breathInstance || on != breathPlaying)
                    std::printf("%6u %7.3f breath item %d playing %d p5 %.4f %s\n", frame, frame * dt, p.breathItem,
                                on ? 1 : 0, sound->instanceParam(id, 5), breathSet.c_str());
                breathItem = p.breathItem;
                breathInstance = p.breathInstance;
                breathPlaying = on;
                const auto aid = LyN::Sound::System::InstanceId(p.anxiousInstance);
                const bool aon = aid && sound->playing(aid);
                if (aid != LyN::Sound::System::InstanceId(anxiousInstance))
                    anxiousSet = aon ? sound->describe(aid) : "-";
                if (p.anxiousItem != anxiousItem || p.anxiousInstance != anxiousInstance || aon != anxiousPlaying)
                    std::printf("%6u %7.3f anxious item %d playing %d %s\n", frame, frame * dt, p.anxiousItem,
                                aon ? 1 : 0, anxiousSet.c_str());
                anxiousItem = p.anxiousItem;
                anxiousInstance = p.anxiousInstance;
                anxiousPlaying = aon;
            }
        }

        if (renderParamsLog) {
            // The render parameters' view 0 (K3D/RenderParamsManager.h): a line for each group whose
            // block or fade changed
            const LyN::K3D::RenderParamsManager::View& v = player.renderParams();
            for (u32 g = 0; g < LyN::K3D::RenderParamsManager::kGroups; ++g) {
                const LyN::K3D::RenderParamsManager::Fade &f = v.fades[g], &o = lastRenderParams.fades[g];
                if (f.to == o.to && f.from == o.from && f.start == o.start && f.duration == o.duration) continue;
                if (!f.to && !f.from) continue;  // (the defaults to themselves: nothing shows)
                auto name = [&](u32 key) {
                    if (key == LyN::K3D::RenderParamsManager::kCompositeKey) return std::string("volumes' composite");
                    return key ? lib.nameOf(key) : std::string("defaults");
                };

                std::printf("%6u %7.3f render params group %#x %s -> %s over %.2f s (priority %u)\n", frame, frame * dt,
                            1u << g, name(f.from).c_str(), name(f.to).c_str(), f.duration, v.priority[g]);

                // The border's group (0x20000000, the cinematics' bars): what its block draws
                // (settings +0x748..+0x750, wor::RenderSettings::border)
                const LyN::K3D::RenderParamsManager::Block* block = v.source[g];
                if ((1u << g) == 0x20000000u && block && block->settings) {
                    const LyN::World::RenderSettings::Border& border = block->settings->border;
                    std::printf("%6u %7.3f render params border %s: switch %u size %.2f colour %08X\n", frame,
                                frame * dt, name(block->key).c_str(), border.enabled, border.size, border.color);
                }
            }

            // --render-params-blend: the blend factor of the chosen groups at this frame (0x6A6940's
            // t * lerp(from strength, to strength, t), the snapshot's and the world blocks' strengths 1, the
            // composite's its coverage): how far the group has gone from what it showed at its switch
            for (u32 g = 0; g < LyN::K3D::RenderParamsManager::kGroups; ++g) {
                if (!(renderParamsBlend & (1u << g))) continue;
                const LyN::K3D::RenderParamsManager::Fade& f = v.fades[g];
                const bool composite = f.to == LyN::K3D::RenderParamsManager::kCompositeKey;
                const f32 strength = composite ? v.composite.strength[g] : 1.0f;
                const f32 b = LyN::K3D::RenderParamsManager::blendFactor(v.now, f, strength);
                const f32 duration = f.duration <= 0.001f ? 0.001f : f.duration;
                const f32 t = f.duration == 0.0f ? 1.0f : std::min(std::max((v.now - f.start) / duration, 0.0f), 1.0f);

                std::printf("%6u %7.3f render params blend group %#x %s t %.4f strength %.4f b %.4f (priority %u)\n",
                            frame, frame * dt, 1u << g,
                            composite ? "composite"
                            : f.to    ? lib.nameOf(f.to).c_str()
                                      : "defaults",
                            t, strength, b, v.priority[g]);
            }

            lastRenderParams = v;
        }

        if (interact) {
            // A line whenever the prompt or the behaviours change
            const PlayerState p = player.state();
            const std::string now = std::string(p.prompt) + "|" + p.behaviours;
            if (now != lastInteract)
                std::printf("%6u %7.3f interact prompt \"%s\" beh [%s]\n", frame, frame * dt, p.prompt, p.behaviours);
            lastInteract = now;
        }

        if (doors) doorsCheck(frame);
        if (commodes) commodesCheck(frame);
        if (loot) lootCheck(frame);
        if (!lootCallbacksFilter.empty()) lootCallbacksCheck(frame);
        if (gamerTag) gamerTagCheck(frame);
        if (pickups) pickupCheck(frame);
        if (ressLog) ressCheck(frame);
        if (soundWorld) fieldsCheck(frame);
        if (soundSources && soundWorld) sourcesCheck(frame);
        if (soundKeyed && sound) {
            // SLib's keyed propagation probes (one per object that has sounds following it) and the ones waiting on the
            // grace list for a sound; the door shake's slib::ai vt+0x150 makes one ahead (0x5CD200)
            const size_t probes = sound->keyedProbeCount(), waiting = sound->keyedGraceCount();
            if (probes != lastKeyedProbes || waiting != lastKeyedWaiting)
                std::printf("%6u %7.3f sound keyed probes %zu, waiting %zu\n", frame, frame * dt, probes, waiting);
            lastKeyedProbes = probes;
            lastKeyedWaiting = waiting;
        }

        if (soundVoices && rows && frame % u32(std::max(every, 1)) == 0) {
            // Every live SLib instance, whoever started it (a field's bed, a kit's player, the gamecode's SND_Play):
            // its sets, where it is (none: unpositioned), the switch owner, and each voice's level and cutoffs
            const auto live = sound->liveInstances();
            std::printf("%6u %7.3f sound voices: %zu instances\n", frame, frame * dt, live.size());
            for (const LyN::Sound::System::InstanceId id : live) {
                std::string where = "2D";
                if (const auto at = sound->positionOf(id)) where = Gear::format("%.1f,%.1f,%.1f", at->x, at->y, at->z);
                std::printf("%6u %7.3f   instance %u %s @ %s owner %llx\n", frame, frame * dt, id,
                            sound->describe(id).c_str(), where.c_str(),
                            static_cast<unsigned long long>(sound->owner(id)));
                for (const auto& v : sound->voices(id)) {
                    std::printf("%6u %7.3f     voice %s: %s %d mB bus %u low-pass %u Hz high-pass %u Hz%s", frame,
                                frame * dt, lib.nameOf(v.setKey).c_str(), lib.nameOf(v.waveKey).c_str(), v.level, v.bus,
                                v.lowpass, v.highpass, v.snapshot ? " (snapshot)" : "");
                    if (v.snapshot) std::printf(" weight %.4f", v.weight);
                    std::printf("\n");

                    // The bus's low-pass insert of a snapshot (0x5F52A0's last step): the set's cutoff moves toward the
                    // insert's frequency by the snapshot's weight
                    if (v.busInsertHz)
                        std::printf("%6u %7.3f       bus low-pass insert %u Hz weight %.4f from %u Hz\n", frame,
                                    frame * dt, v.busInsertHz, v.busInsertWeight, v.preBusLowpass);

                    // The propagation probe of a set that asked for one (0x5F5250): its cutoff, the filter insert's
                    // mute, whether it is an object's keyed probe, the state and the last ray (listener to source)
                    if (v.probed)
                        std::printf(
                            "%6u %7.3f       probe cutoff %u Hz mute %d mB %s state %u ray %s from %.2f,%.2f,%.2f to %.2f,%.2f,%.2f\n",
                            frame, frame * dt, v.probeCutoff, v.probeMute, v.keyed ? "keyed" : "own", v.probeState,
                            v.blocked ? "blocked" : "clear", v.probeListener.x, v.probeListener.y, v.probeListener.z,
                            v.probeSource.x, v.probeSource.y, v.probeSource.z);
                }
            }
        }

        if (zombies) zombiesCheck(frame);
        survivorLookCheck(frame);
        survivorVisualsCheck(frame);
        if (surfaceLog && frame % u32(every) == 0) {
            i32 material = -1;
            f32 noise = -1.0f;
            player.surface(&material, &noise);
            std::printf("%6u %7.3f surface material %d noise %.4f\n", frame, frame * dt, material, noise);
        }

        armsCheck(frame);
        if (rows && frame % u32(every) == 0) {
            print(frame);
            if (waterLog) {
                // The water ray's state (docs/gameplay/water.md 3): in water, deep (+0x28D), the
                // depth and level, the material, the ripples held; then the behaviours
                auto line = [&](const char* who, const WaterState& w, const char* beh) {
                    std::printf("%6u %7.3f water %s in %d deep %d depth %.4f level %.4f mat %d ripple %d/%d beh %s\n",
                                frame, frame * dt, who, w.inWater ? 1 : 0, w.deep ? 1 : 0, w.depth, w.level, w.material,
                                w.ripple ? 1 : 0, w.deadRipple ? 1 : 0, beh);
                };

                const PlayerState ps = player.state();
                line("player", ps.water, ps.behaviours);

                // (the water on the lens while it's there: its clock)
                if (ps.water.lens)
                    std::printf("%6u %7.3f water player lens %.4f\n", frame, frame * dt, ps.water.lensTime);
                if (zombies)
                    for (const ZombieState& z : player.zombies())
                        if (z.status >= 0 && zombieShown(z)) line(objName(z.spawner).c_str(), z.water, z.behaviours);
            }

            if (weatherLog) {
                const WeatherInfo w = player.weather();
                std::printf(
                    "%6u %7.3f weather present %d target %d value %.4f covered %d rain-param %.4f outside-param %.4f lists %d/%d cone %.4f inside %.4f cam %u/%d/%d/%X alpha %.3f/%.3f lens %X\n",
                    frame, frame * dt, int(w.present), w.target, w.value, int(w.covered),
                    sound ? sound->gameParam(0x9B - 0x96) : 0.0f, sound ? sound->gameParam(0x9C - 0x96) : 0.0f,
                    w.outsideObjects, w.insideObjects, w.cone, w.inside, w.cameraRainSerial, int(w.cameraRainRendered),
                    w.cameraRainActiveLayers, w.cameraRainGroups, w.coneLightAlpha, w.coneHeavyAlpha,
                    w.onLensEmitterMask);

                // Inspect the actual first-person draw layers, not only the manager's weather state.
                u32 armsWet = 0, armsLayers = 0, weaponWet = 0, weaponLayers = 0;
                for (const LyN::K3D::VisualItem& item : player.visualItems()) {
                    if (!(item.drawMask & 0x100)) continue;

                    // The renderer draws a part's first registered instance (0x4EAAA0, Render/Metal/
                    // visual_items.mm): a second one made for the same entry before the first was
                    // registered is never drawn, so it isn't counted
                    std::vector<u32> subsSeen;
                    for (const LyN::K3D::MatAnimDraw& material : item.matAnims) {
                        if (std::find(subsSeen.begin(), subsSeen.end(), material.sub) != subsSeen.end()) continue;
                        subsSeen.push_back(material.sub);
                        for (const auto& layer : material.layers) {
                            const std::string name = lib.nameOf(layer.mtaKey);
                            if (name.find("Rain") == std::string::npos) continue;
                            if (name.starts_with("VFX_Survivors_")) {
                                ++armsLayers;
                                armsWet += layer.active;
                            } else if (name.starts_with("VFX_Weapons_")) {
                                ++weaponLayers;
                                weaponWet += layer.active;
                            }
                        }
                    }
                }

                std::printf("%6u %7.3f weather fps rain layers arms %u/%u weapon %u/%u\n", frame, frame * dt, armsWet,
                            armsLayers, weaponWet, weaponLayers);

                // (the active third-person puppet's FX items while one runs)
                if (w.thirdFxRunning > 0)
                    std::printf("%6u %7.3f weather third-person fx running %X kept %d/%d/%d\n", frame, frame * dt,
                                w.thirdFxRunning, w.thirdFxKept[0], w.thirdFxKept[1], w.thirdFxKept[2]);

                // (the DRC cone's own line while its gate is on or it renders)
                if (w.drcGate || w.drcRendered)
                    std::printf("%6u %7.3f weather drc gate %d rendered %d layers %d scale %.3f\n", frame, frame * dt,
                                int(w.drcGate), int(w.drcRendered), w.drcActiveLayers, w.drcScale);
                if (zombies)
                    for (const ZombieState& z : player.zombies())
                        if (z.status >= 0 && zombieShown(z)) {
                            std::printf("%6u %7.3f zombie %s rain channel %d exposed %d fx %d\n", frame, frame * dt,
                                        objName(z.spawner).c_str(), z.rainChannel, z.rainVisible ? 1 : 0,
                                        z.rainFxCount);

                            // (its own line while it's under a water curtain or has the copies)
                            if (z.underWaterCurtain || z.curtainOn)
                                std::printf("%6u %7.3f zombie %s water curtain %d copies %d\n", frame, frame * dt,
                                            objName(z.spawner).c_str(), z.underWaterCurtain ? 1 : 0, z.curtainFxCount);
                        }
            }

            if (!particleFilter.empty()) {
                for (const auto& object : player.objects().all()) {
                    const std::string name = lib.nameOf(object->key());
                    if (object->destroyed || name.find(particleFilter) == std::string::npos) continue;
                    for (const auto& modifier : object->modifiers()) {
                        const auto* par = dynamic_cast<const LyN::Particles::Modifier*>(modifier.get());
                        if (!par || !par->system()) continue;
                        const LyN::Particles::ParticleSystem& system = *par->system();
                        for (const LyN::Particles::Emitter& emitter : system.emitters)
                            std::printf("%6u %7.3f particle %s parent %s apply %d render %d registered %d slot %u "
                                        "state %d live %zu spawned %u rate %.3f scale %.3f pos %.3f,%.3f,%.3f\n",
                                        frame, frame * dt, name.c_str(),
                                        object->father ? lib.nameOf(object->father->key()).c_str() : "-",
                                        int((object->control & LyN::Objects::GameObject::kControlApply) != 0),
                                        int((object->control & LyN::Objects::GameObject::kControlRender) != 0),
                                        int(par->registered()), emitter.element.slot, emitter.state,
                                        emitter.particles.size(), emitter.spawned,
                                        emitter.def->nbPerSec * emitter.element.freqFactor, system.globalSize,
                                        system.position.x, system.position.y, system.position.z);
                    }
                }
            }

            if (splashLog) {
                // Each shape sprite generator in the world: in the render's update list, and per
                // subsystem its ID, whether it's on, its rate and its last update's spawns per second
                for (const auto& o : player.objects().all()) {
                    if (o->destroyed) continue;
                    for (const auto& m : o->modifiers()) {
                        const auto* g = dynamic_cast<const LyN::K3D::ShapeSpriteGenModifier*>(m.get());
                        if (!g || !g->generator()) continue;
                        std::string subs;
                        const auto& states = g->generator()->states();
                        for (u32 i = 0; i < states.size(); i++)
                            subs +=
                                Gear::format(" %u:%u/%.4f/%d", g->generator()->id(i), g->generator()->on(i) ? 1u : 0u,
                                             states[i].rate, states[i].spawnedPerSecond);
                        std::printf("%6u %7.3f splashes gen %s registered %d%s\n", frame, frame * dt,
                                    lib.nameOf(o->key()).c_str(), int(g->registered()), subs.c_str());
                    }
                }

                const LyN::K3D::SpritePackManager& packs = player.objects().spritePacks();
                std::printf("%6u %7.3f splashes packs %u live %u groups %zu clock %.3f views %zu\n", frame, frame * dt,
                            packs.packCount(), packs.liveSpriteCount(), packs.groups().size(), packs.clock(),
                            LyN::K3D::generatorViews().size());
            }

            if (!skinPlacementFilter.empty()) {
                for (const LyN::K3D::VisualItem& item : player.visualItems()) {
                    const std::string name = lib.nameOf(item.objectKey);
                    if (name.find(skinPlacementFilter) == std::string::npos || item.palette.empty()) continue;
                    std::printf("%6u %7.3f skin placement %s at %.4f,%.4f,%.4f\n", frame, frame * dt, name.c_str(),
                                item.skinTransform.at(0, 3), item.skinTransform.at(1, 3), item.skinTransform.at(2, 3));
                }
            }

            if (navActors) Host::Tools::navigationListing(player.navigation(), frame, dt);
            if (!faunaFilter.empty()) {
                for (const auto& object : player.objects().all()) {
                    if (object->destroyed) continue;
                    const std::string name = lib.nameOf(object->key());

                    // (a copy, the shot animal's corpse, keeps the original's key: its name matches too)
                    bool matches = false;  // the filter holds names separated by commas
                    for (size_t from = 0, comma = 0; comma != std::string::npos; from = comma + 1) {
                        comma = faunaFilter.find(',', from);
                        const std::string part =
                            faunaFilter.substr(from, comma == std::string::npos ? comma : comma - from);
                        matches |= part == "copies" ? object->duplicated : name.find(part) != std::string::npos;
                    }

                    if (!matches) continue;
                    const auto* kit =
                        dynamic_cast<const LyN::Actions::Modifier*>(object->modifier(LyN::Actions::kComponent, 0));
                    if (!kit) continue;
                    const auto* node = dynamic_cast<const LyN::Actions::NodeAction*>(kit->currentNode);

                    // "copies": the animals' corpses (the death actions 0x32 to 0x35 playing on a copy)
                    if (faunaFilter == "copies" && !(node && node->number >= 0x32 && node->number <= 0x35)) continue;
                    const Gear::Vec3 position = object->posGet();
                    const auto* sounds = kit->signals().list(2000);
                    Gear::Vec3 body = position;  // the body bone's world position, 0xDED10611 (GPE_Raven::die)

                    if (auto* skeleton =
                            dynamic_cast<LyN::Skeleton::Modifier*>(object->modifier(LyN::Skeleton::kComponent, 0));
                        skeleton && skeleton->skeleton().find(0xDED10611u) != -1) {
                        const Gear::Mat4 world = object->matrix * skeleton->boneDrawn(0xDED10611u);
                        body = {world.at(0, 3), world.at(1, 3), world.at(2, 3)};
                    }

                    std::printf(
                        "%6u %7.3f fauna %s %08X copy %d applied %d rendered %d action %d signals %zu at %.3f,%.3f,%.3f body %.3f,%.3f,%.3f\n",
                        frame, frame * dt, name.c_str(), object->key(), int(object->duplicated),
                        int((object->control & LyN::Objects::GameObject::kControlApplied) != 0),
                        int((object->control & LyN::Objects::GameObject::kControlRendered) != 0),
                        node && node->number != 0xFFFF ? int(node->number) : -1, sounds ? sounds->size() : size_t(0),
                        position.x, position.y, position.z, body.x, body.y, body.z);
                }
            }

            if (!objectStateFilter.empty()) {
                for (const auto& object : player.objects().all()) {
                    if (object->destroyed) continue;
                    const std::string name = lib.nameOf(object->key());
                    bool listed = false;
                    for (size_t from = 0, to; from <= objectStateFilter.size() && !listed; from = to + 1) {
                        to = objectStateFilter.find(',', from);
                        if (to == std::string::npos) to = objectStateFilter.size();
                        listed = name.find(objectStateFilter.substr(from, to - from)) != std::string::npos;
                    }

                    if (!listed) continue;
                    const Gear::Vec3 position = object->posGet();
                    std::printf("%6u %7.3f object-state %s copy %d applied %d rendered %d at %.4f,%.4f,%.4f\n", frame,
                                frame * dt, name.c_str(), int(object->duplicated),
                                int((object->control & LyN::Objects::GameObject::kControlApplied) != 0),
                                int((object->control & LyN::Objects::GameObject::kControlRendered) != 0), position.x,
                                position.y, position.z);

                    // (the hierarchy the object hangs in: a lift's rider, 0x62F1D0; a separate row, so the
                    // rows above keep their form)
                    if (object->father)
                        std::printf("%6u %7.3f object-father %s father %s local %.4f,%.4f,%.4f\n", frame, frame * dt,
                                    name.c_str(), lib.nameOf(object->father->key()).c_str(),
                                    object->hierarchyLocal.at(0, 3), object->hierarchyLocal.at(1, 3),
                                    object->hierarchyLocal.at(2, 3));
                    if (objectMatrix) {
                        const Gear::Vec3 x = object->xAxisGet(), sight = object->sightGet(), up = object->bankingGet();
                        std::printf(
                            "%6u %7.3f object-matrix %s x %.5f,%.5f,%.5f sight %.5f,%.5f,%.5f up %.5f,%.5f,%.5f\n",
                            frame, frame * dt, name.c_str(), x.x, x.y, x.z, sight.x, sight.y, sight.z, up.x, up.y,
                            up.z);
                    }

                    if (objectActivity) {
                        // 0x602FE0: active whatever its sectors with control bit 0x40000 (the file's 0x20000; a zombie's
                        // death clears it, 0x10095D50), else in sector 0 / none, or one of its sectors raised (+0x244)
                        std::string where;
                        for (u8 i = 0; i < object->sectors.count; i++)
                            where +=
                                Gear::format("%s%u%s", i ? " " : "", object->sectors.sector[i],
                                             player.objects().sectorInactive(object->sectors.sector[i]) ? "-" : "+");
                        std::printf("%6u %7.3f object-activity %s keep-active %d inactive %d sectors [%s]\n", frame,
                                    frame * dt, name.c_str(), int((object->control & 0x40000u) != 0),
                                    int((object->flags & 0x10000u) != 0), where.c_str());
                    }

                    if (objectDyn) {
                        const auto* dynamics =
                            dynamic_cast<LyN::Dynamics::Modifier*>(object->modifier(LyN::Dynamics::kComponent, 0));
                        std::printf("%6u %7.3f object-dyn %s flags %#x\n", frame, frame * dt, name.c_str(),
                                    dynamics ? dynamics->dyn.flags() : 0u);
                    }

                    if (objectTransform) {
                        f32 lengths[3];
                        for (int axis = 0; axis < 3; ++axis) {
                            const Gear::Vec3 v{object->matrix.at(0, axis), object->matrix.at(1, axis),
                                               object->matrix.at(2, axis)};
                            lengths[axis] = Gear::length(v);
                        }

                        std::printf("%6u %7.3f object-transform %s lengths %.6f,%.6f,%.6f\n", frame, frame * dt,
                                    name.c_str(), lengths[0], lengths[1], lengths[2]);
                    }
                }
            }

            if (!placementFilter.empty())
                for (const LyN::K3D::ObjectPlacement& p : player.placements())
                    if (lib.nameOf(p.objectKey).find(placementFilter) != std::string::npos)
                        std::printf("%6u %7.3f placement %s (%08X) at %.4f,%.4f,%.4f sight %.5f,%.5f sectors %u\n",
                                    frame, frame * dt, lib.nameOf(p.objectKey).c_str(), p.objectKey,
                                    p.transform.at(0, 3), p.transform.at(1, 3), p.transform.at(2, 3),
                                    p.transform.at(0, 1), p.transform.at(1, 1), p.sectors.count);

            if (mountedRows) {
                for (const auto& object : player.objects().all()) {
                    MountedWeaponState gun;
                    if (object->destroyed || !player.mountedWeapon(object.get(), &gun)) continue;
                    std::printf("%6u %7.3f mounted %08X apply %d ammo %d heat %.3f occupied %d fire %d callbacks %d/%d "
                                "type %u point %.3f,%.3f,%.3f sight %.3f,%.3f,%.3f range %.3f angles %.1f/%.1f\n",
                                frame, frame * dt, object->saveKeyGet(),
                                int((object->control & LyN::Objects::GameObject::kControlApplied) != 0), gun.ammunition,
                                gun.heat, gun.occupied, gun.canFire, gun.enterEnabled, gun.exitEnabled,
                                gun.interactionType, gun.point.x, gun.point.y, gun.point.z, gun.direction.x,
                                gun.direction.y, gun.direction.z, gun.range, gun.angle, gun.allowedAngle);
                    for (const auto& modifier : object->modifiers()) {
                        const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(modifier.get());
                        if (!visual || !visual->itemShown()) continue;
                        const LyN::K3D::VisualItem item = visual->item();
                        const Gear::Mat4& matrix = item.skinned ? item.skinTransform : item.transform;
                        std::printf("%6u %7.3f mounted visual %08X skinned %d at %.3f,%.3f,%.3f\n", frame, frame * dt,
                                    object->saveKeyGet(), item.skinned, matrix.at(0, 3), matrix.at(1, 3),
                                    matrix.at(2, 3));
                    }
                }
            }

            if (ladderRows) {
                for (const auto& object : player.objects().all()) {
                    LadderState ladder;
                    if (object->destroyed || !player.ladder(object.get(), &ladder)) continue;
                    std::printf("%6u %7.3f ladder %08X type %d bottom %d top-reach %d\n", frame, frame * dt,
                                object->saveKeyGet(), ladder.type, ladder.bottomEnabled, ladder.topReach);
                }
            }

            if (c4Rows) {
                for (const auto& object : player.objects().all()) {
                    C4State wall;
                    if (object->destroyed || !player.c4(object.get(), &wall)) continue;
                    u32 collision = 0, visuals = 0;
                    i32 rank = 0;
                    for (const auto& modifier : object->modifiers()) {
                        if ((modifier->type() == 0x14 || modifier->type() == 0x44) && modifier->applied()) ++collision;
                        if (modifier->type() == 3) {
                            if (modifier->rendered()) visuals |= 1u << rank;
                            ++rank;
                        }
                    }

                    std::printf(
                        "%6u %7.3f c4 %08X exploded %d available %d prompt %d timer %.3f charge %d collision %u visuals %X\n",
                        frame, frame * dt, object->saveKeyGet(), wall.exploded, wall.available, wall.prompt,
                        wall.countdown, wall.charge != nullptr, collision, visuals);
                }
            }

            if (mineRows) {
                for (const auto& object : player.objects().all()) {
                    auto* o = object.get();
                    MineState m;
                    if (o->destroyed || !player.mine(o, &m)) continue;
                    const auto pos = o->posGet();
                    std::printf(
                        "%6u %7.3f mine %s (%08X) copy %d apply %d state %d safe %d pickup %d fuse %.3f at %.4f,%.4f,%.4f\n",
                        frame, frame * dt, lib.nameOf(o->key()).c_str(), o->key(), o->duplicated,
                        int((o->control & LyN::Objects::GameObject::kControlApplied) != 0), m.state, m.playerSafe,
                        m.pickup, m.fuse, pos.x, pos.y, pos.z);
                    if (pafRows)
                        std::printf("%6u %7.3f paf-records mine %08X copy %d records %u\n", frame, frame * dt, o->key(),
                                    o->duplicated, m.pafRecords);
                }
            }

            if (destructibleRows) {
                // A generic destructible's health, machine and flags (docs/gameplay/throwables.md 10)
                for (const auto& object : player.objects().all()) {
                    auto* o = object.get();
                    DestructibleState d;
                    if (o->destroyed || !player.destructible(o, &d)) continue;
                    const auto pos = o->posGet();
                    std::printf(
                        "%6u %7.3f destructible %s (%08X) apply %d hp %.3f/%.1f st %d paf %d depleted %d destroyed %d "
                        "feedback %d first %d remove %d leak %.3f hit %.3f delay %.3f copies %d react %d at %.4f,%.4f,%.4f\n",
                        frame, frame * dt, lib.nameOf(o->key()).c_str(), o->key(),
                        int((o->control & LyN::Objects::GameObject::kControlApplied) != 0), d.health, d.totalHealth,
                        d.state, d.paffed, d.depleted, d.destroyed, d.feedback, d.firstHit, d.removeAfterAction,
                        d.leakTimer, d.hitTimer, d.delay, d.copies, d.reactType, pos.x, pos.y, pos.z);
                }
            }

            if (explosionRows) {
                // An Effect_Explosion's machine, wait, falling fire and zone (docs/gameplay/throwables.md 8)
                for (const auto& object : player.objects().all()) {
                    auto* o = object.get();
                    ExplosionState e;
                    if (o->destroyed || !player.explosion(o, &e)) continue;
                    const auto pos = o->posGet();
                    std::printf(
                        "%6u %7.3f explosion %s (%08X) st %d wt %d wait %.4f/%.4f falling %d %.4f,%.4f,%.4f zone %.4f "
                        "life %.3f copies %d at %.4f,%.4f,%.4f\n",
                        frame, frame * dt, lib.nameOf(o->key()).c_str(), o->key(), e.state, e.weaponType, e.waitElapsed,
                        e.wait, e.falling, e.fallingPosition.x, e.fallingPosition.y, e.fallingPosition.z, e.zoneSize,
                        e.life, e.copies, pos.x, pos.y, pos.z);
                }
            }

            if (motionRows) {
                std::vector<const LyN::Objects::GameObject*> puppets;
                if (motionZombies)
                    for (const ZombieState& z : lastZombies)
                        if (z.puppet && zombieShown(z)) puppets.push_back(LyN::Objects::GameObject::from(z.puppet));
                Host::Tools::motionRows(lib, player.objects(), frame, frame * dt, motionFilter,
                                        motionZombies ? &puppets : nullptr);
            }

            if (motionSupportRows)
                Host::Tools::motionSupport(lib, player.objects(), frame, frame * dt, motionSupportFilter);
            if (zombies)
                for (const ZombieState& z : lastZombies)
                    if (z.status >= 0) zombieRow(frame, z);
            if (playerZombieRows)
                for (const ZombieState& z : player.playerZombies()) {
                    if (!z.actor) continue;

                    // (the object pass's activity: the sectors it's in and the inactive bit +0x10000, 0x602FE0)
                    auto where = [&](OBJ* h) {
                        if (!h) return std::string("-");
                        const LyN::Objects::GameObject* g = LyN::Objects::GameObject::from(h);
                        std::string w = (g->flags & 0x10000u) ? "inactive [" : "active [";
                        for (u8 i = 0; i < g->sectors.count; i++)
                            w += Gear::format("%s%u", i ? " " : "", g->sectors.sector[i]);

                        return w + "]";
                    };

                    std::printf(
                        "%6u %7.3f player zombie actor %s applies %d rank %d %s body %s applies %d rank %d %s\n", frame,
                        frame * dt, objName(z.actor).c_str(), z.actorApplies ? 1 : 0, z.actorRank,
                        where(z.actor).c_str(), objName(z.puppet).c_str(), z.puppetApplies ? 1 : 0, z.puppetRank,
                        where(z.puppet).c_str());
                    zombieRow(frame, z);
                    if (!reports || !z.puppet) continue;
                    if (auto* m = static_cast<const LyN::Dynamics::Modifier*>(
                            LyN::Objects::GameObject::from(z.puppet)->modifier(LyN::Dynamics::kComponent, 0)))
                        dynReports(m->dyn);
                }
        }
    };

    // The session until play (Tools/Play/PlayerSession.h): the logs of its frames at frame 0 (--flow's
    // numbered from the boot, B1...), then the play from frame 0
    player.runToPlay(dt, [&](u32 f) {
        printBoot(f);
        if (f > 0) afterFrame(0, false);
    });

    if (torchFull) player.torchFull();
    if (flowLog)
        std::printf("%6d flow in state %#x after %u frames\n", 0, u32(player.flowState()), player.startFrames());

    // --give: a weapon given to the player at the play's start (a tools' stand-in for the pickup)
    if (!give.empty()) {
        if (!player.weaponGive(lib, give)) {
            std::fprintf(stderr, "--give: %s isn't a weapon entity\n", give.c_str());
            return 2;
        }
    }

    lastFeet = feetOf();
    print(frame);
    survivorLookCheck(frame);
    survivorVisualsCheck(frame);
    if (zombies) zombiesCheck(frame);
    for (const Host::Tools::InputStep& step : steps) {
        for (u32 i = 0; i < step.frames; i++) {
            hudFrame = frame + 1;
            if (pafEvery && frame > 0 && frame % pafEvery == 0 && (!pafCount || pafSent < pafCount)) {
                player.playerPaf(pafType, pafDamage, pafF2C, pafFrom);
                pafSent++;
            }

            // --zpaf: `count` pafs to the nearest zombie, the first at `start` s, then every `period`
            for (const ZPaf& z : zpafs)
                for (i32 k = 0; k < z.count; k++)
                    if (frame == u32(std::lround((z.start + f32(k) * z.period) / dt))) {
                        const bool sent = player.zombiePaf(z.type, z.damage, z.weapon, z.part);
                        std::printf("%6u %7.3f zpaf type 0x%X dmg %.1f wt %d part %d%s\n", frame, frame * dt, z.type,
                                    z.damage, z.weapon, z.part, sent ? "" : " (no zombie)");
                    }

            // --zreset: the nearest zombie's reset at the second, its special flags before and after
            for (const f32 start : zresets)
                if (frame == u32(std::lround(start / dt))) {
                    char text[640] = {};
                    const bool done = player.zombieReset(text, i32(sizeof(text)));
                    std::printf("%6u %7.3f zreset %s\n", frame, frame * dt, done ? text : "(no zombie)");
                }

            // --opaf: one paf to the named object (its first live copy in the world's order)
            for (const OPaf& op : opafs)
                if (frame == u32(std::lround(op.start / dt))) {
                    // (the name, or the object's key in hex)
                    char* end = nullptr;
                    const u32 key = u32(std::strtoul(op.name.c_str(), &end, 16));
                    const bool byKey = end && !*end && op.name.size() == 8;
                    OBJ* target = nullptr;

                    for (const auto& object : player.objects().all())
                        if (!object->destroyed &&
                            (byKey ? object->key() == key : lib.nameOf(object->key()) == op.name)) {
                            target = object.get();
                            break;
                        }
                    const bool sent = target && player.objectPaf(target, op.type, op.damage, op.weapon, op.part);
                    std::printf("%6u %7.3f opaf %s type 0x%X dmg %.1f wt %d%s\n", frame, frame * dt, op.name.c_str(),
                                op.type, op.damage, op.weapon, sent ? "" : " (not sent)");
                }

            // --zcmd: the commands, before the frame, to the filtered zombies' ragdoll (the puppet's
            // MTN of rank 1, its entity's vt+0x48: the engine's side, the gamecode's gate bypassed)
            for (const RagdollCommand& c : zcmds)
                if (frame == u32(std::lround(c.start / dt)))
                    for (const ZombieState& z : player.zombies()) {
                        if (!z.puppet || z.status != 0 || !zombieShown(z)) continue;
                        auto* m = dynamic_cast<LyN::Motion::Modifier*>(
                            LyN::Objects::GameObject::from(z.puppet)->modifier(LyN::Motion::kComponent, 1));
                        if (!m || !m->entity()) continue;
                        m->entity()->command(c.id, c.value);
                        std::printf("%6u %7.3f zcmd %s %s 0x%X %.3f\n", frame, frame * dt, objName(z.spawner).c_str(),
                                    objName(z.puppet).c_str(), u32(c.id), c.value);
                    }

            // --matanim: the channel switched at `start`, before the frame
            for (const MatAnimSwitch& ms : matSwitches)
                if (frame == u32(std::lround(ms.start / dt))) {
                    const i32 n = player.matAnimChannelSet(ms.target, ms.channel, ms.on != 0);
                    std::printf("%6u %7.3f matanim %s channel 0x%X %s: %d levels\n", frame, frame * dt,
                                ms.target == 0   ? "zombie"
                                : ms.target == 1 ? "weapon"
                                                 : "arms",
                                ms.channel, ms.on ? "on" : "off", n);
                }

            // --drc-level: the Prepper pad's level set before its frame
            for (const ItemGive& g : drcLevels)
                if (g.frame == frame) {
                    const bool ok = player.drcLevelSet(g.type);
                    std::printf("%6u %7.3f drc level %d%s\n", frame, frame * dt, g.type, ok ? "" : " refused");
                }

            // --shortcut: the shortcut discovered before its frame
            for (const ItemGive& g : shortcuts)
                if (g.frame == frame) {
                    const bool ok = player.shortcutDiscover(g.type);
                    std::printf("%6u %7.3f shortcut %d discovered%s\n", frame, frame * dt, g.type,
                                ok ? "" : " refused");
                }

            // --give-item: the items given before their frame
            for (const ItemGive& g : itemGives)
                if (g.frame == frame) {
                    const bool ok = player.inventoryItemGive(g.type, g.count, g.countMax);
                    std::printf("%6u %7.3f give item %d count %d%s\n", frame, frame * dt, g.type, g.count,
                                ok ? "" : " refused");
                }

            // --mission, --custom-bits: at `start`, before the frame
            for (const WeatherSet& w : weatherSets)
                if (frame == u32(std::lround(w.start / dt)))
                    std::printf("%6u %7.3f weather set %d: %s\n", frame, frame * dt, w.target,
                                player.weatherSet(w.target) ? "done" : "refused");
            for (const MissionAct& m : missionActs)
                if (frame == u32(std::lround(m.start / dt))) {
                    static const char* const kActions[] = {"activate", "validate", "silence", "osilence", "reset"};
                    const bool done = player.missionAct(m.action, m.mission, m.objective);
                    std::printf("%6u %7.3f mission %s %d %d: %s\n", frame, frame * dt, kActions[m.action], m.mission,
                                m.objective, done ? "done" : "refused");
                }
            for (const CustomBitsSet& c : customBits)
                if (frame == u32(std::lround(c.start / dt))) {
                    const bool done = player.customBitsSet(lib, c.name, c.set, c.clear);
                    std::printf("%6u %7.3f custom bits %s +0x%X -0x%X%s\n", frame, frame * dt, c.name.c_str(), c.set,
                                c.clear, done ? "" : " (no object)");
                }

            for (const BedUse& b : bedUses)
                if (frame == u32(std::lround(b.start / dt))) {
                    const u32 key = lib.keyByName(b.name + ".obj");
                    const bool used = key && player.bedUse(key);
                    std::printf("%6u %7.3f bed use %s: %s\n", frame, frame * dt, b.name.c_str(),
                                used ? "done" : "refused");
                }
            for (f32 time : zombieLootTimes)
                if (frame == u32(std::lround(time / dt)))
                    std::printf("%6u %7.3f player zombie loot handed over %d\n", frame, frame * dt,
                                player.playerZombieLootTake());
            for (const std::string& name : zonePairObjects) {
                const std::string text = player.zonePairs(lib, name);
                std::size_t from = 0;
                for (std::size_t to; (to = text.find('\n', from)) != std::string::npos; from = to + 1)
                    std::printf("%6u %7.3f zone-pairs %s\n", frame, frame * dt, text.substr(from, to - from).c_str());
            }

            for (const MdfActive& m : mdfActives)
                if (frame == u32(std::lround(m.start / dt))) {
                    const bool done = player.mdfActive(lib, m.object, m.type, m.rank, m.on != 0);
                    std::printf("%6u %7.3f mdf active %s class 0x%X rank %d %s%s\n", frame, frame * dt,
                                m.object.c_str(), m.type, m.rank, m.on ? "on" : "off", done ? "" : " (no modifier)");
                }
            for (const ObjectApply& item : objectApplies)
                if (frame == u32(std::lround(item.start / dt))) {
                    const bool done = player.objectApply(lib, item.object, item.on != 0);
                    std::printf("%6u %7.3f object apply %s %s%s\n", frame, frame * dt, item.object.c_str(),
                                item.on ? "on" : "off", done ? "" : " (no object)");
                }
            for (const ScriptCall& call : scriptCalls) {
                const u32 first = u32(std::lround(call.start / dt));
                const u32 period = call.period > 0.0f ? std::max(1u, u32(std::lround(call.period / dt))) : 0u;
                if (frame == first || (period && frame > first && (frame - first) % period == 0)) {
                    const i32 result = player.scriptMethodCall(lib, call.object, call.className, call.rank, call.method,
                                                               call.argument, call.argument1, call.stockObject);
                    std::printf("%6u %7.3f call %s %s[%d].%s(%u) -> %d%s\n", frame, frame * dt, call.object.c_str(),
                                call.className.c_str(), call.rank, call.method.c_str(), call.argument, result,
                                result == -4
                                    ? " (no object)"
                                    : (result == -3 ? " (no method)" : (result == -2 ? " (no instance)" : "")));
                }
            }

            for (const EvalTriggers& item : evalTriggers) {
                const u32 first = u32(std::lround(item.start / dt));
                const u32 period = std::max(1u, u32(std::lround(item.period / dt)));
                if (frame >= first && (frame - first) % period == 0) {
                    const i32 passed =
                        player.sequencerTriggersRun(lib, item.object, item.sequence, item.execution != 0);
                    std::printf("%6u %7.3f eval %s triggers %s: %d passed%s\n", frame, frame * dt,
                                item.execution ? "execution" : "activation", item.object.c_str(), passed,
                                passed == -2 ? " (no object)" : (passed == -1 ? " (no sequencer)" : ""));
                }
            }

            for (const AreaChange& change : areaChanges)
                if (frame == u32(std::lround(change.time / dt))) {
                    const bool done = player.testAreaChange(change.state, change.map);
                    std::printf("%6u %7.3f area change %08X map %d: %s\n", frame, frame * dt, change.state, change.map,
                                done ? "done" : "not in play");
                }
            for (const Teleport& t : teleports)
                if (frame == u32(std::lround(t.start / dt))) {
                    const f32 c = std::cos(t.yaw * 0.017453292f), sn = std::sin(t.yaw * 0.017453292f);
                    Gear::Mat4 m = Gear::Mat4::identity();
                    const Gear::Vec3 axes[3] = {{sn, -c, 0}, {c, sn, 0}, {0, 0, 1}};

                    for (int col = 0; col < 3; col++) {
                        m.at(0, col) = axes[col].x;
                        m.at(1, col) = axes[col].y;
                        m.at(2, col) = axes[col].z;
                    }

                    m.at(0, 3) = t.x;
                    m.at(1, 3) = t.y;
                    m.at(2, 3) = t.z;
                    player.teleport(m);
                    std::printf("%6u %7.3f teleport %.3f,%.3f,%.3f yaw %.1f\n", frame, frame * dt, t.x, t.y, t.z,
                                t.yaw);
                }
            Gear::perf::frameBegin();
            const auto frameStart = Gear::perf::Clock::now();
            f32 frameDt = dt;
            if (jitterSeed && frame >= jitterFirst && frame <= jitterLast) {
                // xorshift32: one draw a frame between the switch's two times
                jitterSeed ^= jitterSeed << 13;
                jitterSeed ^= jitterSeed >> 17;
                jitterSeed ^= jitterSeed << 5;
                frameDt = (jitterMin + (jitterMax - jitterMin) * f32(jitterSeed & 0xFFFFu) / 65535.0f) * 0.001f;
            }

            player.frame(frameDt, step.input);
            Gear::perf::frameEnd(
                std::chrono::duration<double, std::milli>(Gear::perf::Clock::now() - frameStart).count());
            frame++;
            afterFrame(frame, true);
        }
    }

    if (!soundWav.empty()) {
        std::ofstream wav(soundWav, std::ios::binary);
        if (!wav) {
            std::fprintf(stderr, "can't write %s\n", soundWav.c_str());
            return 1;
        }

        auto u32le = [&](u32 v) { wav.write(reinterpret_cast<const char*>(&v), 4); };
        auto u16le = [&](u16 v) { wav.write(reinterpret_cast<const char*>(&v), 2); };
        const u32 bytes = u32(soundPcm.size() * sizeof(i16));

        wav.write("RIFF", 4);
        u32le(36 + bytes);
        wav.write("WAVEfmt ", 8);
        u32le(16);
        u16le(1);
        u16le(2);
        u32le(sound->outputRate());
        u32le(sound->outputRate() * 4);
        u16le(4);
        u16le(16);
        wav.write("data", 4);
        u32le(bytes);
        wav.write(reinterpret_cast<const char*>(soundPcm.data()), bytes);
        std::printf("sound WAV %s: %.2f s\n", soundWav.c_str(), f64(soundPcm.size()) / (2 * sound->outputRate()));
    }

    return 0;
}
