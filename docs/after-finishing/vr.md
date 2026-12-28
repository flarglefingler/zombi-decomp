# VR: the 3D view in a headset

Status: 2026-12-28, first step, on the `vr` branch. Ours, not the game's: the retail game has no VR. The Mac draws the game and streams it to the headset through an OpenXR runtime ([OXRSys](https://github.com/demonixis/OXRSys), which lists the Quest 2). Off by default twice: the build option `ZD_VR` and the run's switch `ZD_VR`.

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

| Switch | What |
|---|---|
| `ZD_VR=1` | the headset; the window shows the menus, the loading and the videos, and stands still while the headset has the 3D view |
| `ZD_VR=preview` | no headset: both eyes from fixed poses, side by side in the window |
| `ZD_VR=look` | the preview with a head that looks around by itself: the aim's check |
| `ZD_VR_SCALE` | the size of an eye's image, times the runtime's recommendation (0.25 to 2) |

The log has a line every five seconds: the frames a second, the GPU's time for both eyes and the largest angle between the head and the player's aim (a turn step counts in it for a frame).

## Controls

The two controllers are the game's first Xbox pad ([player.md](../player.md), The pad), read by `Host/VR/Controllers.cpp`:

| Controller | Pad | What |
|---|---|---|
| Left stick, its click | the same | move, run |
| Right stick left and right | none | the view turns 45 degrees a push |
| Right stick up and down, its click | D-pad up and down, the same | next and previous weapon, torch |
| Triggers | LT, RT | aim; fire, shove |
| Left grip | LB | scanner |
| Right grip | none | the view turns round at once; the game's U-turn (RB) swings the camera for 0.4 s, so RB is left out |
| A, B, X, Y | the same | use, secondary, reload, scan |
| Menu, short and long (0.5 s) | Start, Back | pause, inventory (both show nothing in the headset yet) |

The game always counts as the active window in a `ZD_VR` run: it does not pause when another program on the Mac is in front.

## The aim

`HeadAim` (`Host/VR/HeadAim.cpp`) keeps the game heading that the headset's origin looks along. The view is that heading and the head, nothing else. Before each game frame it asks the game's own mouse look for the turn between the player's sight and the head's, so the torch, the shots, the interactions and the walk's direction follow through the gamecode; a sensitivity other than the default, or the inverted mouse, is measured from the game's answer. The aim is one frame behind the head. The view goes with a turn that the head did not ask for only when it is a cut or when the camera stays more than 20 degrees away (a cinematic): the recoil and the aim assist do not move it.

## How a frame goes

1. The viewer hands the frame over to the render thread as always; `Host::VR::Headset::draw` takes it before the window does. `ZD_RENDER_THREAD=0` (the sync order) has no headset.
2. The headset paces the frame (`xrWaitFrame`) and gives the eyes' poses for the time it will be shown.
3. `eyeCamera` (`Host/VR/EyeCamera.cpp`) sets each eye on the game's camera. The game gives the place, the head the direction. The game's own pitch and roll are left out, so the horizon stays level.
4. `Renderer::drawEyes` (`Host/Render/Metal/EyeViews.mm`) applies the submission once and draws the 3D view twice, in one command buffer. The second eye is a later view of the frame, as the minimap's is: it takes the spot shadow maps and the run-time visuals of the first.
5. The eyes' images are sRGB, written through a plain view: the frame's colours are display-encoded already.

## What is left out in an eye

- The 2D layers: the HUD (FIRe), the texts (STR), the minimap's view, the border and the overlays.
- The remanence: it keeps one history a view.
- The sectors' occluders: their test takes a centred field of view, a headset's is off-centre.
- The ambient occlusion takes the field of view as centred too, so its shading is slightly off [I].

## Seen working

2026-12-28, a Quest 2 over USB from an M4 MacBook Air, the Safe House standing still with the torch on: 72 frames a second (the headset's rate), about 10 ms of GPU time a frame for both eyes at 1512x1680 each. Not measured: a long session, combat, the outdoor levels.

## Not done

- The HUD and the menus in the headset, the full-screen videos.
- Aiming with the hands: the weapon follows the head. The controllers do not rumble.
- The holsters' shortcuts (D-pad left and right).
- The recoil's lasting kick: the aim goes back to the head's direction by itself.
- The pointer in the menus, and the looks of the ladder and the mounted weapons, which read the mouse in their own ways (not tried).
