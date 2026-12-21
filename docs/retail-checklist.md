# Retail checklist

Every check that only the retail PC game can settle, in one place, grouped by where you stand in the game so a sitting needs as few saves and levels as possible. Written 2026-11-14 from [marker-sweep.md](marker-sweep.md) section 4, [open-traces/c.md](open-traces/c.md) (every C row, including OT-1208 and OT-1212 to OT-1217), the retail lines of [known-bugs.md](known-bugs.md), [deviations.md](deviations.md), [roadmap.md](roadmap.md) and the specs they point to, and the reports of the last sessions.

Why the checks exist: the rule is "match the original" ([fidelity.md](fidelity.md)). Where the exe, the DLL and the data are fully traced, our code mirrors them and nothing needs checking. A check is here when the trace is done but the retail game's own look, sound or timing could differ for a reason the trace cannot see (a driver, a platform layer, a rule we could not read). Each item says what to do, what to look at, and what each outcome means for our code. You do not need to know how the engine works to do them.

Each item has a tick box. After a sitting, tell the next session which boxes you ticked and what you saw; the session then closes the open-trace row (same), or turns it into a fix with your observation (differs), or leaves it (cannot tell). Item numbers are `<sitting>.<n>`, so "5.7 differs: the smoke is bright" is enough to name one.

## How to report

Keep it cheap: a sentence per item is plenty. For each ticked item say **same**, **differs** (and how) or **cannot tell**.

**From the retail game** (the thing being compared):

- A screenshot (or a short phone video, a stopwatch time, or just words) of what retail shows. Say the place: level, mission, save, and where you stand (the Notebook / map and the on-screen position help; the items give coordinates where they matter).
- For sound items: say what you heard, and whether you used headphones or speakers.
- For timing items: a stopwatch, or a screen recording at a known frame rate (60 fps is enough).

**From our port** (only when an item asks you to compare, or something goes wrong in it):

- A screenshot **with the status overlay on**: start ZOMBI with `ZD_OVERLAY=1` in the environment (see [engine.md](engine.md), The status overlay). It prints the build, the frame rate, the level and the player's position, angle and state over the picture. Name the same place as in retail.
- For a freeze, a soft lock or a wrong sound, start the window from a terminal with the trace switch the item names and send the file it writes (details in [engine.md](engine.md)):
  - `ZD_LOOT_TRACE=1 ZOMBI > /tmp/loot-trace.txt` for anything with looting (the loot kneel with no screen).
  - `ZD_DOOR_SAVE_TRACE=1 ZOMBI 2> doors.txt` for doors that come up locked or with a changed code after Continue (it prints every door record read and written, with the map).
  - `ZD_NAN_TRACE=1 ZOMBI 2> nan.txt` for a freeze or an object that vanishes or flies off (it names the first thing that wrote a non-finite position; `ZD_NAN_TRAP=1` with it stops at the first one for the debugger). Known bug #258 was this.
  - `ZD_AUDIO_STATS=1 ZOMBI` for crackling or dropouts (it prints the worst audio callback against its budget every 10 s).
- Send the `ZombiU_data_N` save files only if an item says so, and **back your real saves up first** (copy the whole `~/Library/Application Support/zdecomp/saves` folder, and your retail `Saved Games` folder). A run of an old build once overwrote a real save; sessions now isolate their own, but your own window does not.

**Do not fix it yourself**: if retail differs, the worst thing is to guess at the cause. Describe what you saw.

## Do these first

Six checks answer the most open rows for the least time:

1. **2.14 the walking speed** (a stopwatch on 20 m): settles OT-1195, one trace.
2. **6.1 the green glow on dead carriers** (the injector empty, the Brick Lane lab): six rows are this one question.
3. **6.2 one minimap screenshot** at a known place: unblocks OT-0137.
4. **5.1 the lockpick on a pad** (retail PC, ease the left stick back to the centre) and **the dots** on two doors in a row.
5. **3.1 when the shove starts** (hold, then tap the left mouse), **4.1 the loot stall** and **9.5 the doors after Continue**: each is a live report from your own play.
6. **5.10 and 10.4 the glow of lamp bulbs**: whether the bloom pass shows at all.

## Which save for which sitting

The sittings follow the story, so one pass through the campaign (saving at the points below) collects almost everything. If you only have one late save, the sittings marked *works from a late save* can be done from it through the macro map (the shelters and manholes) or the Revisit states.

| Sitting | Where | Save / state needed | Works from a late save | Time |
|---|---|---|---|---:|
| 1 | Title screen, display, menus | none | yes | 30 min |
| 2 | M00-M01 Safe House and its subway | a new game (or the first save) | partly (the rooms, not the first minutes) | 60 min |
| 3 | Anywhere: weapons, input, ragdolls, listening | any save with pistol, bat, torch; a pad for the pad items | yes | 45 min |
| 4 | M02 Brick Lane supermarket and the market | the M02 state before the hanged zombie is cut down | no (the hanged corpse is M02 only) | 30 min |
| 5 | M04-M05 Front Gates and the Front Swamp | a save at the Front Gates in rain, with the lockpick; the Front Swamp's red tent shelter | partly | 60 min |
| 6 | M06 Brick Lane lab, the Palace and the Buckingham bunker | the M06 state with the auto-injector empty; a save at the Palace | no | 50 min |
| 7 | M08 Ravens Flat and the supermarket's freezer | the M08 state | no | 30 min |
| 8 | M09-M10 Swamp, Tower beach, catacombs | M09 and M10 saves | no | 40 min |
| 9 | M11 Gas Station and M12-M13 Nursery | M11, M12 and a Revisit save after M12 | partly | 50 min |
| 10 | M14 Circus arena and the church | M13/M14 | no | 40 min |
| 11 | M15 Front Gates yard, the bunker vault | M15 | no | 25 min |
| 12 | M16-M17 and both endings | a late save at M16 | no | 60 min |
| 13 | Saves and loads: retail saves in the port, banners, respawns | a retail save folder, any saves | yes | 30 min |

## Already done

Confirmed by you in the retail game; nothing left to check. Kept here so nobody asks again.

| What | Result | Date | Ids settled |
|---|---|---|---|
| The Nursery's floor fall: the post-processing returns to normal over about 2 s (the fall event's block, priority 255, fades 0.2 s in and 2 s out) | **DONE, matches** | 2026-11-14 | the timed cross-fade of the fall event ([formats/postprocess.md](formats/postprocess.md), Timed cross-fades); no OT row |
| The ending film's zombie crowd walks about 5 m below the helicopter, not in place | **DONE, matches** | 2026-11-14 | OT-1214 |
| The ending's trigger (what starts it) matches retail | **DONE, matches** | earlier (roadmap, campaign) | part of OT-0933 (the route's timing and the credits' keys stay open: Sitting 12) |
| The bed's wake-up landing sound: the PC game plays it | **DONE, matches** | 2026-11-12 | OT-1198, known-bugs #243 |
| The arena pistol over the first-person hands after the M13 to M14 trap ladder was the port's own, never seen in retail | **DONE, retired** | 2026-11-12 | OT-0860, OT-0842, known-bugs #218 |
| Left click without aiming shoves, with any melee weapon (aim plus left click swings) | **DONE, matches** | 2026-10-01 | [gameplay/melee.md](gameplay/melee.md); OT-1201 asks only *when* the shove starts |
| Gore: wounds land away from where you hit a standing zombie's head | **DONE, matches** | 2026-10-01 | item 9 of the gore checks (inside OT-0775) |
| The Jammer's ghost runs at the player by its animation | **DONE, matches** | 2026-10-08 | item 8 of [gameplay/zombie_types.md](gameplay/zombie_types.md) 15 (inside OT-0871) |
| A bolt-action or pump gun ejects no casing on the bolt pull unless it was the last round | **DONE, matches** | 2026-10-08 | known-bugs #103 |
| The Front Gates' distant scream kit never plays | **DONE, matches** | earlier | R19 in [sound_audit/retail-checks.md](sound_audit/retail-checks.md), known-bugs #240 |
| The cricket bat was in the hands when it rained (the wet-bat report) | **DONE, matches** (fixed: `weather_weapon_switch`) | 2026-11-13 | the weapon half of OT-0925 / OT-0855; the arms half is open (Sitting 5) |
| The Palace vent grab's blank frames: you saw the flash in the port and expect retail to have it | seen in the port; retail still open | 2026-11-13 | known-bugs #248 (Sitting 6.6) |
| The third-person puppet change (when the third-person copy is made, T100's retirement) | **Skip**: only the order of random draws changes, nothing observable | 2026-11-14 | T100 |

---

## Sitting 1. Title screen, display and menus (no save, 30 min)

Run the retail PC game, not ours, windowed first. Anything you cannot find in the options, say so.

- [ ] **1.1 A window that is not 16:9.** Settles OT-0764, OT-0766, OT-0808, OT-0814 (T313, T282).
  Do: run retail windowed at 1440x900 (16:10) and 2560x1080 (21:9), and fullscreen at 16:10 or 21:9 if you can; also plain 16:9. Look at the boot logos, the start screen, the main menu, a level, the pause menu, the minimap in the corner. Resize the window while the pause menu is open.
  Look at: (a) are there bars, and what colour: ours are (18,18,18) at 16:9 with the whole picture and the pause menu inside a centred 16:9 rectangle; (b) during the logos and the front end, before the game's own screen clear, do the bars flash or show old picture; (c) in a letterboxed window, is the mouse cursor on the menu row it highlights, or offset by the bars (the exe's own pointer is shifted by the bars: OT-1204); (d) does the minimap's picture-in-picture rectangle sit where the 16:9 fit puts it.
  Same: close T313's retail wording and the T282 fit text. Differs: each difference is a small fix in the viewport rule, the boot quad or the pointer's feed; say which of (a) to (d).

- [ ] **1.2 Boot logos and the launch screen.** Settles OT-0798, OT-0799, OT-0800, OT-0827 (T111, T114).
  Do: start retail and watch, with the sound on and a screen recording if you can: the Ubisoft logo film, then the SR (SteelSeries) logo film, then the launch screen (title and copyright line). At a 4:3 or 21:9 window too.
  Look at: how long each logo plays; when its sound starts and ends against the picture; how loud it is; whether the launch screen is stretched, letterboxed or cropped, and whether it is upright (ours flips the texture coordinates).
  Same: close T111 and T114. Differs: the logos' frame timing, the Bink speaker volume or the launch screen's fit is a small fix; tell us the numbers.

- [ ] **1.3 The title screen: music, fullscreen, the idle movie.** Settles OT-0805, OT-1193 (closed 2026-11-13, retail check kept), the start screen part of OT-0915.
  Do: reach the start screen ("Press ... to start") and leave it alone. Before pressing anything, listen for any extra track and note whether the window is fullscreen with VSync. After about 30 seconds a film should start (a zombie close-up in black cinematic bars, the menu music gone, the film's own loop sound). Let it run (it lasts about 28 s) and see the prompt and music return by themselves. Then do it again but move the mouse and press an arrow key a few seconds before the 30 s; then start a third time and press a key or a pad button during the film.
  Look at: which film plays (ours is the loading film `Cine_Loading.PC.bik`); does moving the mouse postpone it (ours says no: nothing resets the idle time but entering the start screen); does the arrow key postpone it (ours: no); is its sound (the loop) audible; after a key press does the prompt return at once and the next film start 30 s later.
  Same: close OT-1193 and the retail note in [gameplay/flow/front_end.md](gameplay/flow/front_end.md) 1.1. Differs: if the mouse or a key does postpone it in retail, the idle rule in the start screen's update (`startScreenUpdate`) is wrong; if another film plays, the object the state names is.

- [ ] **1.4 Which keys drive the menus; the menus' click areas.** Settles OT-0893, OT-0894, OT-0829, the menu part of OT-0915.
  Do: at the start screen, main menu, options pages and the pause menu press W, S, A, D, Space, Q, E, Tab, Enter, Return and Esc, one at a time; then click on the left edge, the label and the right edge of each row of the main menu and the options (the left and right edges of a slider or choice row adjust it, the label clicks it).
  Look at: which keys move the highlight or confirm, and whether the start screen's "any action" accepts them. Ours acts only on Return, the keypad Enter (VK 0x0E), Esc, the arrows and Delete. For the clicks: which part of a row does what (left/right adjust, click).
  Same: close T122 and the menu hit-region note. Differs: the menu controller's second keyboard binding set (W/S/A/D, Space, Q, E) is then real and we need to add it; say which keys.

- [ ] **1.5 A clean install's settings, the pad's values and the display options.** Settles OT-0892, OT-0795, the display-options part of OT-0857 (T115).
  Do: on a retail install with no save folder (move your `Saved Games\Ubisoft\ZOMBI` folder aside and keep it, never delete it, or use another Windows user), start the game once, open Options > Controls and take a screenshot of every page, then quit and send the new `ZombiU_global` save file. Then open the display options (window mode list, gamma) and screenshot them. With your pad, open the controls test or just look in the pause menu and play: note the stick's rest value (any drift), the full-tilt values and a trigger half pressed if the game shows them.
  Look at: whether the default key bindings equal our 132 PC defaults (ours treat an all-zero 165-entry binding array as "missing" and apply them); the list of window modes and the gamma control; any pad dead zone you can feel.
  Same: close T115 and T63 (2). Differs: the default binding table or the options pages differ; send the file and the screenshots. (The pad check is low value; skip it if the pad feels normal.)

---

## Sitting 2. New game: the Safe House and its subway (M00-M01, 60 min)

Needs: a **new game** (a new profile; back your real saves up first), played from the bedroom to the Safe House's subway; the later items work from any Safe House save. Place names are the ones in the Notebook; positions are given only where a spot matters.

- [ ] **2.1 What you start with, and a reborn survivor.** Settles OT-0839, OT-0841, OT-0913 (first part), OT-1208.
  Do: start a new game. Note what you hold at the start (no gun until the bat), take the bat, then get the pistol from John Doe's bag, and look at the bag's loot popup (one line per pickup, older lines moving down). Then die on purpose to a subway zombie and look at the next survivor: the outfit, name and voice of each of your first six lives, what a reborn survivor holds, and the former survivor's body and what it carries. Open the backpack before and after you have the bag, and press Tab with no bag. For OT-1208, start two separate new games from a cold launch of the game, play the same first minutes (bedroom to the first outdoor map) and write down the first lost-weapon and ammunition placements the Notebook / map and the spawners show (the supermarket's handgun-ammunition spawners).
  Look at: the pistol from John Doe's bag has 8 rounds, 9 spare and a first-aid kit; a reborn survivor has the bat out, the pistol at 6 rounds, no spare and the torch full; the weapon wheel; with no backpack Tab does nothing and a handgun-ammunition box goes into a new slot while one of the first 12 is free; the six survivors' outfits and names; whether the two new games deal the same loot.
  Same: close OT-0839, OT-0841 and the firearms / inventory retail lines; OT-1208 same means the rand() order we mirror is right. Differs: a different starting kit or rebirth kit is a data-table fix in the player's start; a different loot deal between two runs reopens the random-draw order (OT-0387) as a trace.

