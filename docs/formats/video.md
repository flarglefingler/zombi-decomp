# Bink video

The PC release has 20 Bink 1 clips (`BIKf`–`BIKi`) in the user's `Video_Common_*.bfz`
archives. The host reads them from those archives at run time. No encoded or decoded
game video belongs in this repository.

## Decoder and render paths

The EXE's Bink call layer sets tracks 0–3 and opens a clip at `0x6AED50`, registers
its Y, Cr, Cb and optional alpha frame buffers at `0x6AE270`, waits and advances
frames at `0x6AF890` or `0x6AFA10` (with asynchronous decoding), pauses at
`0x6AF270`, and closes at `0x6AE040`. Its "BinkLyN" thread (`0x6AF4A0`) runs a
worker until it returns 0: `0x6AF890`, or `0x6AFA10` for a player with an
asynchronous decode slot (`+0x44` not −1). Each `0x6AF890` pass calls `BinkSetWillLoop` with the play
flags' bit `0x40` (`+0x2C`, given to `0x6AD7F0`/`0x6ADD70`) and `BinkDoFrame`; while
`BinkShouldSkip` says it's late it skips the frame (`BinkNextFrame`,
`BinkDoFrame`); it shows the frame, sleeps in `BinkWait` until the next frame's
time, and then ends at the last frame (`FrameNum == Frames`) or calls
`BinkNextFrame` for the next pass. `0x40` only lets Bink read on past the last
frame: the full-screen worker still ends there. `bink::Player::update` runs those
passes for the host clock's time over the same calls (`Bink/Binkw32.h`, on the host's
decoder: frames due by their stream timestamps, the last one ending at the clip's
duration, `FrameNum == Frames` once the decoder has reached the end); `zd_bink --worker-check` (case
`video_bink_worker`) plays the Ubisoft logo at 60 Hz with one half-second update,
printing the frame number, the frames skipped and the finish. The PC's `core/bink.fx` selection is `0x4B62B0`;
the `core/VideoPlayer.fx` techniques, including the vertically flipped
versions, are loaded at `0x4B6D90`. The YCrCb conversion constants appear in the
PC shader cache `Cache/fxlist_PC.fxl` and in those PC shader sources.

`.tex` flag `0x8` invokes an animation class (`0x54E8E0`); subtype 1's version-3
loader `0x4DA240` reads the clip key. `0x4DA1A0` updates its texture from the active
frame. Six shipped subtype-1 textures name the video on a CCTV screen:

| Texture | Clip |
|---|---|
| `Screen_SafeHouse01.tex` | `MB_M04_BuckFront_CCTV_tex.PC.bik` |
| `Screen_SafeHouse02.tex` | `MB_M01_BOB_Intro_CCTV_tex.PC.bik` |
| `Screen_SafeHouse03.tex` | `Buckingham_FrontSwamp_Colonel_cctv_tex.PC.bik` |
| `Screen_safehouse04.tex` | `MB_MeetTheHorde_CCTV_tex.PC.bik` |
| `Screen_safehouse05.tex` | `MB_M02_HackTheBox_CCTV_tex.PC.bik` |
| `CCTV_Guard.tex` | `ZmbDRC_CCTV_RoomGuard.PC.bik` |

**[V] Video orientation.** `0x4B7F60` draws to the
window and calls `0x4B7B30(1)`; `0x4B8060` draws to the supplied texture and
calls `0x4B7B30(0)`. For YCrCb, that selects `tech_YCrCb_To_RGB_flip` and
`tech_YCrCb_To_RGB`, respectively. The PC cache's file-4 VS keys `0x0184`
and `0x0004` confirm the difference: normalized input y becomes `1 - 2*y`
for the window and `2*y - 1` for the texture. The UV equations are otherwise
the same. `0x4B7B30` normalizes the colour/alpha boxes supplied by
`0x4DA1A0`; all six shipped subtype-1 TEX files store zero boxes, which
select the full plane `(0,0,1,1)`.

The Metal renderer selects separate window and texture vertex entries with these opposite Y directions. Event frames upload when assigned to their texture, including offscreen captures. `video_safehouse_cctv_portrait` and the event/activator and bunker-screen renders cover these paths.

The EXE registers `K3D_VideoPlayer_*` SCR operations in `0x6C2D50` (queue with
key `0x03F5FFFF`, play `0x0406FFFF`, stop `0x0407FFFF`, pause `0x0408FFFF`, finished
`0x040BFFFF`). Event-track loading dispatches track types at `0x70C200` →
`0x791590`. Type `0x18` is the video track (`0x795880`), with its serializer
at `0x796680`. Each cue is an event header (`0x839230`: flags, then a delay
**after** the cue) followed by a Bink key and a dummy word (`0x7965D0`). After
the cues come the output texture reference (`m_ref.m_key`), `m_fullScreen` and
`m_videoTarget`. The intro track has `m_fullScreen=1`, no texture; the five
Safe House CCTV tracks and the guard-room track have `m_fullScreen=0` and
name their `.tex`. The three video tracks in each Safe House CCTV event list
address object indices 1, 2 and 3, all naming the same output texture. The
engine parser advances through each track's serializer in order and checks
that the final cursor matches the data section's end. All 19 shipped
Bink-referencing lists pass, including the 223-track evacuation sequence.
The variable type-22 stock and type-21 dialogue metadata use `0x7AC550`'s
CHUK length; the ending's camera events use `0x845750` / `0x844160`.
The evacuation ending also selects five `.cina` camera lists from type-23
cues (`0x83AE20`/`0x83AF50` → `0x70C570`). CINA is a version-36
event list with the same `0x70C200` track serializer, not a separate movie
codec. Its 52 shipped files all decode through the sequential parser. The
largest referenced shot has 294 camera cues; `0x70C200` reads a `u16` cue
count and imposes no 256-cue limit. Nine of the 52 lists contain a type-12
camera track (2,423 active orders and nine terminal orders); the other 43
contain position, rotation and scale tracks (types 2/3/4). All 138 tracks use
flag `0x100`; all 20,356 cues have zero cue flags. The camera orders are
version 1, interpolation version 2, and linear type-1 channels, as read by
`0x845750`/`0x844160`. The runtime now evaluates the nested list clock as
`0x83AF50` does and applies the camera's position, degree rotation and focal
via `0x845900`/`0x6FE7E0`/`0xB629A0`. `0x844ED0` supplies the identity base
matrix for these zero-flag orders. A camera in a hierarchy (the object's
`+0xC`) takes the order's position and rotation as its local ones, in its
father's space (`0x62F7F0`, `0x62F650`); without one, the world's
(`zd_OBJ_SetPosition` with its world's offset, `0x62FA40`) [V, 2026-10-16]. The
shelters' sleep cameras (`CineCam_BuckFG_Sleep` …) hang from their
`CineWP_LinkCam` at the bed, a waypoint turned from Y up to Z up, and the CINA
they share (`Shelter_SleepDownFloor_cam.PC.cina`) is keyed in that space: until
2026-10-16 the host placed the order in the world, so the sleep looked up from
near the world's origin, rolled (the user's screenshot,
`ours_sleep_camera_frontgates.webp`), and the waypoint, which no reference names,
wasn't in the host's world to hang from (`wor::Objects::linkLevelHierarchy` now
takes a live child's placed father in, T22). The position (`0x83DD10`) reads three floats
per key and interpolates toward the key `0x83E2F0` picks (Key-to-key transitions
below). Quaternion rotation
(`0x83FBB0`) uses the shortest-arc slerp and normalisation at
`0xBB5810`/`0xBB5AA0`, then the 3×3 from `0xBB5C90`. The scale order
(`0x840630`) interpolates all nine matrix entries. With the shipped zero
cue/list flags, `0x78B970` supplies an identity base for all three;
`0x62FA40` and `0x62FB10` preserve rotation and scale separately in the
transform block, composed by `0x4B5C50`/`0xB637A0`. The host evaluates all
three tracks per nested clock and sends that combined matrix to the bound
object and its hierarchy children. The 52-list check validates every
transform payload size and flag. `zd_bink --cina-users Bucket_Fall.PC.cina`
resolves `CineEvt_seauanim.tre` and its bound bucket object;
`--cina-play-check CineEvt_seauanim 15` and `34` check the animated object's
numeric world matrix at two times. The camera and object tracks are separate
consumers of the same nested transport (`0x83AF50`). A headless evacuation-world replay reaches
`Shot3Take 001.PC.cina` at event frame 126 and logs camera keys at its frames
0, 30 and 60. The full event's remaining
track families and activation also remain before an ending can claim complete
playback.

**A cue's last frame** [V exe, 2026-11-09]. The nested list's time is
`(start / rate + cue time) × rate`; `0x83AF50` takes the list's duration
(`+0x18`) off it only while it passes the duration by more than `0.0001`, then
keeps it within `[0, duration]`, seeks back when it is before the runner's
clock and advances the runner to it. The animation track (`0x841F30`) does the
same with its `.trl`'s duration, for the cue's list and for the previous one it
blends from. The transport applies a cue's last frame at its full duration
(`0x791060`), so a cue exactly as long as its list ends on the list's last
frame. The host took `fmod`, which is 0 there: for that one frame, the last
before the track stops, the bound object went back to the list's first key (the
Circus cages came down for good, [campaign](../gameplay/flow/campaign.md) 6;
an animated actor took its first pose).

