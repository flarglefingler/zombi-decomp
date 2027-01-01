# VR: the 3D view in a headset

Status: 2026-12-30, on the `vr` branch. Ours, not the game's: the retail game has no VR. The Mac draws the game and streams it to the headset through an OpenXR runtime ([OXRSys](https://github.com/demonixis/OXRSys), which lists the Quest 2). Off by default twice: the build option `ZD_VR` and the run's switch `ZD_VR`.

## Build and run

The build folder must have no space in its path (FFmpeg's configure refuses one).

```
cmake -S engine -B ~/.cache/zdecomp/vr -G Ninja -DZD_VR=ON && ninja -C ~/.cache/zdecomp/vr ZOMBI
ZD_VR=1 ~/.cache/zdecomp/vr/ZOMBI.app/Contents/MacOS/ZOMBI --data <Data> --wog M01M02_SafeHouseRoomSASS --play --play-start -77.5,11.156,57.922,0
```

The game takes the runtime OXRSys Home registered (`~/.config/openxr/1/active_runtime.json`); `XR_RUNTIME_JSON` names another. Over USB the headset's OXRSys app reaches the Mac through four ports, to open again each time the headset is plugged in or wakes without them:

```
for p in 9944 9945 9946 9948; do adb reverse tcp:$p tcp:$p; done
```

`tools/play_vr.sh` does it all for a normal game: the ports, the game with VR's own saves and settings (`~/.cache/zdecomp/vr-save`, `vr-config`), then the headset's app. The game goes first: the app falls back to Wi-Fi when nothing answers on the cable.

| Switch | What |
|---|---|
| `ZD_VR=1` | the headset; the window shows the menus, the loading and the videos, and stands still while the headset has the 3D view |
| `ZD_VR=preview` | no headset: both eyes from fixed poses, side by side in the window |
| `ZD_VR=look` | the preview with a head that looks around by itself: the aim's check |
| `ZD_VR_SCALE` | the 3D view's size in an eye's image (0.25 to 1), instead of the size the GPU's time gives (The picture) |

The log has a line every five seconds: the frames a second, the GPU's time for both eyes and the largest angle between the head and the player's aim (a turn step counts in it for a frame).

## Controls

The two controllers are the game's first Xbox pad ([player.md](../player.md), The pad), read by `Host/VR/Controllers.cpp`:

| Controller | Pad | What |
|---|---|---|
| Left stick | the same | move; the menus' choice |
| Left stick's click | L3, held | run: a click starts it and it lasts while the stick is held forward (the game's own needs the button held and the stick full) |
| Right stick left and right | none | the view turns 45 degrees a push |
| Right stick up and down, its click | D-pad up and down, the same | next and previous weapon, torch |
| Right trigger | RT | fire, swing or throw what is in the hand at any time, plant the mine; without a weapon, shove |
| Left trigger | LB, held | the scanner, in the right hand |
| Left grip, held | none in play | the left hand grips what the right one holds: a gun, the bat, the scanner (The hands); at the left hip, the Prepper pad (The pad) |
| Right grip | Back; LB, held, at the pad's free edge | inventory (it needs the backpack); the scanner, while the pad is in the left hand (The pad) |
| A, B, X, Y | the same | use, secondary, reload, scan |
| Menu | Start | pause |

In a menu the right controller is the mouse: the game's cursor goes where its laser meets the panel, and the trigger is the left button. A row lights up under the laser: the move is given to the game as the mouse's, past a hand's shake. Off the panel the trigger is RT again. The prompts are always the pad's in a headset. The right stick is the pad's right stick and the whole D-pad, and does not turn the view; the grips are LB and RB and turn the inventory's pages, the left trigger is LT, and B closes it. A grip that was closed before the menu opened turns no page. A menu is told by the cursor: the gamecode centres it in play and frees it for a menu.

