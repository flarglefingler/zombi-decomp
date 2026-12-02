// ZOMBI --headless <Data dir> [--wog <level state> | world key hex...] [--input <script>] [--fps 60] [--every N]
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
//           [--console FRAME,TEXT] [--teleport T,x,y,z,yawDeg] [--dialogs] [--subtitles] [--loot NAME]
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
// --name-tag-places (ours, co-op) adds, for each name tag, its place in five window sizes as the overlay puts it and as
// the game's own projection (CAM_View3Dto2D across the game's viewport of the window) does (Overlay/NameTagPlace).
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
// past 2 cm (Tools/Play/MotionListing.h).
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

#include "Gear/Logging/DebugSwitches.h"
#include "Tools/Play/HeadlessRun.h"
#include "Tools/Play/PlayerTool.h"

int headlessMain(int argc, char** argv) {
    Host::Tools::HeadlessRun run;

    return run.execute(argc, argv);
}