A parent event's type-3 quaternion rotation track uses the same `0x83FBB0`
as CINA: the cue's quaternion slerped toward the key `0x83FF60` picks (none
when the cue holds, flag `0x10`; the final active cue's next wraps to cue
zero; Key-to-key transitions below) at the cue's fraction, a disabled cue
(flag 2) doing nothing, set as the bound object's rotation with its position
kept (`0x62FA40`; a child's local, `0x62F650`). Until 2026-10-14 the host applied
it only inside CINA: the bug-out bag cinematic's `CinePj_Survivor` kept its
previous facing (behind the shutter instead of in front of John Doe), and the
wake-up's and first survival's `CineCam_Rebirth` never turned (their tracks
20 and 15, keys at 0, 50, 90, 130 and 194/199).

The parent ending list contains 37 type-2 position and 37 type-14 Euler
rotation tracks. The type-2 handler is the same `0x83DD10` as CINA. Type 14's
vtable (`0x83E6E0` → `0xCB0AA0` at +`0x38`) selects `0x83F8B0`: each cue's
three sixteen-byte channels are evaluated by `0x6FE7E0` (kind 1 linear,
kind 2 hold), converted from degrees through quaternion `0xBB5280` and
matrix `0xBB5C90`, then applied by `0x62FA40`. All 37 shipped Bink-event
type-14 tracks bind `.obj` files whose transform flag is zero, so the host
can preserve the live translation and assign the rotation without discarding
a separate scale matrix. The ending's 36 pairs place the camera, helicopter,
survivors, background and actors. `zd_bink --event-audit` prints the actual
track/cue flag and channel-kind distributions; the ending has one running
type-12 camera track, three running type-23 nested tracks, and its 0x1100
tracks are disabled by `0x770770`. The `video_outro_pose` text case captures
the bound objects' transforms after one frame. The type-20 snapshot track
(`0x843DF0`/`0x842CB0`, Snapshots below) is implemented; all three in the Bink
event lists have flag `0x1100`, so `0x770770` skips them. The nested CINA
position/rotation/scale orders now run; their visual comparison remains open.
The same ending has a parent type-12 camera track with flag `0x100`; its two
flag-`0x1100` alternatives do not run in `0x770770`. Its type-1 order uses
the same `0x8458A0` → `0x845900` evaluator as the CINA camera tracks, so the
runtime now applies it to the bound camera before the nested shot starts.
The `video_outro_pose` change is exactly that camera: at frame 1 its position
becomes (−215.8424, −127.2400, −20.8536) from track 11's first order, where
the previous capture kept the `.obj` initial (−187.3324, −52.0429, 9.2962).
An unknown serialized variant fails rather than scanning for a plausible header.

**Key-to-key transitions (2026-10-14).** A position or quaternion cue moves toward
the key its track's accessor picks (`0x83E2F0`, `0x83FF60`; `0x8409D0` for scale):
none when the cue has flag `0x10` (it holds its value for its whole duration) or
`2` (off), the next cue unless that one is off, and cue zero's value from the last
cue before the terminal one. The fraction is the cue time over its duration (flag
`0x100` eases it through `0x83CD40`); positions take the current value below
`1e-7` and the next above `0.9999999`, quaternions below `0.0001` and above
`0.9999` (`0x83FBB0`, slerp `0xBB57D0`). A position cue with flag `0x20` stores a
spline before its value (type, control count, controls) and follows `0x858630`
from its value to the next: type 2 is the cubic Bézier `a·(1−t)³ + c0·3t(1−t)² +
c1·3t²(1−t) + b·t³`, type 1 the quadratic `a·(1−t)² + c0·2t(1−t) + b·t²`. The 202
shipped spline cues (the rats', the Safe House sleep's, the zombie closet's and
the nurse's RTCs) are of types 1 and 2 and end with the value the cue before them
holds. A camera order (`0x845900`) holds when its cue has `0x10` or the next (cue
zero after the last active one) has `2`. The Euler track (`0x83F8B0`) has no such
test: it takes the next cue before the last active one, the current values below
`0.0001` and the next's above `0.9999`, and between them each channel by its kind
(`0x6FE7E0`: 1 linear, 2 held, 3 the cubic `0x6FE890` with the channel's two
parameters, five shipped channels). All three transform tracks place their keys in a base (vt+`0x58`,
`0x78B970`): the bound object's initial transform for track flag `0x400`, the
event object's for `0x8000` (seven tracks of the shelter RTCs), else the identity
(a cue's `0x8000`, a bone's or an object's transform, has no shipped use, T141).
The cinematics' camera cuts are these holds: the rebirth wake-up's
`CineCam_Rebirth` has a position track (type 2) and a quaternion track (type 3)
keyed at frames 0, 50, 90 and 130, each key flagged `0x10`, so it holds four shots
and cuts three times. 297 shipped tracks have hold keys. The parent lists' 24
type-3 tracks run through the same `0x83FBB0` as CINA's (vtable `0xCA7910`
+`0x38`); the host had applied none of them. The `video_rebirth_camera_cuts` text
case samples the wake-up's bound objects on both sides of each cut.

**Parameter tracks (types 7, 8, 9; `0x83C3F0`, cues `0x83C140`).** A float (7), a colour (8) or a vector (9) set on a modifier of the bound object: the track's `u32_Modifier` (`+0xC`) names it (bit 0 there is one, its component class in bits 17 and up, its rank among the object's modifiers of that class in bits 1–15; `0x6FE970` → `0x6339A0`; track flags `0x20` and `0x40` find it by its ID or among a world's) and `u32_Param1` the parameter, which the modifier's vt+`0x80` (`MDF_Setf`), vt+`0x7C` or vt+`0x84` sets every frame the track runs. A cue holds its value at `+0x24` and two control points at `+0xC` and `+0x18` (in the file: the value, then the controls); the track's value is the cue's while it has flag `0x10`, else it goes to the next cue's (cue zero's after the last before the terminal marker) linearly or, with flag `0x20`, along the cubic Bézier through the cue's two controls (`0x6FE890`); flag `0x100` eases the fraction. 48 shipped tracks, all floats: 44 on the render-parameter class (40), the generators' events setting the Safe House volume's precomputed-light groups 0 and 3 (params `0x6E`, `0x71`: `CineEVT_M01_LumOff` to 0, `CineEVT_M01_GenOn` back to 1 through a flicker, `…GenOnNoBlink` at once; [lighting.md](lighting.md), Precomputed-light groups) and the nursery's and the church's RTCs; three a light's multiplier (class 9, param 1: the Nightmare's fall, the nursery's RTCs); one class 52 (the palace's secret passage, disabled: track flag `0x1000`). `zd_bink --tracks` lists them. Engine: `eve::ParameterTrack` (`LyN/Events/Tracks/Track.cpp`, `Track.h`) [I, T170: the float only, not the eased fraction; ID and world lookups use `EventModifier::linkedModifier`].

The Bunker injection and evacuation lists use type-17 animation tracks.
`0x841DB0` reads the 17-byte cue, and `0x841F30` evaluates its named `.trl`
at `(startFrame × TRL frameDelay / frequency + cueTime) × frequency` onto the
bound class-6 skeleton through `0x6E92F0`. Nine shipped cues with a
15-frame blend also evaluate the previous `.trl`; `0x841C70` blends local
translation and rotation before rebuilding owner matrices. `video_bunker_pose_start/later`
and `video_outro_pose_blend` check changing bone matrices.

**Root motion of an animation cue [V exe, 2026-11-14].** `0x841F30` tests two flags:
`+0x18` bit 4 of the event (set only by `0x770D20`, the seek of a nested runner, so
clear for a plain event) and **bit 4 of the cue's spec flags**, the first two bytes of
its 17-byte payload (`+8` of the cue record, `0x841DB0`; the TRL's own `m_Flags` 0x8 or
0xA, which an earlier reading took for it, is another field). With the cue flag set the
animation's magic box (joint 0) moves the bound object: on the cue's first application
(the track state's bit 4 not yet set) the box is sampled alone (`0x6E9410`, mode 1)
at the cue's start time (its start frame x the TRL's frame delay, 0 once the cue has
looped) and its rigid inverse (`0x478360`) is the base; later frames' base is the last
frame's box (the skeleton's local 0, kept between frames). A frame whose time went
back (the list looped) takes the base at the list's time 0 instead (the stretch to the
list's end is lost; the exe computes its running sum `D` and never reads it). After the
pose (and the blend, which puts the new list's box back in local 0) the move is the
box x the base (`0x4B0EE0`) and the object's matrix becomes move x its matrix
(`0xB652B0` reads the object's block, `0xB647E0` and `0x62F880(1, 1)` set it): the
move in the object's own frame, accumulated frame by frame. 57 of the evacuation
film's 89 running animation cues (the zombies' `ZMB_MOV_STD_*` walks and idles) and 3
of the Bunker injection's 4 have it. The film places each zombie at the walk's start
with a held position cue (frame 285/286, then the position track is off) and the walk's
root motion carries it back to the spot its object was authored at, which it reaches
within 2 mm: all 17 zombies of the crowd, 14 of which walk 0.8 to 7 m. Before this the
host ignored the flag and the crowd walked in place, 2.5 to 7 m from where it stands
once the walk ends. `zd_bink --event-walk-check CineEVT_Outro_EvacFinal 290 727`
(regress `video_outro_walk`) samples the walkers at frame 1, 290 and 727 and fails
when fewer than ten have moved or one ends off its authored spot. The `.trl` signals run
through `0x6E3840` → `0x776E50` → `0x835A10`; type-1 signals play the
target's class-22 sound-kit item through `0x84BDA0`/`0x84BE60`/`0x812720`
and stop through `0x84BF30`/`0x812880` when their stop flag is set. Type-0
ID signals call the empty `0xBC68D0` body. The evacuation event's bound
`.obj` files have no class-22 kit, so its animation signals cannot play a
kit item in this isolated event; its separate type-10 sound tracks remain.
`0x795490` handles its timeline and `0x796900` loads and advances the player.
The host now hands active EVE type-24 frames to the animated texture or the
full-screen Bink pass in the same object frame. At the Safe House CCTV desk,
`CineEVT_CCTVmonitor_MB_M01_BOB_Intro` replaces `Screen_SafeHouse02.tex` on
its addressed screens. `video_safehouse_cctv` captures the result; the other
monitor uses `Screen_SafeHouse01.tex` and belongs to another event.

Type-10 sound tracks use `0x791590` → `0x788130`, `0x790E40` and cue serializer
`0x839B80` (the event header is `0x839230`). A cue gives a resource key and an
SLib type. The intro's frame-zero sound is `CINE_Intro_VI.set`, type 3; a second
track starts `Cine_00_Intro_SMX.smx`, type 5. The rebirth video likewise starts
`CineEVT_Mus_Rebirth.set` and `SMX_CINE.smx` at frame zero. `zd_bink --tracks`
prints these timed cues beside the video cues. The event runtime now plays each
cue through its SLib type and stops its prior track instance when replaced
(`0x788130`/`0x790E40`). **Where it plays** (`0x839CD0`): the new instance follows
the track's object (`slib::ai` vt+`0x90`, `0xC32AF0`, with the object `0x6FE970`
resolved into the track's `+8`), which is the event's own object when the track
binds none (object index `0xFFFF`); nothing resolved, it isn't positioned. So an
in-world video's sound plays at its event object by the monitors: the Safe House
CCTV events' (track 9, unbound) sets are on bus 11 (GPE) with a distance pan
(channel modes `0x30000`) and a type-24 low-pass on a distance curve, and the
clips have no audio of their own (below). The engine had positioned only the
bound tracks' sounds, so the monitors' played unpanned and unfiltered wherever
the player stood (since 2026-10-15 every track's; `video_cctv_event` prints
where each plays).

The Bink lists are not video-only timelines. The intro has five tracks (two
sound, one video, one `.oli`/dialogue, one stock-effect); its video, voice
set and mix snapshot all begin at frame zero. The evacuation ending has 223
tracks: script, position, scale, sound, comment, animation, material,
`.oli`/dialogue, stock-effect, nested-event and video tracks. `0x70C200`
loads each in order through `0x791590`; `0x770770` advances enabled tracks.
`0x772760` turns every track on, while `0x7725C0` tests the state of one track.
A complete cinematic player therefore needs the event runtime and its gamecode
activator (`0x1014DCE0`), not just a call that starts a Bink decoder.
Type 11 is serialized at `0x83A100` but its vt+`0x38` cue consumer is
`0x61DAC0`, an empty function. It has no run-time effect; the rebirth list's
type-11 track needs only its timing advanced.
The type-22 cue runner (`0x83B340` → `0x700CD0`) deserializes its KUHC
`ai::Trigger`, binds the target AI modifier and calls its registered method.
Type 21 takes a different route: `0x841960` resolves the cue's `.oli` line
and sends it through `0x463890`, then invokes its metadata trigger's method
with the engine's 0x8C-byte stock (class `0xA423B612`). The stock's first
word is the line key and `+0x14` is the cue duration, or 10000 seconds when
the metadata flags at `+0x3C` have bit `2` set (`0x841960`, constant
`0x461C4000`). The doctor's first-round track sets that bit: limiting each
voice to its cue boundary cut it short. Passing the reflected
trigger itself to that method would leave `Exec_PlayCineDialog` idle. The
host's engine/gamecode bridge now preserves these two calls separately.
The intro list's type-22 cue at frame 4072 names
`Exec_DisplayIntroCinematicText` on `sharedLib::TriggerExec`. Its wrapper
`0x1001B580` tail-calls `0x1001F700`, which sends FIRe player 9
(`HUD_VIDEO`) `displayIntroTextEvent` with zero arguments. The registered
gamecode method now sends that event to the shipped movie's ActionScript.
`video_intro_text` captures frame 4200 of the M00 intro event: the full-screen
`GENERIC.PC.bik` frame and the movie's caption are both present after the
frame-4072 trigger; the capture is generated from the user's archive at run
time under `out/regress`.
The title, Prepper ending, evacuation and failed evacuation lists use
`Exec_SetGameInPause`: wrapper `0x1001BC10` calls `0x10022880` with
`PauseParam.m_on` (`0x10026760`). A true value invokes `WOR_PauseApply(0,0,1,0)`;
false invokes `WOR_UnPauseApply(0,0,1,0)` only while GameFlow `+0x84` lacks
the loading bit `0x100`. The shared trigger now follows that guard.
`CineEVT_BK_FailedEvac_Death` calls `Exec_StartRebirthLoading` at frame
1754. The wrapper `0x1001BD90` calls `0x10022E70`, which directly calls the
existing GameFlow rebirth load `0x101A0C70` and returns 1; the trigger now
uses that same path.
The Bunker injection list's `Exec_ActivatorEventHidePlayer` cues call
`0x1001B370` → `0x1001ECB0`: their `m_HidePlayer` writes the event's byte
`+0x2A` and calls the views layout `0x102DF440`. The cue now updates that
live event field and relayouts the same views manager.
The evacuation ending's `Exec_RenderParamActivate` cue calls `0x1001BAF0` →
`0x10021E40`: it reads `m_Active` and `m_RdpId` (class registration
`0x10026BE0`), finds that ID's
class-`0x28` world modifier with `WOR_MDFGetByID`, and passes `m_Active` to
`MDF_ControlApplySet`. The gamecode trigger now follows this path; no
render-parameter ID is chosen by the host.
The same ending and the Bunker injection use `Exec_StartCinematicCamera`
(`0x1001BCD0` → `0x10022B80`) and `Exec_StopCinematicCamera` (`0x1001BDC0` →
`0x10022E90`). Their `CinematicCamera` parameter is registered at
`0x10025820`: `m_CameraObject` (a `CAM_BaseCamera`), `m_TargetViewport`,
`m_BlendDuration`. Start writes the target to the camera's `+0x24`, sets
the game flow's `+0x84` bit `0x200` (`[Universe+0x10CC]+0x84`, the word of
the loading bit `0x100`; `Exec_Dialog_Play` `0x1017A800` and
`Test_IsDialogFinished` `0x10030CC0` hold dialogues while it is set during
missions `0x12`/`0x13`), and calls the views manager's
`0x102E07D0`. Stop clears that bit and, if the same camera still owns the
slot, calls `0x102E0890`. The manager places it in its screen-camera slot
before the player's camera (`0x102DF9E0`), and blends from the current view
with `0x10190A30` when the duration is positive. The three view axes come
from AI table indices 205/211/200 (`0x64A280`/`0x64AA40`/`0x649ED0`);
`0x4B5B40` maps the source object's X/Y/Z to the view's horizon/sight/
banking. These ABI entries and the manager's camera handoff are now mirrored.
The type-1 script cue serializer (`0x839340`) stores a word count, then count
minus one bytecode words. The 19 Bink lists contain 126 such tracks and 401
cues. Across all 250 shipped event lists, 1,636 cues have bytecode. The EXE's
event script runner (`0x839450`) seeds the current OBJ from the track's EVE
binding and skips the leading `00190000, 00000000, 080C0000` words when that
header selects the bound OBJ. Running those words literally selected null in
the host, so the monitor reveal cues could not call `OBJ_Resurrect`. The host
now applies the same dispatch rule; the shipped monitor event shows its clip.
When more than six words begin with that header followed by a null
modifier literal and ultramdf (`001A0000, 00000000, 080D0000`), the runner
skips those six and makes ultramdf's selection (`+0x24010`) the track's linked
modifier (the track state's `+0xC`), for the first native that consumes one
[V, 2026-10-16]. `0x6FE970` links it from the track's `u32_Modifier` (bit 0;
its class in bits 17 up, bits 1–15 a rank or an ID) on the bound object: the
object's of that rank (`0x6339A0`), with track flag `0x40` the main world's of
that rank (`0x6A2980`), with `0x20` the object's of that ID (`0x633930`), with
both the loaded worlds' of that ID, the last first (`0x6CC350`). The sleep
cinematics fade so: `CineEVT_RTC_BuckFG_Sleep`'s track 16 (no binding, flags
`0x160`, class 40 ID `0x155`: `BuckFG_ShelterSleep_RTC_CINE.rdp`, opaque black
fullscreen colour, priority 255, fades 1 s / 1 s) applies the block at its
frame 420 and switches it off at 597 (`MDF_ControlApplySet`), and the Safe
House's `CineEVT_RTC_SafeHouse_Sleep` track 18 its `REBIRTH_Sleep_Cine.rdp`: the
screen goes black before the cinematic camera stops and the survivor is
teleported out of the bed, and comes back on the first-person get-up. The host
ran the header's words until 2026-10-16 (its `0` word ended the script), so the
sleeps had no fade (the maintainer's report), nor any other cue that works on its
track's linked modifier (`eve::EventModifier::linkedModifier`,
`Events/Tracks/Track.cpp`; [I, T108] the main world's rank is the host's combined
list of the worlds' modifiers, as for SCR's packed references).
The EVE owner supplies the track's binding ID, type and key (`0x6FE970`),
resolving type 1 as an OBJ and type 2 through OBJRef (`0x6FFBF0`). The event list's
labels (`numLabels`, 44 bytes each) and its bindings follow the TRE_ key (`0x774DB0`, 2026-11-24).
The EXE's
`0x618F30`/`0x657520`/native registries identify object render and apply
control (`0x1903FFFF`, `0x1902FFFF`), destroy (`0x19D2FFFF`), **resurrect**
(`0x1BEFFFFF`, `0x6D0EF0` → `0x6D0F30`), modifier apply (`0x3A9AFFFF`), custom
bits (`0x1B58FFFF`), local rotation (`0x1BBCFFFF`, `0x1BC3FFFF`), and camera
focal/view changes (`0x1C850000`, `0x1C9A0000`). The earlier identification of
`0x1BEFFFFF` as rotation was wrong: it is `OBJ_Resurrect`. The shared SCR
evaluator now has the registered literal `0x001A0000`, resurrect, rotations and
focal setting. The 12 shipped `CAM_ViewSet` cues use `0x1C9A0000` (`0x64A940` →
`0x64A9A0`). The wrapper pops a class-`0x34` camera modifier with `0x66E140`;
its packed reference has the component class in bits 17–31 and ordinal in
bits 1–15. The evacuation cue `0x00680001` selects the first camera modifier
of its bound object. The EXE registers Camera at `0x6C9C50` and constructs it
at `0x767AA0`. Its vt+`0x3C` (`0x767AE0`) refreshes the view block from the
owning object (`0x4B5B40`), then `0x4B5A30` copies its matrix, clamped focal,
ratio and flag bit 0 to the chosen view. The 36 shipped `.cam` resources are
all version 0 with a 34-byte payload; their class-`0x34` header is followed by
the flag, focal and ratio used by that copy (`0x767B40`). The engine now loads
the component and executes the camera cue. The isolated evacuation event no
longer stops at `CAM_ViewSet`; the existing three video renders are unchanged.