Both controllers are drawn where the hands are (`EyeOverlay`), half transparent and with light of their own so that they show in the dark, with a laser from the right one along its aim. The level hides them in play, nothing does in a menu. While the player has the character's full control (no menu, cinematic, ladder or forced move) the character's arms are drawn instead; the laser stays. The headset's grip pose is taken as the middle of the art's handle [I].

The sticks' clicks (run, torch) do not reach the Mac with OXRSys 1.3.0: its Quest app has no action for them. Its source has had one since (1.4.0, not released on 2026-12-28): both the Mac's runtime and the Quest app are built from commit `9c9582859` here, with one change of ours in the app (The picture).

The shove is both hands' push (The hands). The game's U-turn (RB) has no button: it swings the camera for 0.4 s. The holsters (D-pad left and right) have none either.

The game always counts as the active window in a `ZD_VR` run: it does not pause when another program on the Mac is in front.

## The hands

While the right controller is tracked and the player has the character's full control, the first-person arms are on the player's hands and the weapon is in them (`PlayableActorHand.cpp`, `HandArms.cpp`; the hands cross the boundary as `io::Hands`, what the game does with them comes back as `io::HandState`). Without that control the arms and the weapon are not drawn, and the controllers are. The whole body that a camera of the game's sees then (the backpack) is drawn.