- [ ] **2.2 The first banners, the objective lights, the Prepper's lines.** Settles OT-0913 (rest), OT-0936, OT-0850 (the first load), OT-0404 (optional).
  Do: on the first arrival in the Safe House note: the opening objective's banner and how long it stays before and after you take the bag; the Safe House's objective lights; the tutorials that stay on screen (known-bugs #105); whether you ever hear the Prepper's radio lines 27 and 46 in M01, and the two lines that may be lost (#101). In the first 5 seconds also count the zombies that stand or lie about (the 17 dead bodies in the subway and by the hub, the hanged man, the two roamers, the office one): our census says 21 of the 34 spawners are applied at first arrival and it only needs a count if you are looking anyway (OT-0404).
  Look at: the lines heard or missing; the tutorials that never go away; the counts.
  Same: close OT-0913, OT-0404 and the roadmap line. Differs: a line we never play means a sequence in the M01 script (the AND over an empty trigger) is missing; a different count means a spawner we apply or skip wrongly.

- [ ] **2.3 A zombie loses you round a corner; noise radius; crawl; one attacker.** Settles OT-0872, OT-0873, OT-0874, OT-0879, OT-0876, OT-0745.
  Do (all in the subway hall and its south corridor):
  (a) Let a roaming zombie see you, then **walk** (do not run) round a pillar and into the south corridor.
  (b) Run past a zombie's back at 6 to 8 m in the open, then walk past a different one the same way.
  (c) Lead a zombie to the vent north of the hall (3 m high, crouch height).
  (d) Shoot a zombie's shin until the leg comes off.
  (e) Let two zombies reach you together.
  (f) Let a zombie chase you, then walk sideways across its path 3 to 5 m ahead.
  (g) Stand so that the blinking info panel (`PFB_VFX_InfoPanelBlink`) is between you and a zombie that has seen you, and see whether the zombie keeps seeing you through it.
  Look at: (a) it keeps coming about 1 s, walks to where you were about 1 s later, stands and looks 5 s (up to 10 s), then wanders within about 2 m; if it rounds the corner and finds you out of view past 4 m by path, something else is going on; (b) running turns it at 8 m, walking does not; subway roamers must never run; (c) it gets on its stomach at the mouth, crawls through and stands up, taking about 10 s (4.7 m crawled at 0.5 m/s, not a 6 s walk); (d) it falls, rises as a crawler and crawls after you for good, attacking from the ground at about 0.5 m/s; (e) one punches or grabs, the other waits within reach, and no second punch lands while you are grabbed, struggling or bitten; (f) its head turns ahead of its body, easing in about 0.5 s, up to about 70 degrees sideways and 60 up and down, never the wrong way when you are behind it, and a headless zombie does none; (g) our zombie's sight line is not blocked by the panel (an object whose AI class the gamecode does not implement gets no collision body, T22 (1)).
  Same: delete the zombies.md 5.x retail lines. Differs: (g) if the panel blocks the sight line in retail, the panel needs a body (T22); otherwise a different timer or radius is a value in the bunny actor's lose-target, noise or head-look code (A-24 is where an unexplained timer would go); say which sub-item and the seconds.

- [ ] **2.4 A ladder with a zombie behind you.** Settles OT-0863, OT-0875 (the Safe House half).
  Do: at the Safe House exterior ladder (about (-38.5, -35.5, 61)) climb with a zombie chasing you, and watch where you leave the ladder; watch any zombie that climbs.
  Look at: only evolved or super zombies (fast, run from the start) ever climb after you, and only upward; a normal zombie stops at the foot. Where one climbs, note level, ladder, whether it goes straight up or rung by rung, and its exit position and orientation. (The Tower dock ladder by the Remington is in Sitting 8.)
  Same: close T280 and the zombies.md ladder lines. Differs: the ladder's two-node follower or its exit placement is wrong; send a clip.

- [ ] **2.5 Bodies and props: the subway at the start.** Settles OT-0750, OT-0753, OT-0904, OT-0752 (the start part), OT-0901, OT-0903.
  Do:
  (a) Walk straight into a lying dead body ahead of the hub stairs (`LD_Spawner_Dead_01($DAD)_4`, about (-0.57, 2.35)) at walking speed, keep walking, then stop just past it.
  (b) Walk into the detergent drum and the cones at walking speed.
  (c) At the start of the level watch the hung man (does the neck look stretched for the first 3 s, then the cord at the neck?) and the 17 dead bodies settling; kill the first roaming zombie in the first seconds.
  (d) Bat a zombie four times quickly; watch the knock-down, its get-up (about 2 s of blending from where it lay) and hit it while it lies.
  (e) Headshot a zombie in a hat and watch the hat; cut a limb off and watch the dangling flesh.
  Look at: (a) the body is shoved about 3 m ahead at a bit under walking speed; (b) how far the drum is pushed and whether a cone tips over; (c) the neck (known-bugs #106), whether the first kill ragdolls limp or plays its death animation; bodies stay still while you look at them, then go limp after some seconds and slide on slopes and stairs, their limbs passing through each other; (d) the body lies limp where it fell and a hit on the ground jolts it and it settles; (e) the hat bounces and comes to rest, the flesh swings with the zombie.
  Same: delete the motion.md 12 retail lines. Differs: a physics A row (A-01 / A-02) with the distance or time you saw.

- [ ] **2.6 Torch volumes, a shadow through a spot, bullet trails.** Settles OT-0777 (Safe House SAS 3 half), OT-0760, OT-0767, OT-0768 (T317).
  Do:
  (a) In the Safe House's SAS 3 room switch the torch on and off and compare how bright the room is.
  (b) Find a door that swings through a spot light's shadow (a Safe House or shelter door with a spot nearby) and watch its shadow while it moves.
  (c) In a lit yard and in the dark fire the pistol and the shotgun and look for a trail from the muzzle.
  Look at: (a) a change in ambience with the torch (our torch changes none; no script links the torch to those volumes); (b) the shadow updating smoothly each frame; (c) any visible bullet trail streak.
  Same: close the player.md lines and T317 (4). Differs: (a) the volumes are linked to the torch somewhere we did not find; (b) the spot's shadow map must redraw every frame, not only when casters change (T26 (2)); (c) trails need drawing: the unapplied header read for trails is wrong (`K3D/EffectModifier.cpp`). Repeat (a) in the supermarket (Sitting 4) and the Buckingham bunker (Sitting 6).

- [ ] **2.7 The Safe House's doors, shutters and keycards.** Settles OT-0929 (Safe House part), OT-0807 (the lone-player half), OT-0757.
  Do:
  (a) At the card-lock doors (the grid doors, the two plain wooden ones, the restroom's two) read the prompt and press E.
  (b) Press E on a shutter (type 10, no text).
  (c) Stop a door on yourself (stand in its path while it moves) in the Safe House.
  (d) If you find a hidden sliding door (`GPE_Secret_Door`; we do not know where), stand on it as it moves.
  Look at: (a) the prompt "USE KEYCARD" and on E "Keycard Required" with the handle rattle; (b) whether E on a shutter does anything visible (ours shows nothing); (c) is a lone player stuck when a door stops (ours: no); (d) are you carried with it.
  Same: close the doors.md 11.1a checks and #37's lone-player half. Differs: each is a small door fix; (d) differing means the COB father rule (OT-0468) is wrong for the secret door.

- [ ] **2.8 Sleeping: the mine beside the bed, planks, the saving screen, the shelf.** Settles OT-0868, OT-0937, OT-0912 (the bed part), OT-0848.
  Do: plant a mine about 1.4 m from the Safe House bed (`WP_LD_Trigg_REST`) and sleep. Nail a barricade slot (Q, "NAIL BARRICADE"), sleep, then Continue. Watch the saving screen. At the Safe House shelf (the commode) let it put you down and listen for a landing sound.
  Look at: the mine detonates 0.4 s after the bed swaps the player body, before the sleep's save (that is what the traced library step says); the planks you nailed are gone after Continue (#148: the code says so); the saving screen lasts about 1.5 s and says "Saving..."; at the shelf, record the sound and the camera when it puts you down (our gap is 11 mm between the shelf z 57.9244 and the floor 57.913).
  Same: close T168 (the saving screen), known-bugs #148 and the player.md shelf line. Differs: the mine's timing is a library or sleep order fix; the plank slot saving means the door's save bit is wrong (the door code, known-bugs #148); a landing sound at the shelf means a ground report we do not make.

- [ ] **2.9 Workbench and the CCTV app.** Settles OT-0833, OT-0834, OT-0836, OT-0851 (census retail checks).
  Do: open the workbench and listen for any sound of its own beyond the notices (open, close, craft). Open the CCTV GamePad app (app 27), open a ward's popup and use the pointer or the pad. While in the Safe House's menus, look for any GamePad or online element (the `dps_app_*` screens) on screen at any time (OT-0836: expect none), and any developer text label (OT-0851: the `TextDisplayer` labels, the one in M03's `LD_TextDisplayer`).
  Look at: workbench sound; the popup list's pointer animation and whether pad and mouse behave the same; any GamePad UI on the PC build.
  Same: close T271, T286, T321. Differs: add the workbench sound kit, or the CCTV popup pointer animation.

- [ ] **2.10 Death and rebirth.** Settles OT-0882, OT-0898, OT-0908 (1 to 6), OT-0797.
  Do: die in several ways. (a) In a level with a roaming zombie die and watch the death screen. (b) Die inside the subway's no-respawn zone (`LD_ZDE_NoPlayersZombies*`) and look where the former survivor's zombie appears. (c) Die and watch the loading transition: what is on screen between the death fade and the respawned view (frozen last frame, black, a loading camera, the front-end camera) and for how long. (d) Look at the recap, Continue timing, the fade, the generated name and age, and the real loot screen of a former survivor; compare former survivors at scores 499, 500, 1999 and 2000 if you can arrange them. (e) With a spare profile: die to a zombie's grab, confirm through the credits and open the Survival slot ("SURVIVAL MODE / You are dead", choosing it asks "This game is over"); a punch or fall death the same.
  Look at: (a) the zombie stands idle at its point while the death screen shows; (b) it waits at the zone's object, not where the survivor fell; (c) the loading camera (ours holds its last camera one frame); (d) timings and names.
  Same: close death.md's retail list, T103 and T317. Differs: each is a fix in the death or rebirth flow with the thing you saw.

- [ ] **2.11 The Safe House's sound.** Settles OT-0809, OT-0815 (shutter half), OT-0866 (reverb half), SA-024 (N-C-01), OT-0861 (footsteps half). *(d), the aimed walk's footsteps, done 2026-11-30: retail pairs the same way, known-bugs.md 290 closed as reproduced.*
  Do: with the music low and the effects up, headphones if you have them: (a) climb and descend the metal shutter and listen to the slide sound; (b) walk living room, corridor, subway and listen to the reverb change (the Warehouse reverb in the hall and living room, Indoor in small rooms, the cross-fade in a doorway, the tail ending when you leave a room, the ambience and music dipping, a silent holster); (c) if you can capture the audio of one loud sound in the hall (a shot or a zombie's bang) as a recording, keep it: it is the reference for the reverb; (d) the aimed walk's footsteps, the protocol after this paragraph.
  Look at: the slide's start and stop; the reverb's length and tone against ours (ours is a stand-in comb model of XAudio2's reverb, SA-024); and the aimed walk's footsteps (d). For (d), in the Safe House living room with the Browning (or the pump shotgun or the Remington 770; the bat and the crossbow have no animation steps in their aimed walk): (1) stand still, hold RMB, then hold W and walk five steps; (2) walk forward with W for about 2 s, then press and hold RMB while still holding W, and walk five steps; do (2) ten times, releasing everything between, and for each try write down whether two steps of different feet sound within about 0.1 s of each other, in the first two seconds after the sights go up; (3) walk aimed in a straight line for 10 s. Ours: (1) one step every 0.68 s, left and right alternating, none doubled; (2) a close pair (a left and a right step 0.02 to 0.15 s apart) within the first 2 s of the sights in 6 of 8 tries (walking 100 to 156 frames before the aim, 1.7 to 2.6 s), 2 to 5 pairs in the first 4 s; (3) pairs come and go (`tools/check_aim_footsteps.py` prints ours; the Safe House room's floor makes the speed vary, so ten metres of open floor are cleaner).
  Same: close SA-024's text and the roadmap line. Differs: for audible reverb differences send the recording (the XAudio2 parameter block needs a retail capture at a known room); the aimed walk: if retail shows (1) single steps and (2) the pair in about half the tries or more, it does what we do (the DLL's code, the animation's data and the sound categories are the same, [player.md](player.md) Aimed footsteps and floor material): close known-bugs.md 290 as a reproduced original defect and OT-0861's footsteps half. Differs: (2) never or hardly ever shows the pair in retail, so an input is different (the speed the player has when the sights go up, the phase of the aimed animation's cycle, the foot the speed-timed steps are on): send the ten tries and, if you can, a video with sound of one aim start; known-bugs.md 290 stays open and those three are what to trace next.

- [ ] **2.12 Animals: the Safe House can rat.** Settles OT-0779, OT-0905 (rat half).
  Do: walk up to the can from the east and from the north (the zone starts at x -50.04 and y -36.82), walk into its zone, hit it with the bat, kick it.
  Look at: where the rat runs; the bat kills what it touches and the kick does not.
  Same: close the ambient_animals.md rat line. Differs: the rat's zone start or the kick are wrong (A-20 area). (Crows are in Sittings 4 and 7.)

- [ ] **2.13 Finishing a sleeper, and looting from both sides.** Settles OT-0867, OT-0922.
  Do: shove a flat corpse from about 1 m; hit a sleeping zombie (SLEEPING_FRONT_HIT, then SLEEPING_FRONT_TO_STANDUP); watch the finishing-blow prompt while a sleeper or a knocked-down zombie gets up. Loot a fallen zombie standing at its head side and then its feet side, and a container.
  Look at: the kick misses a flat corpse unless a part sticks out (its capsule ends 0.43 m above the floor); the prompt's timing and its head-height and stance gates; you approach from your own side with the camera third-person.
  Same: close the melee.md 6 and loot.md lines. Differs: a melee or loot-approach fix; the loot deferral was at your request (2026-10-18).

- [ ] **2.14 The walking speed.** Settles OT-1195 (the DYN's flag 8, `OBJ_PosSetCut`). One stopwatch run; do it first.
  Do: on a straight, flat stretch of known length (the Safe House's hall, or any 20 m you can measure along a wall) walk forward with W only and time it (a stopwatch, or a recording at a known frame rate); then sprint the same stretch. A zombie's chase speed shows the same ratio if you want a second reading.
  Look at: the settings say walk 3.0 m/s and run 4.9 m/s; the DYN as traced (flag 8 set by every placement and never cleared) gives about 3.3 m/s walking and about 10 % over 4.9 m/s running. About 3.0: retail does not keep the flag (something clears it that the trace did not find). About 3.3: the flag is right.
  Same: about 3.0: leave things as they are (the flag is off by default; `ZD_CUT_SKIP_REST=1` turns it on) and close the row. Differs: about 3.3: tell us and it becomes the default (`OBJ_PosSetCut` sets flag 8 for the player).

---

## Sitting 3. Anywhere: weapons, input, bodies and listening (any save with pistol, bat and torch; 45 min)

These need no particular level. Do them on the side whenever you have the weapon, a few zombies and room, ideally at the first outdoor stretch after the Safe House (Brick Lane's streets or the Front Gates). Items that need a pad say so.

### 3A. Input and the first-person view

- [ ] **3.1 The shove, the aim while running, and the U-turn.** Settles OT-1201, OT-0297, OT-0835 (T156, T299).
  Do: (a) With the bat or nothing in hand, not aiming, press and hold the left mouse for about a second, then tap it quickly, in front of a zombie or a prop. (b) With a gun in hand hold the right mouse (aim) and press and hold Left Shift (run), then let go of Shift. (c) Stand still and press V (the U-turn) in different states: in a menu-free moment, after a hit, while reloading.
  Look at: (a) when the shove starts: on the press, or on the release; and whether a long hold shoves at all (the DLL's binding is the trigger's *short press*: a click that lasts at most 0.5 s shoves one frame after the release, so a held click never shoves; ours does exactly that since 2026-11-12); (b) does the aim end when the run starts (ours ends it) or stay while running; (c) does the U-turn always turn.
  Same: close OT-1201 and OT-0297; (c) closes T299 (1). Differs: (a) the shove starts on the press in retail, the controller's listener is wrong; (b) the explore state's forced run displacing the aim is wrong; (c) the GamePad touch conditions are not always false on PC.

- [ ] **3.2 Field of view, mouse, vault, camera height, shakes.** Settles OT-0849, OT-0831, OT-0837, OT-0847.
  Do: (a) Set a known display setting, note the field of view (default 60 degrees vertical) with a ruler against a wall or a known screenshot. (b) Move the mouse a fixed distance (or measured counts) and measure the turn. (c) Vault the Safe House sofa or any low obstacle and note where you land. (d) Jump on flat ground and off a ledge in first person and note the camera dip's start and whether it replays on every jump or only the first (a video). (e) Open the backpack from standing, watch the first-person camera drop into the kneel and note its height over the first 2.5 s; then equip a different weapon (pistol to melee) and see whether the weapon-slot animation restarts at once. (f) Stand within 20 m of an explosion (grenade or barrel) in first person, land from a height and take a hit, and watch for any shake.
  Look at: FOV; degrees of turn per mouse count; the landing spot; the dip; the kneel's eye height (ours 0.6736 m; the reverted attempt was 0.8867 m); no shake of the first-person view on PC.
  Same: close the player.md remaining-retail lines. Differs: each is a number to bring back (FOV, sensitivity, vault landing offset, camera curve, kneel height); a shake means a camera animation the PC build runs that ours does not.

- [ ] **3.3 Animation signals: ladder rumble, bite spray, grenade hand, no grabs during a push.** Settles OT-0885.
  Do: with a pad, climb a ladder; let a zombie bite the first-person view; throw a grenade and plant a mine; shove and switch weapons with a zombie at arm's length; hit zombies in the body at medium force.
  Look at: a rumble pulse on each rung; a blood spray at the neck on the bite; the weapon in hand disappears from the shot to 1 s later; the zombie must not grab or punch during the push, the weapon swap, the strike's loose part or the throw's shot; whether the reaction's end varies from hit to hit.
  Same: close the animation.md 3.6 lines. Differs: a missing or extra signal is an A row in the animation signals (eve) with what you saw.

- [ ] **3.4 The torch's shadows and its scripted modes.** Settles OT-0307.
  Do: with the torch on, stand in front of a wall and bring a held weapon up; then, where a script switches the torch's mode (the radar jammers' zones, Buzz and Glitch modes), compare the flicker.
  Look at: does the weapon cast a shadow into the beam (ours: the first-person arms do not cast; the weapons' own draw masks were not checked); the flicker's look.
  Same: close T12. Differs: the weapon's draw mask needs the shadow pass, or a mode's flicker differs.

- [ ] **3.5 The sniper scope on a pad; the extraction approach.** Settles OT-0832, OT-0862 (T81, T279).
  Do: in a level with a sniper pad (scope) open the scope on a pad, move the look stick at zoom 2 and zoom 4, and note the turn speed and the largest horizontal and vertical angle. At a virucide extraction (the sewer's, or the Safe House's) watch the approach: the path, the camera and where you stop.
  Look at: rotation per frame at each zoom, the clamp angles; the extraction approach path and stop position.
  Same: close T81 (5) and T279. Differs: the scope coefficients (`m_Pad_CoefRotationFromAimView_SniperInZoom2/4`) or the extraction's reach and camera; give the numbers (A-19, A-27).

- [ ] **3.6 Pickups, gauges and prompts; the stamina breath.** Settles OT-0857, OT-0849 (stamina), OT-0819 (a).
  Do: pick items up and note the landing sounds, the gauge and battery and ammunition displays, and the prompt wording; sprint until the stamina is gone and listen to the recovery breath.
  Look at: the breath is a loop take, one stop take, then silence; the prompts' wording.
  Same: close the roadmap line and T33 (11). Differs: wording or sound differences are small text or sound-kit fixes.

### 3B. Weapons, throwables and what happens to bodies

- [ ] **3.7 Aim, recoil, crosshair, fire rate, reload.** Settles OT-0864, OT-0865.
  Do: with the pistol in any area: aim and shoot, shoot quickly, walk and jump while firing, reload with R held, run dry and wait, raise the pistol and click in the first 0.2 s, lower it and look at the crosshair.
  Look at: aiming narrows the field of view from 60 to about 52 degrees over 0.375 s (the first 0.13 s unchanged); full walking speed during the first 0.375 s then 2 m/s; the same degrees per mouse count aiming; recoil about 5 degrees up per shot, up to 11.5 under quick fire, never sideways, the view coming back, a quick second shot landing higher. The crosshair shows three marks (left, right, below) opening about 21 to 37 px when you walk or jump on a shot, a dot with the pistol lowered; about 3 shots a second at most; a click in the raise's first 0.2 s fires once the raise is done; R held reloads; RELOAD shows at 3 rounds or fewer with a spare; 0.5 s after a dry click it auto-reloads (with a spare); muzzle flame 1 to 3 frames, smoke about 0.5 s, a warm light on the hands and the near wall for 0.15 s, the casing one frame later and silent through the floor.
  Same: close firearms.md's retail lines. Differs: each number is a table or timing in the weapons code; bring the one that differs.

- [ ] **3.8 Impacts, how zombies react to a shot, how many shots kill.** Settles OT-0866 (impacts), OT-0871 (item 10).
  Do: shoot walls of different materials (concrete, glass, water, wooden fence); shoot at a zombie 20 to 30 m away that sees you and one next to the impact but out of reach; count the shots that kill within 12 m with the Browning (and the pistol).
  Look at: sparks and a concrete hole on almost everything (glass and water included), splinters on wooden fences, at most 19 to 20 holes at once; the far zombie turns and runs to the shot, the near one out of reach does not; two headshots or five body shots kill a plain zombie within 12 m (the table in zombie_types.md 15 item 10 lists the others).
  Same: close the firearms.md impact lines. Differs: the decal count, the hearing rule or the damage numbers.

- [ ] **3.9 Thrown things: grenade, flare, molotov, mine.** Settles OT-0746, OT-0751, OT-0869.
  Do: throw a grenade (and a flare, a molotov) (a) at a standing zombie from a few metres, (b) at a dense mesh (rubble or a curved wall) and (c) at a wall or floor at high speed, from the same spot, and note the first bounce's direction, height and distance. Time the fuse (4 s); watch the flare's brightness and smoke density, the zombies' 10 s attraction and the flame following the wick; watch props (a chair) in a blast.
  Look at: the first bounce off the body (capsule) or a wall holds a substep ahead of the surface; the flare's brightness against ours.
  Same: close the motion.md 12 (13) and throwables.md lines. Differs: physics A rows (CCD constraints, A-01) or the flare's values (A-10); send the throw's position and aim so it can be re-rendered.

- [ ] **3.10 Ragdolls: how many fall limp, how long they stay.** Settles OT-0902, OT-1196, OT-1197.
  Do: (a) in an open place with eight or more zombies close together (a street, the subway after waking the horde) kill them all in one second (a grenade, a molotov or a gas barrel) and count how many fall limp and how many die stiff, keeping their death pose; (b) in one place kill one zombie every second (bat kills or pistol headshots) and note how many fall limp before the first one dies stiff, how many seconds after the first kill the next limp fall comes, and whether limp bodies are still moving after 5 s.
  Look at: ours ragdolls exactly five (`RagdollMaxCount` 5) whatever the timing; a kill every 1.2 s never meets the cap (each body still after 0.85 to 3.9 s, about 1.6 s on average); a kill every 0.3 s fills five slots at the fifth. A body already knocked down bypasses the cap.
  Same: close OT-0902 (motion.md 5.3), OT-1196 and OT-1197. Differs: bring the number and what killed them; the cap or the hold time becomes a table value in the MOTION library's ragdoll slots.

- [ ] **3.11 Gore.** Settles OT-0775.
  Do: with the bat and the shotgun on zombies: (1) one bat hit on the head: does the top of the skull go, and does the killing hit take the head off at the neck with a spurt; (2) bat hits close by: blood on the screen every hit, on the bat and hands (ours: heavy about 5 s, faint at 8 s, gone at 10 s, restarting on each hit); (3) a splatter about 1 m across on the wall or floor behind, gone after about 25 s; (4) no blood pool under bodies, a steady drool without spurts; (5) bat marks on concrete, wood, metal and glass stay until 19 newer impacts, then the oldest fades; (6) a shotgun or heavy hit on a forearm or shin cuts it, a stump and dangling flesh, a crawler without a shin; (7) hats fly off on the first head hit; (8) no gore option in the menus; (10) a headshot kill: the voice stops at once with the explosion sound and no vocal cry (known-bugs #79); (11) shoot the Front Gates ambulance's windscreen head-on and from the side, then its bonnet and body: a hole on the glass that stays after you walk round, a small metal mark on the bonnet.
  Same: close the gore.md 14.9 lines. Differs: each item is a small A row in the gore code.

- [ ] **3.12 The crossbow's bolt.** Settles OT-0886.
  Do: headshot zombies with the crossbow many times (different types, near and far, after looting some) and look at whether the bolt stays in the head or neck and in the loot; note when it vanishes.
  Look at: an intermittent missing bolt (the reported symptom; ours keeps the bolt in every checked corpse).
  Same: close OT-0886. Differs: tell us the zombie, distance and what you did before; a corpse-attachment bug.

- [ ] **3.13 The backpack while a zombie chases you; Esc with the backpack open.** Settles OT-0859, OT-0915 (backpack part), OT-0841 (backpack part).
  Do: open the backpack (Tab) while a zombie chases you and in a quiet room; with it open press Esc; press Esc again. Pick an ammo stack for a reload (E on ammo with a weapon in hand).
  Look at: any reaction of the survivor (an alert, behaviour 0x3E) or change of the backpack screen; Esc closes the backpack without pausing and the next press pauses (T117); the ammo reload pick.
  Same: close T117 and the inventory-application stand-ins (they may be GamePad-only). Differs: the alert or reload pick are real on PC.

### 3C. Listening (use [sound_audit/retail-checks.md](sound_audit/retail-checks.md) as the script)

- [ ] **3.14 Positioned sounds: the pan matrix and what a wall or a door does.** Settles OT-0816, OT-0817, OT-0796.
  Do: find a sound that repeats from one fixed place (a zombie growl, a buzz) and stand at the same distance ahead, left, right and behind, turning on the spot; record the left and right level and the loss at the centre. Then listen to a zombie behind a wall, behind a closed door and in an open doorway at the same distance (for the Nursery's segment link and the Bunker lab's fence see Sittings 6 and 9).
  Look at: the left/right difference; muffling level, the time it takes to unmuffle when the door opens, and which side the sound seems to come from; a stereo emitter and a 2D random-spread sound (the first crunch of a grab).
  Same: close sound.md's pan and obstruction checks (R23, R26). Differs: A-18 sub-items with the capture's numbers: the pan law or the obstruction's gain.

- [ ] **3.15 Dialogue ducking, a burst of shots, a horde's voices, the pause fade.** Settles OT-0818, OT-0828, OT-0861 (steal fade), R01, R02, R10, R21.
  Do: (a) Stand still while a Prepper call plays over music and ambience (the Safe House's buzz, a cinematic) and note how far the music and ambience duck; (b) fire a burst of 5 to 10 shots with ambience and music playing; (c) in a horde (M00 Nightmare, M12, M14) listen to the voices as it grows past 15; (d) pause in a loud place (a zombie growl, the Safe House's buzz, music), listen to the fade out, resume and listen to the fade in.
  Look at: (a) music about -3 dB and ambience further down; (b) the ambience stays ducked through the burst by a fixed amount; (c) when a new voice steals an old one is the cut abrupt (ours fades over 6 ms); (d) our pause fades -1.2 dB at 0.1 s, -10 dB at 0.4 s, -17 dB at 0.5 s, -50 dB at 0.6 s, silent at 0.65 s.
  Same: close the sound audit rows R01, R02, R10, R21 and the pause fade table. Differs: an A-18 sub-item with your numbers.

- [ ] **3.16 What the rest of the list needs.** The other rows in sound_audit/retail-checks.md that are place-specific are in the sitting of their place: the Safe House (R04, R07, R09, R25, 2.11), Brick Lane's street (OT-0820, OT-0822 in Sitting 4), Ravens Flat (R15, R27 in Sitting 7), the Tower beach and the catacombs (OT-0821, OT-0823, OT-0803, OT-1199 in Sitting 8), the Nursery (OT-0824 in Sitting 9), the Circus (OT-0910, OT-0819 (b) in Sitting 10) and the ending (OT-0826, OT-0920 in Sitting 12). The music's continuous-route timing (OT-0809) and the supermarket approach (OT-0815) are in Sitting 4.

### 3D. How things look, in any level

- [ ] **3.17 Distance, particles, arms in the dark, heads at doorways.** Settles OT-0769, OT-0771, OT-0778, OT-0788, OT-0792, OT-0899.
  Do:
  (a) In an open area walk away from a small prop (a bottle, a can) and note the distance where it disappears (expect about 70 m); in a storm watch a lightning strike's far shadow cascade.
  (b) Look at the first-person arms and the weapon in the darkest places (SAS rooms, outside any light probe).
  (c) Find places where smoke or fire draws under translucent glass or under the sky.
  (d) If you ever see a level object with an `AsymetricExclusionZone` visible, check it draws through walls (we do not know a level that has one).
  (e) Stand in one room with the camera along the far wall and watch a zombie in or beyond a doorway: does its head (and hair) ever vanish while the body shows.
  (f) Look at a COP zombie (the `H_COP_Suit` outfit) for a green test layer on its body.
  Look at: (a) about 70 m; (b) how dark the arms get; (c) the draw order of the fire and the glass; (d) draw through walls; (e) the head disappearing; (f) a green layer.
  Same: close lighting.md T320, render_order.md 8, visual.md 163. Differs: A-12 (culling), A-09 (render order) or A-15 (material layers; if the COP layer is absent in retail its active-layer default is wrong).

- [ ] **3.18 Skin tones and outfits (also in the Palace and the bunker).** Settles OT-0878, OT-0926.
  Do: look at a dozen Palace guards and bunker soldiers (different skins and tints on one uniform, civilians' clothes colour within one outfit); in the bunker look at OmegaGuards (`Ch_Gen_Ome_Z_M_Reg_Third`): half keep their own head under the picked one (#94); look at female civilians (skin set 557 is not in the 24-entry list) and garment colour 408.
  Look at: flicker or doubled features on OmegaGuards; whether a female civilian visibly keeps default materials; stained retained `.mat` defaults on the human trader.
  Same: close known-bugs #94 and the zombies.md 7.7 items. Differs: A-13 / A-15 or the skin-set pick (a character generator row).

- [ ] **3.19 The trader and the lost items.** Settles OT-0891.
  Do: with a known save, note which trader (human variant) appears in a given area, and compare with ours in the same state.
  Look at: the variant seen; both shipped human variants are accepted by our check.
  Same: close T19. Differs: the shared random-draw sequence needs a full compare (low value).

- [ ] **3.20 A zombie that dies where its area is switched off.** Settles the `deactivated()` destruction (zombie_actor_fields.md 5 and 9; `zombie_type_stuck`, `horde_m03`).
  Do: set a zombie on fire (a molotov) or shoot it to the edge of death at a distance, then leave through a door, an airlock or round a corner so that its place is no longer in the sectors around you before it dies (a burning one dies after about 7 s); wait a minute and come back. In a horde (the Front Gates' lockpick waves), kill members out of sight the same way and watch whether the wave finishes.
  Look at: a zombie with no health whose death clock counts is destroyed at once when its sector goes inactive (ours since 2026-11-13: its spawner then hears that it is gone; before, a husk stayed that the spawner never heard of); so on your return the corpse is gone and the spawner may deal a new one, and a wave counts its kills.
  Same: close the zombie_actor_fields.md 5 and 9 retail note. Differs: if the body is still there after you return, or a wave never finishes, the destruction should wait for something else (the object's own sector rule, `0x602FE0`); say where you stood. "Cannot tell" is a fine answer: this is hard to see in retail.

- [ ] **3.21 Which device's glyphs show (a pad plugged in).** Settles OT-1218 (T356).
  Do: plug in a pad and, without touching it, start the game. (a) At the start screen read the prompt ("Press A" or "Press Enter"). (b) Press a key (not Enter), then Enter: in the menus, does "ESC BACK / ENTER OK" turn into the pad's buttons when you use the pad, and back when you use the keyboard? (c) In play stand where a prompt shows (a door: "Press E to open"). Use only the keyboard; then move the stick (not a button) until the prompt goes and come back; then press only keys (W, S) and come back again; then move the mouse a little with the pad's stick still. Try the pad's A button and a trigger in place of the stick, and unplug the pad while a prompt is not showing.
  Look at: the glyph each time the prompt first shows again; whether a prompt already on screen changes at once when you switch (ours: it keeps its glyph until it shows again); what switches back to the keyboard (a key, a mouse move, a click, the wheel?) and what switches to the pad (the stick out of its dead zone, a button, a trigger?); whether the pad's glyph is there with the pad untouched at the first prompt in play.
  Same: close OT-1218's check and T356's "guessed" list. Differs: say which input flipped it (or didn't) and the glyph shown; that fixes the rule in `Input/Input.cpp`.

- [ ] **3.22 The zombies' hair bands and the multiply decals.** Settles OT-0133 (known-bugs #268).
  Do: look closely at a zombie's hair band in a lit room and in daylight (the `HairBandMat_H` / `_Z` decal on the head), and at a stone wall crack or a plank crack in a lit room (`ToL_WallStoneCrack02`, `ToL_GroundPlankCrack`, the sewer's `nuroutWALLCrackDirt`).
  Look at: whether the band or the crack is a black patch with no light on it (the decal's multiply blend would also have multiplied the baked lighting by 0 where the GPU writes zero for an output the shader does not write), or the same lit surface as around it with a darker tint (ours).
  Same: close known-bugs #268 as not visible. Differs: say which decals are black; the multiply decals then write 0 to the precomputed lighting target (mask `0x7000`, `Device.mm` `makeDecalPipeline`).

---

## Sitting 4. M02 Brick Lane supermarket and the market (30 min)

Needs: the M02 state (the supermarket world `BrickLane_CommonSupermarket`) **before** you cut the hanged zombie down; a save outside it is best, with a few bullets or the bat. The supermarket's door is `GPE_Door_Wood02ns($150)`.

- [ ] **4.1 The hanged corpse and the loot stall.** Settles OT-0887, OT-0923, OT-0924, known-bugs #257, deviation 14.
  Do: (a) Cut the hanged zombie down (a pistol shot or bolt at its head, z 4.5 to 4.8, or the bat), then loot it at once and mash E. Do it several times if you can reload the state. Note whether the loot screen always comes up (our screen needs a full second to show) and whether you ever stay in the kneel with no screen and no way out. (b) Stand 2.1 m from the body (the prompt's reach edge), cut it down and watch the prompt: does it flicker up, down, up while the body falls. (c) The soft lock proper: loot a corpse while a zombie is coming at you, so that it *starts its attack while the screen is open*, then have that zombie die, or miss, or lose its target before its blow lands (a molotov or a flare's fire already on it, a grenade, a second zombie, a trap). This is hard to arrange on purpose; if it ever happens by accident, note it.
  Look at: (a) the screen appears about 1 s after E in ours; your own 2026-11-10 reports were "behaviour 0x34 with no screen" on a machine that was struggling (about 34 fps, twice), so also note your frame rate; (b) the prompt; (c) in ours, once the screen has been dropped by the attack slot the kneel waits for a close nobody makes: the backpack's Tab does not end it either, and only the process's restart does. Does retail leave you kneeling with no screen, or does the kneel end by itself?
  Same: if retail also stalls in (c), the original has the bug (#257 stays "reproduced", deviation 14's guard is disabled for comparison with `ZD_LOOT_STALL_GUARD=0`) and the live stalls had another cause (a hitch frame). Differs: if retail gets you out, the exit callback is started by a path we have not found: the guard becomes the default and the trace is reopened. If your own port stalls on (a), run `ZD_LOOT_TRACE=1 ZOMBI > /tmp/loot-trace.txt` from a terminal, play to the stall, and send the file with the weapon you used, whether the pad was scanning or you were walking, and the time from the cut to E.

- [ ] **4.2 Walking up to and into the supermarket.** Settles OT-0815, OT-0809 (continuous music routes).
  Do: walk up to the door `GPE_Door_Wood02ns($150)` continuously and enter. Note when the music's entry 57 and the alarm bell scream start, and when the warehouse area 12 stops (about 481 to 512 frames, 8 s at 60 fps, after).
  Look at: the cue mix and its timing along the approach; the order of entry music, bell and area ambience.
  Same: close sound.md 602 and roadmap 49. Differs: the sound field or music-route timing differs; send the times (A-18).

- [ ] **4.3 The Prepper's hack door, before you scan it.** Settles OT-0929 (1).
  Do: at the door between SAS1 and EXT (the Prepper's door), before scanning it, read the prompt and press E.
  Look at: the prompt reads "OPEN"; E shows "Scan for remote hack." for about 1.5 s with the door-handle rattle and leaves the door shut.
  Same: close doors.md 11.1a check 1 (the Nursery's hack door says "Locked Door": Sitting 9). Differs: the prompt or the rattle's text in the door's fail-text table.

- [ ] **4.4 The market's burning barrel and the clouds.** Settles OT-0785.
  Do: outside the supermarket at about (-13.6, 100.9, 1.3), yaw 138, pitch -12: shoot a barrel (it bursts into flame and mist), look at the mist and at the bus's glass against the clouds.
  Look at: the cloud dome (`Pr_Gen_Sta_Clouds_moving`, `Wa_Overcast`) should draw over ZList 3 effects when you face away from its centre: does the sky paint over the barrel's mist and the glass?
  Same: close render_order.md 113. Differs: A-09 (the render collection's order).

- [ ] **4.5 Bottles hanging in the air in the basement.** Settles OT-0810.
  Do: in the supermarket basement, the corridor and the generator room west of the CCTV hub room (x 170 to 175, y 169 to 175), look for bottles and cans hanging at head height (0.5 to 1.9 m) beside the block pillars.
  Look at: bottles in the air (ours draw them where the data puts them: `Pr_Gen_Sta_Drt_junks04` sits 1.8 m north of the shelves).
  Same (present in retail too): the original has the bug (#104); close it. Differs (absent): something moves or hides them; say what you see there instead.

- [ ] **4.6 Street echo, a shot in a doorway, a stun grenade.** Settles OT-0820, OT-0822, R18.
  Do: in Brick Lane's street fire a pistol and listen for the slap; in the small side street the same; throw a stun grenade; and fire a gun in a doorway between two sound-field areas (the street door between the small street and the Square, for instance), walking through that door while you listen.
  Look at: the street's echo (0.3 s repeat, 16 dB down), the side street's (100 ms, 22 dB down), the stun grenade's 100 ms repeats at half level; at the door, the shot's two items (`Wea_<gun>` for each side's field) cross-fading.
  Same: close sound.md 674 and 677. Differs: A-18 sub-item with the capture's numbers.

- [ ] **4.7 Crows.** Settles OT-0905 (crow part), OT-0802 (repeat in Sitting 7).
  Do: at a perched crow before its event (the supermarket's Underground sign at (-113.5, 67.1, 3.9)) listen; shoot a perched and then a flying crow; hit a crow with the bat; kick one; listen for double flap sounds on a crow with a sound action (35 nursery crows and the Land crows).
  Look at: the perched crow idles silent; the shot crow's corpse plays its hit, fall and crash animations, `Amb_Sfx_Crow_Die` and the flap sounds; the bat kills what it touches, the kick does not.
  Same: close ambient_animals.md 83 to 87. Differs: the model table stand-in (T293) is wrong; give the animation order and the sound.

- [ ] **4.8 The torch in the supermarket.** Settles OT-0777 (supermarket half).
  Do: in the supermarket compare the ambient level with the torch on and off (see 2.6 (a)).
  Same / differs: as 2.6.

- [ ] **4.9 The supermarket's storeroom: is its volume off?** Settles M020 (`RDP_SM_entrepot`, OT-0099).
  Do: after the Safe House's manhole (or by the supermarket's airlock), walk into the storeroom ("entrepot") with the torch on and look at the shelves, the floor and the dark corners.
  Look at: the ambient level. Since 2026-11-30 our storeroom is brighter than before (up to about 50 grey levels in the regress render `minimap_pip_travel`): the render-parameter volume `RDP_SM_entrepot` has an object that doesn't apply (control flag `0x4` clear), so the exe never registers it (`0x602FE0`), and nothing names it; the same for `RDP_SUB_flashLight_01` / `_07` (the subway), `RDP_NurOutside_Room` and `rdp_MBukPaBH_TopoSAS3`.
  Same: close M020 (the exe does not register unapplied objects' volumes). Differs (retail is darker, like our old picture): an unapplied object's volume counts in the exe after all: send where and how dark, and the registration rule gets another look.

---

## Sitting 5. M04-M05 Front Gates and the Front Swamp (60 min)

Needs: a save at the Front Gates (`M04M05_FrontSwamptoFrontGates`, rain, the thunderstorm), the lockpick taken (M04-M05's `LD_MinimapDisplay_TakeLockPick` objective) and a pad for 5.1; a save at the Front Swamp's red tent shelter for 5.10. The Front Gates' manhole, the crypt and the Front Underground lie below the Front Gates; the Swamp's tunnels and bank are the Front Swamp.

- [ ] **5.1 The lockpick: the dots and the pad.** Settles known-bugs #249, deviation 13, and the controller question (doors.md 11.6, retail checks for the lockpick 1 and 2).
  Do: (a) Pick two doors one after the other in one session (the Front Gates' fence is a three-pin lock; tiers one and two show a dot when picked) and look where the green dot of each picked tier sits on the ring. (b) With a **pad**, in a lockpick: hold the left stick left and ease it back toward the centre slowly; watch the pick. Do it on the retail **PC** game with your pad (you have said the Xbox One version does not snap; this is the PC one).
  Look at: (a) the exe's rule (traced) says the second door's dots stay where the *first* door's were; our port now puts them at each tier's goal (deviation 13, your request). Which does retail do? About four times in five the dots were in the wrong place in the port before the fix. (b) **Part (b) is settled** (your retail report of 2026-11-14: retail's pick does not snap near the centre; the port's snap was the pad's per-axis dead zone, which the exe clears when the pad registers, `0xB82590`; fixed, doors.md 11.6 "The stick"). A last look is still welcome: the pick is a *lever* of the deflection, 90 degrees at full left, 65 at three quarters, 25 at half, 4 at a quarter, half a degree at a tenth of the stick, 0 only inside about 1.5% of it; it remembers nothing, so letting the stick go drops it to the default at once. Does the port's pick now feel like retail's?
  Same: (a) retail shows stale dots: deviation 13 is the "fix on top of" the exe's rule, kept and logged; if retail puts them right, the exe's `_alpha` rule is not what its FIRe does and deviation 13 becomes the better reading. (b) the port feels like retail: closed. It still snaps or stops short of the centre: say at what deflection (the threshold is 0.015 of the stick's length, `0xBB3830`). Differs on the dots: tell us which door and tier.

- [ ] **5.2 The lockpick horde.** Settles OT-0881.
  Do: after taking the lockpick, check the waves after the first spawn (waves 2 and up) and that the first three Gatling zombies wake on entering the next zone, on damage or after 45 s; also a live encounter that stays inactive after the hand-off.
  Look at: waves arriving as in ours; any zombie that stays inactive for ever.
  Same: close zombies.md 1233 to 1244. Differs: `Exec_ChangeZombiPerception`'s timer or the hand-off (A-24).

- [ ] **5.3 Thunder: flash against sound.** Settles OT-0747, OT-0758, OT-0763.
  Do: in the Front Gates (`MBukPaBF_Topo_GEN`) in heavy rain walk through the thunder zone's entry and exit (`LD_ZDE_BeginThunder_Random`) several times, with headphones if you have them, and record a clip. Stand in the courtyard when a strike flashes and look at the shadow edges of the walls and zombies in the flash.
  Look at: does the sound follow the flash with a similar delay each time; thunders only outdoors; any double thunder; on leaving and re-entering the zone; whether your footsteps and foley drop out during thunder (the reported loss: our zombie-bus fix did not isolate it, and the footstep probe admitted a 20 kHz cutoff); the strike's shadow cascades, soft or hard edges.
  Same: close T107 (2), scripts.md 497 and T190. Differs: the SCR zone's timing or the thunder mix; for the foley loss send a clip and run `ZD_AUDIO_STATS=1` on the port in the same place.

- [ ] **5.4 The burning Chinook: fog against fire; smoke against fire; the sky in the smog.** Settles OT-0784, OT-0765, OT-0787.
  Do: stand at the barrel (-17.5, 24.3, 1.6) in the state `M04M05_FrontSwamptoFrontGates` at yaw about 297: the fog card `VFX_Fog_ShapeBigOpaque_01` covers the wreck's fire `VFX_FireHelico`; at yaw about 117 the fire is over the fog. Turn slowly all the way round the burning Chinook and watch the fog over the flames; then look at the smoke against the fire planes while turning.
  Then, in the Front Swamp tunnels, stand inside a smog volume and look at the sky or the exit through it.
  Look at: the fog flipping as the large fog cards pass behind you; whether the smoke is in front of or behind the fire planes; whether the sky seen through the smog volume is fogged (ours draws the smog after the sky since 2026-11-10).
  Same: close render_order.md 112, 115 and T312. Differs: A-09 (the effects' collection order is what to read) or A-13 (smog after the sky).

- [ ] **5.5 The background tree line and the air conditioner.** Settles OT-0774, OT-0813, OT-0794 (first half).
  Do: (a) Go to the highest point the player reaches at the Front Gates and look south at the tree line beyond the fence: overlapping trees should blend into each other and the cards' lower parts stand against the background. (b) Stand near (-42.9, -20.9, 1.6) facing +X (yaw 90, pitch 35) at the military containers' top (-44.0, -20.5, 3.6): is there a stretched white shape running from the air conditioner (`Air Conditionner_0($87D)`) over the containers? (c) Look at the net (`0A007197`) and the air conditioner (`87D0F37B`) from their outside faces.
  Look at: (a) branches showing through trunks, the horizon below the trees; (b) 20 stray mesh points drawn as slivers (known-bugs #35: ours does the same); (c) the outside faces visible.
  Same: close material.md 338, #35 and visual.md 42. Differs: (b) absent in retail means the exe skips or clamps something (it may read the clean `$A0` geometry); (a) is A-15 (blend and depth).

- [ ] **5.6 Wet arms and a wet weapon.** Settles OT-0855, OT-0925, T348.
  Do: in heavy rain at the Front Gates go below the manhole into the tunnel (the lockpicked manhole) and watch the first-person arms for wetness. Note the exact position in the tunnel when wet appears or fails to (the failing probes were (-40, 18.7, -4) and (-65.55, 29.35, -5.06)). Separately: the first time you draw a weapon in heavy rain that has never been wet (not highlighted either), does it show its heavy wet layers at once or only after the next take-out or lowering?
  Look at: the arms wet or dry underground; the weapon's first look in the rain.
  Same: arms dry in the tunnels: close OT-0855 and OT-0925 (they were never reproduced, our arms dry at the first covered update); T348's one-pass walk shows the layers at once, and if retail shows them at once too, close it. Differs: arms stay wet underground: our weather channels are the thing (note the position; it needs `ZOMBI --weather`); if a first-time weapon is dry for one raise in retail, T348's single pass is wrong and the two-walk order must come back.

- [ ] **5.7 Water: surface, flicker, splash, ripples, the crypt's beam.** Settles OT-0776, OT-0780, OT-0804, OT-0759, OT-0870, OT-0890.
  Do:
  (a) At the Front Underground (-91, 43, -7.97) yaw 180 and at the crypt pool (-88.5, -49.5, -4.9) stand still with the flashlight off, then on, then turn slowly without walking; also turn through yaws 135 to 225 at the water in the crypt (the Swamp crypt) and look for flicker, darkening under the flashlight or loss of shine at some view angles.
  (b) In the Front Swamp crypt stand below the grate looking up at `LGT_natural_beam`; cross the loading zone toward the Front Gates and back, and toward SAS2 and back.
  (c) Drop a corpse or prop at the swamp's far edge (the zone object is at (-121.4, -48.9), its boxes reach 40 m) and listen.
  (d) Watch splash and ripple size on a corpse, the floating corpse height, a bag over the head (look and timing), the zombie's water walk speed, the lens look (does it play once), the deep-water exit sound climbing out, red ripples.
  (e) Let a corpse lying in the water be cleaned up (the corpse overflow) and look for a lingering ripple or blood-under-water effect where it lay.
  Look at: (a) flicker; (b) the beam's brightness and ray visibility in each state (ours predicts a dim beam with `FrontSwamptoFrontGates` loaded and narrow visible rays after the switch to `FrontSwamptoFrontSwampSAS2`); (c) the splash's position (ours: at the water zone's object, not where it fell: #189); (d) sizes and timings; (e) a leftover effect (#192).
  Same: close water.md's retail lines, #189, #192 and lighting.md 466. Differs: A-13 (the forward lights' pick order for the flicker), A-09 (fire and smoke), the water zone's sound owner, or the ripple VFX's destruction.

- [ ] **5.8 The Super zombie that stands still; interest points.** Settles OT-0883, OT-0884, OT-0889.
  Do: stand where the Buckingham front's zombies roam (the Front Swamp or the Front Gates) and watch one go between the same few spots, stopping a few seconds at each. At the bank (-97, -47) lead a Super zombie (`SPW_SuperZombie`) so it heads to an interest point near the low wall and watch whether it walks up to the walkway behind the low wall or stands against it.
  Look at: stops at interest points, none visited twice in a row (76 points in the `MBukPa*_Topo` worlds); the Super zombie standing 0.32 m from the lip at (-98.147, -46.870) (ours) or climbing over.
  Same: close zombies.md 5.11. Differs: if retail walks up, the lip contact's inputs differ (our MOTION is bit-exact against the library, so look at its start and height).

- [ ] **5.9 Colour, sky and lens flare against a PC screenshot.** Settles OT-0772.
  Do: take screenshots at fixed positions of a fire (the Front Swamp's campfire), a sky (the Front Gates or a Buckingham exterior), a lens flare (the torch or the sun's glint in open sky) and the lens dirt overlay (look at the sun through the dirt texture). Say the position and the time of day.
  Look at: over-bright or too dim sprites and skies against our render at the same camera (the sRGB decode was removed from the sprites; the smog scale and the lens dirt's restore are tuned values).
  Same: close lighting.md 429 and 433. Differs: a shader constant (A-13).

- [ ] **5.10 The glow of lamp bulbs (LDR bloom).** Settles OT-1212 (shelter half).
  Do: at the Front Swamp's red tent shelter go to the hanging lamp at (-105.2, -32.6, -2.8) with bloom on (the default) and look at the bulb at night or in the dark; see also the church's string lights in Sitting 10.
  Look at: a soft halo round the bulb (ours: `shelter_lamp` regress render), or none.
  Same: close OT-1212's shelter half. Differs: if retail shows no glow the LDR bloom pass or its multiplier (the bloom group's blend factor to the fourth, 1 in the steady state) is wrong; tell us if the halo is stronger, weaker or a different size.

- [ ] **5.11 The leaf pile and the RNM lightmap.** Settles OT-1216 (and the retail half of OT-0132).
  Do: at the Front Gates, in daylight or at night, stand about 3 m up (on a crate or the like) looking down at the leaf pile at (-18.7, -0.5, 0) (`Leaves_A_27`) beside the wooden wall.
  Look at: with RNM lighting the leaves read lighter than a plain lightmap would draw them (the sum of three maps weighed by 0.577 each, about 1.7 times the first map's); compare the pile's brightness and the contrast between the leaves with the engine's `rnm_leaves` render. It is the one RNM surface that shows (the Nursery's RNM fixtures are lit to a few levels of 255; the Safe House's generator is hidden at load).
  Same: close OT-1216; OT-0132 stays done. Differs: the pile is darker or flatter in retail: the three-map weighing or the sampler's key byte (OT-1217) is wrong; send two screenshots at the same angle.

- [ ] **5.12 Shelter wake-up and the first manhole shortcut.** Settles OT-0914, OT-0913 (shortcuts part).
  Do: sleep (or Continue) at the Front Gates shelter, the Bunker's shelter and the Gas Station's (Sitting 9); at the first manhole shortcut take it from either side and press E repeatedly in the gauge.
  Look at: the Prepper's wake-up dialogue after you sleep or Continue (known-bugs #204: the original bug); the first-use presentation from either side; how fast the E-mashing gauge decays on PC.
  Same: close #204 and the plan.md lines. Differs: a missing line is a dialogue-gate fix.

---

## Sitting 6. M06 Brick Lane lab, the Palace and the Buckingham bunker (50 min)

Needs: the M06 state with the **auto-injector empty** (M06's pickup gives it empty; or use the dose first) in the Brick Lane lab; a save in the Palace (`M06_PalacetoPalaceSAS1`: the BlackLight room, the big room, the fire room, the gallery); the Buckingham bunker after mission 6 objective 1 (its lift works). A pad is not needed.

- [ ] **6.1 Does a dead carrier keep its green glow after the scanner closes?** Settles OT-0845, OT-0853, OT-0854, OT-0938, OT-0838, OT-0830 (known-bugs #216, deviation 12). The most valuable check in this sitting: six rows are the same question.
  Do: in the M06 Brick Lane lab (all four lab zombies are carriers while the auto-injector is empty) scan a carrier and a cadaver, kill or find a dead carrier, **close the scanner** and then look at the bodies in light for a lingering green glow. Repeat in the supermarket after you have taken the M06 dose (there carriers are rare: 5 % of rolls, against 40 % plus 5 % per registration while the injector is empty).
  Look at: does the green glow stay on the dead bodies after you close the scanner? You have never seen it in retail over a lot of play, so the carriers must be common for the test to be fair (that is why the injector must be empty).
  Same (the glow *stays* in retail): the DLL's omission is real and visible; the default of deviation 12 flips to the DLL's behaviour (`ZD_PC_SCANNER_CORPSES=1` becomes the default) and #12 retires, #216 stays reproduced. Differs (the glow *never* shows even with common carriers): the exe hides it somewhere we have not found; deviation 12 stays as it is and OT-0830 becomes an A trace of what hides it (the hypotheses ruled out are in scanner.md 4.1). Cannot tell: say how many dead carriers you looked at.

- [ ] **6.2 The minimap's brightness and the icons' lag.** Settles OT-0856, OT-0843 (minimap half), OT-0137 (unblocks it).
  Do: with the minimap shown, take **one screenshot** at a known place (the Safe House's kitchen is the reference we have; a place you can name) at your usual display settings; turn quickly and watch the icons' lag behind the camera.
  Look at: the plan's brightness: the retail photos we have read floors about (8, 30, 48) and outlines (17, 55, 58); ours reads (7, 62, 109) and (11, 109, 121), about twice as bright for a cause we have not found; the markers' lag in a fast turn (ours: none apparent).
  Same: close OT-0856 and the minimap.md 7 note. Differs: send the screenshot and the display settings: it is what unblocks OT-0137 (the picture-in-picture's brightness; an A-16 row, large).

- [ ] **6.3 The Palace's digicode door and the sound fields.** Settles OT-0807, known-bugs #37, T331, R27 (Sitting 7 has the other half).
  Do: in the Palace kitchen (the BlackLight area) open and close the digicode door `GPE_Door_MetalCodeLocker($AFD)` at (-265.55, 112.20) and listen to whether the ambience cuts.
  Look at: the ambience cutting when the door's bind goes back to -1 (known-bugs #37: the second field in `M06_PalacetoPalaceSAS1` takes the digicode door's bind back to -1; ours cuts it).
  Same: close doors.md 553 to 556 and the retail half of #37. Differs: the order in which the two fields' objects initialise is not the worlds' order.

- [ ] **6.4 A gap in the wall beside the big room's door.** Settles OT-0812.
  Do: in the BlackLight room, at the door into the big room (x about -264, y 107 to 108.4) stand at (-259.25, 109.65, 6.66), yaw -160, field of view 60, and look behind the potted plants (`PFB_Vg_Plantes01`).
  Look at: a slot of sky and a missing pot beside the door (known-bugs #28: no portal there; ours does the same).
  Same: the original has the bug, close it. Differs: a portal or hidden object fills the gap in retail; say what.

- [ ] **6.5 The fire room from outside, the sleeper on the walkway.** Settles OT-0786, OT-0900.
  Do: at about (-310, 79, 7), yaw 78, look at the fire room's fire planes with sky and clouds behind them. Reach the fire room and look at the walkway sleeper (`SPW_Zombie_Echaffaud_Sleeper`, 12 m up) before and as it spawns.
  Look at: whether a ZList 3 cloud dome ever draws over the fire; the sleeper lying on the walkway or on the fire room floor (ours: it lands there 5 s after spawn), twitching or jumping.
  Same: close render_order.md 114 and motion.md 12 (12). Differs: A-09 for the fire, A-27 / MOTION for the sleeper.

- [ ] **6.6 The vent grab's one or two blank frames.** Settles known-bugs #248 (the Palace vent; the Tower's crouch-area grab is in Sitting 8).
  Do: play retail at an **uncapped** frame rate; at the Palace's vent crawl let a zombie grab you (the grab starts when you are crouched in the vent area) and record the screen at the highest rate you can (a phone at 120 or 240 fps pointed at the screen is better than a screen capture), then step through frames. You saw this flash in the port on 2026-11-13.
  Look at: two frames where the eye goes below the floor (the screen is the zombie, the arms and the HUD over the sky), once per grab. In ours it is 33 ms at 60 fps; at an uncapped rate it should be a few milliseconds and hard to see, which is why you might not have noticed it in retail.
  Same (retail has it too): the original bug is reproduced; keep #248 as it is. Differs (retail's eye never leaves the room): the crouch hips curves are not released on the pair's second frame in retail: the order of the paired actions' start (`updates + 1`) or the clip's last-pose hold is wrong in ours; reopen the trace. Cannot tell: a note that you could not catch a frame is a useful answer.

- [ ] **6.7 Two zombies grabbing at once; the mouse; looting alignment.** Settles OT-0888.
  Do: in the Palace let two zombies grab you at the same time and note the distance between them; play a long session with the mouse and see whether the mouse lock drops intermittently (the pointer escaping the window or freezing); loot corpses and see whether the player and the body are aligned.
  Look at: the spacing of a paired grab; a mouse lock that drops; the loot alignment.
  Same: close roadmap 42. Differs: A-24 (paired grabs), or the port's mouse capture (the platform layer, not the original).

- [ ] **6.8 Are the Palace's guards the same each launch?** Settles OT-0927, OT-0878 (Palace half), OT-0926.
  Do: quit to the desktop, start, load the Palace checkpoint (M06) and note the first guards' heads and hair (the red-tunic ScotGuards in the hall, the blue BeefEaters); repeat; then die and reload *without* quitting.
  Look at: the same guards each fresh start; different ones after a reload in the same session.
  Same: close zombies.md 11. Differs: our random-draw seed at the character generator (OT-0891's family) is wrong.

- [ ] **6.9 Special zombies (as you meet them).** Settles OT-0871 (all the sub-items).
  Do: tick each as you see it:
  (a) Armoured (Palace, `Feu_Armor`): the voice is muffled; a fast series of hits knocks it down or not; the church revisit's family-bodied armoured look; the thrown helmet stays for ever or not; the pop at the third blow (what sound plays: ours plays `Zmb_Armo_Sfx_Hit_Helmet_Explo.set`, T323).
  (b) Spitter: the impact's splatter stays for good; a shot can stop the slime ball in flight; standing in the puddle does nothing.
  (c) Explosive (the Palace gallery, the M11 garden): shooting the corpse of a headshot-killed one blows it up; the corpse hisses until it rots; which surfaces block the blast.
  (d) Screamer: which get-up a woken sleeper plays; the two electric effects.
  (e) Stuck (the shutter zombie): stays in its pose.
  (f) Evolved / super: whether one ever paths through a ladder link and what it does there.
  (g) The doctor's eye (item 535) and what M15 does with it.
  (h) Jammer (the Nursery's nurse, Sitting 9): her torch flicker with other zombies around, what the PC shows of the GamePad's jamming, where the camera ends after the BOUH, whether her teleport displaces a running hit reaction, the ghost's white grainy look and the shadow of her arms, hands and legs only in the torch.
  (i) Burning (a molotov, anywhere): the zombie keeps walking, dies after about 7 s (Normal), one burning death, turns black over 1.5 s; a riot zombie flames for half a second unharmed; a corpse catches fire and decays to ashes.
  Look at: the lines above. Same: close zombie_types.md 15 item by item. Differs: each is an A row in zombie types with what you saw.

- [ ] **6.10 The Bunker lift.** Settles OT-0806, OT-0928.
  Do: in the Buckingham bunker after mission 6 objective 1 enter the lift car several times; on the first opening listen for a sound; watch both leaves of the door every time.
  Look at: does the lift make any sound when it opens (the left leaf's kit names a sound bank whose four entries are null and the right leaf has none, so ours is silent); does one leaf ever stay shut (the intermittent one-leaf symptom).
  Same: silent and both leaves open: close both rows. Differs: a sound means another environmental source (A-18: say what it plays); a stuck leaf with a visit number is the symptom to reproduce.

- [ ] **6.11 The bunker's rooms: the torch, zombies behind a fence, the lab cabinet.** Settles OT-0777 (bunker half), OT-0796 (Bunker lab fence), OT-0794 (the cabinet `1E00B13A`), OT-0877 (bunker half).
  Do: (a) in the bunker rooms and its day exteriors compare the ambient level with the torch on and off. (b) Listen to a zombie behind the Bunker lab's fence and behind a wall. (c) Look at the lab cabinet's outside face. (d) In the M15 bunker (under the Palace) look for any zombie or guard at the four spawners that apply for a family the kit lacks: `SPW_ZombieCanalisation($E6D)` ScotGuard at (-52.1, -30.0, 0.0), `WP($E6D)_19` and `_20` Cops at (13.0, 27.0) and (5.3, 25.2), `WP($E6D)_0` Cop at (-2.6, 8.0, -4.6) (Sitting 11 repeats it for the M15 state).
  Look at: (a) a change with the torch (ours: none); (b) muffling and fade; (c) the face visible; (d) expect no zombie there and no red-tunic guard or policeman anywhere in the bunker.
  Same: close those rows. Differs: (d) a zombie or guard there: note whether it depends on arriving from the Palace or on loading the bunker checkpoint.

---

## Sitting 7. M08 Ravens Flat and the supermarket's freezer (30 min)

Needs: the M08 state: Ravens Flat (the flat, its lift and shaft, the nightclub flat) and the Brick Lane supermarket's cold room (the freezer: stand at the door at (203.4, 187.85, 2.2) looking into the room).

- [ ] **7.1 Smoke and carcasses in the freezer's smog.** Settles OT-1215, OT-0770, OT-0781 (known-bugs #14).
  Do: in the freezer at the door (203.4, 187.85, 2.2) look into the room. The smoke particles that drift inside the cold room's smog volume, and the hanging carcasses seen through it, should be tinted by the room's smog like the floor and walls (the volume's colour is the area's fog colour). Look at the smoke layer over the floor against the sky or far background, and from outside the doorway (`MBrkLnSMin_Topo_VFX_Interior`). Compare with the engine's `freezer_light_flicker` and `freezer_carcass_swing` renders.
  Look at: the smoke's tint, how far the far carcasses fade into the smog, and the smog's thickness. The smog's thickness scale (`ZD_SMOG_SCALE=1`) was matched against one retail capture only (the doorway); this is a second place.
  Same: close OT-1215 and OT-0781's second-place half. Differs: a different tint or fade is the forward smog's reading (A-13: `applySmog`); a different thickness means a different constant than 1; give a screenshot at the doorway.

- [ ] **7.2 The Ravens Flat lift and its shaft zombies.** Settles OT-0749, OT-0755, OT-0756.
  Do: ride the lift (`GHE_Asc_Base_Motion_0`) both ways standing still and watch whether you sink into the floor or hover over it, especially at the start and stop. Then trigger or wait for the shaft zombies (`AscShaft_A1_4` and `_5`) to fall while the car moves, and see where they end.
  Look at: the player stays put on the floor (the car is the player's father) rather than sinking or floating a frame behind; a zombie that drops on the moving car rides on its roof (ours: it grounds on the car's top frame and rides to 17.63) or ends inside the car on floor 15 (ours before the fix) or falls through.
  Same: close physics.md 8 checks 1 and 2. Differs: the DYN's object layer (T316): a COB father's flags; send which of the outcomes you saw.

- [ ] **7.3 Broken glass is noisy.** Settles OT-0846.
  Do: in the Ravens Flat flat (the broken glass `G_BrokenGlass_Small_Graph`, x 103 to 105, y 48 to 50, z 15) walk slowly across the glass with a zombie 8 to 12 m away behind a wall; then stand on the glass; then step off.
  Look at: the zombie investigates only while you are on the glass and walking; the noise fades within a second of stepping off; standing on glass makes none.
  Same: close zombies.md 5.10. Differs: the noise's rule in the sound-propagation code (A-24).

- [ ] **7.4 First-person arms in dark areas.** Settles OT-0793.
  Do: at the Ravens Flat exterior near (112.16, 22.44) aim the Browning at the wall with the torch on and off; at the stairwell around (99.7, 48.4); on the underground floor (125, 48.65, -19.24).
  Look at: how dark the arms get where the cloud's lighting probes are weak or missing; compare our `ravens_arms_torch_on`, `_off`, `ravens_arms_cloud_miss` renders.
  Same: close visual.md 165 and OT-0771. Differs: the arms' SH lookup (A-13).

- [ ] **7.5 Glass, crystal and the CCTV screens.** Settles OT-0789.
  Do: look for glass and crystal (`Glass.mta`, `LD_Crystal`) and the broken-glass parts in Ravens Flat after script events; and the scripted reveal of the CCTV screens in the five CCTV worlds (a self-lit shader).
  Look at: whether they look like the engine's rendering (a shader reachable only by script).
  Same: close shader-audit.md 97 to 110. Differs: an A-17 row naming the object.

- [ ] **7.6 The M08 route that skipped the objective.** Settles OT-0918.
  Do: with your M08 save, check that the M08 supermarket world streams in and that the volume `LD_ZDE_SpawnM08ZombiSM` (near (-28.05, 122.18, -0.03)) validates the objective (8, 1) on entry. Also look at the mission checkboxes (a six-checkbox mismatch was reproduced from a scratch Continue).
  Look at: which route skipped the validation in your playthrough, and whether the checkboxes are right.
  Same: close scripts.md 326. Differs: a streaming-order or script gate; give the route.

- [ ] **7.7 The apartment music and the dance-room door.** Settles R15, R27, T331, known-bugs #37 (the other half).
  Do: with the nightclub radio on, walk the dance room, the bedroom and the hall (clear music in the dance room, muffled in the bedroom and hall); open the dance room's hall door (`GPE_Door_WoodRavenFlat01($53D)_1`, hall side, feet about (108.7, 49.6, 15)), walk in a metre at a time; stand 1 m inside (feet (109.28, 47.23, 15.0)) and shut the door.
  Look at: the music's dulling over the 3 m of the doorway (ours: 2.4 kHz in the hall, 5 kHz at the door, 11.6 kHz one metre inside the open door, 18.6 kHz at 1.6 m); shut, is the fade gradual (ours) or a step.
  Same: close R15 and R27 and T331. Differs: A-18 with your description of the steps.

- [ ] **7.8 The crows of the swamp and Ravens Flat.** Settles OT-0802.
  Do: shoot a perched and a flying crow (`GPE_Raven`) and watch the corpse.
  Look at: Hit Idle or Hit Fly, Fall, Crash, `Amb_Sfx_Crow_Die` and the flap sounds; the corpse's state when the kit merge runs.
  Same: close T293. Differs: the retail model table's state: give the order.

---

## Sitting 8. M09-M10 Swamp, the Tower beach and the catacombs (40 min)

Needs: an M09 save at the walkway above Sondra's beam; an M10 save at the Tower beach (`M10_TowerBeachtoTowerSASS`); the Front Swamp SAS1 room (`M09M10_FrontSwamptoFrontSwampSAS1`); the catacombs' crawlspace. A late save reaches these through the macro map.

- [ ] **8.1 Sondra's laser line and the walkway.** Settles OT-0762, OT-0761 (T107, T108), OT-0840, OT-0935.
  Do: at the M09-M10 Swamp walkway look at the beam from Sondra's rifle (red, 0.01 m wide, `LensFlare_Snipe.gfx`): its colour, width, brightness against the lighting, how it looks from the side and end-on; take a screenshot. Walk the walkway the first time and watch Sondra's actor: does she rise as much as 0.68 m before her cinematic on the walkway edge (Y -27.5973, Z 4.6066) and fall? At the Tower dock climb watch the walls (rise and fall near the edges), the sniper encounter and the laser route.
  Look at: the line's shape, width, colour and fade; the climb or fall near the edge.
  Same: close T108, T107 (1) and scripts.md 685, 706. Differs: A-14/A-10 (the EFF line setter's draw: type-2 line, forward) or the walkway's collision; screenshots plus position.

- [ ] **8.2 The Tower dock ladder and the first crouch-area grab.** Settles OT-0875 (Tower half), known-bugs #248 (Tower half).
  Do: climb the dock ladder by the Remington and watch the exit pose and timing; at the Tower's first crouch-area grab record the screen (see 6.6).
  Look at: the climb pose and the exit; the same blank two frames as the Palace vent.
  Same / differs: as 2.4 and 6.6.

- [ ] **8.3 Sound on the Tower beach.** Settles OT-0821, OT-0823, OT-0803.
  Do: (a) At the beach near (-266, -100) where the beach field and the tower exterior field both lie under you listen to which ambience plays (the exe plays only the one with the higher floor: `Amb_Tower_Ext_Lp...`). (b) Walk the shore across the UnderPerimeter band under the bridge (field space x -37, y -12 to -5; world about (-237.6, -121 to -110)) and cross Brick Lane's perimeter between the small street and the square; (c) walk in and out of the UnderTheBridge area at its border.
  Look at: (a) one ambience, not two; (b) the perimeter bind's fade length; (c) a 6 dB step at the border.
  Same: close sound.md 676 and 678, T315. Differs: A-18 with the fade's or the step's numbers.

- [ ] **8.4 The catacombs' crawler and the nerve-centre bell.** Settles OT-1199 (T333).
  Do: at the catacombs (zone `LD_ZDE_Zombi_Canalisation` at (-262.6, -45.85, -22)) climb through the crawlspace until the crawler (the pipe north of (-262.7, -48.5, -22)) pops out. Listen: is there a sudden stinger (a short low impact, 2 s) as it appears, or only the music starting about 0.7 s later? Kill it: does a short ending sound play? Then walk to (-231.8, -53.2, -17.4) with the crawler still alive. Also, after the nerve-centre keypad unlock, note whether the bell (`SND_Bell`, sector 22, the castle's top at (-240.3, -57.3, -14.1)) rings before you are near it.
  Look at: ours plays no stinger at the pop (the stinger kit `SND_Chill_Tunnel_BooStinger($91D)` stands 31 m away in an inactive sector), the cuckoo music after 0.7 s and the outro at the kill; the exe-derived expectation is that the stinger plays at (-231.8, -53.2, -17.4); the bell does not ring until you are near.
  Same: close T333. Differs: the sound sectors' activity rule (`0x602FE0`) needs changing: bring what you heard.

- [ ] **8.5 Footsteps in the Front Swamp's SAS1 room.** Settles OT-1200 (known-bugs #244).
  Do: start the `M09M10_FrontSwamptoFrontSwampSAS1` transition (the player appears at the west end of the airlock room, about (-199.96, -63.04)), walk east to the inner wall and back (the floor is x -200.5 to -194.2), then through to the second room, with the music and ambience low and the effects up.
  Look at: ours plays gravel crunches (`PC_Fs_Male_Walk_Gravel`) for every step in the first room (the floor has no surface: it keeps the last one) and concrete in the second. If retail plays concrete (or anything else) in the first room, say what it is.
  Same: close #244 and `swamp_footsteps`'s first-room check. Differs: the ground ray in retail meets a surface ours does not (the dirt patches' meshes or the LD surface under the floor); `swamp_footsteps` changes.

- [ ] **8.6 The beach's barrels and tanks at the level's start.** Settles OT-0895, OT-0748.
  Do: start M10 (the beach) from the level start and watch the explosive barrels and gas tanks placed on the beach during the first second; and the Prepper's DRC dialogue timing against the area load.
  Look at: do the barrels and tanks jolt or settle visibly (ours: they settle with an impact at frames 2 and 3) or sit still; the dialogue's start (a one-frame difference is not observable, so this is low value).
  Same: close T220 (5) and T108 (7). Differs: a visible hop in retail or none changes the MOTION init of those bodies.

- [ ] **8.7 The helicopter on the Tower's roof.** Settles OT-0907 (also in Sitting 12).
  Do: take an airlock in M10 (or M17) that keeps the beach's worlds loaded and look at the Tower's roof (-193, -60, 1.7) from the beach before the helicopter's event; then leave the sewer and see whether it appears with rotor sound at the same moment (note a new game against a Continue route).
  Look at: a helicopter parked or hovering with its rotor audible, or an empty sky.
  Same: close campaign.md 119 to 121. Differs: the roof's object or its activation is wrong (a level-state fix).

---

## Sitting 9. M11 Gas Station, M12 Nursery, M13 and the Revisit states (50 min)

Needs: the M11 Gas Station (the card readers, the garden, the lock `PFB_GPE_Door_Metal01_6`); M12 at the Nursery; and **a Revisit save after M12** (the Gas Station and the Nursery in their Revisit states, `REVISIT_NIGHT_...`) for the door checks.

- [ ] **9.1 The pad's scan-hack and sonar.** Settles OT-0844.
  Do: pick up the scan-hack upgrade at the Gas Station, hold C on a card reader and time the scan; try the sonar at pad levels 1 and 2 (manual reload) and 3 (automatic cadence).
  Look at: the scan fills in about 5 s (not 0.5 s), the lock goes off with no card, the tutorial text lasts 8 s; the aim point (the reader 1.2 m to the door's side and 1.45 m up); whether "Keycard Required" shows first; whether retail ever shows pad level 1 (the data says the pad item sets 2); the auto-sonar's cadence at level 3 (`m_AutomaticSonar*`); that no scope or silencer kits appear anywhere. (The cypher-before-AutoSonar order, level 2 to 4 then M11 makes 5, needs a save edit: skip it unless you want it.)
  Same: close pad_upgrades.md 119 to 127. Differs: each timing is a table value in the pad code.

- [ ] **9.2 The radar jammer on the minimap.** Settles OT-0843.
  Do: at the Gas Station walk into the placed RadarJammer's area with the minimap shown; then turn quickly and watch the icons.
  Look at: the jam overlay's look; icon lag in a fast turn (see 6.2).
  Same: close minimap.md 110, 166. Differs: the overlay's picture.

- [ ] **9.3 A door that cannot be opened by lockpick.** Settles OT-0939, OT-0917 (3), known-bugs #220.
  Do: at the Gas Station pick the lock of `PFB_GPE_Door_Metal01_6` and watch the explosive zombie in the garden (`SPW_Zombie_Jardin_Explosif`): does it react to you (be alerted)? At the Nursery lockpick the level-2 lock: does the falling-corpse cinematic (`CineEVT_RTC_FallCorpse`) ever play?
  Look at: ours: neither happens (`Test_LockPickUnlockLevel` is never true in the DLL).
  Same: the original bug, close #220. Differs: retail alerts the zombie or plays the cinematic: the DLL's test is read wrongly (scripts.md 3).

- [ ] **9.4 The street and the rain at the Gas Station.** Settles OT-0811, OT-0773 (gas station half), OT-0770 (rain half), OT-1215 (rain half).
  Do: (a) In the Brick Lane gas station street at (-138.9, 128.5, 1.8) yaw 200 (west): is the small brick house at the west end (centre (-168.1, 110.0)) drawn, or missing with its baked shadow left on the road and facade? Does it pop in west of x = -141.5? (b) Play the gas station and watch for a script event that darkens the whole scene uniformly to 45 % or 20 % (`BrkLnGS_Topo_A_LA`), and whether corners darken more than open walls. (c) In `BrkLnGS_Topo_A_VFX_DayRain` (the rain) look at the smog volume near (-138, 81, 2.4): is the sky covered by smog, and do the rain sheets behind the volume get tinted?
  Look at: (a) a missing house (known-bugs #20: ours does the same); (b) a uniform darkening (the AO switch: the trace says ZOMBI never draws computed AO); (c) smog over the sky and the rain's tint.
  Same: close #20, lighting.md 253, 467. Differs: A-13 (smog and sky, light blocks) or A-12 (the sector gap); screenshots.

- [ ] **9.5 The Nursery's hack door and the Gas Station's gate stay unlocked (the doors' persistence).** Settles the door persistence fix (doors.md 11.8), OT-0929 (1) (Nursery half).
  Retail question: after the M12 escape and Save the Girl, does the Nursery's hack door (the Prepper's door; its save record is `AFD0B96C`; from the SAS1 side) answer E with "OPEN" and open, or refuse with "Locked Door"? And the Gas Station's gate (`GPE_Door_MetalFence02`, at (-78.1, 103.8, 0.15)) once you have unlocked it: does it stay open and unlocked after you leave and return, sleep, or Continue?
  Port check (the fix): start the window from a terminal with `ZD_DOOR_SAVE_TRACE=1 ZOMBI 2> doors.txt`, Continue your save, and walk to both doors through the Revisit states (the airlocks and the streaming loads). The window used to write a door's default record over the saved one while its level state was still loading, which is what locked them. Now no door should save before it has read.
  Look at: both doors unlocked and E opening them; in `doors.txt`, no line `door save read ... no record` for a door you know you unlocked, and no write before its read.
  Same: retail's doors stay unlocked and ours too: close the 2026-11-14 report. Differs: if ours still locks one, send `doors.txt` plus the save files before and after (`tools/save_diff.py BEFORE AFTER` in the repo prints which records differ) with the map in the trace; if retail itself re-locks them, the door code needs the matching rule (T27).

- [ ] **9.6 The Nursery: nav, sound, the scanner and the fall.** Settles OT-0754, OT-0824, OT-0852, OT-0906 (Nursery half), OT-0934, OT-0817 (Nursery half), OT-0796 (Nursery half), OT-1213.
  Do:
  (a) Go into the Nursery interior and the glass room and watch whether zombies path across the interior floors.
  (b) Listen to the cinematic curtain fan (`Amb_Sfx_FanOnBlinds_LP`, `CINEGPE_Curtain`) and the interior thunder (`SND_Lightning`, `Sfx_Thunder_Inside`) at the zones `0804A59E`, `AFD087AD`, `0804A599`; and a zombie's growl across a wall (from (41.5, 202.0) to (38.5, 200.0)) and across a segment link.
  (c) Scan the BOUH patient (the "search" and "scan" branches): note the scanner HUD's layout and the frame rate at several points.
  (d) Note whether an old save of yours still holds books that were already delivered.
  (e) During the floor-fall cinematic (`CineEVT_RTC_BrKLnNur_A_M01_FallInNursery`; the post-processing return was confirmed 2026-11-14) look at whether the planks and the plaster pieces are visible falling with you (the engine shows none of the 25 planks and 15 plasters after the event takes them in).
  Look at: (a) zombies on the interior floors (the mesh `BrkLnNur_Topo_LD` ProtoMap.nav owned by `COL_Nursery_F1` is placed at 37.7, 202.6, -6.6); (b) the volume and timing; (c) the HUD; (e) props visible or not.
  Same: close those rows. Differs: (a) A-27 (the nav owner); (b) A-18; (c) the scanner presentation (A-23); (e) retail shows the props: OT-1213 is a real A row: the route that shows them (a type-22 trigger stock on three bound objects, the event binding, or none) is untraced.

---

## Sitting 10. M14 Circus arena and the church (40 min)

Needs: M13/M14: the Circus (`M14_ChurchCircustoChurchCatacombs` for the church at night), the cage, the arena's waves and the final button.

- [ ] **10.1 The arena's flares and lamps.** Settles OT-0783, OT-0782, OT-0931.
  Do: (a) After the waves, stand in the first arena at about (107, 11) facing the three lamps over the cage (north-east) and compare the flare veil over the dark sky and floor. (b) In the yard behind the bus, look toward the arena wall so a stage lamp is hidden behind it: does its flare (streak and glow) show through the wall or flicker? (c) In the cage after the confiscation look at the first-person arms (do they keep the confiscated weapon's animation?). (d) Are the arena's spot lights and flares blinding?
  Look at: (a) the veil's brightness against our `circus_arena_flares` render (the second arena's four flares register only when its lights go on); (b) the exe counts an unfinished occlusion query as visible, so a hidden lamp's flare may show or flicker (ours always has the result); (c) the arms; (d) glare.
  Same: close postprocess.md 319, 340 and roadmap 35. Differs: A-14/A-09 (flares, A-14 post chain), or the arms' animation in the cage is A-19.

- [ ] **10.2 Die in the arena and replay.** Settles OT-0906, OT-0931 (retry half), OT-0919.
  Do: die in the arena during wave 2 or 3 and replay: do the cage, the confiscation and the first wave start over; do the raised rooms' zombies drop into the arena? Play the whole encounter: the movers, the drawer sonar. At the button (`CineEVT_RTC_CBrkLnChurch_PrezButton`) look at the black bars' exact height on screen and the HUD over the top bar.
  Look at: the sequence restarting from the cage; zombies from the raised rooms dropping in; the bars and HUD.
  Same: close campaign.md 101, 182 to 202 and scripts.md 583. Differs: A-27/A-24 or the cinematic's presentation (A-20).

- [ ] **10.3 The crowd's thrown props and the screams.** Settles OT-0930, OT-0940 (known-bugs #222), OT-0910, OT-0819 (b).
  Do: (a) Watch the crowd's thrown bottles and props in the arena (`ACT_PublicThrowsObjects`, 8 calls) and the direction they fly when their prefab is turned about Z; (b) after the final button listen to Tim's and Sarah's screams (`SND_CineEVT_RTC_SoundOutBreack`: Tim from frame 59 over Sarah's first line and the start of Boris's; Sarah's second line inside Boris's); (c) open and close a Circus cage or portcullis and listen to the loop ending with its stop sound.
  Look at: (a) the exe transposes the object's matrix (`Exec_AddLinearImpulse`), so crowd props fly along world y whatever their prefab's turn: ours moves a thrown bottle 10 m along y; (b) the overlaps; (c) loop then stop.
  Same: close #222. Differs: (a) retail props fly with their turn: the transpose is a port bug; (b) A-18.

- [ ] **10.4 The church's lights at night.** Settles OT-1212 (church half), OT-0773 (church half).
  Do: at the church at night (the arena's string lights, camera near (133, -4, 4), looking at the pennants and bulbs) look at the bulbs with bloom on. Also note whether the scene darkens uniformly at a script event (the three `MBrkLnCh_Topo_LA_0` blocks).
  Look at: a soft halo round the bulbs (ours: `ldr_bloom_rope`); a uniform darkening to 45 % or 20 % or none.
  Same: close OT-1212 (with 5.10). Differs: no halo in retail: the LDR bloom pass or its multiplier is wrong (the multiplier is the bloom group's blend factor to the fourth, 1 in the steady state).

- [ ] **10.5 The church's hordes and spawners.** Settles OT-0934 (church half), OT-0877 (church and Circus half).
  Do: in the church trigger each horde and see whether any wave stays idle; compare the room ambience at the nursery and church doors; look for any zombie at `AI_ZombSpawner_DamePipi` (a ScotGuard at (75.6, 29.1, -6.0)) and the Circus's `AI_ZombSpawner_Circus_DeadOnGrill_1`.
  Look at: every wave waking; no zombie at the two spawners (the kit lacks the family).
  Same: close those rows. Differs: a handoff in the horde code or the spawner's applied family.

- [ ] **10.6 Back at the church between the Circus and mission 15: the crowd and the Prepper.** Settles the 2026-11-14 report (saves.md, Sequencer records).
  Do: finish the Circus (take the bag, leave), then before mission 15 starts (the seven letters, mission 18, not finished) go back to the church by the Safe House subway's church airlock or the macro map's shortcut; walk to the trap ladder and the arena's entrance, and into the arena.
  Look at: (a) whether the crowd of the arena (a murmur and shouts, thrown bottles: `Amb_Sfx_ChurchArena_Crowd`, `Amb_Sfx_TrashesThrow`) is audible from the sewer, at the ladder and in the arena; (b) whether the Prepper talks as if you had just taken the bag ("I don't know how the hell you got out of there alive", "There's a shitload of gear past that door"); (c) whether any wave or cage starts again.
  Same: (b) and (c) never happen (ours: the arena's scripts are off, `SEQSAV_Kill_M14`) and (a): note what you hear and where, to settle whether the crowd's emitters are left on in retail's mission 14 states (ours: they are). Differs: (a) silent in retail: send where you stood; (b) or (c) happen in retail: the Kill sequencer's apply is wrong.

- [ ] **10.7 Boris's gate line in a fast Circus run.** Settles the circus_campaign check's one loosened assertion (2026-11-14).
  Do: in the Circus arena, play the gate sequence at normal pace (finish the first wave, open the gate to the second), and listen to the dialogue lines around Boris at the gate (`VO_ACT2_M14_FD_24_KINGB_MEG_0009713`, "the gate line") between the dialogue before it (FD_28 and FD_34 are the neighbours).
  Look at: whether Boris's gate line (FD_24) is audible in full, or is cut at once by the next line (FD_35) as in our compressed headless route (our run starts FD_24 at the gate's full rise but its voice is cut one frame later by the next line, because `SEQSAV_M14Dials_FIN2emeVague` step 0 plays the frame FD_34 ends and the WolfTraps sequence's step 2 runs one update later; the DLL's sequence update `0x102488C0` mirrors that as written).
  Same: the line is cut in retail as well, or never heard in a normal run: ours is right and the check's loosening is justified. Differs: the line plays in full in retail: a timing rule of the sequence update (priority 0 stop of the previous line, the one-update delay of a validated step) is wrong: reopen the trace.

---

## Sitting 11. M15 Front Gates yard, the bunker's vault and the Palace (25 min)

Needs: an M15 state: the Front Gates with the panacea walking into the yard from the Front Underground; objective 6 active at the bunker vault; the Palace (`M15_PalacetoPalaceSAS1`).

- [ ] **11.1 The napalm yard and the vault's vent crawler.** Settles OT-0917 (1) and (2), OT-0936 (M15 half), known-bugs #219.
  Do: (a) Walk the panacea into the yard from the Front Underground: every yard zombie should light about 1 s after entering `LD_ZDE_IgnitFire` and burn to death in about 7 s (the big ones in 14 s), and a later wanderer should not be lit. (b) With objective 6 active lockpick the bunker's vault door (a keypad door with a vent camera): a crawler should appear in the vent behind you as the pick starts, even if you cancel at once. (c) At the M15 sleeper (`SEQ_WakeSleeper`) watch the ragdoll step; back in the BlackLight area without all of Dee's letters check whether the doctor line plays.
  Look at: the burning timings and that a later wanderer is not lit (known-bugs #219: `Exec_SendPaf` mode 2 ignores the area's mask); the crawler; the sequences that never run in ours (the AND over an empty trigger).
  Same: close scripts.md 3 checks and #101, #219. Differs: a different yard order or a sequence that runs in retail: the empty-AND rule is wrong.

- [ ] **11.2 Hair and eyes of special zombies.** Settles OT-0790, OT-0791.
  Do: in the Palace of M15 (`M15_PalacetoPalaceSAS1`) look at the explosive zombie in the gallery (`SPW_Zombi_Explo` near (-298.3, 79.1)): dark stringy see-through hair over its mask straps; the two nurses; the armoured zombie's visor. Look at a short-haired male zombie's hairline (does it shade into the scalp?) and zombies' eyes catching additive glints from lights and the torch.
  Look at: our `zombie_hair_explosive`, `zombie_hair_nurse`, `zombie_visor_armored`, `zombie_hair_band`, `subway_grab` renders.
  Same: close visual.md 160 to 162. Differs: A-15 (the wet layer and the hair band decal).

---

## Sitting 12. M16-M17 and both endings (late save, 60 min)

Needs: a late save: M16 at the Safe House (the escape), then the M17 Tower and the Prepper film. Play both endings if you can (with and without item 522, the ending's trigger item).

- [ ] **12.1 The Safe House escape's horde.** Settles OT-0880.
  Do: in the M16 escape note whether zombies appear around you at the end of the first wave, out of sight and not through walls, and keep coming (`AI_Horde_Radius` 10, OMNI zombies).
  Look at: zombies appearing out of sight, not through walls, and the horde continuing.
  Same: close zombies.md 1177. Differs: the horde's spawn rule (A-24).

- [ ] **12.2 The Tower extraction and the helicopter.** Settles OT-0920, OT-0907, OT-0935 (extraction half), R06.
  Do: play the Tower extraction: listen to `Mus_Extract_Tower_Intro` (36.43 s), the `In_FastExp` fade (15 s) and the bell at the helicopter's start; board the helicopter at `NET_Helico_08` (flown by script only); listen to the helicopter's fly-by and hover (does its pitch rise as it comes and fall as it leaves: Doppler).
  Look at: the music's length and fade; boarding; the Doppler.
  Same: close scripts.md 745, 799 and R06. Differs: A-18 (the Doppler insert) or the helicopter's script.

- [ ] **12.3 The ending route, the credits and the survival slot.** Settles OT-0911, OT-0933, OT-0906 (credits half), OT-0858, OT-0825, OT-0826, OT-0908 (survival half).
  Do: play from M16's Prepper film to the main menu in the success ending and in the death ending (with and without item 522); note: the film's stop-list snapshots, whether the profile is marked finished, what the main menu's slot reads ("Game completed" or "game is over"), that no credits follow where none should, the M17 helicopter's timing, which keys end the credits (ours: Return, the keypad Enter and others), the credits' transition visual and whether the credits ever hang. Watch each Bink video consumer (startup, intro, rebirth, loading, monitor) and the evacuation ending's shots (`CineEVT_Outro_EvacFinal`, `FinalEvac.PC.bik`): the object and camera placement shot by shot against our `video_outro_pose` capture, and whether any animation signal plays a sound.
  Look at: the shots' placement; sounds the signals would trigger; skip and hold behaviour.
  Same: close campaign.md 4, video.md 155 to 156, 211 to 212 and roadmap 39, 41, 60. Differs: B-level cinematics A rows in video/eve (A-20); a credits hang is a real finding: say the time.

---

## Sitting 13. Saves and loads (a retail save folder, any saves, 30 min)

Needs: a **copy** of your retail save (`Saved Games\Ubisoft\ZOMBI\Player_n`, a level past the Safe House with weapons and a shelter) and the port's save folder. **Back both up first.** Never point the port at the only copy of a save.

- [ ] **13.1 A retail save in the port.** Settles OT-0801, OT-0896 (T276).
  Do: copy a real retail save into the port's saves folder and Continue; look at the inventory, the map, the mission list and the level state; and the reverse (can retail read ours: only if you try it on a copy).
  Look at: a failed read, a wrong inventory, level or ID card; the shelter save once lost its level state through the type 0x28/0x27 key.
  Same: close T276 (one pass or fail). Differs: bring the file: the save reader's STMF info version 2 handling.

- [ ] **13.2 The banners after Continue and the loading transition.** Settles OT-0850, OT-0897, OT-0912.
  Do: Continue a save with an active mission and objective (for example after M01), and quit just after an airlock without sleeping; Continue from a bed and from a death; compare the loading, the ellipse, the rebirth films and the prompts.
  Look at: the mission banner a second into play and the objective's after it, with the HUD's recap reset first; the order and timing of the queue; that area changes and checkpoints write no save.
  Same: close death.md/campaign.md live text and saves.md 40. Differs: A rows in the HUD banners (A-23).

- [ ] **13.3 John Doe's corpse after a round trip.** Settles OT-0909, OT-0932.
  Do: after the M02 supermarket round trip and a save and Continue, look at whether John Doe's body returns in the Safe House or the supermarket. Keep a copy of the save before the return if he appears again; note the kill method, whether the corpse was looted, the area changes and any bed save between.
  Look at: the body returning (a live report on your build that was never reproduced here).
  Same / differs: if it reappears in retail it is original behaviour; keep the copy and note the route.

- [ ] **13.4 Saved and unsaved spawners.** Settles OT-0916.
  Do: in any area with a saved spawner (an `m_Save`, `dontRespawn` one) and an unsaved one, kill one of each, leave the area and return.
  Look at: which respawn.
  Same: close saves.md 297 to 299. Differs: the spawner record rules.

- [ ] **13.5 The Vikram route with a save made before it.** Settles OT-0921.
  Do: from your save before the Vikram scene (the M06 book handoff, the M08 letters, the M11 medicine 505 and petrol 531) play Vikram, go to the Nursery and return: are those mission items removed and the third mission slot free?
  Look at: items 527 and 528 retained from an affected save; the mission slot.
  Same: close inventory.md 515 to 524. Differs: the item removal's rules (A-23).

---

## Left out on purpose

- T100 (the third-person puppet's change): only the random-draw order changes, unobservable.
- OT-1210 (the C4 ghost's leak), OT-1211 (done), OT-1213 (an A row: the retail look is item 9.6 (e)), OT-1217 (the samplers' key byte): not retail checks.
- OT-0404 is answered by the data census, not retail (item 2.2 only counts, if you are there anyway); OT-0789 and OT-0754 are census questions with a retail fallback (items 7.5, 9.6).

---

## Index: open-trace id to item

| Id | Item |
|---|---|
| OT-0132 | 5.11 |
| OT-0133 | 3.22 |
| OT-0137 | 6.2 |
| OT-0297 | 3.1 |
| OT-0307 | 3.4 |
| OT-0404 | 2.2 |
| OT-0745 | 2.3 |
| OT-0746 | 3.9 |
| OT-0747 | 5.3 |
| OT-0748 | 8.6 |
| OT-0749 | 7.2 |
| OT-0750 | 2.5 |
| OT-0751 | 3.9 |
| OT-0752 | 2.5 |
| OT-0753 | 2.5 |
| OT-0754 | 9.6 |
| OT-0755 | 7.2 |
| OT-0756 | 7.2 |
| OT-0757 | 2.7 |
| OT-0758 | 5.3 |
| OT-0759 | 5.7 |
| OT-0760 | 2.6 |
| OT-0761 | 8.1 |
| OT-0762 | 8.1 |
| OT-0763 | 5.3 |
| OT-0764 | 1.1 |
| OT-0765 | 5.4 |
| OT-0766 | 1.1 |
| OT-0767 | 2.6 |
| OT-0768 | 2.6 |
| OT-0769 | 3.17 |
| OT-0770 | 7.1, 9.4 |
| OT-0771 | 3.17 |
| OT-0772 | 5.9 |
| OT-0773 | 9.4, 10.4 |
| OT-0774 | 5.5 |
| OT-0775 | 3.11 |
| OT-0776 | 5.7 |
| OT-0777 | 2.6, 4.8, 6.11 |
| OT-0778 | 3.17 |
| OT-0779 | 2.12 |
| OT-0780 | 5.7 |
| OT-0781 | 7.1 |
| OT-0782 | 10.1 |
| OT-0783 | 10.1 |
| OT-0784 | 5.4 |
| OT-0785 | 4.4 |
| OT-0786 | 6.5 |
| OT-0787 | 5.4 |
| OT-0788 | 3.17 |
| OT-0789 | 7.5 |
| OT-0790 | 11.2 |
| OT-0791 | 11.2 |
| OT-0792 | 3.17 |
| OT-0793 | 7.4 |
| OT-0794 | 5.5, 6.11 |
| OT-0795 | 1.5 |
| OT-0796 | 3.14, 6.11, 9.6 |
| OT-0797 | 2.10 |
| OT-0798 | 1.2 |
| OT-0799 | 1.2 |
| OT-0800 | 1.2 |
| OT-0801 | 13.1 |
| OT-0802 | 4.7, 7.8 |
| OT-0803 | 3.16, 8.3 |
| OT-0804 | 5.7 |
| OT-0805 | 1.3 |
| OT-0806 | 6.10 |
| OT-0807 | 2.7, 6.3 |
| OT-0808 | 1.1 |
| OT-0809 | 2.11, 3.16, 4.2 |
| OT-0810 | 4.5 |
| OT-0811 | 9.4 |
| OT-0812 | 6.4 |
| OT-0813 | 5.5 |
| OT-0814 | 1.1 |
| OT-0815 | 2.11, 3.16, 4.2 |
| OT-0816 | 3.14 |
| OT-0817 | 3.14, 9.6 |
| OT-0818 | 3.15 |
| OT-0819 | 3.6, 3.16, 10.3 |
| OT-0820 | 3.16, 4.6 |
| OT-0821 | 3.16, 8.3 |
| OT-0822 | 3.16, 4.6 |
| OT-0823 | 3.16, 8.3 |
| OT-0824 | 3.16, 9.6 |
| OT-0825 | 12.3 |
| OT-0826 | 3.16, 12.3 |
| OT-0827 | 1.2 |
| OT-0828 | 3.15 |
| OT-0829 | 1.4 |
| OT-0830 | 6.1 |
| OT-0831 | 3.2 |
| OT-0832 | 3.5 |
| OT-0833 | 2.9 |
| OT-0834 | 2.9 |
| OT-0835 | 3.1 |
| OT-0836 | 2.9 |
| OT-0837 | 3.2 |
| OT-0838 | 6.1 |
| OT-0839 | 2.1 |
| OT-0840 | 8.1 |
| OT-0841 | 2.1, 3.13 |
| OT-0843 | 6.2, 9.2 |
| OT-0844 | 9.1 |
| OT-0845 | 6.1 |
| OT-0846 | 7.3 |
| OT-0847 | 3.2 |
| OT-0848 | 2.8 |
| OT-0849 | 3.2, 3.6 |
| OT-0850 | 2.2, 13.2 |
| OT-0851 | 2.9 |
| OT-0852 | 9.6 |
| OT-0853 | 6.1 |
| OT-0854 | 6.1 |
| OT-0855 | 5.6 |
| OT-0856 | 6.2 |
| OT-0857 | 1.5, 3.6 |
| OT-0858 | 12.3 |
| OT-0859 | 3.13 |
| OT-0861 | 2.11, 3.15 |
| OT-0862 | 3.5 |
| OT-0863 | 2.4 |
| OT-0864 | 3.7 |
| OT-0865 | 3.7 |
| OT-0866 | 2.11, 3.8 |
| OT-0867 | 2.13 |
| OT-0868 | 2.8 |
| OT-0869 | 3.9 |
| OT-0870 | 5.7 |
| OT-0871 | 3.8, 6.9 |
| OT-0872 | 2.3 |
| OT-0873 | 2.3 |
| OT-0874 | 2.3 |
| OT-0875 | 2.4, 8.2 |
| OT-0876 | 2.3 |
| OT-0877 | 6.11, 10.5 |
| OT-0878 | 3.18, 6.8 |
| OT-0879 | 2.3 |
| OT-0880 | 12.1 |
| OT-0881 | 5.2 |
| OT-0882 | 2.10 |
| OT-0883 | 5.8 |
| OT-0884 | 5.8 |
| OT-0885 | 3.3 |
| OT-0886 | 3.12 |
| OT-0887 | 4.1 |
| OT-0888 | 6.7 |
| OT-0889 | 5.8 |
| OT-0890 | 5.7 |
| OT-0891 | 3.19 |
| OT-0892 | 1.5 |
| OT-0893 | 1.4 |
| OT-0894 | 1.4 |
| OT-0895 | 8.6 |
| OT-0896 | 13.1 |
| OT-0897 | 13.2 |
| OT-0898 | 2.10 |
| OT-0899 | 3.17 |
| OT-0900 | 6.5 |
| OT-0901 | 2.5 |
| OT-0902 | 3.10 |
| OT-0903 | 2.5 |
| OT-0904 | 2.5 |
| OT-0905 | 2.12, 4.7 |
| OT-0906 | 9.6, 10.2, 12.3 |
| OT-0907 | 8.7, 12.2 |
| OT-0908 | 2.10, 12.3 |
| OT-0909 | 13.3 |
| OT-0910 | 3.16, 10.3 |
| OT-0911 | 12.3 |
| OT-0912 | 2.8, 13.2 |
| OT-0913 | 2.1, 2.2, 5.12 |
| OT-0914 | 5.12 |
| OT-0915 | 1.3, 1.4, 3.13 |
| OT-0916 | 13.4 |
| OT-0917 | 9.3, 11.1 |
| OT-0918 | 7.6 |
| OT-0919 | 10.2 |
| OT-0920 | 3.16, 12.2 |
| OT-0921 | 13.5 |
| OT-0922 | 2.13 |
| OT-0923 | 4.1 |
| OT-0924 | 4.1 |
| OT-0925 | 5.6 |
| OT-0926 | 3.18, 6.8 |
| OT-0927 | 6.8 |
| OT-0928 | 6.10 |
| OT-0929 | 2.7, 4.3, 9.5 |
| OT-0930 | 10.3 |
| OT-0931 | 10.1, 10.2 |
| OT-0932 | 13.3 |
| OT-0933 | 12.3 |
| OT-0934 | 9.6, 10.5 |
| OT-0935 | 8.1, 12.2 |
| OT-0936 | 2.2, 11.1 |
| OT-0937 | 2.8 |
| OT-0938 | 6.1 |
| OT-0939 | 9.3 |
| OT-0940 | 10.3 |
| OT-1193 | 1.3 |
| OT-1195 | 2.14 |
| OT-1196 | 3.10 |
| OT-1197 | 3.10 |
| OT-1199 | 3.16, 8.4 |
| OT-1200 | 8.5 |
| OT-1201 | 3.1 |
| OT-1208 | 2.1 |
| OT-1212 | 5.10, 10.4 |
| OT-1213 | 9.6 |
| OT-1215 | 7.1, 9.4 |
| OT-1216 | 5.11 |
| OT-1218 | 3.21 |

The ids in the "Already done" table (OT-0842, OT-0860, OT-1198, OT-1214) need no check.