An `ActivatorEvent` is class `0xBE0C20C6`, registered at DLL
`0x1014EA50`; its `m_UserCanSkip` is offset `+0x94`, and its update is
`0x1014E5A0`. Its `.obj` references an `.eve` event component, which references
the `.tre` list. The video key is a `.tre` reference, rather than a field of
`ActivatorEvent`.

The activator's machine is made by `0x1014DCE0`. State 5 enters 6 on a tick
when `0x1014DBF0` passes its `m_Start_TriggerTest` list (its logical connector
at `+0x48`). State 6 has default child 7; 7 enters 8 after the start fade's
completion guard `0x1014E160`. State 8's enter (`0x1014E230`) runs the start
exec list (`+0x50`, 0x80-byte triggers) and calls EVE_PlayAll (AI index 452).
Its exit (`0x1014E330`) checks skip, reinit, EVE_StopAll and the stop exec list
(`+0x80`). The 8→9 guard (`0x1014E0B0`) waits until EVE track 0 is no longer
running; 9→5 uses the stop fade's guard. The parent 6's enter/exit
(`0x1014DA20`/`0x1014DAD0`) manage the player's cinematic state, locks,
visibility and save completion. The activator's reset (`0x1014E960`) binds its
class-13 event modifier. Its init (`0x1014E500`) stops the old event and applies
the skip probability and bypass list. The update (`0x1014E5A0`) ticks the
machine and switches its object off once the ending flag at `+0xFC` is set.
The gamecode class now instantiates from the reflected fields registered at
`0x1014EA50`. Its reset, init, start and update follow `0x1014E960`,
`0x1014E500`, `0x1014E4A0` and `0x1014E5A0`. The state machine uses the
DLL's state hierarchy and trigger-list connector (`0x1014DBF0`). It executes
the start and stop trigger lists around EVE playback and uses track 0 as the
end guard (`0x1014E0B0`). `0x1014DA20`/`0x1014DAD0` add and remove it from
the player manager's current or background cinematic list; priority comes
from `0x10288E40`. A kind-0 event joins the background list unless it is the
flow's loading cinematic (`GF+0xC`). A nonzero kind takes the current slot,
asks the priority test in `0x1014DBF0` and refreshes the slot at its event's
enter/exit (`0x1014E230`/`0x1014E330`) only when it is not the loading
cinematic and the flow's outgame bit 2 (`GF+0x84`) is clear (`0x1014DC18`):
front-end cinematics never hold the player manager's slot. The HUD player mask is `0x240` during a hiding event and
`0x3F7` otherwise (`0x10288AD0`). Completed saved events use the per-world
`rabbids_save::ActivatorEvent {aiRef, done}` record (`0x101BFA80`,
`0x101BDEC0`, registration `0x101CA380`). The flow's loading-cinematic slot
now holds the event's gamecode instance and reads its live skip and completion
flags (`0x1019D830`, `0x1019D710`). The current event's playing byte `+0xF5`
gates its hide-player (`0x10288CB0`), hide-NPC (`0x10288C60`), hide-HUD
(`0x10288C10`), hide-crosshair (`0x10288BC0`), lock-player (`0x10288DF0`)
and lock-NPC (`0x10288DA0`) queries. Its lock-input query `0x10288D60`
checks `+0x28` without that playing gate. Each query also checks every event
in the background list without a playing gate. The host now uses these
queries for the HUD, crosshair, move stick and view display flags instead of
returning true unconditionally. `0x10288AD0` relayouts the views before it
changes the FIRe player mask; the host does so when the cinematic refreshes.
The flow's cinematic loading state sets the views manager's `+0x8C` bit 0
and relayouts on enter (`0x1019D7B0`); `0x102DF440` then omits the game
players' cameras. Its exit (`0x1019D7F0`) clears that bit and relayouts,
restoring the player view. The host now follows both state boundaries.
On intro skip, the flow's key test (`0x1019D710`) posts event `0x19`; the
PC player-manager skip handler (`0x10289910` → `0x10289730`) dispatches event
6 to the activator, whose exit (`0x1014E330`) stops every EVE track. The host
delivers that cancel at the flow's skip test [I: T121]. In play the same handler is the game manager's update (`0x10289910`, `PlayerManager::cinematicSkipUpdate`): while the player manager's current cinematic has `m_UserCanSkip` (in the data the Tower's three final films, `CineEVT_Outro_EvacFinal`, `CineEVT_Render_Outro_EvacFinal` and `CineEVT_BK_FinalEVAC_EndVideo`), a pad's button or any key just pressed starts the prompt (`+0x52C` the time, the skip button shown, `0x101A4950(1)`); from then on only the skip keys count (a pad's button 2, the key slots 0, `0x65` and `0x63`: Escape, Enter) and one pressed 0.2 s or more after the first cancels the event (`0x10289730`); when no key is pressed for `m_SkipRTCPromptDuration` (`+0xDC`) the prompt is over. `tools/check_cinematic_skip.py`. The EXE separately
resets retained EVE modifiers on `WOR_Reinit`: object `0x632250` calls the
class-13 vt+`0x1C` (`0x6DFF10` → `0x6FF5E0` → `0x6FFA40` → `0x6FF6B0`),
closing a type-24 Bink player via `0x796D50`. This reinit is now mirrored,
including base MDF apply/render flag restoration (`0x63EBC0`), so a second
area-door movie starts at zero. The earlier short Nightmare check missed the
later mission validation: with the wake-up event reset, its world pause delays
`SEQ_Walkthrough_Mission_01` until frame 713 instead of 431. The extended
`tools/check_area_cinematic.py` check confirms mission 19 objective 1 validates
and mission 1 objective 1 activates. `ZOMBI --headless --front-end-skip-probe` checks one
video immediately before Enter, none in the skip frame, and playable M00
state `0x14` with no video 100 frames later.
The host's render-instance selection now applies both view words from
`0x47D820`/`0x47F5E0`: the first word is required and the second excludes
matches. `0x102E0040` places the player/NPC hide bits (`0x10000`/`0x20000`)
in that second word for a cinematic view. The zombie actor's vt+`0x130`
(`0x10095790`) requires the game-active test (`0x10254310`/`0x10288E70`)
and `0x10288DA0`'s NPC-allowed result. `0x10253CB0` advances its controller
and behaviours only when that method returns true. The shipped rebirth event's
`m_LockNPCs` therefore stops zombie AI and its movement sounds; the host
applies the NPC half of this gate, and since 2026-10-15 the steering's use of
the same method (`0x1027FB50`: no wanted speed and the DYN switched off), which
keeps John Doe wedged through M01's wake-up ([../gameplay/zombie_types.md](../gameplay/zombie_types.md) 10).
The game-active half (`GF+0x84` bit `0x1` set and `0x10` clear) is taken as
set [I] (deviations.md T151). `tools/check_death.py` checks the sound log during rebirth.
The move controller `0x100EEBC0` and look controller `0x100EFA70` call their
input callbacks only when `0x10288D60` allows input; the mouse reader
`0x10196E70` applies the same check. The host now passes zero move and look
axes during that lock while continuing to poll the device. `tools/check_death.py`
holds forward during the rebirth film and checks that the new survivor stays in
place. The cinematic backpack display is mirrored ([death.md](../gameplay/flow/death.md)
5). The other action-key consumers are traced: `0x10288D60` has about 200
callers, among them the keyboard action reader `0x10006980`, the weapon
controller `0x100F1A90`, the per-player input sampler `0x10197080` and the
GamePad applications, so retail takes no action while an event locks the
inputs (the rebirth film from its session's enter, the wake-ups). The host
gates every action read on it too: use, attack, reload, the torch and
the backpack do nothing under the rebirth film or a wake-up.

`CineEvt_RebirthVIDEO` has a reflected `Test_PlayerRebirth` start trigger with
`m_Invert=0`. The DLL's `0x1002E9A0` dispatches to `0x10033A30`, which compares
flow mode `GF+0xDC` with 2 and applies the reflected inversion; the companion
`Test_PlayerResumeSavedGame` (`0x1002E9D0` → `0x10033AA0`) tests mode 1.
These methods are now registered in the shared trigger table. A headless death
and confirmation loads `M01M02_SafeHouseRoomSASS` in mode 2 and starts the
placed rebirth event; the prior flow log-only start/stop stand-in is gone. The
event's type-1 script cue uses `0x00010016`, which is the sound-kit class 22's
`SND_Play` registration (`0x80CDC0`: class ID + `0x10000`, script wrapper
`0x811C80`, native `0x811E80`). The evaluator now pops its item, owner and
flags, consumes the selected sound modifier and routes the call to the same
SLib/SNK native as gamecode. The rebirth cue uses that shared sound path; the track-family consumers are described under Event transport below.

All 200 shipped `ActivatorEvent` instances have `m_Start_Fade.m_Way = 0`
and `m_Stop_Fade.m_Way = 0`. The state machine's fade states therefore cross
in one tick for the shipped data, matching the zero-way branch of
`0x1014E160`; a nonzero dynamically created fade remains outside this check.
The `--play-activator` viewer switch applies a placed event object and lets
its reflected test list start playback. The Safe House CCTV render through
that switch is pixel-identical to the direct `--play-event` capture at
1280×720. The direct event switch remains a dev inspection path.

| Event track | Referenced clip |
|---|---|
| `CineEVT_INTRO.tre` | `GENERIC.PC.bik` |
| `CineEvt_RebirthVIDEO.tre` | `REBIRTH.PC.bik` |
| `CineEVT_BK_Loading.tre` | `Cine_Loading.PC.bik` |
| `CineEVT_ELLIPSE.tre` | `Ellipse.PC.bik` |
| `CineEvt_TITRE.tre` | `TITRE_ZombiU.PC.bik` |
| `CineEVT_BK_PrepperEnd.tre` | `PREPPER END2a.PC.bik` |
| `CineEVT_Outro_EvacFinal.tre`, `CineEVT_BK_FinalEVAC_EndVideo.tre` | `FinalEvac.PC.bik` |
| `CineEVT_BK_FailedEvac_Continue.tre` | `FailedEvac_Continue.PC.bik` |
| `CineEVT_BK_FailedEvac_Death.tre` | `FailedEvacHd_Death.PC.bik` |
| `CineEvt_MeetFather.tre` | `MeetFather.PC.bik` |
| `CineEVT_BK_CBukBunker_DocPiqure.tre` | `Doc-Piqure.PC.bik` |
| `CineEVT_UPLAY.tre` | `Uplay.PC.bik` |

The six CCTV clips also occur in the relevant monitor event tracks. The two
startup logos, `LOGO_UBI_ZOMBIU.bik` and `SR_Logo_1080p.PC.bik`, are the only
shipped Bink clips with embedded audio (stereo 48 kHz, Bink audio DCT). The
remaining 18 clips have video only: the associated sound is separate game data.
`zd_bink --audio-audit` opens all 20 shipped clips through the pinned decoder
and checks these track counts; `video_audio_tracks` records them in the text
regression set. The two logo streams each expose one 48 kHz stereo track,
which the host sends to the sound mixer's left and right outputs. The EXE's
`0x6AED50` calls `BinkSetSoundTrack` with IDs 0–3 and maps track 0 to
speakers 0/1, tracks 1 and 2 to 2 and 3, and track 3 to 4/5 using
`BinkSetSpeakerVolumes` with a NULL volumes array, which binkw32 (`0x100153E0`) reads as 1.0 per speaker; the other three tracks are absent from every
shipped file.

The EXE's boot splash table at `0xD920F0` has two type-1 entries before a
type-2 five-second image phase and type-4 handoff. The first names key
`0xD4D00086` (`LOGO_UBI_ZOMBIU.bik`), the second `0x000001C2`
(`SR_Logo_1080p.PC.bik`); those names resolve in the shipped archives.
`0xBC1F10` advances the table, calls `0xBC1DD0` to open each video and
`0xBC1E10` to wait for completion or skip. The DLL flow's logo state 7
(`0x1019D290`) merely posts event 6 once its `+0x84` bit `0x400` is clear;
the boot videos therefore belong to the EXE's startup layer. The DLL's user wait (`0x1019D2B0`) asks `bootEnvironment::Interface` vt+`0x38` (`0xB95950`) whether the sequence is done: true without a sequence player (`+0xC`) or at the type-4 entry (`0xBC1ED0`); the engine's `bootEnvironment::Implementation` (named by the exe's string at `0xD11028`) answers from its `BootSequence` (the exe's name, given by `0xBC1B20`), which the viewer's retail boot hands it (none for the headless mode).
The type-2 entry names `LaunchScreen.tex` (`0xCCC00C00`) and lasts five
seconds. Its image alpha begins at zero, rises by 15 each update to 255,
and falls by 15 after elapsed time passes four seconds (`0xBC1F10`).
`bootEnvironment::BootSequence` reads the same table (`kTable`: each entry's type, key and
duration, `-1` for the videos, which end with their clip) and follows it as `0xBC1F10`
does, an entry with a duration ending strictly after it (`0xBC1E10`), with the same Bink
player; the
`zd_bink --startup-check` check reaches Ubisoft, SteelSeries, LaunchImage and
the type-4 handoff at frames 0, 482, 843 and 1144 at a 60 Hz host clock.
The image alpha now changes by 15 on the EXE's 33 ms draw cadence, independent
of the display's refresh rate. The renderer draws `LaunchScreen.tex` over the
black boot target during this phase. `ZOMBI --data <Data> --boot-time 1|16
--screenshot <out.png>` captures the first logo or the launch image from the
user's archive; the `video_boot_*` render cases check repeatability. The host's
texture-coordinate flip and 16:9 fit are recorded as T114. A PC retail capture
at a non-16:9 window size would settle the exact fit.
With no world argument, the live viewer advances this boot controller and then
starts the DLL's outgame flow: state 7 posts 6 (`0x1019D290`), state 8 requests
`_kit_outgame.wog` (`0x1019D6B0`), state 9 waits for the loader/save scan
(`0x1019D2B0`) and goes to state B, whose menu shows its own start screen
(menu state 5, `0x101AEB30`) to FIRe players 8 and 7 (game flow state A,
`0x1019F530`, is the other branch of state 9's guard, never left on PC:
known-bugs #130). The PC start prompt is text bank 5, rank `0x9D` (`Press <8>
to start` in the shipped English data), from the PlayerManager's menu bank
(`0x10006150`). Return leaves it for the top menu
([../gameplay/flow/front_end.md](../gameplay/flow/front_end.md)). The menu builds
its settings rows from the DLL's page builders (`0x101ACC50`, `0x101A8BC0`,
`0x101AAC80`, `0x101A9B00`, `0x101AE4B0`, `0x101AB140`) and sends the
shipped FIRe events. The controls page's first row is action `0x21`
(`0x101A9140`); zero made its value undefined. The remap page uses the 20
action groups from `0x101A8600`, live key names from `0x100017C0` and
`0x101B0950`'s replacement path. A headless W-to-P remap survives a fresh
`ZombiU_global` reload. Settings defaults follow `0x1018E490`/`0x1018E740`;
the host applies input, display, language, subtitles and output volume through
its interfaces. The saved resolution, fullscreen and VSync fields are also
queued to the SDL/Metal host as soon as the universe reads `ZombiU_global`,
before the outgame view appears; the display page uses the same interface for
later changes. The window itself is made as the exe makes it, after the same
file is read first: a plain launch opens full screen from the first frame, the
logos included, unless the profile says windowed
([engine_options.md](engine_options.md) 1.1, T361). The host presentation/gamma mapping and old zero-filled
key-binding compatibility are [I] (T115).

**The start screen's idle movie** [V DLL `0x101AE920`, `0x101A7800`, `0x101A7890`, `0x101A7690`, 2026-11-13]. Left alone for 30 s the start screen plays `CineEVT_BK_Loading` (the universe's `m_LoadingCine`), the film a continue's loading screen plays: `Cine_Loading.PC.bik` (1280 × 720, 30 fps, 842 frames, 28.07 s, full screen, no embedded audio) with the loop sound `EVT_Cine_Loading_lp.set`. The menu's state 6 initialises the cinematic's object again, applies it and keeps the start screen's music off; a pad button or any keyboard-table key, or the event's own end (the sentinel track, then the object applied off and on again, `+0xFC`), takes the menu back to the start screen with its music. The timer, what resets it and the exit are in [front end](../gameplay/flow/front_end.md) 1.1; `front_end_attract` plays it through the offscreen front end (`tools/check_front_attract.py`).

The idle menu motion is in `CineEVT_CamsSnap.tre`, not a procedural sway.
Its type-20 cue names `CineCAM_mesh.obj` key `0x9CD01A56` and bone
`CineCAM_Bone` hash `0x36B0CEC4`; that object's two-bone `CineCAM.skn` and
`Cam_Menu_float_cycl_lgt.PC.trl` supply the animated pose. The EXE's
`0x842CB0` looks up the bone (`0x635660`), gets its world transform
(`0x6379F0`), composes the cue's offset with that **source** (`0x4E41F0`),
then copies position and rotation. Applying the offset to the destination
instead pointed the camera into black. `video_front_end_idle_camera` records
four settled frames: the sight vector changes while position stays fixed.

**Snapshots.** A type-20 cue holds its source object's key, a bone hash (`0xFF`
for the object itself) and `m_snapFlags`, then with flag 1 a 0x90-byte offset
transform. `0x843DF0` runs `0x842CB0` for the bound object and sets its
transform from the result (`0x62F880`). Without flag `0x20`, `0x842CB0` copies
the bound object's transform block, then flag 4 takes the source's position,
8 its rotation (`0x4B5EF0`, keeping the bound object's scale) and `0x10` its
scale (`0x4B5C50`'s scale matrix through `0x62FD60`, which drops a scale within
`0.0001` of the identity). With `0x20` on the current cue it interpolates per
channel: the keys are the cues from the current one on that carry the
channel's flag (the first such, then the next after the current cue), each
sampled by the same snapshot; position is linear, rotation a slerp of the keys'
quaternions (`0xBB53F0`, `0xBB5810`), scale a clamped linear blend of the scale
matrices; a channel with one key holds it. Its search for the next keys stops
once the next position and scale and the **first** rotation key are known
(known-bugs.md #140), and a bone missing from the source's skeleton leaves the
result unwritten for `0x843DF0` to set (#141). The 65 shipped snapshot cues use
flags 4, `0xC` and `0xD` only: neither `0x10` nor `0x20` occurs. `zd_bink --snapshot-check` runs both on synthetic keys (`eve::snapshotTransform`): halfway between a scale-2 key at the origin and a scale-4 key turned a quarter at x = 10 the result is at x = 5, turned 45 degrees, scale 3; a cue without `0x20` copies its source's scale with `0x10` and keeps the bound object's without.

The shipped `SND_Mus_StartScreen($91D).skm` has three items: the menu
loop, `Mus_Menu_8bit_V3` and credits. `0x101A16C0` calls `0x101AEB30`
when the outgame enters; that starts item 0 through `0x101AF840` before
Return, with parameter `0xA9` initially zero. Return changes the same
instance's parameter to one. The `video_front_end_start_music` sound probe
records the loop during the press-start page.

The opening's menu-to-session path follows `0x101AC6CC` by making the
player before the loading state. Selection of either a new or saved
profile plays loading-bank item 10 (`0x101A79A0` → `0x10191F50(10)`,
shipped `Menu_Butt_Start_Campain.set`). The menu's movement and selection
sounds use `0x100099F0`: GameFlow `+0x84` bit 0 selects the game manager's
in-session bank (`+0x470`); otherwise it selects OutgameManager's kit (`+0xB8`).

The PC's plus pointer is STR text, not a FIRe movie: `0x10009A60` sends
`/FFFFFFFF/+` through AI-table entry 1585 (`0x6758F0` → `0x517C30`) at
the IO mouse position minus `(0.01, 0.04)`, option `0x3727C5AC`, viewport
zero. `rabbids::OutgameManager::init` (`0x102EEC20`) obtains the first
visual of its reflected `m_Fonts` object, takes `VIS_MaterialGet` and calls
STR_MaterialSet (AI-table entry 1599, `0x6766C0` → `0x517890`). The host
uses that shipped material's FOD glyph pages; the main-menu capture now
shows the plus at the fixture's centre. LyN hides the OS cursor over its
client window (`0x45B590`/`0x45BDB0`), which SDL mirrors. The transient
string lifetime is [I, T118].

**Pause presentation.** `0x100065B3..0x1000660E` supplies
`displaySoloMultiEvent`'s background argument from GameFlow `+0x84` bit 0
(in session); `0x101AFAD0` preserves it through menu transitions unless the
Uplay skin is selected. The shipped movie selects frame 3 for that background.
The normal pause list's DRC event also requests it (`0x101B03E0`). The host
releases relative mouse mode in flow state `0x15` and restores it on resume.

Gameplay also initializes STR's material: `_global.obj` holds
`rabbids::BasicGlobal` (class `0x86A54A12`, vtable `0x10335128`). Its attach
`0x1018DE10` and reset `0x1018DF00` read `m_Fonts` at `+0x28`, then use
`OBJ_MDFGet(3,0)` → `VIS_MaterialGet` → `STR_MaterialSet`. Mirroring this
reset fixes the invisible pause cursor when the OutgameManager was never
loaded. BasicGlobal's developer-menu helpers remain unported; this addition
only mirrors its font binding. Direct-start loading of `_global.obj` follows
the existing kit stand-in (T10). The pause root, Options, centred cursor and
pause/back/resume navigation have focused regressions. [V DLL/data]

**Pause/Options cues.** `0x101AD0E0` calls the shared
`0x100099F0` router with item 0 on movement, 2 on confirm (including Resume),
and 3 on Esc/back before `0x101AD5F0` posts the resume event. The quit
confirmation also uses 0/2; cancelling that popup with Esc is silent.
`Menu_Pause_InGame.snk` (`C2D04BA1`, kit `C2D04BA2`) maps 0/4 to
`Menu_Butt_List_Move.set`, 1/2 to `Menu_Butt_List_Select.set`, 3 to
`Menu_Butt_List_Back.set`, 5 to `Menu_Butt_PressPause.set` and 10 to
`Pause.smx`. Plays are untracked on bus 24; stopping the tracked pause
snapshot does not stop the close cue. [V DLL/data]

Options now uses the same router, including adjustments, key remapping and
Back. Missing call sites were restored for remap selection/exit
(`0x101A8850`), controls/credits Back (`0x101A93E0`, `0x101A98CD`), and
display-change notice dismissal (`0x101A9BF0`). Options' return-camera
branch (`0x101ACE80..0x101ACE9C`) is outgame-only, requests transition 7 once and plays item 6 on success. Pause/Options sound probes cover movement, selection, adjustment, Back and both resume paths. The report about abrupt world-audio fades remains an open retail check.


**Cursor draw order.** `0x4802C0` queues the 2D text before the
scene via `0x4AA9A0(view,1,0)`. That call sets batch flag 1;
`0x48E0D0` stores it, and `0x48DF00` rejects it during the early
`0x48E550(0,0,0)` flush. After `0x47FD00` has completed post-processing
(`0x4B8F70`) and FIRe (`0x4C1050`), `0x47F5E0` calls
`0x48E550(1,...,0)` and draws the 2D batches. The Metal pass now follows
that order into the window output, before the display gamma ramp. It
previously drew them into HDR before post, exposing the cursor to bloom,
refraction and chromatic aberration. This is the shared 2D STR route,
not a cursor-specific shader exception. [V EXE]

The `ui_cursor_*` renders put the pointer at left, centre and right on the main menu (`--front-end-screen main`: Enter at frame 30, the capture at frame 120), where the white "+" is drawn at the position over a fixed background. Offscreen runs finish each save-file job before the frame that polls it (docs/engine.md, Headless determinism), so Enter at frame 30 is taken, as in the window once the saves are read; before 2026-11-10 the worker's thread decided it, and a run could stop on the start screen (no pointer, its "Press ... to start" line dimmed with "Saving..." showing in some runs, or the title absent) and give a different picture on every run under load. `ui_cursor_menu` (the live loop's main menu after a Down key, the mouse at (0.3, 0.55)) and `str_drawn` assert the pointer's "+" is drawn: the pointer is an STR entry of 1e-5 s, freed by the frame's count and drawn once more (flag 8), and the layout has to lay that entry out (2026-11-10: it skipped it, so the cursor vanished with the timed STR store while every headless pointer line stayed right). Mouse and backpack probes cover their shared draw path. Live hit-region verification is separate from draw-order parity.

The PC menu's mouse row hit test is in `Rabbids.win32.f.dll`
`0x10007F70`. It asks FIRe for each `dps_mainmenu_itemN` rectangle through
`0x10006CC0`, uses the row's vertical band (shortened at the previous row's
edge if they overlap), and chooses left/right adjustment clicks from the
rectangle's **right edge** rather than requiring the pointer to be over the
label. Its return codes are `0xD` for left, `0xC` for right and `1` for a
plain click; the option pages handle `0xC`/`0xD` as right/left. The headless
`--front-end-mouse-probe` now enters Options by clicking within a row band.

The FFmpeg 9.0.2 Bink demuxer and `bink`, `binkaudio_rdft`,
`binkaudio_dct` decoders provide the codec behind the host call layer. CMake pins
the official release and SHA-256 and builds shared libraries under the build
directory. The [third-party notice](../../THIRD_PARTY_NOTICES.md) records its LGPL
terms and source link.

`tools/regress.sh --texts --only video_decode` hashes decoded planes from the
two startup logos, the rebirth and one CCTV clip. The check reads the user's
archives at run time and writes only hash text to `out/regress`.
`video_event_lists` sequentially decodes all 19 Bink-referencing `.tre` lists
and reports their total tracks, timed cues, video, sound and script tracks;
the cue references retain their serialized payload and metadata offsets for
the event runtime. It fails on a misplaced or
unknown serialized track instead of finding a later header by pattern.
`video_event_play_all` also loads each corresponding event object and runs its
first 60 frames through the timeline, sound and video consumers. It reports
the active decoded frame's hash and live sound instance count. The shipped
active track types in those lists are 1, 2, 10, 11, 12, 14, 17 and 21–24;
type 20 occurs only with the `0x1000` disabled flag. This check covers the
event transport and resource bindings at the start of all 19 lists; it does
not establish that later cues or the game-flow trigger reach the event.
`video_event_components` checks their 19 `.eve` owners: the PC registers class
`0x0D` as Events at `0x6C9C50`, and all 250 shipped `.eve` files have their
`TRE_` reference at data offset `0x12`. The world now loads that component and
keeps the parsed timeline with its owner. The separate `0x7704E0` loader is for
class `0x57` (Dominapse Graph), so its node format does not apply to `.eve`.
`zd_bink --cina-lists-check` checks all 52 shipped CINA lists and the 2,423
active camera orders against the type-12 serializer; it prints the track and
cue flag distributions used by the runtime.
`all_event_components` additionally parses all 250 shipped `.eve`/`.tre` pairs
through their PC serializers. This reaches type-2/3/4 control points
(`0x83DAF0`/`0x83F3F0`/`0x840160` → `0x858B80`), type-7/8/9 curves
(`0x83C140`), camera orders (`0x845750`, `0x844160`, `0x844A60`),
type-13 animation actions (`0x83C970`), and snapshot offset transforms
(`0x843CA0` → `0x51A400`). This check establishes boundaries and references; it does not establish behavioral parity for each track consumer.

## Event transport

The EXE's per-instance track state is 0x1c bytes per track. `0x6FF6B0`
initializes its cue to zero and sets the running bit when the track has flag
`0x100`. `EVE_PlayAll` (`0x772760`) and `EVE_PlayTrack` (`0x772920`) set that
bit without rewinding; `EVE_IsTrackRunning` (`0x7725C0`) also rejects tracks
with flag `0x1000`. The per-object event apply (`0x770770`) visits tracks in
file order and calls their `+0x34` advance, generally `0x791060`, for each track that isn't flagged `0x1000`, has its running bit and a nonzero cue count (the track's vt+`0x4C`, `0x840D50`): an empty track is never advanced and keeps its running bit (the crows' and rats' events, whose track 0 is empty, stay in their event state: [gameplay/ambient_animals.md](../gameplay/ambient_animals.md) 4). That advance
applies the current cue through `+0x38`, moves at the serialized frame delay,
loops at flag `0x200`, and calls `+0x54` to stop a completed track. `0x795490`
seeks by cue and local time without executing passed cues. The last cue is a
terminal marker. `eve::EventTransport` keeps this common timing and exposes the
per-type apply and stop callbacks. `Events/Tracks/` supplies sound, video, dialogue, camera, script, animation and world-action consumers, installed before the modifier advances. The running-sound synchronization of `0x770B90` is mirrored (SA-020): the first running type-10 track is advanced first and takes the playback position of its sound as its cue time (`0x839CD0`, the instance's vt+`0x7C`); `0x770770` advances every other track by the distance from its position (`0x6FF170`) to that track's, backwards (a negative step of `0x791060`) when it is ahead, or rewinding it (`0x795490`) when it has run out; the event's clock (+`0x2C`) is that position. A sound that starts late, or is paused, holds the picture, the cameras and the scripts; one that has ended, or a scene mix or multi-player (no clock: `0x404A30`), lets the track go by dt. Checks `video_sound_clock_intro`, `video_sound_clock_late_audio`, `video_sound_clock_loop`.

The EVE AI-table functions currently mirrored are indices 451
(`IsTrackRunning`, `0x7725C0`), 452 (`PlayAll`, `0x772760`), 453
(`PlayTrack`, `0x772920`), 454 (`ReinitAll`, `0x772A80`), 463 (`StopAll`,
`0x773DA0`), 2196 (`GetCurrentFrameNumber`, `0x772320`) and the PC's empty
2719 (`Skip`, `0x829D80`). The header is generated from `tools/abi_table.py`.
`StopAll` passes each track to its type's stop callback; the modifier advances
in the object pass after those callbacks are installed. `zd_scr --vm-check`
checks the shipped EVE bytecode shapes for resurrect, rotation and focal
setting, including the event cue's rotation fraction (`0x6D1A00`).

`zd_bink --transport-check CineEVT_INTRO.tre` advances the shipped intro at
60 Hz and reports each track's first apply, last apply, stop and call count.
The five tracks start together through `EVE_PlayAll`; the delayed dialogue and
stock tracks first apply at frames 930 and 4071 respectively. This checks the
transport's cue boundaries, not the playback of their effects.

## Bunker doctor and laboratory figures (2026-10-20)

[V EXE/data] The early Bunker states already load `CBukBunker_Doc_RTC_CINE`
(`9D900984`) and `CBukBunker_Doc02_RTC_CINE` (`9D900A92`). Their doctor and
two laboratory bodies are placed ANI/SKL/TBL figures, not enemy spawners.
The host's selective world walk omitted ANI-only objects, so their table
initialization (`0x69EAC0` / `0x69EC70`) never bound their shapes to their
skeletons. They now enter the live world and initialize through the same
component path as other placed figures (the selective walk remains T22).

[V EXE/data] The doctor's enabled action track is EVE type 13 (`0x83CB70`),
not the disabled type-17 alternative in the same list. It selects the cue's
action on the bound ACT modifier through `0x77BE50` only when its current
NodeAction number differs. A nonzero start frame seeks to
`(frame / 60) / totalPlayTime` unless the duration is −1. The version-4
serializer (`0x83C970`) also stores play speed; this consumer does not use it.
`CineEVT_RTC_Doc_S01_Enter` selects actions 1 and 27; ZoneC selects 2 and 19.
The first-round dialogue metadata permits full voice durations as above;
the DLL's `0x10298420` / `0x10298370` use the supplied time limit.

Checks: `bunker_progression` enters the laboratory naturally, follows both
events, checks all six first-round voices and reaches mission 6 objective 2.
`bunker_doctor_first_round` captures the doctor and the two laboratory bodies
with the live action track. These are expected additions to the old renders,
which omitted the figures.

### Doctor missing after streaming (2026-10-20)

[V EXE/live] The direct-start check above missed a second initialization bug.
Loading the supplied mission-6 save directly placed the doctor correctly.
Continuing the preceding shelter save, finishing the guard-room briefing and
entering the laboratory streamed in the same figure with an identity skin
world matrix. Body, head and hair had valid palettes and correct culling
positions, so all three passed visibility checks while their vertices were
drawn away from the laboratory.

`0x601E90` initializes newly loaded objects through `0x632250`. Before calling
the modifiers' initialization callbacks, that function queues change mask
`0xFFFFFF7F`. Our loaded-object path omitted this queue; duplicates and world
reinitialization already supplied it. The `0x610AE0` flush dispatches flag 2
through `0x63DB30` to SKL `0x6382C0`, which supplies the object's world transform
through `0x63DAC0`. TBL `0x69EBC0` forwards it to its skinned links. Restoring
the initial queue fixes streamed figures without changing their authored
positions, visibility, animation or script state.

`bunker_progression` starts outside the lab, activates mission 6, crosses its DynLoading zone and checks all three draw transforms. `bunker_doctor_streamed` captures that arrival; `bunker_doctor_first_round` covers the direct-start action track.

The Nightmare chute and Circus knockout use world-linked float tracks: `0x83C3F0` → `0x6FE970` → RDP `0x7AA910`. `MNm__M01_Nightmare_Fall` drives `Eye.rdp` centre (`0x4B2`) between 1.3 and −1 and `DOF.rdp` spread (`0x3E9`) from 2 to 10. `CBrkLnChurch_MeetChavs` drives the same eyelid/DOF controls and radial-blur strength (`0x643`). Global RDP settings now reach the renderer live, rather than freezing at level load. `cinematic_params_fall/capture` replay these shipped lists; `cinematic_blink_closed/open` render the chute. Remanence is drawn since 2026-11-14 (`Eye.rdp` carries it; [postprocess.md](postprocess.md#remanence-slot-6-v-exe-data-2026-11-14)).

Checks: `cinematic_params_fall` and `cinematic_params_capture` sample the authored RDP curves; `cinematic_blink_closed`/`cinematic_blink_open` capture the chute closing to black and reopening, and `cinematic_capture_blur` captures the knockout. The scanner and dark Safe House control renders (`scanner_pad_tv`, `safehouse_generator_off`) are pixel-identical to the pre-change build. These are targeted checks, not a full-suite or retail visual comparison.