- The arms: the shoulders hang under the head, the hands are on the controllers, and the elbow is solved between them, down, out and back [I]. A hand out of reach pulls its shoulder up to 0.1 m, then stretches the arm. The forearm takes part of the hand's twist. Nothing of the animation's elbows or wrists is kept.
- A hand that holds nothing has its fingers at rest [I]. A left controller that is not tracked leaves that arm at the hip.
- The hold is the character's: the hands' places on the weapon are sampled from its own animations, the ironsight wait (action 42) for a gun and the wait (39) for the bat. The weapon's link to the arms' bone is ended and its object is set to the hand once the camera has its place for the frame.
- A pose read for one frame's eyes is in the game's next update, whose picture is drawn in the frame after that one: what the hands held trailed them by two frames (35 ms in the preview). The hands the game gets are carried on by two frames with the grips' measured speeds (`HandPoses::after`), which leaves some 3 ms. OXRSys cannot be asked for it: it predicts by its own streaming delay, whatever the time asked for. The gestures (the shove, the swing, the toss) keep the poses as read.
- A runtime's speeds are used only while they agree with its poses (`SpeedCheck`): over the last 0.25 s, no more than twice the way the hand went, and 0.1 m or 0.75 radians. Else the hands are not carried on, the swing and the toss take their speed from the poses, and the log says so once. A tester's Windows PC (its runtime not known) had the arms stretched out and the bat swinging by itself from the first build that carried the hands on; made-up speeds of 12 m/s in the preview do the same [I].
- The left grip, closed within 0.17 m of a place for the left hand, grips the weapon there until it is let go or the hand is 0.35 m away (or 0.9 of the way between the hands, when that is more). A pistol has one place, the character's. A long gun (the character's palms more than 0.15 m apart along it) is held anywhere from 0.1 m ahead of the right palm to 0.08 m short of the muzzle, and a bat from 0.05 m over its handle's end (its mesh's lowest) to 0.6 m up it, the fists at least 0.081 m apart, as the character's are: the character's hand and fingers, moved along [I]. The right hand is then the pivot: the weapon, the aim and the laser turn with the left hand, fully with the hands 0.2 m apart or more, not at all under 0.08 m, so a pistol stays the right hand's. A long gun turns fully from 0.1 m, and the left hand's moves on it are smoothed, by 0.06 s with the hands that near and less further apart, none from 0.4 m; the right hand's and the view's turns are not. Taking the grip turns nothing by itself.
- The weapon is drawn at its place in the level, without the first person's depth range, which puts it before everything. Whether it has one is asked of the weapon (`Weapon_Entity::hasDepthRange`): the Remington 870's and the double-barrelled shotgun's puppets have a table of shapes and answer for those, so these two were drawn over the hands until 2026-12-31.
- In a run only a hard swing counts (9 m/s): the running arms' own used up the stamina, which ended the run and kept it from coming back.
- A gun's barrel lies on the right controller's aim, where the laser is. The game's aim matrix is that aim instead of the camera's, so the press's rays leave from the hand along the laser, and the bullets' trails from the muzzle. The game's own dispersion stays (but for the scoped weapons in both hands). The game's crosshair is not shown.
- The aim's behaviour channel (`0x40`), without which the game neither shoots nor swings, is always on, without the aim itself: no slow walk, no zoom, and none of the aiming arms' pose (behaviour `0x13`).
- The bat lies along the controller's handle. A swing is the hand's (`Swing`): the controller's measured speed, taken 0.65 m along the bat, over 5.5 m/s once it has gone 0.2 m, and not when the bat is drawn back towards the player; under 3 m/s it ends. It starts the game's shot of the bat. A quick swing is half over by then, so the capsule sweeps the bat's places from where the motion began (`handPathHits`), none left out. The game's capsule is 1.2 m long and 0.4 m thick, for its own animation: a hand's is 0.9 m and 0.24 m, about the bat that is seen [I]. It costs the bash's stamina. The trigger plays the game's swing, and the arms and the bat are the animation's while it does.
- A shot's action (40) is the arms' to its end, as in the game's aim: the chambering of a manual gun (signal 6013) and a throw's release (1011) are in it. A chambering that was cut short starts again.
- A grenade, a molotov or a flare is tossed (`Toss`): the right hand over 3.2 m/s, away from the player, 0.2 m or more, lets go once it slows to 0.85 of its fastest. In a run it takes 5.5 m/s. It flies the way the hand went at its fastest, at 2.5 times its speed and no faster than the game's own throw. The trigger plays the game's throw, along the aim. The mine has no gesture: the trigger plants it.
- The scopes of the Remington 770 and the crossbow show a picture on their eyepiece while the head is behind it, within 0.7 m and some 45 degrees: a round one, 1.7 times as wide as the glass, which is hard to see through in a headset, and 0.17 radians high (the game's own scope has 0.23 on the whole screen), with the post chain an eye has, behind the glass of the game's scope model (its scratches and dark rim, `T_weaponCrossbowLensIronSight_DA.tex`, made stronger than the game has them), black lines and its orange chevron (`T_weaponCrossbowLensIronSight01_DA.tex`), whose tip is the aim; a tenth of the weapon's own shining glass shows through. Its camera is on the bullet's line past the muzzle, so the tip is where the shot goes at any distance; it sees through a wall that the muzzle is in. In both hands these two weapons have no dispersion, as in the game's scope (`0x100552C0`); in one they have the game's. The laser is off meanwhile. The game's own scope is not opened. The eyepieces' places are measured from the two meshes. The picture takes the scanner's way (`io::HandScreen`, 512x512) and is not drawn while nobody looks.
- Both hands pushed out ahead of the head at once (`Shove`: 0.75 m/s between them, at least 0.2 m away, and not while the left one grips what the right one holds) is the game's shove. One of them stops before the next. Its hit comes at once: the game's own waits for the arms' animation, which is not seen here.

The speeds are guesses to be tuned on the headset. The torch, the interactions and the walk still follow the head.

## The scanner

Held up (the left trigger, or the right grip on the pad: The pad) with the right controller tracked, the scanner is in the player's right hand, by its right edge (`AppAimHand.cpp`). The left grip near its left edge takes it with the left hand too, which then turns it. The view and the body stay the player's: the game's own way, the scanner's camera in view 0 and the pad on the third-person body, is not taken.

- The pad (`GPE_DRC.obj`) stands across the controller's aim, 1.35 times its size, for its print to be read. A camera on its back looks along the aim, with the game's scanner focal. The scan is made from that camera: the candidates' tags, the circle in the middle, the sight rays. The blue light is on the pad and shines where it points.
- The hands and fingers on its edges are the third-person body's in action 351, the only animation that holds the pad, measured in a run without a headset. The first-person arms' have no place for it.
- The pad comes once the weapon is down, some 0.7 s after the button, and its screen with it. The weapon is not drawn meanwhile.
- The pad's screen shows what that camera sees with the scanner's HUD over it, in place of the glass: the clip `mc_scanner` of the GamePad's movie (FIRe player 4). The movie's other clips (the health, the battery, the loot) stay on the HUD's panel. The two cross the boundary as `io::HandScreen` and reach the renderer as a `Display` with a `handScreen`.
- The picture is 960x600, with the lights and the shadow maps the eyes made, and ends with the tone mapping: no post chain. It has targets of its own beside the eyes'. It is drawn after the eyes, so they show the frame before's.
- The scanner's post-process modifier (`0xCC`) stays off: the eyes see the level as before.
- Its image is 1600x900, but at arm's length the screen is only some 250 pixels wide in a Quest 2 eye, and OXRSys streams less than the eye has (`resolution_scale`, 0.75 as shipped). `EyeOverlay` takes sixteen samples a pixel of a larger mipmap and sharpens them; the small print still needs the scanner near the face.
- The movie is 16:9 on a 16:10 screen: it is a tenth taller than drawn.
- Lost tracking leaves the pad where it was. With no tracked hand when it is raised, the scanner is the game's.

## The pad

Once the player has the Prepper pad it hangs on the left hip, and the left grip closed within 0.24 m of it takes it in the left hand, by its left edge, until the grip opens (`PlayableActorPad.cpp`). It is then back on the hip. The right hand keeps its weapon. Losing the control of the character (a menu, a cinematic, a grab) drops it too. A hand that is already on the weapon does not take it.

- Its screen shows the minimap, and the floating panel no longer does, whether the pad is in the hand or on the hip. The minimap's display entry (view 1: its camera, masks and render parameters, FIRe's player 7, its texts) is taken off the panel and given a `handScreen` with `map`; the renderer draws it with the post chain (`encodePadScreen`). On the panel it only ever had its icons: the floor plans' view draws over a whole rectangle, and was left out.
- Where the view draws nothing the game shows the TV's image. The pad has a dark blue ground instead, ours: the Wii U's images of it (`HUD_MAPGRILLE`, `HUD_MAPCACHE`) are not in the PC's files. The grid is the movie's own.
- The health bar is at the screen's bottom left, as on the Wii U's, and stays up while the pad is held (`+0xDA9`'s case for the GamePad's screen). It is the HUD's own clip (`mc_healthBar`, FIRe's player 4) drawn there instead of on the panel. On the hip, the panel has it as before.
- The hip is 0.24 m to the left of the head and 0.66 m under it [I]. Its heading follows the head's, but not while the player looks down, up to 1 radian: looking at the pad does not move it away.
- The sounds are the DRC manager's for a pocket, items 13 and 14 of `Mng_DRC_0.skm` (`HUD_DRC_Mng_Inventory_Pocket_Drag`, `_Drop`). [I]: which sounds the Wii U plays for a pad that is picked up has no answer. Kept for the bag on the pad: `HUD_DRC_Mng_Inventory_In` and `_Out` (9, 10).
- The right grip closed within 0.18 m of the held pad's right edge is the scanner's button instead of the inventory's, until it opens (`HandState::padEdge`, `PadMap`): the weapon is put away and the pad scans, in both hands. In a tracked hand the weapon is lowered at once, not by the arms' animation, so the scanner is up some three frames after the grip. The pad stays where the left hand had it: how it lay is kept against the hand that takes it over (`handRightLean_`, `handLeftLean_`), and goes away in some 0.1 s once a hand holds it alone. When the right hand lets go, the pad stays in the left one, with the map again once the game has lowered its scanner (some 0.3 s), and the weapon comes back with the game's own time for it. The left hand may let go while the right one scans. The left trigger still raises the scanner from anywhere.
- The screen goes on under the bezels: the map and the movie are drawn 3 % inside it, on its ground.
- The right hand within 0.12 m of the held pad's screen is a finger (`HandState::points`): its weapon is hidden, as with the scanner, its index is out along the controller's aim, and the hand stops at the glass. The tip touches at 4 mm and lets go at 15 mm.
- The backpack's tab, BACKPACK, hangs from the top of the map (`PlayableActor::handPadTab`). Pulled down it opens the backpack, whose screen comes down with the finger over the map's last picture; let go past 0.3 of the way it goes on by itself, before that it goes back. All the way in, the tab turns over: BACK, at the bottom, is pushed up to close. A tap does either too. The Wii U's own tab is not in the PC's movie, only its zones in the DRC manager (`0x102AB000`: `+0x5C8`, `+0x610`): the shape is ours, after pictures of the Wii U's, and the words are ours in the game's font (FetteMitD, by the HUD's movie). It opens and closes by the DRC manager's own requests, so when the game does not let the backpack open there is no tab.
- With the pad in the hand the backpack and the other applications of its group are on the pad (`HandState::padMenu`): `BehaviourBackpack` neither kneels nor asks for the third person, the view, the walk and the danger stay the player's, and the game's second of dark before the screen (`0x101CF790`, for the kneel) is left out. The inventory's button does the same as the tab. Letting go of the pad closes it. Off the pad the backpack is the game's, in the third person.
- The finger is the mouse with its left button (`HandState::touches`), at the place in the window where the game looks for it (the views manager's rectangle of the applications): the slots' drag and drop are the game's. A touched slot is selected as well, which the PC leaves to the keys. In the backpack the buttons are the menus'.
- There is one screen in the hands at a time: with the pad held a scope has no picture.
- Checked in the preview: held, dropped, and the scanner raised by either button and lowered, with each hand letting go first; the backpack opened by the tab and by the button, an item selected, one dragged to another slot, closed by the tab and by letting go of the pad, with Metal and with Vulkan. The map and the scanner were tried in the headset; the backpack was not.

## The height

The head's resting height stands for the game's eyes, sitting or standing (`RestingHeight`): it moves to where the head has stayed, within 8 cm, for 0.8 s when that is higher and 2.5 s when it is lower, so a short crouch or lean is the player's own. A longer crouch ends up at the game's height.

Recentring (the Meta button held) sets the height, the place and the heading again. OXRSys was not seen to report it (`XrEventDataReferenceSpaceChangePending`), so a head that moves 0.25 m or turns 34 degrees in one frame counts as one too. So does turning both controllers over, the backs of the hands to each other, for 0.4 s (`RecentreTwist`).

### Vulkan and Windows

VR draws with either renderer. `-DZD_VULKAN=ON -DZD_VR=ON` is the Mac's Vulkan build (MoltenVK), and a Windows build takes `-DZD_VR=ON` ([windows-linux-port.md](windows-linux-port.md), section 5.0). What differs is behind `Host/VR/HeadsetGraphics.h`: OpenXR's binding, the images, the copies, the GPU's times.

- The Vulkan device is made as the headset's runtime asks (`XR_KHR_vulkan_enable`: its extensions, its GPU), so `Headset::prepare` starts OpenXR before the renderer. A headset that is not connected by then is not used in that run: the game goes on in the window, and the log says so.
- On Windows the runtime is the one registered there (SteamVR, Meta Quest Link, ...).
- The eyes are drawn into an image of our own and copied to the runtime's: not every runtime gives a plain view of an sRGB image.
- `tools/package_windows.sh` adds `PLAY-VR.bat`, which starts the game with `ZD_VR=1`.
- The controls are bound for the Touch controllers only. Another controller works where the runtime maps it to them.

## The menu's camera

Without a player (the main menu) the origin looks along the game's camera, its pitch too: the menu's looks down at about 65 degrees. The origin is taken again from the head when a player or the menu's camera comes, so ahead is where the head looks then. The retail boot's frames are the front end's in play as well (`Feed::Kind::FrontEnd`): they are drawn for the eyes once there is a view, and the videos stay on the flat screen.

## The sound

The game's sound plays on the Mac. OXRSys has a port reserved for the headset's sound but neither its runtime nor its Quest client carries any (its roadmap).

## The aim

`HeadAim` (`Host/VR/HeadAim.cpp`) keeps the game heading that the headset's origin looks along. The view is that heading and the head, nothing else. Before each game frame it asks the game's own mouse look for the turn between the player's sight and the head's, so the torch, the interactions and the walk's direction follow through the gamecode; a sensitivity other than the default, or the inverted mouse, is measured from the game's answer, once the answers to several different asks agree. A turn the game makes by itself is not one: getting up from the bed, the player takes the mouse's pitch but not yet its yaw, and a slow turn of the game's own there was once taken for a sensitivity of -0.06, which spun the player from then on. While the game turns the player itself (a vault, a ladder, a cinematic) or shows a menu, nothing is asked: the view stays still and the player comes back to the head after it. The aim is one frame behind the head. The view goes with the camera only in a cinematic, when that cuts or stays more than 20 degrees away: the recoil, the aim assist and a vault do not move it.

## The picture

- The eye's image has the size the runtime recommends. OXRSys's Quest 2 preset is 1440x1584, less than the panel's 1832x1920, and stretching it blurs. In OXRSys Home the custom resolution takes 1744x1920 (the same shape); Home keeps it in its own file of headset profiles beside `oxrsys-runtime.toml`, and writes the latter over from there, so an edit by hand with Home closed goes in both. Used with 72 Hz, 120 Mbit/s and a sharpening of 0.40. Not tried on the headset yet.
- The 3D view is drawn at 67 to 100% of that image (`EyeResolution`): a step smaller when the GPU's mean time is over 80% of the headset's period, a step larger when it would fit for three seconds. `ps_EyeResolve` brings it to the image with a Catmull-Rom filter. The panel, the hands and the laser are drawn after it at the image's own size.
- The chromatic aberration of the game's settings is left out in an eye: it stands for a lens, and only blurs one's own.
- Two frames at most are on the GPU at once. With more, the picture was up to 90 ms old at Brick Lane, and so were the hands.
- The headset must be at the rate the Mac draws at. OXRSys's Quest app asks for 72 Hz but told the Mac the 90 Hz it still had for some 50 ms: a quarter of the frames were drawn for nothing. Our build of the app tells the rate it asked for.
- Measured on an M4 with the GPU kept busy, the Supermarket's outside, 1440x1584 an eye: 8.1 ms a frame for both eyes at 100%, 6.0 at 83%, 4.4 at 67%. `ZD_PROFILE=1` times the eyes' passes too; at a light load the GPU slows its clock, and the times say little.

## How a frame goes

1. The viewer hands the frame over to the render thread as always; `Host::VR::Headset::draw` takes it before the window does. `ZD_RENDER_THREAD=0` (the sync order) has no headset.
2. The headset paces the frame (`xrWaitFrame`) and gives the eyes' poses for the time it will be shown.
3. `eyeCamera` (`Host/VR/EyeCamera.cpp`) sets each eye on the game's camera. The game gives the place, the head the direction. The game's own pitch and roll are left out, so the horizon stays level.
4. `Renderer::drawEyes` (`Host/Render/Metal/EyeViews.mm`) applies the submission once and draws the 3D view twice, in one command buffer. The second eye is a later view of the frame, as the minimap's is: it takes the spot shadow maps and the run-time visuals of the first.
5. The eyes' images are sRGB, written through a plain view (Metal) or copied from a plain image (Vulkan): the frame's colours are display-encoded already.

## The HUD, the menus and the videos

- In play the 2D layers (FIRe, STR) are drawn once on a transparent 1600x900 image, which `EyeOverlay` draws over each eye as a panel 2 m ahead of the eyes, 60 degrees wide, that goes with the head. Its colours are premultiplied: FIRe's blend states write what they cover to the alpha in a `ZD_VR` build.
- The markers of what was scanned (`ScannerPickable`, STR glyphs) are not on the panel: their entries carry the place in the world (`io::kWorldTextViewport`), and each eye, and the scanner's camera, projects it for itself. As in the game, walls do not hide them.
- In a menu the panel stands still where the head looked when it opened.
- A frame without a 3D view (the front end, the loading, the videos on the whole window; not those on a monitor of the level) is the window's whole picture on a still screen in the dark, 2.5 m away.
- `ZD_VR=preview` and `look` show the panel too, and two hands held out ahead.

The ammunition's and the torch's gauges (`mc_ammo`, `mc_battery`) are cut out of the panel's image and stand beside the right hand, facing the head (`OverlayFrame::part`). The game shows the ammunition for 8 s after a change; with a weapon in the tracked hand it stays (`PlayableActor::handAmmo`). They are not shown while that hand points or scans.

## What is left out in an eye

- The minimap's 3D view (it is on the pad, The pad), the border and the overlays (the HUD's panel has the other 2D layers).
- The remanence: it keeps one history a view.
- The sectors' occluders: their test takes a centred field of view, a headset's is off-centre.
- The ambient occlusion takes the field of view as centred too, so its shading is slightly off [I].

## Seen working

In the preview only, not yet on the headset: the controllers, the laser and the menus' pointer (the cursor lands under the laser, a click on RESUME closes the pause); the pistol in the hand (the trigger fires without the aim), the bat (a made-up swing hits a door, and a wall after a switch from the pistol) and the shove (seven of seven made-up pushes). A made-up swing of 0.1 to 0.3 s hits the Supermarket's zombies, and the same way back slowly does nothing. The scanner: with the hand turned 39 degrees from the head, the thing it pointed at was scanned to the end; the pistol and the torch came back on its release. The pause menu's rows follow the laser; a made-up flick, the hand's place still, starts a swing. A run with swinging arms lasts as long as the stamina does; the main menu and the start of the game are drawn for both eyes from a normal boot. The arms, in the preview with made-up hands: a pistol in one hand and both, the MP5 with both (the left hand moved 8 cm to the side and up turned it 16 degrees, the pistol not at all), the bat, the scanner with one hand and both; the arms and the weapon gone and the controllers back without control. The Lee Enfield, the shotgun and the Remington chamber after each of several shots; the grenade, the molotov and the flare fly from a made-up toss and the grenade from the trigger; the trigger lays the mine; both scopes' pictures, and their shots in both hands on the pictures' middle line at 3.5 m (one hand: up to 1 degree off); the body beside the open backpack; the scanner's screen without the health bar. The resting height was checked with made-up heads only, the recentring not at all.

2026-12-28, a Quest 2 over USB from an M4 MacBook Air, the Safe House standing still with the torch on: 72 frames a second (the headset's rate), about 10 ms of GPU time a frame for both eyes at 1512x1680 each. Not measured: a long session, combat, the outdoor levels.

2026-12-30, Vulkan: the preview through MoltenVK looks as Metal's does (the Safe House with the Remington's scope, the scanner, the death menu with the controllers and the laser). The headset's whole path ran on the Mac with no headset connected (OXRSys built from a newer source than the one installed, which refuses images that are copied to, and with the Vulkan loader preloaded): 72 frames a second, 9 to 10 ms of GPU time a frame. Khronos's validation layer found nothing in it that is ours. Never run on Windows, nor in a headset through Vulkan.

## Not done

- The minimap's 3D view on the HUD's panel. The multiply and darken blend modes of FIRe have no meaning over a transparent image.
- The controllers do not rumble. The scopes have one zoom.
- The recoil's lasting kick: the aim goes back to the head's direction by itself.
- The looks of the ladder and the mounted weapons, which read the mouse in their own ways (not tried).
