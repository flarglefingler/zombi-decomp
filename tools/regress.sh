#!/bin/zsh
# Regression check (docs/conventions.md, 5): renders the standard views and runs the headless
# checks, then compares them with stored baselines.
#
#   tools/regress.sh --update     store baselines from the current build (a known-good state)
#   tools/regress.sh              run again and compare with the baselines
#   tools/regress.sh --only NAME  only the cases whose name contains NAME
#   tools/regress.sh --texts      only the headless checks (gameplay and game code changes)
#   tools/regress.sh --renders    only the renders (renderer, shaders, anything visual)
#   tools/regress.sh -j N         N cases at a time (default ZD_REGRESS_JOBS or 4)
#   tools/regress.sh --update --allow-failing   store even a check's failed output (a Python traceback or an
#                                 AssertionError line) as the baseline; without it such a case is refused
#
# Which to run (docs/roadmap.md, How to work): docs only, nothing; gameplay, --texts; visual,
# --renders (and --texts if gameplay is touched too); engine-wide changes, everything.
#
# Outputs go to out/regress/{base,new} (git-ignored; an update is staged in out/regress/base_stage first, and a
# case whose check failed is moved to out/regress/base_rejected instead, its old baseline kept: a failing check must
# never be blessed as the expected output, and the compare reports a baseline that holds one as BAD BASELINE).
# A text output that holds a failed Python check is a FAIL whatever the baseline says (tools/regress_compare.py). Images pass when at most ZD_REGRESS_PIXELS
# pixels (default 300) differ by more than 2; text outputs must match exactly (timing lines
# dropped). The data directory is ZD_DATA or references/app_339230/depot_339231/Data; the build
# is ZD_BIN or engine/build: its ZOMBI.app (the window's renders and the headless mode, `ZOMBI
# --headless`) and the dev tools beside it (zd_sound, zd_physics, ...).
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
DATA=${ZD_DATA:-references/app_339230/depot_339231/Data}
if [[ -z ${ZD_DATA:-} && ! -d $DATA ]]; then
  # A managed worktree has the code but not the ignored reference data. Its shared Git
  # directory is in the main checkout, whose references/ directory is still read-only.
  COMMON_CHECKOUT=$(dirname "$(git rev-parse --git-common-dir)")
  [[ -d $COMMON_CHECKOUT/$DATA ]] && DATA=$COMMON_CHECKOUT/$DATA
fi
BIN=${ZD_BIN:-engine/build}  # ZD_BIN: another build directory (to check a build while the game runs)
APP=$BIN/ZOMBI.app/Contents/MacOS/ZOMBI  # the game's executable, both modes (docs/engine.md, The ZOMBI app)
[[ $APP == /* ]] || APP=$ROOT/$APP
PYTHON=$ROOT/.venv/bin/python
[[ -x $PYTHON ]] || PYTHON=$(dirname "$(git rev-parse --git-common-dir)")/.venv/bin/python
MODE=new
ONLY=""
KIND=all
ALLOW_FAILING=0
JOBS=${ZD_REGRESS_JOBS:-4}
while [[ $# -gt 0 ]]; do
  case $1 in
    --update) MODE=base ;;
    --allow-failing) ALLOW_FAILING=1 ;;
    --only) ONLY=$2; shift ;;
    --texts) KIND=texts ;;
    --renders) KIND=renders ;;
    -j) JOBS=$2; shift ;;
    *) echo "unknown option $1"; exit 2 ;;
  esac
  shift
done
OUT=out/regress/$MODE
if [[ $MODE == base ]]; then
  # An update is staged, and only the cases whose check passed are moved into the baseline (below)
  OUT=out/regress/base_stage
  rm -rf $OUT
fi
mkdir -p $OUT

# The engine / gamecode boundary (docs/conventions.md, 2): the gamecode (every file under src/Rabbids,
# its reflection reader src/Rabbids/Reflection and its folders included) includes only Abi/, Gear/ and
# Rabbids/ (and system headers), the ABI only Abi/ and Gear/.
INCLUDE='^[[:space:]]*#[[:space:]]*include[[:space:]]*"'
BAD=$(grep -HnE $INCLUDE engine/src/Rabbids/**/*(.) | grep -vE '#[[:space:]]*include[[:space:]]*"(Abi|Gear|Rabbids)/[^".]+\.h"')
BAD+=$(grep -HnE $INCLUDE engine/src/Abi/**/*(.) | grep -vE '#[[:space:]]*include[[:space:]]*"(Abi|Gear)/[^".]+\.h"')
if [[ -n $BAD ]]; then
  echo "FAIL  the gamecode reaches past src/Abi, src/Gear, src/Rabbids:"
  echo $BAD
  exit 1
fi
echo "ok    include boundary"
# The files changed since HEAD are clang-formatted (docs/conventions.md, 7); `tools/format.sh --check --all` checks the tree.
if [[ -x tools/format.sh ]]; then
  FORMAT=$(tools/format.sh --check 2>&1); FORMAT_RC=$?
  if [[ $FORMAT_RC -eq 1 ]]; then
    echo "FAIL  files not formatted (run tools/format.sh):"
    echo $FORMAT
    exit 1
  fi
  [[ $FORMAT_RC -eq 0 ]] && echo "ok    formatting (changed files)" || echo "skip  formatting (clang-format not installed)"
fi
# The ZD_* switch table (engine/src/Gear/Logging/DebugSwitchTable.cpp) agrees with the sources and docs/debug_switches.md
if ! SWITCHES=$(python3 tools/debug_switches.py check 2>&1); then
  echo "FAIL  the switch table:"
  echo $SWITCHES
  exit 1
fi
echo "ok    switch table"
# each case overwrites only its own files, so --update --only NAME refreshes one baseline

# name | environment | ZOMBI arguments (--screenshot and --size are added)
# Scripted (--play-input) and --play-start runs, like every headless run, begin past the M01
# opening, as a save made after it would (docs/engine.md, Direct starts); the cases that test the
# opening itself pass --play-opening / --opening.
RENDERS=(
  "bunker_doctor_first_round|ZD_HIDE_GAME_HUD=1|--wog M06_BunkerDocLabSASStoBunkerDocLab --play --play-start -33.2,-44,0,90 --play-input 240~. --play-camera -29,-44,1.6,90,0"
  "bunker_doctor_streamed|ZD_HIDE_GAME_HUD=1|--wog M05_BunkerSASshelter --play --play-mission activate,6,1 --play-teleport 2,-21.761,-17.210,0,270 --play-teleport 8,-33.2,-44,0,90 --play-input 1200~. --play-camera -36.52,-42.4,1.584,0,0"
  "bunker_bridge_early|ZD_HIDE_GAME_HUD=1|--wog M06_BunkerHUBtoBunkerLabo --play --play-start -44.357,-5.732,-0.005,332.2 --play-input 30~. --play-camera -44.46,-5.68,1.58,332.2,-23.5"
  "bunker_bridge_collapse|ZD_HIDE_GAME_HUD=1|--wog M15_BunkerHUBtoBunkerLabo --play --play-give-item 535,1 --play-start -44.357,-5.732,-0.005,332.2 --play-input 60~. --play-camera -44.46,-5.68,1.58,332.2,-23.5"
  "mounted_weapon_idle||--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-profile rebirth --play-start 0.1,28.27,-0.09,201.36 --play-input 60~."
  "mounted_weapon_fire||--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-profile rebirth --play-start 0.1,28.27,-0.09,201.36 --play-zpaf 0x100032,1000,6,6,0.1,0.05,20 --play-input 90~.;1~E;5~LMB"
  "safehouse_map||--map /SafeHouse_Room/MAP_Topo/ --camera -58.5,8.5,59.7,98,7"
  # K3D_material_LDRBloom (docs/formats/material.md): the Front Swamp shelter's lamp, whose base layer the engine
  # drew as a white stand-in (the BasicRabbids layer after it was unreachable); and the Brick Lane church's rope lights
  # at night, whose batch buffer is added to the bloom (the multiplier is the bloom group's blend factor to the fourth:
  # 1 in the steady state). K3D_material_PostProcessMask (OT-0147): the scene under a forced fullscreen colour
  # (ZD_FORCE_FULLSCREEN_COLOR=r,g,b,a[,mask default]: black at 174/255 as the scanner's), where the Safe House's
  # pickup, a mask object, stays out of it
  "shelter_lamp||--map /Buckingham_FrontSwamp/MAP_Topo/ --camera -105.2,-32.6,-2.8,90,30"
  "ldr_bloom_rope|ZD_HIDE_GAME_HUD=1|--wog M14_ChurchCircustoChurchCatacombs --play --play-profile rebirth --play-start 99.5,12,-0.6,270 --play-input 60~. --play-camera 133,-4,4,100,5"
  "scanner_mask|ZD_HIDE_GAME_HUD=1 ZD_FORCE_FULLSCREEN_COLOR=0,0,0,174,255|--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -47.7,-11.41,57.93,180 --play-input 60~."
  "buckingham||--map /Buckingham_Palace/MAP_Topo/ --camera -310,79,7,78,0"
  "supermarket||--map /BrickLane_Supermarket/MAP_Topo/ --camera -70.6,82.3,4.3,99,18"
  "frontgates||--wog M04M05_FrontGatestoFrontGatesSASshelter --camera 2.3,23.5,2.4,90,0"
  # RNM lightmaps (OT-0132, lighting.md Lightmaps): a pile of leaves in the Front Gates (Leaves_A_27, a type 3 entry: the three maps
  # weighed by the surface normal, USE_RNM without a normal map), and the Safe House's hidden Generator_GRAPH drawn anyway (a
  # normal-mapped USE_RNM variant, its three maps and BC5-less bump)
  "rnm_leaves||--wog M04M05_FrontGatestoFrontGatesSASshelter --camera -18.7,-0.5,3.0,0,-35"
  "rnm_generator|ZD_SHOW_HIDDEN=1 ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-input 240~. --play-camera -91,-7.6,59.2,180,0"
  "safehouse_wire_sparks_burst|ZD_HIDE_GAME_HUD=1|--wog M09_SafeHouseRoomSASS --play --play-start -64.493,-3.892,57.914,37.5 --play-input 12~. --play-camera -64.493,-3.892,59.514,37.5,-1"
  "safehouse_wire_sparks_quiet|ZD_HIDE_GAME_HUD=1|--wog M09_SafeHouseRoomSASS --play --play-start -64.493,-3.892,57.914,37.5 --play-input 118~. --play-camera -64.493,-3.892,59.514,37.5,-1"
  "mirrored_props_tarp||--wog M09M10_FrontSwamptoFrontGates --camera -61.832,-29.694,1.58,132.8,10"
  "mirrored_props_vent||--wog M09M10_FrontSwamptoFrontGates --camera -39.830,-26.152,1.58,150.6,26.9"
  "mirrored_props_cabinet||--wog M08_BunkerDocLabSASStoBunkerDocLab --camera -37.400,-41.640,1.584,207.9,-24.4"
  # WeatherManager at the same exposed Front Gates view: the PC camera mesh's
  # heavy rain and on-lens emitters must change the image without moving it.
  "weather_rain_dry|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start 10,20,0,180 --play-weather 0 --play-input 900~."
  "weather_rain_heavy|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start 10,20,0,180 --play-weather 2 --play-input 900~."
  "weather_rain_shelter_exit|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatesSASshelter --play --play-start 14.645,24.218,0.122,180 --play-weather 2 --play-teleport 2,13.5,21.25,0.12,180 --play-teleport 4,10,20,0,180 --play-input 900~."
  # The same heavy rain through the Remington's scope: the DRC rain cone (gameplay/weather.md 3.1),
  # 0.4 m ahead of the scope's camera and scaled 7, as well as the player's cone
  "weather_rain_scope|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start 10,20,0,180 --play-weather 2 --play-give WPN_Remington770_Entity,5,10 --play-input 900~.;80~RMB+Space"
  # A wet survivor: the same heavy rain outside, the torch on and the Browning aimed, so the arms'
  # (VFX_Survivors_Generic_RainHeavy, _SKIN_RainHeavy) and the weapon's
  # (VFX_Weapons_Generic_Shaders_RainHeavy) wet layers draw (gameplay/weather.md 2)
  "weather_wet_survivor|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-torch-full --play-start 10,20,0,180 --play-weather 2 --play-give WPN_HandGunBrowningMP_Entity --play-input 900~.;45~RMB"
  # The surface splashes (formats/gpu_sprite.md): looking down at the yard's exposed ground in
  # heavy, light and no rain, and in heavy rain inside the SAS shelter, where the generators still
  # spawn ahead of the camera, behind its walls
  "weather_splash_heavy|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start 10,20,0,180 --play-weather 2 --play-input 880~.;20~.~0,4"
  "weather_splash_light|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start 10,20,0,180 --play-weather 1 --play-input 880~.;20~.~0,4"
  "weather_splash_dry|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start 10,20,0,180 --play-weather 0 --play-input 880~.;20~.~0,4"
  "weather_splash_shelter|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-weather 2 --play-input 880~.;20~.~0,4"
  # The Front Gates thunder (gameplay/weather.md 6): in its zone, SCR_thunder's Sun_Update renders
  # SUN_Thunder and drives its multiplier along Thunder.crv; the view's sun and its four shadow
  # cascades (Render/Metal/sun.mm) light the courtyard at the strike's peak (frame 156, x 8.87)
  # and are gone once it ends (frame 188).
  "thunder_strike|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start -26.36,-10.98,2.28,30 --play-obj-apply LD_ZDE_BeginThunder_Random,1 --play-input 156~."
  # The strike with the items' own view distances off (ZD_NO_VIEW_DISTANCE=1): thunder_strike differs from it by 59
  # pixels, the cascades' least view distance (+0x11C: 11.1, 22.2, 66.6 and 200.1 m for SUN_Thunder, 0x4A2230) leaving
  # small casters out of their shadow maps and the distant props out of the view.
  "view_distance_off_thunder_strike|ZD_HIDE_GAME_HUD=1 ZD_NO_VIEW_DISTANCE=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start -26.36,-10.98,2.28,30 --play-obj-apply LD_ZDE_BeginThunder_Random,1 --play-input 156~."
  "thunder_after|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start -26.36,-10.98,2.28,30 --play-obj-apply LD_ZDE_BeginThunder_Random,1 --play-input 200~."
  "nursery_decals||--wog MBrkLnNur_TopoNIGHT --camera -127,296.2,0.4,314,-3"
  "nursery_water||--wog MBrkLnNur_TopoNIGHT --camera -132.8,266.7,2.0,279,-30"
  "nursery_jammer_light_off|ZD_DEBUG_VIEW=2 ZD_NO_PARTICLES=1 ZD_HIDE_GAME_HUD=1|--wog M12_NurserySAS1toNursery --play --play-start 38.714,178.232,-20.097,176 --play-input 1200~. --play-camera 37.0,178.0,-18.8,176,-4"
  "nursery_jammer_light|ZD_DEBUG_VIEW=2 ZD_NO_PARTICLES=1 ZD_HIDE_GAME_HUD=1|--wog M12_NurserySAS1toNursery --play --play-start 38.714,178.232,-20.097,176 --play-zplace Nurse,38.714,177.2,-20.097,0 --play-zapply Nurse --play-zpaf 0x100032,10000,6,6,3,0.1,1 --play-input 1200~. --play-camera 37.0,178.0,-18.8,176,-4"
  "gs_park||--wog MBrkLnGS_TopoNIGHT --camera -148.4,75.6,0.5,101,16"
  "gs_park_ao|ZD_FORCE_AO=0.55|--wog MBrkLnGS_TopoNIGHT --camera -148.4,75.6,0.5,101,16"
  "gs_park_ao_lyngame|ZD_FORCE_AO=0.55 ZD_AO_LYNGAME=1|--wog MBrkLnGS_TopoNIGHT --camera -148.4,75.6,0.5,101,16"
  "gs_shadows||--wog MBrkLnGS_TopoNIGHT --camera -138.9,128.5,11.1,200,-18"
  # Level lights that load at multiplier 0 stay in the exe's light list and are collected when a script raises them
  # (docs/deviations.md T167): the Front Gates' two LCD lamps (VFX_LCD_Flicking01/02, 2.2 m far) raised to 8 with
  # --play-light light the wall, the door and the monitors of the room they hang in; the second case is the same
  # view with the lamps as the level loads them (off)
  "light_raised_lcd|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start 2.3,23.5,0.1,90 --play-light VFX_LCD_Flicking02,8 --play-light VFX_LCD_Flicking01,8 --play-input 20~. --play-camera -47.3,-25.5,2.2,0,0"
  "light_raised_lcd_off|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-start 2.3,23.5,0.1,90 --play-input 20~. --play-camera -47.3,-25.5,2.2,0,0"
  # --play-generator: the Safe House room lit, as a save after M01's generator has it (docs/engine.md, Direct
  # starts), for the cases about what the room's light shows; the arrival's and the generator's own stay dark
  "safehouse_torch||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-input 10~.~-31,0;20~.;30~F;5~."
  "safehouse_tiles|ZD_DEBUG_VIEW=8|--map /SafeHouse_Room/MAP_Topo/ --camera -58.5,8.5,59.7,98,7"
  "safehouse_collision|ZD_SHOW_COLLISION=1|--wog M01M02_SafeHouseRoomSASS --camera -83.7,-5.1,59.5,90,-10"
  "safehouse_collision_dynamic|ZD_SHOW_COLLISION=1|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-profile rebirth --play-torch-full --play-start -0.50,6.2,55.5,270 --play-input 30~.;90~W;30~. --play-camera -3,8,58,300,-30"
  "safehouse_play||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-input 30~W;30~.~20,0"
  "safehouse_card_door_half|ZD_DEBUG_VIEW=3 ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-start -36.5,-15.535,60.941,0 --play-give-item 523,1 --play-input 30~.;2~E;28~. --play-camera -36.5,-18.2,62.3,65,-5"
  "safehouse_vault_arms||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-input 20~.;128~W;2~W+E;53~."
  # CP02: before the generator, CineEVT_M01_LumOff (GPE_Generator's custom bits 0) has switched its targets' lights,
  # self-illuminated meshes and flares off and set the room volume's precomputed-light groups 0 and 3 to 0: the
  # lightmaps and the SH black, as the retail screenshots of the arrival (safehouse_arrival_*_retail.webp)
  "safehouse_generator_off|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-input 240~. --play-camera -83.7,-5.5,59.5,80,3"
  # the same view past the generator: LumOff's flares (Lensflare01, Lensflare_spot_buckfront, the neons') registered
  # again with their objects' render bit (k3d::LensFlareModifier, 0x76D550 -> 0x63F550), as GenOn leaves them
  "safehouse_flares_lit|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-input 240~. --play-camera -83.7,-5.5,59.5,80,3"
  # The Front Gates shelter's bed (gameplay/flow/saves.md 1.1): the sleep's camera from the shelters' CINA in its
  # CineWP_LinkCam's space (0x845900: a child's local position and rotation), the survivor on the mattress from
  # above; the cinematic's black (BuckFG_ShelterSleep_RTC_CINE.rdp, which track 16 applies as its linked modifier,
  # 0x839450 / 0x6FE970) over the cut to the first person; the get-up fading in
  "bed_sleep_camera||--wog M04M05_FrontGatesSASshelter --play --play-profile rebirth --play-teleport 2,16.0,22.4,-0.09,90 --play-input 240~.;2~E;400~."
  "bed_sleep_black||--wog M04M05_FrontGatesSASshelter --play --play-profile rebirth --play-teleport 2,16.0,22.4,-0.09,90 --play-input 240~.;2~E;520~."
  "bed_sleep_fade_in||--wog M04M05_FrontGatesSASshelter --play --play-profile rebirth --play-teleport 2,16.0,22.4,-0.09,90 --play-input 240~.;2~E;720~."
  # the same on the New Game path: M00's airlock, the arrival, a few steps with the torch on the far wall
  "safehouse_arrival_dark||--wog M00_Nightmare --play --play-start -21.87,-37.3,-40.1,270 --front-end-play 30~.;2~E;1100~.;40~W;150~."
  "palace_ladder_unfold||--wog M06_PalacetoPalaceSAS1 --play --play-torch-full --play-start -288.54,30.2,3.5,270 --play-input 10~.;1~.~0,300;20~.;2~E;70~."
  "palace_bookshelf||--wog M06_PalacetoPalaceSAS1 --fov 60 --camera -298.26,41.97,7.66,84,-1"
  "spitalfields_window_jump|ZD_HIDE_GAME_HUD=1|--wog M11_GasStationSAS2toGasStation --play --play-start -100.909,102.564,0.240,1.5 --play-input 60~.;120~W --play-camera -98,103,1.84,350,20"
  # From this camera the helicopter is behind the Traitors' Gate tower: its flare (Lensflare_flash_LD) is occluded,
  # the gate lamps' flares show (until 2026-11-09 the old query box showed it through the wall)
  "tower_helicopter_flare|ZD_HIDE_GAME_HUD=1|--wog M10_TowerCastleInteriortoTowerEXT --play --play-start -238.28,-49.87,-20,90 --play-mission activate,10,8 --play-teleport 2,-220,-59,-16.8,90 --play-zpaf 0x100,5000,1,6,2.25,0.2,25 --play-input 540~. --play-camera -230,-57,-15.182,325,34"
  # The Circus arena's stage lights (Lensflare*_ARENE_*: three in view), after check_circus.py's first waves: the
  # flares' A8R8G8B8 buffer (colour and alpha clamped per element) and their sum. Then the same state from the
  # yard behind the bus: the lamps hidden by walls are occluded (the query's helper cube, 0xC13AC0).
  "circus_arena_flares|ZD_HIDE_GAME_HUD=1|--wog M14_ChurchCircustoChurchCatacombs --play --play-start 99.5,12,-0.6,270 --play-profile rebirth --play-give-item 532,1 --play-give-item 520,1 --play-give-item 3,5 --play-give-item 103,12 --play-mission activate,14,1,0.1 --play-teleport 2,113.178,12.096,-0.6,270 --play-teleport 8,99.5,12,-0.6,270 --play-teleport 50,131.22,6.45,-0.6,90 --play-teleport 50.2,99.5,12,-0.6,270 --play-zpaf 0x100032,10000,6,6,12,0.3,130 --play-input 540~.;1~.~0,65;20~.;3~E;2438~.;3~E;600~. --play-camera 107,11,1.1,75,5"
  "circus_flare_occlusion|ZD_HIDE_GAME_HUD=1|--wog M14_ChurchCircustoChurchCatacombs --play --play-start 99.5,12,-0.6,270 --play-profile rebirth --play-give-item 532,1 --play-give-item 520,1 --play-give-item 3,5 --play-give-item 103,12 --play-mission activate,14,1,0.1 --play-teleport 2,113.178,12.096,-0.6,270 --play-teleport 8,99.5,12,-0.6,270 --play-teleport 50,131.22,6.45,-0.6,90 --play-teleport 50.2,99.5,12,-0.6,270 --play-zpaf 0x100032,10000,6,6,12,0.3,130 --play-input 540~.;1~.~0,65;20~.;3~E;2438~.;3~E;600~. --play-camera 125,28,1.2,180,8"
  "tower_helicopter_before_flight|ZD_HIDE_GAME_HUD=1|--wog M10_TowerCastleInteriortoTowerEXT --play --play-start -188.7,-66.45,-10.65,0 --play-input 60~. --play-camera -180,-59,4,183,-9"
  # The items' own view distances (formats/visual.md, View distances; 0x4D1D70, 0x47D820): the view above and the
  # Safe House's `safehouse_flares_lit` cap each item's far distance at 100 x its volume's radius x its scale x
  # the .vii's +0xA8 x the view's (about 0.7): small props far from the camera (the lamp and sconce over the
  # tower stairs, the Safe House's lamp over the kitchen) are gone. ZD_NO_VIEW_DISTANCE=1 draws these views
  # as they were before (626 and 534 pixels differ from them, which the two cases keep apart).
  "view_distance_off_tower_helicopter|ZD_HIDE_GAME_HUD=1 ZD_NO_VIEW_DISTANCE=1|--wog M10_TowerCastleInteriortoTowerEXT --play --play-start -188.7,-66.45,-10.65,0 --play-input 60~. --play-camera -180,-59,4,183,-9"
  "view_distance_off_safehouse_flares|ZD_HIDE_GAME_HUD=1 ZD_NO_VIEW_DISTANCE=1|--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-input 240~. --play-camera -83.7,-5.5,59.5,80,3"
  "sondra_swamp_laser|ZD_HIDE_GAME_HUD=1|--wog M09M10_FrontSwampSAS1toFrontSwamp --play --play-obj-apply LD_ZDE_SeqSondra_Init,1 --play-start -100.68,-45.92,-4.997,270 --play-teleport 4,-105.79,-44.96,-5.72,270 --play-input 335~. --play-camera -111,-34,3.4,43,7"
  "sondra_swamp_after|ZD_HIDE_GAME_HUD=1|--wog M09M10_FrontSwampSAS1toFrontSwamp --play --play-obj-apply LD_ZDE_SeqSondra_Init,1 --play-start -100.68,-45.92,-4.997,270 --play-teleport 4,-105.79,-44.96,-5.72,270 --play-input 1140~. --play-camera -121,-31,4.2,73,4"
  "swamp_crypt_shaft||--wog M04M05_FrontSwamptoFrontSwampSAS2 --fov 60 --camera -89.737,-45.829,-1.144,311.6,-3.6 --time 10.56"
  "swamp_crypt_gate_loaded||--wog M04M05_FrontSwamptoFrontGates --fov 60 --camera -89.737,-45.829,-1.144,311.6,-3.6 --time 10.56"
  # Water visual audit: the same pool across its caustic sort boundary, and an actual
  # flashlight toggle aimed at Front Underground's water (gameplay/water.md 8). The torch pair starts
  # in the water: since the first-person puppet's reset (0x10276570, OT-0243) the player's ground timer
  # is 0.1 s at its first frame, so no entry splash (0x6F) is made at the start (before it, the player
  # counted as airborne on its first water update and the splash's spray, lit by the beam, made the
  # frames bright: mean 15 against 6 now). The dark frames are the faithful ones.
  "water_visual_crypt_90||--wog M04M05_FrontSwamptoFrontSwampSAS2 --camera -88.5,-49.5,-4.9,90,-50 --time 10.56"
  "water_visual_crypt_100||--wog M04M05_FrontSwamptoFrontSwampSAS2 --camera -88.5,-49.5,-4.9,100,-50 --time 10.56"
  "water_visual_underground_torch_on|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontUndergroundtoFrontGates --play --play-torch-full --play-start -91,43,-7.97,180 --play-input 45~.;1~.~0,150;14~."
  "water_visual_underground_torch_off|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontUndergroundtoFrontGates --play --play-torch-full --play-start -91,43,-7.97,180 --play-input 45~.;1~F~0,150;14~."
  "ravens_flat_outer_wall||--wog M08_RavensFlatSASStoRavensFlat --fov 60 --camera 112.160,22.437,6.271,68.9,23.4 --time 0.39"
  "ravens_arms_torch_on||--wog M08_RavensFlatSASStoRavensFlat --play --play-torch-full --play-start 112.16,22.437,4.7,69 --play-give WPN_HandGunBrowningMP_Entity --play-input 60~.;45~RMB"
  "ravens_arms_torch_off||--wog M08_RavensFlatSASStoRavensFlat --play --play-torch-full --play-start 112.16,22.437,4.7,69 --play-give WPN_HandGunBrowningMP_Entity --play-input 60~.;2~F;60~.;45~RMB"
  "ravens_arms_cloud_miss||--wog M08_RavensFlatSASStoRavensFlat --play --play-torch-full --play-start 125,48.65,-19.24,90 --play-give WPN_HandGunBrowningMP_Entity --play-input 60~.;45~RMB"
  "ravens_arms_cloud_miss_mask|ZD_DEBUG_VIEW=11|--wog M08_RavensFlatSASStoRavensFlat --play --play-torch-full --play-start 125,48.65,-19.24,90 --play-give WPN_HandGunBrowningMP_Entity --play-input 60~.;45~RMB"
  "menu_arms_no_cloud||--wog 09_Test_Menu_CINE --play --play-torch-full --play-start 0,0,0,69 --play-give WPN_HandGunBrowningMP_Entity --play-input 60~.;45~RMB"
  "menu_arms_no_cloud_mask|ZD_DEBUG_VIEW=11|--wog 09_Test_Menu_CINE --play --play-torch-full --play-start 0,0,0,69 --play-give WPN_HandGunBrowningMP_Entity --play-input 60~.;45~RMB"
  # The Nightmare's fall (walked into from the duct's platform; the cinematic starts at about frame 170; --play-history 150
  # renders the platform frames before it, since the arms' light is kept from frame to frame): the first-person
  # arms' SH block is zeroed where the locked cinematic takes control (deviations.md T360), and the shaft lies between the
  # probe clouds, so the arms stay dark (retail's); before, they kept the platform's last hit (c0 0.085, 0.068, 0.042)
  "nightmare_fall_arms|ZD_HIDE_GAME_HUD=1|--wog M00_Nightmare --play --play-opening --play-start 0.6,-25.85,2.93,175 --play-input 20~.;2~E;198~W+D --play-history 150"
  "nightmare_fall_arms_sh|ZD_HIDE_GAME_HUD=1 ZD_DEBUG_VIEW=1|--wog M00_Nightmare --play --play-opening --play-start 0.6,-25.85,2.93,175 --play-input 20~.;2~E;198~W+D --play-history 150"
  "ravens_flat_disco_room||--wog M08_RavensFlatSASStoRavensFlat --fov 48.82 --camera 109.0,47.8,16.7,326.5,1.5 --time 0.39"
  "material_bus_windows||--wog MBrkLnNur_TopoNIGHT --camera -142.1,314.5,2,90,0"
  "material_selfillum_screen||--wog M05_BunkerHUBtoBunkerRQ --camera -3.2,-20,2.2,90,0"
  "video_safehouse_cctv|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-event CineEVT_CCTVmonitor_MB_M01_BOB_Intro --play-input 60~. --play-camera -79,1.6,59.5,0,0"
  "video_safehouse_cctv_portrait|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-event CineEVT_CCTVmonitor_MB_M01_BOB_Intro --play-input 180~. --play-camera -79,1.6,59.5,0,0"
  # The parent rotation tracks (0x83FBB0): the bug-out bag cinematic's survivor turned to face John Doe at the shutter,
  # and the rebirth wake-up's camera (CineCam_Rebirth) turned onto the waking survivor
  "video_safehouse_bob|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-opening --play-give WPN_HandGunBrowningMP_Entity --play-input 760~."
  "video_rebirth_wake_camera|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-start -11,-14.278,60.92,180 --play-paf 0x1008001,1000,2 --play-paf-count 1 --play-input 500~.;2~Enter;848~."
  # The reborn survivor's neck as she sits up in the bed, from the front and from behind: the head's and the body's
  # skins meet there (formats/visual.md, The survivors' necks: the data's seam and the head's AO and specular)
  "survivor_neck_front|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-start -11,-14.278,60.92,180 --play-paf 0x1008001,1000,2 --play-paf-count 1 --play-input 500~.;2~Enter;898~. --play-camera -82.85,-6.55,58.85,270,15 --fov 30"
  "survivor_neck_side|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-start -11,-14.278,60.92,180 --play-paf 0x1008001,1000,2 --play-paf-count 1 --play-input 500~.;2~Enter;898~. --play-camera -82.85,-7.85,59.05,90,0 --fov 30"
  "video_safehouse_activator|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-activator CineEVT_CCTVmonitor_MB_M01_BOB_Intro --play-input 60~. --play-camera -79,1.6,59.5,0,0"
  # The same desk seen from 1.5 m to the side (yaw -35): the picture and its overlay had equal keys here and the overlay was drawn
  # first (only scanlines); the picture is a SelfIllum layer drawn in the pass "End final shading", never in the transparency
  # list (render_order.md 7 (1), tools/check_forward_sort_order.py)
  "video_safehouse_cctv_edge|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-activator CineEVT_CCTVmonitor_MB_M01_BOB_Intro --play-input 60~. --play-camera -78.85,2.93,59.5,-35,0"
  "video_intro_text|ZD_NO_SOUND=1|--wog M00_Nightmare --play --play-opening --play-event CineEVT_INTRO --play-input 4200~."
  # The new game's intro film with the subtitles option on: the voice's subtitle on the HUD_VIDEO movie at the last frame (player 0's slot is active
  # under the loading cinematic, 0x10298D60, before its actor exists)
  "video_intro_subtitles||--front-end-play 29~.;1~Enter;40~.;1~Enter;60~.;1~Enter;40~.;1~Enter;1000~. --play-subtitles"
  "video_boot_ubisoft||--boot-time 1"
  "video_boot_launch||--boot-time 16"
  # 2D STR (the PC pointer) flushes after the post chain and FIRe, 0x47F5E0 -> 0x48E550(1,...,0).
  "ui_cursor_left||--front-end-screen main --front-end-pointer 0.08,0.5"
  "ui_cursor_centre||--front-end-screen main --front-end-pointer 0.5,0.5"
  "ui_cursor_right||--front-end-screen main --front-end-pointer 0.92,0.5"
  # the live loop's main menu after a Down key with the mouse at (0.3, 0.55): the pointer, a white "+" (the
  # three above are the main menu too, Enter taken at frame 30 since the offscreen runs finish the save jobs
  # in step, docs/engine.md Headless determinism)
  "ui_cursor_menu||--front-end-play 200~.;1~Enter;100~.;1~Down;40~.~pointer=0.3,0.55"
  # the start screen again after Enter then Esc: "Press" at its first show's place, before the key's box
  "ui_start_screen_return||--front-end-play 200~.;1~Enter;80~.;1~Esc;120~."
  "ui_pause_root||--wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-input 120~.;1~Esc;60~."
  "ui_pause_cursor||--wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-input 120~.;1~Esc;60~pointer=0.5,0.5"
  "ui_pause_tall|ZD_ASPECT=letterbox|--size 1440x900 --wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-input 120~.;1~Esc;60~."
  "ui_pause_wide|ZD_ASPECT=letterbox|--size 2560x1080 --wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-input 120~.;1~Esc;60~."
  "view_viewport_tall|ZD_ASPECT=letterbox|--size 1440x900 --wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-input 120~."
  "view_viewport_wide|ZD_ASPECT=letterbox|--size 2560x1080 --wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-input 120~."
  # The setting "Aspect: Fill" (docs/after-finishing/widescreen.md): the 3D view and the post chain fill the window, the HUD
  # and the menus keep the 16:9 layout with the edge elements out at the window's edges. The five above stay on the faithful
  # line (ZD_ASPECT=letterbox); these render at 21:9, 32:9, 16:10 and 4:3 (the size is the case's own, after the default)
  "widescreen_hud_219|ZD_ASPECT=fill|--size 2560x1080 --wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-paf 0x1008001,20,1 --play-input 90~."
  "widescreen_hud_329|ZD_ASPECT=fill|--size 3840x1080 --wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-paf 0x1008001,20,1 --play-input 90~."
  "widescreen_hud_1610|ZD_ASPECT=fill|--size 1440x900 --wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-paf 0x1008001,20,1 --play-input 90~."
  "widescreen_hud_43|ZD_ASPECT=fill|--size 1024x768 --wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-paf 0x1008001,20,1 --play-input 90~."
  "widescreen_menu_219|ZD_ASPECT=fill|--size 2560x1080 --front-end-play 200~.;1~Enter;100~.;1~Down;40~.~pointer=0.3,0.55"
  "widescreen_menu_43|ZD_ASPECT=fill|--size 1024x768 --front-end-play 200~.;1~Enter;100~.;1~Down;40~.~pointer=0.3,0.55"
  "widescreen_pause_219|ZD_ASPECT=fill|--size 2560x1080 --wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-input 120~.;1~Esc;60~."
  "widescreen_pause_329|ZD_ASPECT=fill|--size 3840x1080 --wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-input 120~.;1~Esc;60~."
  "widescreen_pause_43|ZD_ASPECT=fill|--size 1024x768 --wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-input 120~.;1~Esc;60~."
  "widescreen_inventory_219|ZD_ASPECT=fill|--size 2560x1080 --wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-input 200~.;1~Tab;120~."
  "widescreen_minimap_219|ZD_ASPECT=fill|--size 2560x1080 --wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -47.7,-11.41,57.93,180 --play-drc-level 2 --play-input 120~."
  "widescreen_minimap_43|ZD_ASPECT=fill|--size 1024x768 --wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -47.7,-11.41,57.93,180 --play-drc-level 2 --play-input 120~."
  "widescreen_scanner_219|ZD_ASPECT=fill|--size 2560x1080 --wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -47.7,-11.41,57.93,180 --play-drc-level 2 --play-input 60~.;90~c"
  "widescreen_lockpick_219|ZD_ASPECT=fill|--size 2560x1080 --wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-teleport 0.5,-31.3,7.5,-0.13,103 --play-give-item 504,1 --play-input 60~.;6~E;40~.;30~LMB~pointer=0.5763,0.555"
  "widescreen_cinematic_219|ZD_ASPECT=fill|--size 2560x1080 --wog M13_ChurchCatacombstoChurchCircus --play --play-event CineEVT_RTC_CBrkLnChurch_MeetChavs --play-input 750~."
  "widescreen_cinematic_43|ZD_ASPECT=fill|--size 1024x768 --wog M13_ChurchCatacombstoChurchCircus --play --play-event CineEVT_RTC_CBrkLnChurch_MeetChavs --play-input 750~."
  "ui_pause_options||--wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-input 120~.;1~Esc;20~.;1~Down;20~.;1~Enter;60~."
  # the M00 exit's airlock load 3 frames into its loading's end: "Loading..." over the black, top right (the menu
  # movie's title under its empty mask, docs/deviations.md T169)
  "loading_text_airlock_tv||--wog M00_Nightmare --play --play-start -21.87,-37.3,-40.1,270 --front-end-play 30~.;2~E;564~."
  "ui_pause_quit_play||--wog M01M02_SafeHouseRoomSASS --play --front-end-play 800~.;1~Esc;20~.;1~Up;20~.;1~Enter;20~.;1~Left;20~.;1~Enter;200~."
  # The developer console's panel (ZD_CONSOLE, docs/after-finishing/dev-console.md): the ` key opens it in the live window's
  # frames, `help` and `god` are typed and entered, the panel is drawn over the top of the frame by the third overlay
  "dev_console_panel|ZD_CONSOLE=1|--wog M01M02_SafeHouseRoomSASS --play --front-end-play 800~.;1~grave;3~.;1~H;1~.;1~E;1~.;1~L;1~.;1~P;1~.;1~Enter;3~.;1~G;1~.;1~O;1~.;1~D;1~.;1~Enter;3~.;1~P;1~.;1~O;1~.;1~S;1~.;1~Enter;5~."
  "palace_door||--wog M06_PalacetoPalaceSAS1 --play --play-torch-full --play-start -300.54,51.6,6.0,90 --play-input 30~.;2~E;40~S;30~."
  "palace_spitter_body||--wog M06_PalacetoPalaceSAS1 --play --play-torch-full --play-start -307.6,46.0,6.0,270 --play-input 40~."
  "palace_armored_helmet||--wog M06_PalacetoPalaceSAS1 --play --play-torch-full --play-start -307.85,78.5,6.0,270 --play-input 216~. --play-zpaf 0x100032,65,6,6,1.5,1.0,3"
  "palace_spitter_spit||--wog M06_PalacetoPalaceSAS1 --play --play-torch-full --play-start -307.6,49.5,6.0,270 --play-input 439~. --play-omniscient Spitter("
  "zombie_explosive||--wog M10_TowerBeachtoTowerSAS1 --play --play-torch-full --play-start -206,-110,-20.3,90 --play-zapply LD_SPW_Beach_00 --play-zpaf 0x100,40,1,0,0.5,1,1 --play-input 40~."
  "zombie_super||--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -9,46.3,50.4,180 --play-zapply SUPER_ZOMBIE --play-input 100~."
  "zombie_screamer_cry||--wog M02_SupermarketEXTtoSupermarketSAS1 --play --play-torch-full --play-start -19.5,90.0,0.05,90 --play-zapply Spawn_Mission2_SuperScream --play-omniscient SuperScream --play-input 780~."
  "zombie_stuck_reach||--wog M02_SupermarketEXTtoSupermarketIN --play --play-torch-full --play-start 202.0,183.0,2.2,194 --play-zapply Spawn_Mission_02UnderRideau --play-input 120~.;150~W;60~.~0,1"
  "zombie_jammer_ghost||--wog M15_PalacetoPalaceSAS1 --play --play-torch-full --play-start -302.6,103.5,9.5,90 --play-zpaf 0x100,400,1,0,1.0,10,1 --play-input 130~."
  "zombie_jammer_ghost_run||--wog M15_PalacetoPalaceSAS1 --play --play-torch-full --play-start -302.6,103.5,9.5,90 --play-zpaf 0x100,400,1,0,1.0,10,1 --play-input 160~."
  "zombie_jammer_ghost_mid||--wog M15_PalacetoPalaceSAS1 --play --play-torch-full --play-start -302.6,103.5,9.5,90 --play-zpaf 0x100,400,1,0,1.0,10,1 --play-input 140~."
  "zombie_explosive_corpse||--wog M10_TowerBeachtoTowerSAS1 --play --play-torch-full --play-start -206,-110,-20.3,90 --play-zapply LD_SPW_Beach_002 --play-zapply LD_Spawner_Explosif --play-zplace LD_Spawner_Explosif,-202.9,-104.9,-20.5,0 --play-zpaf 0x100,300,1,6,0.5,0.1,1 --play-zpaf 0x100,40,1,0,2.0,1,1 --play-input 480~."
  "safehouse_commode||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-start -62.25,9.2,57.924,-90 --play-input 30~.;2~Q;140~.;45~S;30~."
  "fire_hud|ZD_FIRE=HUD|--map /SafeHouse_Room/MAP_Topo/ --camera -58.5,8.5,59.7,98,7"
  "fire_prompt|ZD_FIRE=HUD ZD_FIRE_RUN=frames~2;event~setInitalizeEvent~0,0;event~setKeyMappingEvent~2,E;event~displayActiveTextEvent~1,0,OPEN,,,;frames~5|--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-start -77.5,11.156,57.922,0 --play-input 30~."
  "safehouse_navmesh|ZD_SHOW_NAVMESH=0 ZD_NAV_PATH=3.992,2.135,56.021:-20,8,61.3|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --camera 10,-12,63,140,-30"
  "subway_zombie||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3,5,55.5,-70 --play-input 120~."
  "bat_raised||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-give WPN_BaseballBat_Entity --play-input 60~.;45~RMB"
  "bat_swing||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-give WPN_BaseballBat_Entity --play-input 60~.;40~RMB;2~RMB+LMB;24~RMB"
  "pistol_aimed||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,7.3,55.5,270 --play-give WPN_HandGunBrowningMP_Entity --play-input 60~.;45~RMB"
  "pistol_kick||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,7.3,55.5,270 --play-give WPN_HandGunBrowningMP_Entity --play-input 60~.;45~RMB;2~RMB+LMB;8~RMB"
  # Disposable weapons: inventory equip, the kit's hand poses, and the animation-signal release.
  "mine_hand||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 303,1 --play-input 60~.;1~WheelDown;120~.;45~RMB"
  "mine_armed||--wog M11_GasStationSAS1toGasStation --play --play-profile rebirth --play-start -150,97.85,-2.1,0 --play-input 125~. --play-camera -145.5,96.2,-0.5,42,-35"
  "throwable_grenade_hand||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 81,1 --play-input 60~.;1~WheelDown;120~.;45~RMB"
  "throwable_molotov_hand_move||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 82,1 --play-input 60~.;1~WheelDown;120~.;20~D"
  "throwable_molotov_hand||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 82,1 --play-input 60~.;1~WheelDown;120~."
  "throwable_flare_hand||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 85,1 --play-input 60~.;1~WheelDown;120~."
  "throwable_grenade_release||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 81,1 --play-input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;20~."
  "grenade_blast||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-start 7,-7,55.5,90 --play-zplace Roaming_00,3.99,5,55.5,270 --play-profile rebirth --play-give-item 81,1 --play-input 60~.;1~WheelDown;89~.;1~.~0,200;45~RMB;2~RMB+LMB;40~.;120~S;112~. --play-camera 3.99,1,57.5,270,-15"
  # A swamp barrel shot twice (77 + 77 of its 90): its RedBarrel fire burning where it stood, 2 s on
  # (docs/gameplay/throwables.md 11)
  "barrel_fire|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontSwamptoFrontGates --play --play-start -16,28.26,0,180 --play-give WPN_HandGunBrowningMP_Entity,3,0 --play-input 60~.;1~.~0,75;60~RMB;2~RMB+LMB;20~RMB;2~RMB+LMB;120~. --play-camera -17.5,24.3,1.6,117,-14"
  # Brick Lane's Market Street barrels: untouched, no fire (their own BarrelOnFire PAR has neither
  # header bit, 0x63EBC0); one shot (77 of 90) 70 frames on, its m_VFX_Idle fire and impact spray
  # (docs/gameplay/throwables.md 11.2)
  "barrel_market_idle|ZD_HIDE_GAME_HUD=1|--wog M02_SupermarketEXTtoSupermarketSAS1 --play --play-start -10,99.5,0.05,180 --play-input 60~. --play-camera -11,99.5,2.5,178,-15"
  "barrel_market_burning|ZD_HIDE_GAME_HUD=1|--wog M02_SupermarketEXTtoSupermarketSAS1 --play --play-start -12,102.75,0.05,180 --play-give WPN_HandGunBrowningMP_Entity,3,0 --play-input 60~.;1~.~0,95;60~RMB;2~RMB+LMB;70~RMB --play-camera -13.6,100.9,1.3,138,-12"
  "flare_burning|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-give-item 85,1 --play-input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;162~. --play-camera -84.2,4.5,59.5,90,-25"
  "flare_expired|ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseRoomSASS --play --play-profile rebirth --play-give-item 85,1 --play-input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;1302~. --play-camera -84.2,4.5,59.5,90,-25"
  "crossbow_flight||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,6.3,55.5,270 --play-give WPN_Crossbow_Entity,1,9 --play-input 60~.;14~RMB~0,1;26~RMB;1~RMB+LMB"
  "crossbow_stuck_zombie||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,6.3,55.5,270 --play-give WPN_Crossbow_Entity,1,9 --play-input 60~.;14~RMB~0,1;26~RMB;2~RMB+LMB;15~RMB"
  "crossbow_head_corpse|ZD_DEBUG_VIEW=3 ZD_HIDE_GAME_HUD=1|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,6.3,55.5,270 --local-second 0 --play-give WPN_Crossbow_Entity,1,9 --play-input 60~.;14~RMB~0,1;26~RMB;2~RMB+LMB;220~. --play-camera 4.2,3.8,57,250,-50"
  "crossbow_scope_tv||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,7.3,55.5,270 --play-give WPN_Crossbow_Entity,1,9 --play-input 60~.;80~RMB+Space"
  "remington_scope_tv||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,7.3,55.5,270 --play-give WPN_Remington770_Entity,5,10 --play-input 60~.;80~RMB+Space"
  "nursery_booh_scan||--wog M12_NurserySAS1toNursery --play --play-start 38.714,178.232,-20.097,194 --play-zplace Nursery_,3000,3000,0,0 --play-zplace Nurse.obj,37.2,178.3,-20.097,0 --play-zapply Nurse.obj --play-zpaf 0x100032,10000,6,6,0.2,0.1,1 --play-drc-level 4,10 --play-input 420~.;1~.~0,270;60~c+LMB"
  "nursery_booh_search||--wog M12_NurserySAS1toNursery --play --play-start 38.714,178.232,-20.097,176 --play-zplace Nursery_,3000,3000,0,0 --play-zplace Nurse.obj,37.2,178.3,-20.097,0 --play-zapply Nurse.obj --play-zpaf 0x100032,10000,6,6,0.2,0.1,1 --play-drc-level 4,10 --play-input 420~.;2~E;70~."
  # what the scanner detected stays marked in the TV view (0x101DF630): the ammunition box on the Safe House shelf after the scan, its glyph over it
  "scanner_marker_tv||--wog M01M02_SafeHouseRoomSASS --play --play-start -47.7,-11.41,57.93,180 --play-give-item 520,1,30 --play-input 100~.;10~.~0,10;10~.;40~c;4~c~0,10;106~c;30~."
  "scanner_pad_tv||--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -47.7,-11.41,57.93,180 --play-drc-level 2 --play-input 60~.;90~c"
  # a virucide carrier lit green by the scanner's opening (its Shape_Manager's channels 0x20 / 0x21): M06's lab
  # patient, SPW_ZombieAScanner, a carrier by its spawner's m_VirucidePolicy 1, so whatever the random table gives
  # (a plain zombie's roll is the table's: docs/gameplay/scanner.md 8); scanner_virucide_off_tv the subway's office
  # zombie with no auto-injector held, without which no roll makes a carrier: none lit
  "scanner_corpse_closed||--wog M06_BunkerDocLabSASStoBunkerDocLab --play --play-start -35.59,-42.89,0,270 --play-zplace SPW_ZombieAScanner,-35.59,-44.25,0,90 --play-give-item 507,0,0 --play-drc-level 4,10 --play-zpaf 0x100032,1000,6,6,1,.5,1 --play-input 300~.;1~.~0,180;120~c;120~."
  "scanner_corpse_closed_pc|ZD_PC_SCANNER_CORPSES=1|--wog M06_BunkerDocLabSASStoBunkerDocLab --play --play-start -35.59,-42.89,0,270 --play-zplace SPW_ZombieAScanner,-35.59,-44.25,0,90 --play-give-item 507,0,0 --play-drc-level 4,10 --play-zpaf 0x100032,1000,6,6,1,.5,1 --play-input 300~.;1~.~0,180;120~c;120~."
  "scanner_virucide_tv||--wog M06_BunkerDocLabSASStoBunkerDocLab --play --play-torch-full --play-teleport 0.5,-42.4,-42.3,0.1,254 --play-drc-level 2,10 --play-input 60~.;30~c;20~c~0,4"
  "scanner_virucide_off_tv||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -3.31,-17.5,60.95,270 --play-drc-level 2,10 --play-input 110~.;40~c"
  "scanner_lowered_tv||--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -47.7,-11.41,57.93,180 --play-drc-level 2 --play-input 60~.;90~c;90~."
  # the minimap's picture in picture (docs/gameplay/minimap.md 7): the Safe House's floor plan under the
  # minimap's camera at the TV's bottom right, the player's icon and the floors' indicator over it;
  # minimap_pip_sonar the manual sonar's wave and a zombie's dot (minimap.md 4.4)
  "minimap_pip||--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -47.7,-11.41,57.93,180 --play-drc-level 2 --play-input 120~."
  "minimap_pip_tall|ZD_ASPECT=letterbox|--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -47.7,-11.41,57.93,180 --play-drc-level 2 --play-input 120~. --size 1200x800"
  "minimap_pip_sonar||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -3.31,-17.5,60.95,270 --play-drc-level 2,10 --play-input 200~.;2~t;24~."
  # minimap_pip_doors the subway's bathroom door the roaming zombie hits (as zombie_door_bash) red on its
  # hit's frame (MINI_MAP_ITEM's mc_door_attack), the other doors' bars; minimap_pip_marker the office's loot
  # zombie scanned at level 3, its mark (mc_zombieloot); minimap_pip_travel the supermarket after the Safe
  # House's manhole, its three floors in the indicator (minimap.md 2, 4.6, 5, 7)
  "minimap_pip_doors||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -11.0,-14.278,60.92,180 --play-omniscient Roaming_00 --play-drc-level 2 --local-second 37 --play-input 1643~."
  "minimap_pip_marker||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -3.31,-17.5,60.95,270 --play-drc-level 2,10 --play-drc-level 3,105 --play-give-item 507,1,0 --play-input 110~.;100~c;150~."
  "minimap_pip_travel||--wog M01M02_SafeHouseRoomToSUB --play --play-generator --play-torch-full --play-start -77.91,-8.42,58.03,240 --play-give-item 520,1 --play-give-item 532,1 --play-drc-level 2 --play-shortcut 2 --play-input 30~.;20~0,10;5~.;1~e;60~.;20~pad:lx=32000;60~.;1~e;30~.;1~e;110~.;1~enter;200~."
  # minimap_pip_arrow the opening's second objective followed as the player walks, off the map at the
  # corridor (its arrow, miniMapObjArrow_0), back in at the room: the arrow's element freed under #181's
  # wrong name hides its clip (FIRe's element destructor, 0x70D150), no arrow left behind (minimap.md 4.5)
  "minimap_pip_arrow||--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-drc-level 2,10 --play-teleport 13.0,-62.0,-10.0,57.93,180 --play-teleport 14.0,-83.72,-5.06,57.91,100 --play-input 720~.;60~W;120~."
  "scanner_pad_turn_tv||--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -47.7,-11.41,57.93,180 --play-drc-level 2 --play-input 60~.;40~c;10~c~40,0;60~c"
  # the GamePad's macro map (docs/gameplay/flow/macro_map.md): macro_map_tv reached through the
  # carousel (Tab, V five times: "6 - MY MAP"), the Safe House's part and glow; macro_map_travel_tv the
  # Safe House's manhole's travel with the supermarket's shortcut discovered, the stick's pick and E's
  # popup ("Are you sure you want to go to the BRICK LANE MARKETS?", yes chosen)
  "macro_map_tv||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-input 200~.;1~Tab;100~.;1~V;60~.;1~V;60~.;1~V;60~.;1~V;60~.;1~V;60~."
  "macro_map_travel_tv||--wog M01M02_SafeHouseRoomToSUB --play --play-generator --play-torch-full --play-start -77.91,-8.42,58.03,240 --play-give-item 520,1 --play-give-item 532,1 --play-drc-level 2 --play-shortcut 2 --play-input 30~.;20~0,10;5~.;1~e;60~.;20~pad:lx=32000;60~.;1~e;30~."
  # the supermarket Prepper door's red lamp while the scanner hacks it (rabbids::SynchronizedBlink, docs/gameplay/
  # scanner.md 5): the camera beside it at the blink's dark end
  "door_hack_blink_tv||--wog M02_SupermarketSAS1 --play --play-torch-full --play-teleport 0.3,-130.0,61.0,-4.2,90 --play-drc-level 2 --play-input 60~.;40~c;3~c~0,-10;91~c --play-camera -129.5,63.2,-2.1,90,-10"
  "inventory_loot_popup||--wog M01M02_SafeHouseRoomSASS --play --play-start -47.7,-11.41,57.93,180 --play-profile rebirth --play-input 30~.;40~E;20~."
  "inventory_pickup_highlight||--wog M01M02_SafeHouseRoomSASS --play --play-start -47.7,-11.41,57.93,180 --play-profile rebirth --play-input 20~.~0,10;10~."
  "inventory_pickup_gone||--wog M01M02_SafeHouseRoomSASS --play --play-start -47.7,-11.41,57.93,180 --play-profile rebirth --play-input 20~.~0,10;10~.;40~E;30~."
  # Tab with a backpack (docs/gameplay/inventory.md 9.3, 9.4): the inventory screen over the kneel, the
  # third-person puppet with its bag seen from the custom camera
  "inventory_backpack_open||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-input 200~.;1~Tab;120~."
  "inventory_backpack_large||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 520,1 --play-give-item 534,1 --play-input 200~.;1~Tab;120~."
  # The direct-start rebirth-loadout fixture uses the first survivor's saved DNA. This is the
  # user's exact subway boot, with FIRe hidden for an unobstructed identity check.
  "survivor_direct_arms|ZD_HIDE_GAME_HUD=1 ZD_DEBUG_VIEW=3|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-input 200~.;45~RMB"
  # The third survivor, the policeman, after two deaths: his first-person arms take RGBA(0x89, 0x79, 0x75), his skin
  # set's head material being 11 (0x1027A0C0), unlit
  "survivor_arms_police|ZD_HIDE_GAME_HUD=1 ZD_DEBUG_VIEW=3|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-start -11,-14.278,60.92,180 --local-second 37 --play-paf 0x400000,1000,8 --play-paf-count 2 --play-input 700~.;2~Enter;500~.;2~Enter;1300~.;45~RMB"
  "survivor_direct_body|ZD_HIDE_GAME_HUD=1 ZD_DEBUG_VIEW=3|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-input 200~.;1~Tab;120~. --play-camera -31.5,-50.57,63.3,180,-7"
  "survivor_body_spawn|ZD_HIDE_GAME_HUD=1 ZD_DEBUG_VIEW=3|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-input 200~.;1~Tab;120~."
  "survivor_body_far|ZD_HIDE_GAME_HUD=1 ZD_DEBUG_VIEW=3|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-fly-to 3,3.99,6.3,57.1,270 --play-input 200~.;1~Tab;120~."
  # the screen's keys (inventory.md 9.4): D the selection to the pistol, 1 its quick slot (the badge, the item's
  # information); then S to the ammunition and R its drop (the slot empty, the information gone)
  "inventory_screen_quickslot||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-give-item 101,15 --play-input 200~.;1~Tab;100~.;3~D;20~.;1~1;20~."
  # the key guide (inventory.md 9.4, The key guide): D to the pistol, E Equip and Q Close at the bottom, the carousel's
  # C and V, the quick slots' helper (Quickslots 1..4) shown for a weapon
  "inventory_key_guide||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-give-item 101,15 --play-input 200~.;1~Tab;100~.;3~D;20~."
  "inventory_pointer||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-input 200~.;1~Tab;100~pointer=0.45,0.5;5~pointer=0.45,0.5~2,1;10~pointer=0.46,0.51"
  # dragging (inventory.md 9.4): the ammunition under the pointer at 1.2, the slots it can't go onto at half alpha, the
  # pistol's full; then with 16 slots the scroll bar's thumb dragged to its end (the slots one column along)
  "inventory_drag_screen||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-give-item 101,20 --play-input 200~.;1~Tab;100~pointer=0.480,0.608;10~LMB~pointer=0.480,0.608;20~LMB~pointer=0.62,0.75"
  "inventory_scroll_drag||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 520,1 --play-give-item 533,1 --play-input 200~.;1~Tab;100~pointer=0.42,0.65;5~LMB~pointer=0.42,0.65;10~LMB~pointer=0.60,0.65;10~LMB~pointer=0.80,0.65"
  "inventory_screen_drop||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-profile rebirth --play-give-item 520,1 --play-give-item 532,1 --play-give-item 101,15 --play-input 200~.;1~Tab;100~.;3~D;20~.;1~1;20~.;3~S;20~.;1~R;20~."
  # the workbench (docs/gameplay/workbench.md): mission 1's objective 7 activated and the Prepper pad given (its
  # validation applies the bench's AI, LD_Seq_COmmon 3), the L9A1 out, E at the bench: the survivor bent over it,
  # the GamePad's "My Workbench" with the L9A1's statistics (the fire power's being fitted) and the kits
  "workbench_screen||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-profile rebirth --play-give-item 520,1 --play-give-item 451,1 --play-mission activate,1,7 --play-give-item 532,1 --play-give WPN_HandGunBrowningMP_Entity --play-start -77.31,6.4,57.92,90 --play-input 30~.;2~E;120~."
  # E on the fire power kit: the confirmation popup (yes chosen)
  "workbench_popup||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-profile rebirth --play-give-item 520,1 --play-give-item 451,1 --play-mission activate,1,7 --play-give-item 532,1 --play-give WPN_HandGunBrowningMP_Entity --play-start -77.31,6.4,57.92,90 --play-input 30~.;2~E;100~.;2~E;40~."
  # with the shotgun held too, V: the carousel on the second weapon (the Model 870, item 2: its statistics, its kits)
  "workbench_carousel||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-profile rebirth --play-give-item 520,1 --play-give-item 451,1 --play-give-item 455,1 --play-give-item 2,1 --play-mission activate,1,7 --play-give-item 532,1 --play-give WPN_HandGunBrowningMP_Entity --play-start -77.31,6.4,57.92,90 --play-input 30~.;2~E;100~.;2~V;100~."
  "loot_screen_badge||--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start 4.318,-20.2,60.932,-90 --play-give-item 532,1 --play-input 60~.;6~E;150~."
  "pistol_reloading||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,7.3,55.5,270 --play-give WPN_HandGunBrowningMP_Entity,3,9 --play-input 60~.;70~R"
  "pistol_slide||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,7.3,55.5,270 --play-give WPN_HandGunBrowningMP_Entity --play-input 60~.;45~RMB;2~RMB+LMB;1~RMB"
  "pistol_trail||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,7.3,55.5,270 --play-give WPN_HandGunBrowningMP_Entity --play-input 60~.;45~RMB;2~RMB+LMB"
  "pistol_magazine||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,7.3,55.5,270 --play-give WPN_HandGunBrowningMP_Entity,3,9 --play-input 60~.;61~R"
  "rifle_bolt||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,7.3,55.5,270 --play-give WPN_LeeEnfield_Entity,5,10 --play-input 80~.;40~RMB;2~RMB+LMB;80~RMB"
  "hunter_shells||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-give WPN_HunterShotGun_Entity,0,4 --play-input 10~.;2~F;68~.;150~R"
  "safehouse_prompt||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-start -77.5,11.156,57.922,0 --play-input 30~."
  "pad_safehouse_prompt||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-start -77.5,11.156,57.922,0 --play-input 30~pad:on"
  "safehouse_prompt_push||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-start -62.25,9.2,57.924,-90 --play-input 60~."
  "safehouse_locked_message||--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -44.7,-11.08,57.932,180 --play-input 30~.;2~E;12~."
  "subway_zombie_close||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.284,1.427,55.6,45 --play-input 110~.;10~.~0,3"
  "zombie_death_fall||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,6.5,55.5,270 --local-second 4 --play-zpaf 0x100032,400,6,6,2.4,1,1 --play-input 10~.;20~.~0,2;150~."
  "zombie_death_down||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,6.5,55.5,270 --local-second 4 --play-zpaf 0x100032,400,6,6,2.4,1,1 --play-input 10~.;20~.~0,2;450~."
  "subway_domino||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,3.3,55.5,270 --local-second 4 --play-zplace Roaming_01,4.45,1.0,55.5,100 --play-input 122~.;5~LMB;45~."
  "zombie_ragdoll_mid||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,9,55.5,270 --local-second 4 --play-zpaf 0x100032,400,6,6,6,1,1 --play-input 10~.;20~.~0,2;350~."
  "zombie_ragdoll_rest||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,9,55.5,270 --local-second 4 --play-zpaf 0x100032,400,6,6,6,1,1 --play-input 10~.;20~.~0,2;370~.;20~.~0,10;180~."
  "corpse_push_mid||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -0.57,6.5,55.5,270 --play-input 150~.;72~W;12~.~0,20"
  "prop_cone_pushed||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -0.50,6.2,55.5,270 --play-input 30~.;90~W;30~."
  # A zombie killed in the front swamp's water: the floating zone's splash as its ragdoll's hips
  # enter (3.55 s), at 3.9 s (docs/gameplay/water.md 2)
  "water_corpse_splash|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontSwamptoFrontGates --play --play-start -126,-28,-5,270 --play-zplace Template(\$95D)_7,-124,-36,-7.6,90 --play-zpaf 0x100032,400,6,6,2,1,1 --play-input 235~. --play-camera -123.5,-31.5,-5.6,265,-25"
  # The player in 1.2 m of swamp water at 4 s: the bag held over the head (behaviour 0x58), its
  # ripple; and a BRQ water curtain's water on the lens at 1.33 s (docs/gameplay/water.md 4)
  "water_player_bag|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontSwamptoFrontGates --play --play-torch-full --play-start -126,-28,-5,270 --play-input 240~."
  "water_lens|ZD_HIDE_GAME_HUD=1|--wog MBukPaBRQ_TopoDAYNIGHT --play --play-torch-full --play-start -3.44,44.65,-7.5,0 --play-input 80~."
  # The same zombie's blood under the water (VFX_Zombies_BloodUnderWater, made at its death at
  # 2.02 s): the red puddle around the floating body at 10 s, gone at 20 s (docs/gameplay/water.md 5)
  "water_corpse_blood|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontSwamptoFrontGates --play --play-start -126,-28,-5,270 --play-zplace Template(\$95D)_7,-124,-36,-7.6,90 --play-zpaf 0x100032,400,6,6,2,1,1 --play-input 600~. --play-camera -123.9,-33.0,-4.9,268,-35"
  "water_corpse_blood_after|ZD_HIDE_GAME_HUD=1|--wog M04M05_FrontSwamptoFrontGates --play --play-start -126,-28,-5,270 --play-zplace Template(\$95D)_7,-124,-36,-7.6,90 --play-zpaf 0x100032,400,6,6,2,1,1 --play-input 1200~. --play-camera -123.9,-33.0,-4.9,268,-35"
  # the hanged man with his rope on his neck (the rope's object and bottom bone follow the neck after
  # the physics, 0x100867A0), at 5 s: fully ragdolled since the 0x3E (3.08 s), his object follows
  # the hips with the gravity off (0x1027FB50's +0x282)
  "subway_hanged_rope||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -38.4,-28.2,63.95,180 --play-input 300~.;1~.~0,-90;29~."
  # the supermarket basement's litter hanging by the generator room: the data's (known-bugs.md #104)
  "supermarket_basement_litter||--wog M02_SupermarketEXTtoSupermarketIN --play --play-torch-full --play-start 173.6,169.6,-2.6,175 --play-input 30~."
  # the supermarket's strip curtain and the freezer's carcasses swinging after the player walked
  # through and into them (bone-linked MOTION bodies posing their skinned meshes; the carcasses
  # hang from their hooks' keyframed bodies by the joints other objects' files name, 0x7C2DA0)
  "strip_curtain_swing||--wog M08_SupermarketEXTtoSupermarketIN --play --play-torch-full --play-start 184.663,179.654,2.179,15.4 --play-input 30~.;90~W;5~. --play-camera 183.9,179.45,3.9,15.4,-5"
  "freezer_carcass_swing||--wog M08_SupermarketEXTtoSupermarketIN --play --play-torch-full --play-start 203.418,187.850,2.180,121.5 --play-input 30~.;90~W;10~. --play-camera 203.9,187.0,4.0,121.5,0"
  # the freezer's flickering spot (LGT_OMNI_9($E0), a rabbids::SynchronizedBlink's light) at a dip of its
  # curve: its multiplier 1.15 of the .lig's 1.8 (docs/formats/lighting.md, The light modifier)
  "freezer_light_flicker||--wog M08_SupermarketEXTtoSupermarketIN --play --play-torch-full --play-start 203.418,187.850,2.180,121.5 --play-input 48~."
  "zombie_finish_blow||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,3.3,55.5,270 --local-second 4 --play-give WPN_BaseballBat_Entity --play-zpaf 0x100032,95,6,6,3,2.5,3 --play-input 440~.;90~W;5~.;40~LMB;35~."
  "zombie_half_head||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,3.3,55.5,270 --local-second 4 --play-give WPN_BaseballBat_Entity --play-input 60~.;40~RMB;2~RMB+LMB;98~RMB;80~."
  "zombie_head_off||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,5.0,55.5,270 --local-second 4 --play-zpaf 0x100032,400,6,6,2.4,1,1 --play-input 10~.;20~.~0,2;130~."
  "zombie_wounds||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,9,55.5,270 --local-second 8 --play-zpaf 0x100032,65,6,6,3,2.5,5 --play-input 790~.;200~W;10~.~0,1"
  "zombie_in_splatter||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,3.3,55.5,270 --local-second 4 --play-give WPN_BaseballBat_Entity --play-input 60~.;40~RMB;2~RMB+LMB;40~RMB;30~W+RMB;20~RMB~0,6"
  "bat_blood_on_cam||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,3.3,55.5,270 --local-second 4 --play-give WPN_BaseballBat_Entity --play-input 60~.;40~RMB;2~RMB+LMB;98~RMB"
  "bat_blood_on_cam_move||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,3.3,55.5,270 --local-second 4 --play-give WPN_BaseballBat_Entity --play-input 60~.;40~RMB;2~RMB+LMB;40~RMB;35~S+RMB;23~RMB"
  "bat_blood_on_cam_turn||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,3.3,55.5,270 --local-second 4 --play-give WPN_BaseballBat_Entity --play-input 60~.;40~RMB;2~RMB+LMB;40~RMB;25~RMB~60,0;33~RMB"
  "spit_on_cam_move||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-paf 0x10001,15,1 --play-input 65~.;35~S;20~."
  "spit_on_cam_turn||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-paf 0x10001,15,1 --play-input 65~.;30~.~60,0;25~."
  "subway_grab||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.99,5,55.5,-90 --play-input 540~."
  "subway_shove||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 2.62,5.89,55.6,-70 --play-give WPN_BaseballBat_Entity --play-input 30~.;5~LMB;90~.;70~S;20~."
  "subway_zombie_puffs||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 6.5,-1.5,55.5,124 --play-input 115~.;10~.~0,8"
  "bat_concrete_mark||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-start -83.7,-4.9,57.93,185 --play-give WPN_BaseballBat_Entity --play-input 60~.;40~RMB;2~RMB+LMB;40~RMB;20~.~8,-4;20~."
  "hud_health_hit||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-paf 0x1008001,20,1 --play-input 90~."
  "subway_vault||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -10.5,-1.5,55.5,0 --play-omniscient Roaming_00 --play-input 590~."
  "subway_door_bash||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -11.0,-14.278,60.92,180 --play-omniscient Roaming_00 --play-input 1979~."
  # the Safe House door's front slot nailed (its planks' second visual rendered, gpe/doors.md 11.1)
  "safehouse_barricade_nail||--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -44.7,-11.08,57.932,180 --play-give-item 511,1 --play-give-item 519,1 --play-input 60~.;6~Q;60~."
  # the mashing's screen during a barricade's removal (FIRe's player 1: the bar, TAP, Q Close; the pointer over its area)
  "safehouse_barricade_mashing||--wog M01M02_SafeHouseRoomSASS --play --play-torch-full --play-start -47.6,-11.08,57.932,0 --play-give-item 511,1 --play-input 60~.;6~Q;150~.;2~pointer=0.50,0.47~2,1;1~LMB~pointer=0.514,0.482;3~pointer=0.514,0.482;1~LMB~pointer=0.514,0.482;3~pointer=0.514,0.482;1~LMB~pointer=0.514,0.482;3~pointer=0.514,0.482;1~LMB~pointer=0.514,0.482;3~pointer=0.514,0.482;2~pointer=0.52,0.49~2,1"
  # a bar across the subway's GPE_Door_MetalClassicBlue (lock type 6) with its brackets (type 0), placed by the locks'
  # update (0x1016C0C0) at the door's position plus m_Visual.m_Position, the door's sight (gpe/doors.md 11.1)
  "subway_door_bar||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 0.9,14.6,55.46,-90 --play-input 30~."
  # The pad's notebook (HUD_DRC_APPLICATION): the page shading and the flip's shadow are gradient fills
  # (docs/formats/fire.md 8.9), drawn from the ramp textures the host makes of their stops
  "fire_gradients|ZD_FIRE=HUD_DRC_APPLICATION ZD_FIRE_RUN=frames~2;event~setInitalizeEvent~0,0;event~addNotebookPagesEvent~start;event~displayNotebookEvent~1;frames~10|--map /SafeHouse_Room/MAP_Topo/ --camera -58.5,8.5,59.7,98,7"
  # the notebook's page turn with its script mask (MovieClip.setMask: pages.note_mask masks pages.flip, formats/fire.md 8.5):
  # the book with its pages, a turn begun by the pointer's place (UpdateNotebookEvent) and autoflip run twice (the
  # first prepares the pages, the second starts the turn)
  "fire_notebook_flip|ZD_FIRE=HUD_DRC_APPLICATION ZD_FIRE_RUN=frames~2;event~setInitalizeEvent~0,0;event~displayNotebookEvent~1;event~addNotebookPagesEvent~start;event~addNotebookPagesEvent~'';event~addNotebookPagesEvent~news_0;event~addNotebookPagesEvent~'';event~addNotebookPagesEvent~end;event~setSummaryEntriesEvent~'',NEWSPAPERS,'','','','';event~UpdateNotebookEvent~-100.00,-192.00;frames~5;call~mc_notebook.autoflip;call~mc_notebook.autoflip;frames~4|--map /SafeHouse_Room/MAP_Topo/ --camera -58.5,8.5,59.7,98,7"
  "fire_battery|ZD_FIRE=HUD ZD_FIRE_RUN=frames~2;event~setInitalizeEvent~0,0;event~displayBatteryEvent~1,2;event~setBatteryEvent~0.70000;frames~2|--map /SafeHouse_Room/MAP_Topo/ --camera -58.5,8.5,59.7,98,7"
  "subway_zombie_putrefaction||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 3.284,1.427,55.6,45 --play-matanim zombie,0xB,1,1 --play-input 170~.;10~.~0,3"
  "zombie_ladder_mid|ZD_DEBUG_VIEW=3|--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -38.48,-35.52,65.1,0 --play-zplace Roaming_00,-38.48,-35.52,61.0,0 --play-zevolved Roaming_00 --play-omniscient Roaming_00 --play-input 400~. --play-camera -35,-38,63,144,8"
  "bat_blood||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-give WPN_BaseballBat_Entity --play-matanim weapon,0xE,1,0.5 --play-input 60~.;150~RMB"
  "bat_arms_blood||--wog M01M02_SafeHouseRoomSASS --play --play-generator --play-torch-full --play-give WPN_BaseballBat_Entity --play-matanim arms,0xE,1,0.5 --play-matanim weapon,0xE,1,0.5 --play-input 60~.;150~RMB"
  "zombie_hair_explosive||--wog M15_PalacetoPalaceSAS1 --play --play-torch-full --play-input 40~. --fov 50 --play-camera -297.8033,79.754,7.29,-121.416,0"
  "zombie_hair_nurse||--wog M15_PalacetoPalaceSAS1 --play --play-torch-full --play-input 40~. --fov 50 --play-camera -303.5233,108.069,11.03,-5.454,0"
  "zombie_visor_armored||--wog M06_PalacetoPalaceSAS1 --play --play-torch-full --play-start -300.54,51.6,6.0,90 --play-input 40~. --fov 50 --play-camera -284.9152,25.522,7.45,82.609,0"
  "zombie_hair_band||--wog M06_PalacetoPalaceSAS1 --play --play-torch-full --play-start -300.54,51.6,6.0,90 --play-input 40~. --fov 55 --play-camera -302.6343,28.8657,7.4,-135,0"
  "zombie_floating_head||--wog M06_PalacetoPalaceSAS1 --play --play-torch-full --play-start -300.54,51.6,6.0,90 --play-input 40~. --fov 55 --play-camera -296.1289,35.3711,7.4,-135,0"
  "door_lockpick_view||--wog M04M05_FrontGatestoFrontGatesSASshelter --play --play-teleport 0.5,-31.3,7.5,-0.13,103 --play-give-item 504,1 --play-input 60~.;6~E;40~.;30~LMB~pointer=0.5763,0.555"
  "door_keypad_view||--wog M02_SupermarketEXTtoSupermarketSAS1 --play --play-teleport 0.5,-160.2,94.7,0,0 --play-input 60~.;6~E;80~."
  # Authored float curves, world RDP links and the eyelid vignette during the Nightmare chute.
  "cinematic_capture_blur||--wog M13_ChurchCatacombstoChurchCircus --play --play-event CineEVT_RTC_CBrkLnChurch_MeetChavs --play-input 750~."
  "cinematic_blink_closed||--wog M00_Nightmare --play --play-opening --play-teleport 7,-2.81,-25.82,0.7,180 --play-input 580~."
  "cinematic_blink_open||--wog M00_Nightmare --play --play-opening --play-teleport 7,-2.81,-25.82,0.7,180 --play-input 635~."
  # The eyelid's post: remanence (the picture mixed with the accumulation of the frames before it: --play-history renders
  # the last 30 frames as the window would) and the vignette cross-fading from Eye.rdp's texture to the world's, half way
  # through Eye.rdp's second of fade-out (docs/formats/postprocess.md, Remanence; tools/check_eye_post.py)
  "eye_remanence||--wog M00_Nightmare --play --play-opening --play-teleport 7,-2.81,-25.82,0.7,180 --play-input 700~. --play-history 30"
  "eye_vignette_crossfade||--wog M00_Nightmare --play --play-opening --play-teleport 7,-2.81,-25.82,0.7,180 --play-input 894~. --play-history 30"
  "flow_area_cinematic_mid||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-start -34.17,-50.4,60.9,270 --play-input 30~.;2~E;148~."
  "flow_arrival_supermarket||--wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start -34.17,-50.4,60.9,270 --play-input 30~.;2~E;240~.;2~Enter;60~."
  # the Palace kitchen's back door opened on the storage room its open streamed in (M06_PalaceSASStoPalace)
  "streaming_palace_room||--wog M06_PalacetoPalaceSAS1 --play --play-torch-full --play-start -238.97,105.5,3.0,90 --play-input 30~.;2~E;150~."
  # the Church Sewer's plank from the top of its ladder (user report 2026-11-14): lit smoothly by the shadowed spots, the screen-UV jitter (known-bugs.md 259)
  "church_plank_spot_shadow|ZD_HIDE_GAME_HUD=1|--wog M14_ChurchSewerSASStoChurchSewer --play --play-torch-full --play-start 90.44,-3.64,-9.10,0 --play-input 60~. --play-camera 90.44,-3.64,-7.5,0,-42"
)

# name | tool and arguments (the data directory is added after the tool, or after
# `ZOMBI --headless`, the game's headless mode)
TEXTS=(
  "bunker_final_presentation|check_final_presentation.py"
  "object_scale|check_object_scale.py"
  "zombie_difficulty|check_zombie_difficulty.py"
  # BunnyActor's field map (docs/gameplay/zombie_actor_fields.md): the reset's every clear (--zreset), a dead zombie destroyed when
  # its object stops applying (vt+0xBC), the data's own scripted phase on the infected former survivor
  "zombie_actor_fields|check_zombie_actor_fields.py"
  # The infected former survivor's zombie active: the data's own scripted phase and its name tag (the HUD's gamerTagAdderEvent)
  "infected_survivor|check_infected_survivor.py"
  "zombie_kit_families|check_zombie_kit_families.py"
  "zombie_chase_voice|check_chase_voice.py"
  "enemy_weapon_level|check_weapon_level_switch.py"
  "credits_campaign|check_credits.py"
  "ending_campaign|check_ending.py"
  "fatal_fall|check_fatal_fall.py"
  # the U-turn (V, behaviour 0x2F): 180 degrees at Uturn.crv's speed, once per press, refused by an interaction
  "player_uturn|check_uturn.py"
  # The aim assist of the look input (0x100EFA70, firearms.md 7.4): the strafe tracking with the keys, the pad's slow-down and
  # snap, the mouse untouched
  "aim_assist|check_aim_assist.py"
  # the crosshair's red frames for a hostile target under the weapon's aim ray (0x10052220 -> 0x10052C60, fire.md 7.5)
  "crosshair_hostile|check_crosshair_hostile.py"
  # the shelters' rugs (rabbids::SFX_MaterialSetup, 0x1011ECE0) are applied by the shelter cinematic's script tracks
  # (CineEVT_RTC_BuckFG_Shelter 28, 29, 31, 32: OT-0121)
  "shelter_rugs|check_shelter_rugs.py"
  # the minimap's icons against the plan in a fast turn (minimap.md 4.2, deviations T363): the DLL places them through the view's block as
  # the frame found it, the exe's render thread draws the plan from that same block while the pass runs, so the icons sit on the drawn plan
  "minimap_lag|check_minimap_lag.py"
  # the pad look's snap vector (0x102B2750, AimingHelper::snapVector) and the views' CAM_View3Dto2D / CAM_View2Dto3D against the
  # DLL's and the exe's own code under Unicorn (tools/aim_snap_golden.py): 3,900 cases, the projections within a few ulps
  "aim_snap|ZOMBI --headless --check-aim-snap tools/aim_snap_golden.txt"
  "pad_assist_aim|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,7.3,55.5,270 --give WPN_HandGunBrowningMP_Entity --zplace Roaming_00,3.99,5,55.5,270 --zapply Roaming_00 --input 50~pad:on;60~pad:lt=255;10~pad:lt=255~pad:rx=12000;40~pad:lt=255 --every 5 --assist"
  "pad_assist_strafe|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,7.3,55.5,270 --zplace Roaming_00,3.99,5,55.5,270 --zapply Roaming_00 --input 50~.;60~D --every 5 --assist"
  # the hit marks (HIT_DIR.obj copies), the vomit screen's flag and the landing's camera shake
  "player_hit_feedback|check_hit_feedback.py"
  # the arms' idle variation (Weapon_Wait 39 -> 65 after 10 to 20 s)
  "player_idle_variation|check_idle_variation.py"
  "nightmare_death|check_nightmare_death.py"
  # A Survival game over by a zombie's lethal grab: the slot reads "You are dead", not "Game completed" (0x101BFB60(1))
  "survival_death_slot|check_survival_death.py"
  # The front-end return resets the game manager's HUD (0x1019F7F0 -> 0x1012DAD0): its events in the DLL's order
  "hud_reset|check_hud_reset.py"
  # Every lock of a door that can't be opened is tried: its prompt, E's message and the rattle (card locks, hacks)
  "door_tries|check_door_tries.py"
  # One attacker at a time: no other zombie's punch lands in a grab (0x100B3160 -> 0x100DCF70)
  "grab_exclusive|check_grab_exclusive.py"
  "nightmare_death_route|ZOMBI --headless --wog M00_Nightmare --opening --paf 0x1008001,1000,4 --paf-count 1 --input 3000~. --flow --seq --videos --inventory --hud --sound --every 300"
  "circus_campaign|check_circus.py"
  "fauna_ambient|check_fauna.py"
  # A restored sequencer's bypass (0x10248CA0 -> 0x1024E330) switches the placed objects: the Gas Station's quest fuel and windows
  "sequencer_bypass|check_sequencer_bypass.py"
  "event_execs|check_event_execs.py"
  # Exec_SendPaf (M15's SEQ_OnFire napalm, M04-M05's helicopter fire), Test_EnterDoorPicking (the bunker vault's
  # lockpick spawns the vent crawler) and Test_LockPickUnlockLevel (never true)
  # RNM lightmaps (OT-0132): the cache's ten USE_RNM pixel shaders run on the CPU against the Metal function, and the data census
  "rnm_lightmap|check_rnm_lightmap.py"
  "front_gates_fire|check_front_gates_fire.py"
  "vault_vent_crawler|check_vault_vent.py"
  # the script methods the data names that were registered late (docs/gameplay/flow/scripts.md 2)
  "script_methods|check_script_methods.py"
  # M14's confiscation puts the arms' unarmed actions back (the kit merge without a weapon,
  # 0x10074960 / 0x100DF670), and the arena pistol's kit and depth range (inventory.md 13)
  "circus_arms|check_circus_arms.py"
  # the first-person hand IK (0x10077BB0): it runs for the guns, never for the bat, and the hand lands on the target
  "hand_ik|check_hand_ik.py"
  "circus_button_presentation|check_circus_presentation.py"
  "circus_drop_rooms|check_circus_drop.py"
  "circus_cage_sound|ZOMBI --headless --wog M14_ChurchCircustoChurchCatacombs --start 113.178,12.096,-0.6,270 --input 900~. --sound-watch GPE_Cage01_lp.set --seq --every 60"
  # an object's render-parameter volume leaves the composite's list when its object stops applying (the arena's three
  # volumes, switched off and on by the stage lights' sequencers; docs/formats/postprocess.md, Per view)
  "render_volumes|check_render_volumes.py"
  "safehouse_wire_sparks|ZOMBI --headless --wog M09_SafeHouseRoomSASS --start -64.493,-3.892,57.914,37.5 --input 240~. --particles Spark_Blue_Light_AI --sound --every 10"
  "survivor_look|check_survivor_look.py"
  "survivor_sequence|check_survivor_sequence.py"
  "new_game_survivor|check_new_game_survivor.py"
  # The first-person arms' skin colour from the DNA for survivors 1 to 9 (0x1027A0C0), the soldier's
  # arms included (known-bugs.md #135)
  "survivor_arms|check_survivor_arms.py"
  # The death screen's recap, the rebirth, the previous survivor's zombie and loot, Survival
  # (docs/gameplay/flow/death.md); the zombies' outfit materials and tints (zombies.md 7.7)
  "death_rebirth|check_death.py"
  "save_weapons|check_save_weapons.py"
  "mounted_weapon_hits|check_mounted_weapon.py"
  "subway_keycard|check_subway_keycard.py"
  "player_equip_aim|check_equip_aim.py"
  "raise_aim|check_raise_aim.py"
  # What the shipped data names against what the gamecode registers and the engine reads: trigger methods and
  # bindings, AI classes, modifier header bits, animation features, per-joint weights, the checkpoints
  # (docs/formats/census.md)
  "data_census|check_data_census.py"
  "abi_null_slots|check_abi_null_slots.py"
  # What the player / GamePad / UI paths mirrored without a shipped user count: the scanner's message with m_messageLdType 1,
  # the move/look/view calibration curves, the power-up items, the scanner's loot sequence (type 0xB: the online
  # message only) and the controller's masked menu actions (docs/open-traces/a-player-ui.md)
  "player_ui_census|check_player_ui.py"
  # The GamePad tutorials' states the inventory writes (docs/gameplay/flow/tutorials.md 3): the inventory's open, a drag
  # onto a slot and the badge's loot, pick-up and TV tutorials
  "drc_tutorials|check_drc_tutorials.py"
  # The shot's release latch (0x100DD0E0): behaviour 0x21 once per gun shot's signal-6012 window with the stick forward
  "shot_release|check_shot_release.py"
  # T in the held scope closes it and leaves the aim running while RMB is held (0x100F3241, 0x100DC4B0), nothing suspends it
  "scope_switch|check_scope_switch.py"
  # rabbids::AI_Mover on its real objects, one run for each of the data's seven combinations (reach type, cycles,
  # continuous rotation, automatic start): the DLL's update, legs, waits and tests (docs/gpe/mover.md)
  "movers|check_movers.py"
  "save_records|check_save_records.py"
  "molotov_held|check_molotov_held.py"
  "particle_follow|zd_dump --check-particle-follow"
  # The spawn's .pam fields (marker-sweep M011): PARFlags 0x40000, speed type 0xF, a mesh emitter's Euler angles,
  # orientation 0x10, PARFlags 0x8000 / 0x20000 (docs/formats/vfx.md)
  "particle_spawn|zd_dump --check-particle-spawn"
  # Small engine-side facts traced from the exe that need no level (docs/open-traces/a-physics-world.md, Round 3): the
  # DialogSDK's language table (0x6A1A60), the lazy snapping of the collision normals (0x7BA650); OBJ_PosSetCut's DYN
  # flag 8 on the zombies of the Safe House (0x6D0730)
  "world_natives|zd_dump --check-world-natives"
  "dyn_cut|check_dyn_cut.py"
  "save_stream|zd_dump --check-save-stream"
  # the logging layer (Gear/Logging): the coded line's format, logCoded's output, the switch table's shape
  "log_format|zd_dump --check-log-format"
  # the assert layer (Gear/Logging/Assert.h, Sink.h, FatalBox.h): the exe's text (0x580DB0), the dispatcher and its handler
  # rules (0x555240, 0x5552A0), the sink list, a failed assert's end in a child process (abort offline, box and trap
  # windowed), the windowed uncaught exception's box, and the start-up error texts (Host/App/StartupError.h)
  "assert_format|zd_dump --check-assert"
  # the log layer's sinks (Gear/Logging/LogSink.h, Module.h, LogFile.h): the record list and its order, the console sink's
  # rule for the windowed game, ZD_LOG's per-module levels, the file sink (stamp, rotation, the fatal box's and a failed
  # assert's text), each run of the switches in a child process; every file is in a temporary folder
  "log_sinks|zd_dump --check-log-sinks"
  # the render thread's primitives (Gear/Thread/: Event, RecursiveMutex, Thread) and its hand-over protocol on them
  # (docs/after-finishing/render-thread.md 1.2 to 1.6): two threads pass 10,000 frames through a Start and a Finish event
  # under the device mutex, in order, with no lost wake-up and no deadlock at the stop
  "thread_handover|zd_dump --check-thread"
  # the co-op transport (Host/Network, docs/after-finishing/coop.md 5.4 and 5.7): zd_net_test's self-check, two processes over
  # loopback UDP on a free port (the handshake, states and reliable events both ways), a host refusing a wrong protocol
  # version and wrong game data, and the simulated link (latency, jitter, loss, duplication from a seed) in two real
  # processes run twice with the same drops both times; needs no game data and no engine build (zd_net_test is built on
  # its own into out/net-build when the build has none)
  "net_transport|check_net_transport.py"
  # the co-op spike (docs/after-finishing/coop.md 12, step C3): a headless host and a headless guest, each with its own
  # save and config folders, over loopback UDP in real time in the Safe House subway: the guest's pose reaches the host,
  # which makes a body for it (slot 1) and places it; the host's roaming zombie reaches the guest, matched to its own
  # copy, shown 100 ms in the past between two states, its own brain off (the lines with " ms" are not compared)
  "coop_spike|check_coop_spike.py"
  # co-op joining from a save (docs/after-finishing/coop.md 12, step C4): a host that continues a Safe House save and a guest
  # that joins with only its address: the save's bytes reach the guest's slot 2 (its own slots untouched), it continues the
  # host's campaign as a new random survivor, its bed saves its own player block in a file named by the host and the next
  # session gives that survivor back; a guest leaves and another joins the running host; the host ends and the guest is told
  "coop_join|check_coop_join.py"
  # co-op, the host's world on the guest (docs/after-finishing/coop.md 12, step C5): the guest shoves a zombie of the host's
  # (the zombie_shove start): its paf is not applied on the guest but sent to the host, which delivers it as a hit of the
  # guest's body; the zombie reacts on the host and the guest shows that (grows with C5's parts)
  "coop_world|check_coop_world.py"
  # the render thread against its oracle (docs/after-finishing/render-thread.md 4.2): the threaded mode's frames equal the inline
  # mode's bit for bit, in the front end's menu, a Safe House play session with the pause menu, the Front Gates' mounted weapon
  # fired (particles, trails, lights) and the Nightmare's start from its level commit on; and the stopwatch: the same frames with the draw in line, inline and on the thread
  # (printed in milliseconds, which the comparison drops, not asserted)
  "render_thread_inline_eq|check_render_thread.py"
  "render_thread_stopwatch|check_render_thread_stopwatch.py"
  # the windowed game's boot failures: the exe's "Startup error" box (0x45BED0), then exit status 1 (ours; the exe runs on)
  "startup_error|check_startup_error.py"
  # the exe's launch options (Host/App/ExeOptions.h): 0x5FEA10's parser over the options of docs/formats/engine_options.md,
  # its prefix rules and off-by-ones, the aliases (ZD_REGION, ZD_EXE_FLAGS, ZD_NO_SOUND) and the command line's split
  "exe_options|zd_dump --check-exe-options"
  # the window's start state (Host/App/DisplayStart.h): the global profile read before the window as 0x6D81B0 reads it (no
  # file: full screen, a record's saved mode, the scan's rules), and the plain launch following it. No window is opened;
  # tools/check_window_start.py is the manual check that opens one
  "display_start|zd_dump --check-display-start"
  # the options on the real program's command line reach what reads them: /Region:JP the gamecode's Test_IsJapanVersion,
  # /RagdollMaxCount the ragdoll slots, the aliases and their order, the windowed boot's Info line of ignored options
  "exe_options_launch|check_exe_options.py"
  # the shader start-up check (Host/Render/ShaderManifest.h, wave 8d): the manifest's reader and the comparison of libraries with their
  # recorded hashes, on files it makes in a temporary folder (a changed one, a missing one, no manifest, a manifest it cannot read)
  "shader_manifest|zd_dump --check-shader-manifest"
  # the manifest the build wrote against the libraries beside it (hashed here), and what the program does with it: "Initializing
  # shaders...", the summary, /shaderlog:2's line for each entry point, a copy of the app with a library changed, missing, or no manifest
  "shader_manifest_launch|check_shader_manifest.py"
  # the kit worlds' objects (MAP_kit's 23 worlds, 563 objects) and the 27 of them that the 7,324 triggers and the SCR files name
  # (tools/data_census.py kit; marker-sweep M030, OT-0046, OT-0048, OT-0170): the lookups that need a live kit object
  "kit_census|check_kit_census.py"
  # AIFunctionsMapping.txt against the compiled function table (LyN/AiNative/Engine.h, 0x6DB3D0): [AI]WAR9006, the reader's
  # rules, the install's own file when it is beside the Data folder
  "functions_mapping|zd_dump --check-functions-mapping"
  "zombie_outfit_materials|check_zombie_outfits.py"
  # the material layer classes the engine used not to decode (docs/formats/material.md): every .mta reads to its
  # last layer, the five classes' fields, and what binds them (OT-0144)
  "material_classes|check_material_classes.py"
  # forward draws read the smog buffer (OT-0131): the PC cache's USE_SMOG pixel shaders of basic.fx and SfxMat.fx against
  # their twins and against rabbids/smog.hlsli's applySmog
  "forward_smog|check_forward_smog.py"
  # CastShadowOnly (OT-1211): the nursery's invisible nurse parts in a spot light's shadow map, and in no colour pass
  "cast_shadow_only|check_cast_shadow_only.py"
  # the spot shadow filter's jitter is the screen UV (known-bugs.md 259): the Church Sewer's plank has a smooth gradient
  "spot_shadow_banding|check_spot_shadow_banding.py"
  # The wake-up after the rebirth film, the cinematic survivor, the survivor's introduction and
  # the bug-out bag cinematic (death.md 3, 5, 6)
  "rebirth_wake|check_rebirth_wake.py"
  "door_attachments|check_door_attachments.py"
  # An opened Safe House door after the subway exit to M02, a death there and the rebirth: open once, not
  # twice (the world reinit's initial transform, docs/gpe/doors.md 11.4)
  "door_rebirth|check_door_rebirth.py"
  # The Nursery's hack door (M12: scan, 5 s and the lock's 90 s while the horde comes) through mission 13, the Gas
  # Station's airlock and the streaming into REVISIT_NIGHT_NurserySAS1toNursery, then through a bed's save and a
  # fresh process: the lock's release bit is in map 3's record and the door is unlocked, E opens it (doors.md 11.8)
  "door_revisit|check_door_revisit.py"
  # The window's asynchronous loads (the commit's 5 ms slices with the frames' object passes between them): a door
  # not yet initialised isn't applied, so its first update doesn't save the locks' default state over its record
  # (the Revisit Nursery's doors locked again, the digicodes drawn again; doors.md 11.8)
  "door_async_load|check_door_async_load.py"
  # A sequencer saved by its sequences (the usual SEQSAV_*: its own m_Save off) keeps `complete` clear and its details'
  # bits, so a restore runs the saved sequences' own m_Skip: the Circus arena stays shut in the Church's mission-14
  # states (no Prepper "bag" talk, no waves), and tools/save_repair.py turns the old builds' `complete` records back
  # into the DLL's form (saves.md, Sequencer records)
  "sequencer_save|check_sequencer_save.py"
  # M02's shutter to the subway opened by its sequence and slid under (doors.md 8.4)
  "safehouse_shutter_slide|check_shutter_slide.py"
  # John Doe kept wedged through M01's wake-up (the NPCs' lock stops his steering's DYN, 0x1027FB50)
  "john_doe_wedged|check_john_doe.py"
  # The beds by E (flow/saves.md 1.1): the Safe House's after the survivor kit's zone, its save continued,
  # refused with a zombie in its zone, the Front Gates shelter's twice with its sound, the bunker hub's and
  # the Gas Station's
  "bed_sleep|check_bed.py"
  # The user's Front Gates shelter save (references/user-saves-20261016, copied at run time):
  # continued, its wake-up without the player's puppet in the cinematic's view, quit during the
  # Prepper's line (no radio static in the menu, the save unchanged), continued again (the wake-up
  # again: the cinematic survivor's custom bit back at the load's reinit)
  "wake_resume|check_wake_resume.py"
  # The sounds across a bed's wake-up, from the Safe House bed and a shelter's, slept and continued: the get-up (0x23)
  # leaves the player in the air (feet sphere off, no ground report), so its end plays one landing (item 5, 0x100DB340)
  # 50 frames before the control returns, and none before or after it (known-bugs.md #243; retail plays it, confirmed by the user 2026-11-12, OT-1198)
  "wake_landing|check_wake_landing.py"
  # Esc closes an open backpack instead of pausing (the GamePad manager's gate 0x102AA5C0, 0x1019EFF0)
  "ui_pause_backpack_gate|check_pause_gate.py"
  # The retail game's own developer features behind ZD_DEBUG and its per-feature variables (docs/debug_features.md): off
  # changes nothing; on, the developer menus (F10, the Cheat page's God Mode), the cheats (god, buddha, ammo), the map
  # launcher's row and level list, the enemy-count display and the exe's /RagdollMaxCount switch work
  "debug_features|check_debug_features.py"
  # The developer console (ZD_CONSOLE, docs/after-finishing/dev-console.md, T381 to T383): off changes nothing; on, the Cheat
  # and Debug pages' rows by name (god keeps the player alive under a lethal paf, buddha, ammo, xp, display enemycount),
  # the ` key and typed words, the keys not reaching the game while it is open, teleport and give
  "dev_console|check_console.py"
  # The zombies' items' drop (loot.md 6.1): a bed save's seen types, the save continued in the Palace (its
  # spawners' m_ItemPolicy 0): seven zombies register, five seconds on the ammunition's need deals 101s
  "zombie_items_drop|check_items_drop.py"
  # The resources manager's save (loot.md 8): a bed save's deal restored by a continue in the supermarket
  # and handed out there; a known Magnum held nowhere dealt as a lost weapon to area 1 at a death
  "ressources_save|check_ressources.py"
  # the C runtime's rand() the DLL shares with the exe (Gear/Math/Random.h, T335): the engine's draws start after the
  # post chain's 0x24C2 table words, recomputed independently
  "crt_rand|check_crt_rand.py"
  # the AI manager's init runs the AI director's start: the seeded generator reseeded with MTH_IntRand(0, 100000)
  "ai_director|check_ai_director.py"
  # rabbids::Section_LD (OT-1207): a level-design section picks a path by the AI director's dataset id and switches
  # its objects and a random share of its lists on: the Revisit supermarket's sections, the Gas Station's (map type 1), the
  # Circus's (a trigger) and the story worlds' (no ids, or Choice 2: nothing chosen), the draws replayed from the printed
  # generator state
  "section_ld|check_section_ld.py"
  # The mission items a death loses (death.md 4.1): kept in a lost record at the death, saved, their bag laid there
  # after the rebirth with the generic objective added, taken back: the record found, the objective done
  "inventory_lost_items|check_lost_items.py"
  # The notebook (docs/gameplay/notebook.md): a newspaper picked up (its page 14 and loot log line), the bed's
  # save holding it, the save continued and the notebook opened on it: the summary, the page turned, its popup
  "notebook_newspaper|check_notebook.py"
  # The game manual (docs/gameplay/game_manual.md): its book's 32 pages and summary, a section opened, a
  # page turned, R back to the summary, the last section opened
  "game_manual_book|check_game_manual.py"
  # The identity card (docs/gameplay/character_id.md): after a death and the next survivor, the card's
  # identity as the rebirth log's, survivor 2, the best score the first survivor's (its pad's 100), and the
  # time survived counting
  "character_id_card|check_character_id.py"
  # The mission recap (docs/gameplay/mission_recap.md): a bed save continued with GET PREPARED active, its item,
  # its objectives' lines and its description
  "mission_recap_missions|check_mission_recap.py"
  # The mission restore at Continue (0x102E7600, docs/gameplay/flow/scripts.md 5, Saving): a saved active
  # objective is activated again, so the mission's and the objective's banners are queued as an activation's
  "mission_restore_banners|check_mission_restore.py"
  # The STR store's timed entries (0x517C30 / 0x4AAF70), the number STR_DisplayViewport_W returns and
  # STR_InsText_W (Exec_DisplayText, docs/gameplay/flow/scripts.md 3)
  "str_timed|zd_dump --check-str-timed"
  # the view list sort against the exe's own (0x4A6BA0, run under Unicorn): 172 key sets, ties included
  "render_sort|zd_dump --check-render-sort tools/render_sort_golden.txt"
  # a sector's item array (K3D/SectorItems.h) against the exe's own (the add 0x4A1CC0, the removal 0x4A2100 and the
  # repositioning 0x4A25C0 under Unicorn): 300 operation sequences with many equal distances
  "sector_items|zd_dump --check-sector-items tools/sector_items_golden.txt"
  # the spot shadow maps' pool (K3D/ShadowMapPool.h) against the exe's own (the light's map 0x4A0500 with 0x4A0680 and
  # 0x49CC90, the update tick's release 0x49D5C0 under Unicorn): 400 sequences of frames with more lights than maps
  "shadow_pool|zd_dump --check-shadow-pool tools/shadow_pool_golden.txt"
  # the frame's constants block (Render/Constants/FrameConstants.cpp, moved out of encodeScene) against the packing it was
  # moved from: 512 input sets (every effect bit, the fog, the smog, the vignette, the depth fog, the noise of a capture
  # face and of a frame), the block's hash against the golden file made from the original code (V2 of vulkan-backend.md)
  "frame_constants|zd_dump --check-frame-constants tools/frame_constants_golden.txt"
  # the Safe House monitors' picture under its overlay in every view of three sweeps: the selector's count (every item of the list,
  # a particle system with no live particle among them) is 60 or more there, the stable radix sort (0x4A6BA0, render_order.md 7)
  "forward_sort_order|check_forward_sort_order.py"
  # the textures' sampler filters (0x54D970, formats/material.md The filter bits): the shipped .tex bytes by filter code, 25,053 of 25,482 the
  # engine's default sampler (code 4: bilinear, the nearest mip)
  "texture_filters|check_texture_filters.py"
  # the occluders (K3D/Occluder/) against the exe's own (0xB72F10, 0x4A5860, 0x4A1E60, 0x4A52E0, 0x4A3960, 0xB65A20, the volume tests 0xB70D30, 0xB65A20, 0xB79080 under Unicorn): 3,520 cases
  "occluders|zd_dump --check-occluders tools/occluder_golden.txt"
  # the particle systems' volume (Particles/ParticleVolume.h) against the exe's own (0x538730 and 0xB6FCC0 under Unicorn): 3,301 cases
  "particle_volume|zd_dump --check-particle-volume tools/particle_volume_golden.txt"
  # The world volumes (OT-0010, OT-0066, OT-0073, OT-0081): who can name a hidden visual's object (184 of 264 are named, 80
  # by nothing), the 737 masked particle objects by their apply bits, and the Safe House VFX world's placements by the item's box
  "world_volumes|check_world_volumes.py"
  # the IO pointer in letterboxed windows against the game viewport (1440x900, 2560x1080 and eight more sizes)
  "view_pointer|zd_dump --check-view-pointer"
  # a view's rectangle in the display's pixels and its place in clip space (the minimap's picture in picture is drawn through it)
  "view_rect|zd_dump --check-view-rect"
  # The text submitted afresh each frame is drawn (the entry's last frame, flag 8): the menu's pointer after a
  # key press and the sonar's dot on the minimap, as pixels of the live loop's renders
  "str_drawn|check_str_drawn.py"
  # The Nursery kitchen's burner glows as a ring: its halo texture is sampled mirrored (T310)
  "burner_halo|check_burner_halo.py"
  # The weapon skills (docs/gameplay/weapon_level.md): the bed save's xp, the handguns given 4 kills and the
  # save continued with the Browning: the HUD's notices and the six categories' lines
  "weapon_level_skills|check_weapon_level.py"
  # The quest items' screen (docs/gameplay/quest_items.md): the readiness's line and emptied slots, the pad's
  # and a mission item's entries, the selection moved and the selected item's information
  "quest_items_screen|check_quest_items.py"
  # A bigger backpack's add doesn't capture the save's quest items (known bug 196): the medium backpack given
  # after a death, the lost items' bag taken: the backpack's entry back to the save's little one
  "backpack_capture|check_backpack_capture.py"
  # The kills' credit and the score's events (docs/gameplay/score.md): gear's and a perk's score, four handgun
  # kills (the infected's, the former survivor's zombie's, the level gained's), a bat's and a kill paf's credit
  "kill_credit|check_kill_credit.py"
  # The score's other awards (docs/gameplay/score.md 4): an objective's reward, a shortcut's event 3 and the script's points
  "score_awards|check_score_awards.py"
  # The noise of a door the player's run bashes open (rabbids::Door::smash 0x10156930): the interest manager's stimulus
  # (type 0x10, life 5, radius 20, priority 2), none for a walked-through door
  "door_bash_noise|check_door_bash_noise.py"
  # The skip of the current cinematic (0x10289910): the Tower's final film, a key shows the skip button, a skip key 0.2 s
  # or more later cancels it, only the skip keys count after the first press
  "cinematic_skip|check_cinematic_skip.py"
  # The workbench (docs/gameplay/workbench.md): no prompt before the Prepper pad's objective, the bench's use opening
  # the GamePad's application, the fire power and the clip capacity fitted (the kits taken, damage 88, the slots'
  # maximum 16), the refusal with no kit held, the close and the exit, the reload to 16, the bed's save and its
  # continue with the perks
  "workbench_upgrade|check_workbench.py"
  "weather_phase|check_weather.py"
  "weather_loading|check_weather_loading.py"
  "weather_weapon_switch|check_weather_weapon_switch.py"
  "scr_resources|zd_scr --check"
  # The SCR VM's unit cases (docs/gameplay/flow/scripts.md 6): stack, calls, natives' selections,
  # status 3, narrow string pointers, cint (the natives on shipped objects: scr_resources)
  "scr_vm|zd_scr --vm-check"
  "scr_frontgates_thunder|check_scr.py"
  # Seven shipped SCR worlds dispatching their rules and natives for 30 seconds
  "scr_worlds|check_scr_worlds.py"
  "pad_move|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 60~pad:on;120~pad:ly=32767 --every 10"
  "pad_drc_focus|check_drc_stick.py"
  "pad_look|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 30~pad:on;60~pad:rx=32767;30~pad:on --every 10"
  "pad_sprint|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 30~pad:on;300~pad:ly=32767~pad:ls;120~pad:ly=32767 --every 30"
  "pad_door|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -77.5,11.156,57.922,0 --input 30~pad:on;2~pad:a;150~pad:on --every 30 --doors --interact --hud"
  "pad_shove|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 30~pad:on;5~pad:rt=255;90~pad:on --every 5 --melee"
  "pad_aim_fire|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,7.3,55.5,270 --give WPN_HandGunBrowningMP_Entity --input 60~pad:on;45~pad:lt=255;2~pad:lt=255~pad:rt=255;35~pad:lt=255 --every 10 --melee"
  "pad_rumble|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,7.3,55.5,270 --give WPN_HandGunBrowningMP_Entity,3,9 --input 60~pad:on;45~pad:lt=255;2~pad:lt=255~pad:rt=255;35~pad:lt=255;60~pad:on;2~pad:x;140~pad:on --every 1000 --rumble"
  "pad_crouch|ZOMBI --headless --wog M01M02_SafeHouseRoomToSUB --start -5.2,18.268,55.6,0 --input 30~pad:on;2~pad:a;120~pad:on;60~pad:ly=32767;120~pad:on;100~pad:ly=32767;60~pad:on --every 10 --interact"
  "player_walk|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 60~.;120~W --every 10"
  "player_strafe|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 60~D;60~A;60~W+D --every 10"
  "player_sprint|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 540~W+LShift;300~W --every 30"
  "player_turn|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 30~.~10,0;30~W~10,0;30~.~0,100 --every 10"
  "player_torch|ZOMBI --headless --torch-full --wog M01M02_SafeHouseRoomSASS --input 30~.;30~F;60~.;10~F;90~.;5~F;30~.~20,0 --every 5 --torch --sound"
  "player_torch_battery|ZOMBI --headless --torch-full --wog M01M02_SafeHouseRoomSASS --input 30~F;22000~. --every 250 --torch"
  # a new game's first level starts with the torch full (0x101BB750 ends with 0x101BDDF0: count 99 of 99; live report 2026-11-23)
  "new_game_torch_full|ZOMBI --headless --wog M00_Nightmare --opening --input 200~. --every 100 --torch --inventory"
  # the pause menu holds the torch (the game flow's +0x84 bit 0x10) and the inventory's torch counts the battery
  "player_torch_pause|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --input 30~.;30~F;600~.;1~Esc;300~.;1~Esc;240~. --every 120 --torch --inventory"
  # the backpack's kneel puts the third-person puppet in: the torch at its Head with the third person's offsets, its fill
  "player_torch_third|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --torch-full --give-item 520,1,30 --give-item 532,1,40 --input 200~.;1~Tab;150~.;1~Tab;150~. --every 25 --torch"
  # the kneel's return after looking down: the third person's puppet is the actor's, so no landing on the way back and the
  # backpack's end levels the view (vt+0x94(0)'s puppet in either person)
  "player_kneel_return|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --torch-full --give-item 520,1,30 --give-item 532,1,40 --input 30~.~0,40;170~.;1~Tab;150~.;1~Tab;150~. --every 25 --sound"
  "player_footsteps|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -49,1.5,57.913,0 --input 10~.;240~W --every 30 --sound"
  "player_aim_footsteps|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -49,1.5,57.913,0 --give WPN_HandGunBrowningMP_Entity --input 80~.;240~W+RMB --every 20 --sound"
  # the aimed walk's two footstep sources (the speed-timed steps 0x10075D60 and FPS_Aim_MOV_W01's list 1002): the categories
  # refuse the same foot twice (the old "two sets"); aiming after walking leaves a close pair of the other foot, as traced
  "player_aim_footsteps_walk|check_aim_footsteps.py"
  "player_landing|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -83.72,-5.064,59.373,91.65 --input 60~. --every 5 --sound"
  "player_fall_sound|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -83.72,-5.064,59.373,91.65 --input 60~. --every 5 --sound"
  "player_vault_sound|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -58.6,-2.37,57.913,0 --input 30~.;2~E;150~. --every 5 --interact --sound"
  "player_crouch_sound|ZOMBI --headless --wog M01M02_SafeHouseRoomToSUB --start -5.2,18.268,55.6,0 --input 30~.;2~E;120~.;60~W;120~.;100~W;60~. --every 10 --interact --sound"
  "player_shelf_sound|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -62.25,9.2,57.924,-90 --input 30~.;2~Q;200~.;2~Q;260~. --every 10 --commodes --interact --sound"
  "player_wheel_sound|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --input 60~.;1~WheelDown;140~.;1~WheelUp;140~. --every 10 --inventory --sound"
  "player_vault_armed_sound|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -58.6,-2.37,57.913,0 --profile rebirth --input 80~.;2~E;150~. --every 20 --interact --sound"
  "player_crouch_armed_sound|ZOMBI --headless --wog M01M02_SafeHouseRoomToSUB --start -5.2,18.268,55.6,0 --profile rebirth --input 80~.;2~E;120~.;60~W;120~.;100~W;60~. --every 20 --interact --sound"
  "player_shelf_armed_sound|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -62.25,9.2,57.924,-90 --profile rebirth --input 80~.;2~Q;200~.;2~Q;260~. --every 20 --commodes --interact --sound"
  "player_slide_armed_sound|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -74.6,-1.0,57.913,90 --profile rebirth --input 80~.;2~E;150~. --every 20 --interact --sound"
  "player_breath|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 540~W+LShift;420~W;10~.~92,0;120~W+LShift;300~W --every 30 --breath"
  "player_vault|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 20~.;128~W;2~W+E;150~. --every 5 --interact"
  "player_counter|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -58.6,-2.37,57.913,0 --input 30~.;2~E;150~. --every 10 --interact"
  "player_slide|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -74.6,-1.0,57.913,90 --input 30~.;2~E;150~. --every 10 --interact"
  "player_crawl|ZOMBI --headless --wog M01M02_SafeHouseRoomToSUB --start -5.2,18.268,55.6,0 --input 30~.;2~E;120~.;60~W;120~.;100~W;60~. --every 10 --interact"
  "player_ladder|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketSAS1 --start -29.03,106.65,0.08,0 --input 30~.;2~E;60~.;250~W;60~. --every 10 --interact"
  # Each rung of a ladder climbed with a pad queues m_Rumble_Default: the first-person ladder animations' list 7000
  # (vt+0x60 of the first-person puppet, 0x100747E0)
  "player_ladder_rumble|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketSAS1 --start -29.03,106.65,0.08,0 --input 30~pad:on;2~pad:a;60~pad:on;250~pad:ly=32767;60~pad:on --every 10 --interact --rumble"
  "player_ladder_down|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketSAS1 --start -27.2,106.665,4.05,180 --input 30~.;2~E;200~.;300~S;60~. --every 10 --interact"
  "player_ladder_armed|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketSAS1 --start -29.03,106.65,0.08,0 --give WPN_HandGunBrowningMP_Entity --input 30~.;2~E;90~.;250~W;60~. --every 5 --interact --melee"
  "player_ladder_unfold|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --start -288.54,30.2,3.5,270 --input 10~.;1~.~0,300;20~.;2~E;80~. --every 10 --interact --sound"
  "player_crouch_cycles|ZOMBI --headless --wog M01M02_SafeHouseRoomToSUB --start -5.2,18.268,55.6,0 --input 30~.;2~E;90~.;40~S;60~.;2~E;90~.;40~S;60~.;2~E;90~.;40~S;60~.;2~E;90~.;40~S;60~.;2~E;90~.;40~S;60~.;60~S;300~. --every 30 --interact --sound"
  "player_door|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -77.5,11.156,57.922,0 --input 30~.;2~E;150~.;2~E;60~. --every 30 --doors --interact --sound"
  "player_door_back|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -74.3,11.156,57.922,180 --input 30~.;2~E;90~. --every 30 --doors --interact --sound"
  "player_door_push|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -77.5,11.156,57.922,0 --input 30~.;2~E;120~.;48~W;30~.;2~E;80~. --every 4 --doors --interact"
  "player_door_locked|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -44.7,-11.08,57.932,180 --input 30~.;2~E;150~. --every 30 --doors --interact --sound"
  "nursery_approach|check_nursery_approach.py"
  "mission_items|check_mission_items.py"
  "dee_letters|check_dee_letters.py"
  "nursery_manager|check_nursery_manager.py"
  "nursery_environment|check_nursery_environment.py"
  # The Nursery night-light (OMNI_10) turns the star pattern it projects on the ceiling: its event track calls
  # OBJ_RotateLocalY(me, 0.01) every 0.1 s (0x6D1860, lighting.md Spinning lights); the pattern stands still inside a
  # loop, turns with each event and has turned 15 s later (offscreen renders of the room at four level times)
  "nursery_star_projector|check_nursery_star_projector.py"
  # The Nursery fall cinematic (M01) places its plank and plaster objects, which only its event names, and the renderer's
  # account of their visuals (T25 (4); docs/formats/visual.md, Rendered at start)
  "nursery_plaster|check_nursery_plaster.py"
  "nursery_fall_post|check_nursery_fall_post.py"
  "eye_post|check_eye_post.py"
  "horde_trigger|check_horde_trigger.py"
  "church_shelf_climb|ZOMBI --headless --wog M13_ChurchSewerSAS1toChurchSewer --start 45.097,41.202,-8.525,270 --input 60~.;2~Q;470~.;45~W;60~.;2~E;200~. --teleport 8.5,45.125,40.1,-8.525,270 --interact --commodes --every 30 --anim"
  "player_commode|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -62.25,9.2,57.924,-90 --input 30~.;2~Q;200~.;2~Q;260~. --every 10 --commodes --interact --sound"
  "player_commode_door|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -63.75,8.4,57.924,-90 --input 30~.;2~E;70~.;36~A;20~.;2~Q;250~. --every 30 --commodes --doors --interact --sound"
  "player_commode_locked|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -6.4,-18.3,60.913,90 --input 30~.;2~E;100~. --every 30 --commodes --doors --interact --sound"
  "player_door_field|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -76.6,11.156,57.922,0 --input 30~.;2~E;150~.;2~E;60~. --every 60 --doors --fields"
  "player_door_hud|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -77.5,11.156,57.922,0 --input 30~.;2~E;150~.;2~E;60~. --every 60 --interact --hud"
  "player_door_locked_hud|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -44.7,-11.08,57.932,180 --input 30~.;2~E;150~. --every 60 --interact --hud"
  "player_door_bash|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -81,11.156,57.922,0 --input 10~.;48~W+LShift;2~W+LShift+E;30~W+LShift;30~. --every 30 --doors --interact --sound"
  "zombie_spawn|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3,5,56.1,0 --input 300~. --every 60 --zombies"
  "zombie_contact|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,5.5,55.5,-90 --input 70~.;90~W;30~. --every 5 --zombie Roaming_00"
  "zombie_roam|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 7,-7,55.5,-90 --local-second 34 --input 1000~. --every 30 --zombie Roaming_00"
  "zombie_chase|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -5.01,8.13,55.5,-20 --input 600~. --every 20 --zombie Roaming_00"
  "zombie_lose|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 4.43,7.12,55.5,-95 --input 45~.;50~A;300~. --every 15 --zombie Roaming_00 --breath"
  "zombie_chase_breath|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -5.01,8.13,55.5,-20 --input 420~. --every 20 --zombie Roaming_00 --breath"
  "zombie_lose_corner|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -3,-10,55.5,180 --zplace Roaming_00,2,-8,55.5,190 --input 170~.;160~W;10~W~-46,0;140~W;900~. --every 15 --zombie Roaming_00"
  "zombie_hearing|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 7,-3,55.5,-90 --input 45~.;45~W+LShift;150~. --every 10 --zombie Roaming_00"
  "zombie_torch|ZOMBI --headless --torch-full --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 7,-3,55.5,120.4 --input 30~F;150~. --every 10 --zombie Roaming_00"
  "zombie_smell|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 6,2,55.5,180 --input 180~. --every 10 --zombie Roaming_00"
  "zombie_voices|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 4.43,7.12,55.5,-95 --input 300~. --every 60 --zombie Roaming_00 --sound"
  "zombie_grab|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,5,55.5,-90 --input 900~. --every 30 --zombie Roaming_00 --melee --sound"
  "corpse_lifecycle|check_corpses.py"
  "ragdoll_slots|check_ragdoll_slots.py"
  "corpse_attachments|check_corpse_attachments.py"
  "rain_death|check_rain_death.py"
  "effect_motion|check_effect_motion.py"
  "zombie_anti_penetration|check_anti_penetration.py"
  "reload_fire|check_reload_fire.py"
  "wound_offset|check_wound_offset.py"
  "hanged_loot|check_hanged_loot.py"
  # the loot screen dropped by a zombie's attack slot (0x101FD4B0 -> 0x102ACC70(0, 0), no exit): the crawler beside the
  # hanged corpse takes the puncher slot and is killed before its blow, the kneel stays (known bug 257); with
  # ZD_LOOT_STALL_GUARD=1 (deviation 14) the container is closed and the exit ends it (docs/gameplay/loot.md 10)
  "loot_slot_stall|check_loot_slot_stall.py"
  # the supermarket hanged corpse's scare: the ragdoll commands 0x3D / 0x3E against the actions' lists (motion.md 6)
  "hanged_scare|check_hanged_scare.py"
  "survivor_corpse_retirement|check_survivor_corpse.py"
  "crossbow_head_attachment|check_crossbow_head.py"
  "palace_fire|check_palace_fire.py"
  "torch_handoff|check_torch_handoff.py"
  # The Torch key in the cutscenes that lock the inputs: the Nursery's fall, the Nightmare's shaft, the bed's wake-up, the Palace's secret passage (docs/player.md, Flashlight)
  "torch_cutscene|check_torch_cutscene.py"
  "tower_tomb|check_tower_tomb.py"
  "tower_audio|check_tower_audio.py"
  "door_bullets|check_door_bullets.py"
  "spitalfields_window_audio|check_window_audio.py"
  "zombie_high_fall|check_zombie_fall.py"
  "zombie_interest_points|check_interest_points.py"
  "zombie_passive_ai|check_zombie_passive_ai.py"
  "player_surface_noise|check_surface_noise.py"
  # the Front Swamp SAS1 room: its floor has no sound surface, so the footsteps keep the previous one (known-bugs.md #244)
  "swamp_footsteps|check_swamp_footsteps.py"
  # the Front Swamp SAS1 passage: no collision at (-191.5, -64.5), 1.3 m inside the rock behind its north wall (player.md, Collision)
  "sas1_collision|check_sas1_collision.py"
  "chicken_profile|check_chicken_profile.py"
  "spitalfields_window_encounter|check_window_encounter.py"
  "tower_helicopter_attachments|check_helicopter_attachments.py"
  "grab_counter|check_grab_counter.py"
  "live_encounters|check_live_encounters.py"
  # the Palace vent's grab: two frames with the eye under the room's floor and no level drawn between the first and
  # second paired action, from the original's signal 6009 ending with its clip (known-bugs #248)
  "vent_grab_gap|check_vent_grab_gap.py"
  "sondra_swamp_encounter|check_sondra.py"
  # A second zombie against the grabber (known-bugs #152): the grab excludes the zombies' bit but the puppet's
  # movement step (0x1008DA80) clears it with a root-motion blend of 0, so Roaming_01 pushes the grabber
  "zombie_grab_pushed|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,5,55.5,-90 --zplace Roaming_01,3.6,9.2,55.5,60 --input 700~. --every 10 --zombie Roaming --melee"
  "zombie_vault|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -10.5,-1.5,55.5,0 --input 900~. --every 20 --zombie Roaming_00 --omniscient Roaming_00"
  "zombie_ladder_evolved|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -38.48,-35.52,65.1,0 --zplace Roaming_00,-38.48,-35.52,61.0,0 --zevolved Roaming_00 --zombie Roaming_00 --omniscient Roaming_00 --input 1200~. --every 100"
  "zombie_ladder_plain|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -38.48,-35.52,65.1,0 --zplace Roaming_00,-38.48,-35.52,61.0,0 --zombie Roaming_00 --omniscient Roaming_00 --input 1200~. --every 100"
  "tower_bunker_code|ZOMBI --headless --wog M10_TowerCastleInteriortoTowerEXT --start -251.45,-51.1,-21.95,90 --drc-level 4,1 --mission activate,10,8,0 --input 60~.;2~Q;208~.;180~c --teleport 4.5,-250.925,-51.65,-21.95,90 --scanner --seq --interact --every 60"
  "tower_decipher|ZOMBI --headless --wog M10_TowerCastleInteriortoTowerEXT --start -251,-62.65,-21.98,349 --drc-level 3,1 --input 60~.;10~.~0,-10;180~c --scanner --drc --every 60"
  "tower_glyph_first|ZOMBI --headless --wog M10_TowerCastleInteriortoTowerEXT --start -235.55,-35.75,-24.85,270 --mission activate,10,4,0 --drc-level 3,1 --input 60~.;5~.~0,10;200~c --particles VFX_Door_BlackLight --scanner --seq --music --sound-sources --every 30"
  "tower_glyph_second|ZOMBI --headless --wog M10_TowerCastleInteriortoTowerEXT --start -257.15,-48.66,-26.15,180 --mission activate,10,4,0 --drc-level 3,1 --input 60~.;5~.~0,10;200~c --particles VFX_Door_BlackLight --scanner --seq --music --sound-sources --every 30"
  "tower_nerve_centre|ZOMBI --headless --wog M10_TowerCastleInteriortoTowerEXT --start -257.15,-48.66,-26.15,180 --mission activate,10,4,0 --drc-level 3,1 --input 60~.;5~.~0,10;180~c;2~.;120~w;780~. --teleport 6.25,-258.478,-47.506,-22,90 --particles VFX_Zombies_WaterRise --scanner --seq --dialogs --sound --every 60"
  "tower_helicopter_stream|ZOMBI --headless --wog M09M10_FrontSwampSAS1toFrontSwamp --start -100.68,-45.92,-4.997,270 --mission activate,10,8,0 --area-change M10_TowerSAS1toTowerBeach,10,2 --teleport 5,-252.45,-114.8,-18.3,340 --input 360~. --placement Helico.obj --seq --music --sound-sources --flow --every 60"
  "tower_helicopter_approach|ZOMBI --headless --wog M10_TowerCastleInteriortoTowerEXT --start -238.28,-49.87,-20,90 --mission activate,10,8,0 --teleport 2,-220,-59,-16.8,90 --zpaf 0x100,5000,1,6,2.25,0.2,25 --input 540~. --placement Helico.obj --seq --music --sound-sources --every 60"
  "tower_rooftop_waves|ZOMBI --headless --wog M10_TowerCastleInteriortoTowerEXT --start -188.7,-66.45,-10.65,0 --mission activate,10,12,0 --teleport 3,-186.6,-48,-4.5,90 --zpaf 0x100,5000,1,6,3.15,0.2,100 --input 1320~. --zombie LD_SPW_Template_Endure --seq --missions --every 120"
  "zombie_ladder_tower_dock|ZOMBI --headless --wog M10_TowerSAS1toTowerBeach --start -252.45,-114.8,-18.3,340 --zplace LD_SPW_SuperZ,-250.8,-115.3,-21.0,160 --zevolved LD_SPW_SuperZ --omniscient LD_SPW_SuperZ --zombie LD_SPW_SuperZ --input 540~. --every 20"
  "zombie_door_bash|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -11.0,-14.278,60.92,180 --input 2100~. --every 30 --zombie Roaming_00 --omniscient Roaming_00 --doors --sound"
  # the bathroom door opened (E) on the roamer while it bashes it: Opening's enter (0x10155140) hits the enemy on the
  # swing side (paf 0x8020, impulse 40, weapon 6): its pushed reaction (0x80025) knocks it back from the door
  "door_push_zombie|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -12.2,-14.278,60.92,180 --input 2300~.;2~E;200~. --every 60 --zombie Roaming_00 --omniscient Roaming_00 --doors --melee --interact"
  # the roamer bursts the bathroom door open onto the player standing in its zone: the smash's hits (0x10154A90 with
  # +0x65D) on the human puppets, paf 0x8020 with m_damageToPlayerOnZombiSmashing (5): 100 -> 95
  "door_burst_player|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -12.6,-14.278,60.92,180 --input 2600~. --every 60 --zombie Roaming_00 --omniscient Roaming_00 --doors --melee"
  # a barricade (gpe/doors.md 11.1): the Safe House door's front plank slot, Q without the hammer ("Need hammer"), with it
  # and no plank ("Need planks"), then with a plank: nailed (the plank taken, GPE_Door_BarricadeOn_Gen); the subway's
  # roamer then bashes its own door nailed on both sides: it bursts 24 s later than zombie_door_bash (2 x m_Overtime)
  "bunker_progression|check_bunker.py"
  "virucide_extraction|check_virucide.py"
  # The Prepper pad's upgrade levels (docs/gameplay/pad_upgrades.md): the gates at levels 0..5, the saved level and
  # quest-items pad continued at 1..5, Dee's black-light pages at 4, and M11's door hacking device (the pickup, the
  # 5 s scan of the card-lock door, the objective), with level 4 as its negative control
  "pad_upgrades|check_pad_upgrades.py"
  # The pad's script methods no object calls (pad_upgrades.md 2.1): Test_BlueLightEnter / Exit, Test_DRCApplicationActive,
  # Test_ObjectIsScannerFocused, Test_DRCIsPressedByPlayer and the DRC unlock placeholder, called through --call
  "pad_methods|check_pad_methods.py"
  # The GamePad applications table (census.md 2.3): the 24 listed applications, the 18 mirrored classes, the 5 dormant or
  # empty entries and the unlisted DRC objects, from the data and the engine's registrations
  "drc_apps|check_drc_apps.py"
  # The CCTV application's category filter (macro_map.md 9): C and V step the summary, guns, ammunition, supplies and (once
  # unlocked) the Letters of Dee in that order, left to right, clamped at both ends, with each step's picto lit
  "cctv_filter|check_cctv_filter.py"
  # The zones' pairs are the physics library's (census.md 4, T26 (5)): the Safe House door's zone against the player's sphere
  # round a grid (the shapes' overlap, not the bounding boxes'), and the step's latency
  "zone_pairs|check_zone_pairs.py"
  "door_minigames|check_door_minigames.py"
  # the lockpick's picked-tier dots follow each opening's goals (deviation 13: a script's _alpha froze the ring dots after the
  # first lock) and its stick is the DLL's lever of the deflection (docs/gpe/doors.md 11.6)
  "lockpick|check_lockpick.py"
  "player_barricade|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 511,1,100 --give-item 519,1,300 --teleport 0.5,-44.7,-11.08,57.932,180 --input 60~.;6~Q;174~.;6~Q;174~.;6~Q;60~. --every 6000 --hud --inventory --sound --interact"
  # the Safe House door's nailed back slot removed with the hammer: Q, the third-person removal and the GamePad's
  # mashing (application 30, mode 4), filled by E pressed again and again (retail's, plan.md check 17; clicks in its
  # area fill it too, the render below); the gauge's top, the wait, the success: the planks off, the door opens
  "player_barricade_remove|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 511,1 --teleport 0.5,-47.6,-11.08,57.932,0 --input 60~.;6~Q;150~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;300~. --every 6000 --interact --drc --sound --hud"
  # the same removal with the mouse moved while the mashing lets it go (the pointer's "+" shown): once the mashing
  # closes the minimap is back and its manager part (0x101CF790, type 0xB) turns the GamePad screen off the next
  # frame, so views 2 and 3 (and the "+" on view 3) leave the TV with the mouse held again
  "player_barricade_remove_display|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 511,1 --teleport 0.5,-47.6,-11.08,57.932,0 --input 60~.;6~Q;150~.;3~pointer=0.45,0.5~2,1;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;100~pointer=0.5,0.5~1,1;200~. --every 6000 --drc --displays --mouse"
  # the crossbow's scope (application 7) closed, then the barricade's removal: the scope's close takes its camera out
  # of slot 1 at once (0x102ACBB0 -> 0x101D7EE0), so the minimap keeps none to give back and the mashing's views
  # (2 and 3) show, the removal's front shot on the TV
  "scope_then_barricade_remove|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 511,1 --give WPN_Crossbow_Entity,1,9 --teleport 0.5,-47.6,-11.08,57.932,0 --input 60~.;80~RMB+Space;1~.;6~Q;150~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;300~. --every 6000 --drc --displays"
  # the bar removed: E ("REMOVE BAR"), teleported to POS_AnimeRemoveBarF($DAD)_1, 0x1000038 in the third person,
  # the mashing (application 30, mode 5) filled by E, 0x1000039, the bar hidden and switched off, "OPEN"
  # the same with a pad (gpe/doors.md 11.1): B the slot's interaction, A the mashing's presses (action 0x103's pad source)
  "player_barricade_remove_pad|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 511,1 --teleport 0.5,-47.6,-11.08,57.932,0 --input 60~pad:on;6~pad:B;150~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;1~pad:A;3~pad:on;300~pad:on --every 6000 --interact --drc --sound"
  "player_door_bar|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 0.9,13.4,55.46,-90 --input 60~.;2~E;150~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;300~. --every 60 --interact --doors --drc --sound"
  # the scope (application 7) closed, then the SUB's door bar removed (mode 5): with the scope's camera out of
  # slot 1 at its close (0x102ACBB0) the bar's mashing shows on views 2 and 3, and the minimap's manager part
  # turns the screen off the frame after the mashing closes
  "scope_then_door_bar|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 0.9,13.4,55.46,-90 --give WPN_Crossbow_Entity,1,9 --input 60~.;80~RMB+Space;1~.;2~E;150~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;300~. --every 6000 --drc --displays"
  "scope_remington_then_door_bar|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 0.9,13.4,55.46,-90 --give WPN_Remington770_Entity,5,10 --input 60~.;80~RMB+Space;1~.;2~E;150~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;1~E;3~.;300~. --every 6000 --drc --displays"
  "zombie_door_bash_barricaded|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -12.2,-14.278,60.92,180 --give-item 511,1 --give-item 519,1 --input 60~.;6~Q;4200~. --every 600 --zombie Roaming_00 --omniscient Roaming_00 --doors --sound"
  "zombie_crawl_vent|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 2.0,17.0,55.5,180 --zplace Roaming_00,-6,17,55.6,0 --input 900~. --every 15 --zombie Roaming_00 --omniscient Roaming_00"
  "zombie_crawl_shin|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,9,55.5,270 --local-second 4 --zombie Roaming_00 --zpaf 0x100,150,1,1,3,1,1 --input 900~. --every 30 --melee --gore"
  "zombie_look|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 2.0,17.0,55.5,180 --zplace Roaming_00,-6,17,55.6,0 --input 900~. --every 15 --zombie Roaming_00 --omniscient Roaming_00 --look"
  "zombie_rumble_grab|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,5,55.5,-90 --input 900~pad:on --every 1000 --zombie Roaming_00 --rumble"
  "zombie_rumble_near|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,5,55.5,-90 --input 586~pad:on;80~pad:on~S;400~pad:on --every 1000 --zombie Roaming_00 --rumble"
  "zombie_rumble_smash|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,3.3,55.5,270 --local-second 4 --zombie Roaming_00 --give WPN_BaseballBat_Entity --zpaf 0x100032,95,6,6,3,2.5,3 --input 440~pad:on;90~pad:on~W;5~pad:on;40~pad:on~LMB;220~pad:on --every 1000 --rumble"
  "player_aim_walk|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity,1,6 --input 80~.;60~RMB;120~RMB+W;20~. --every 10"
  "zombie_dead_body|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -0.57,4.5,55.5,-90 --input 70~.;150~W --every 10 --zombie _4"
  # the hanged man's object, Neck (its row's neck: in the body's space) and bodies (6 the head)
  "hanged_man_pose|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -38.4,-28.2,63.95,180 --input 300~. --every 30 --zombie Hunged --motion zombie"
  "zombie_puffs|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 6.5,-1.5,55.5,124 --input 300~. --every 100 --zombie Roaming_00 --gore"
  "bat_concrete_impacts|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -83.7,-4.9,57.93,185 --give WPN_BaseballBat_Entity --input 60~.;40~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;20~RMB --every 1000 --gore"
  "zombie_matanim|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.284,1.427,55.6,45 --input 600~. --every 1000 --matanim zombie,0xB,1,1.5"
  "arms_matanim|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 900~. --every 1000 --matanim arms,0xE,1,1.5"
  "bat_matanim|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_BaseballBat_Entity --input 60~.;45~RMB;800~RMB --every 1000 --matanim weapon,0xE,1,1.5 --matanim weapon,0xE,0,12"
  "player_paf|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 720~. --every 60 --paf 0x1008001,20,2 --sound"
  "player_paf_hud|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 720~. --every 120 --paf 0x1008001,20,2 --hud"
  "player_battery_hud|ZOMBI --headless --torch-full --wog M01M02_SafeHouseRoomSASS --input 30~F;22000~. --every 5000 --hud"
  "player_bat_hud|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_BaseballBat_Entity --input 60~.;40~RMB;2~RMB+LMB;100~RMB;30~.;60~W;30~. --every 60 --hud"
  "player_shove_hud|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 30~.;5~LMB;90~.;60~W --every 60 --hud"
  "player_shove_turn|check_shove.py"
  "player_shove|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 30~.;5~LMB;90~. --every 5 --melee --sound"
  "player_bat_swing|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_BaseballBat_Entity --input 60~.;40~RMB;2~RMB+LMB;100~RMB;30~. --every 4 --melee --sound"
  "melee_zombie|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,3.3,55.5,270 --local-second 4 --give WPN_BaseballBat_Entity --input 60~.;40~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;2~RMB+LMB;98~RMB;30~. --every 60 --melee --zombies --gore"
  "melee_miss|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,4.7,55.5,270 --local-second 4 --give WPN_BaseballBat_Entity --input 60~.;40~RMB;2~RMB+LMB;100~RMB --every 50 --melee --gore"
  "zombie_fight|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,3.3,55.5,270 --local-second 4 --zombie Roaming_00 --give WPN_BaseballBat_Entity --input 63~.;40~RMB;2~RMB+LMB;98~RMB;55~W+RMB;2~RMB+LMB;98~RMB;55~W+RMB;2~RMB+LMB;98~RMB;55~W+RMB;2~RMB+LMB;98~RMB;30~RMB~0,3;30~W+RMB;2~RMB+LMB;98~RMB;150~.~0,3;40~RMB;2~RMB+LMB;98~RMB;150~.;40~RMB;2~RMB+LMB;98~RMB;400~. --every 300 --melee --sound --gore"
  "zombie_combo|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,9,55.5,270 --local-second 4 --zombie Roaming_00 --zpaf 0x100032,65,6,6,3,0.55,4 --input 600~. --every 100 --melee --sound"
  "zombie_kill|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,9,55.5,270 --local-second 4 --zombie Roaming_00 --zpaf 0x100032,400,6,6,3,1,1 --input 480~. --every 120 --melee --sound --gore"
  "zombie_cut_shin|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,9,55.5,270 --local-second 4 --zombie Roaming_00 --zpaf 0x100,150,1,1,3,1,1 --input 300~. --every 100 --melee --sound --gore"
  "zombie_shove|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,3.3,55.5,270 --local-second 4 --zombie Roaming_00 --input 122~.;5~LMB;200~. --every 100 --melee --sound"
  "zombie_domino|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,3.3,55.5,270 --local-second 4 --zombie Roaming --zplace Roaming_01,4.45,1.0,55.5,100 --input 122~.;5~LMB;200~. --every 100 --melee --sound"
  "zombie_finish|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,3.3,55.5,270 --local-second 4 --zombie Roaming_00 --give WPN_BaseballBat_Entity --zpaf 0x100032,95,6,6,3,2.5,3 --input 440~.;90~W;5~.;40~LMB;220~. --every 60 --melee --interact --sound --gore"
  "zombie_wound_rows|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,9,55.5,270 --local-second 4 --zombie Roaming_00 --zpaf 0x100032,65,6,6,3,2.5,6 --input 1000~. --every 100 --melee --gore"
  "zombie_finish_lying|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,3.3,55.5,270 --local-second 4 --zombie Roaming_00 --give WPN_BaseballBat_Entity --zpaf 0x100032,65,6,6,3.15,0.55,4 --input 200~.;85~W;5~.;40~LMB;200~. --every 60 --melee --interact"
  "zombie_finish_offer|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,3.3,55.5,270 --local-second 4 --zombie Roaming_00 --give WPN_BaseballBat_Entity --zpaf 0x100032,65,6,6,3.15,0.55,4 --input 200~.;85~W;5~.;40~LMB;200~. --every 60 --melee --interact --anim"
  "zombie_finish_offer_getup|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,9,55.5,270 --local-second 4 --zombie Roaming_00 --zpaf 0x100032,65,6,6,9,0.55,4 --input 960~. --every 120 --melee --anim"
  "zombie_shove_dead|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 4.1,-0.9,55.5,90 --local-second 11 --zombie _5 --input 130~.;20~.~0,20;5~LMB;150~. --every 10 --melee"
  "zombie_shove_lying|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,3.3,55.5,270 --local-second 4 --zombie Roaming_00 --give WPN_BaseballBat_Entity --zpaf 0x100032,65,6,6,3.15,0.55,4 --input 200~.;110~W;10~.~0,12;5~LMB;200~. --every 10 --melee --anim"
  "zombie_sleeper_walk|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --start -302.45,3.5,0.1,90 --input 10~.;90~W;60~. --every 5 --zombie GSalle --melee --anim"
  "zombie_sleeper_shove|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --start -309,6.0,0.1,0 --zpaf 0x8000,0,9,0,1.0,1,1 --input 200~. --every 10 --zombie GSalle --melee --anim"
  "zombie_sleeper_bat|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --start -309,6.0,0.1,0 --zpaf 0x100032,65,6,6,1.0,1,1 --input 300~. --every 10 --zombie GSalle --melee --anim"
  "zombie_sleeper_bat_getup|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --give WPN_BaseballBat_Entity --start -302.45,3.5,0.1,90 --input 20~.;20~W;40~RMB;2~RMB+LMB;98~RMB;120~. --every 10 --zombie GSalle --melee --anim"
  # the special zombie types (docs/gameplay/zombie_types.md 14): the Palace's special bodies and their take; an evolved zombie;
  # an armored zombie's helmet hit off by the bat, and its attacks (punches, no grab); a spitter's spits
  "zombie_types_palace|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --start -300.54,51.6,6.0,90 --input 60~. --every 60 --zombies"
  "zombie_type_evolved|ZOMBI --headless --wog M10_TowerBeachtoTowerSAS1 --start -196,-104,-20.3,180 --input 300~. --every 30 --zapply LD_SPW_Beach_000 --zombie LD_SPW_Beach_000 --omniscient LD_SPW_Beach_000 --melee"
  "zombie_type_armored|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --start -307.85,78.5,6.0,270 --input 400~. --every 400 --zombie Feu_Armor --zpaf 0x100032,65,6,6,1.5,1.0,5 --melee --sound"
  "zombie_type_armored_voice|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --start -307.85,78.5,6.0,270 --input 400~. --every 400 --zombie Feu_Armor --zpaf 0x100032,65,6,6,1.5,1.0,5 --melee --sound-filters"
  "zombie_type_armored_attack|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --start -307.85,77.0,6.0,270 --input 900~. --every 90 --zombie Feu_Armor --melee"
  "zombie_type_spitter|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --start -307.6,49.5,6.0,270 --input 900~. --every 60 --zombie Spitter( --omniscient Spitter( --melee --sound --gore"
  "zombie_type_explosive|ZOMBI --headless --wog M10_TowerBeachtoTowerSAS1 --start -206,-108,-20.3,90 --input 150~. --every 30 --zapply LD_SPW_Beach_00 --zombie LD_SPW_Beach_00 --zpaf 0x100,40,1,0,0.5,1,1 --melee --sound --gore"
  "zombie_type_explosive_chain|ZOMBI --headless --wog M10_TowerBeachtoTowerSAS1 --start -206,-108,-20.3,90 --input 90~. --every 30 --zapply LD_SPW_Beach_002 --zapply LD_Spawner_Explosif --zplace LD_Spawner_Explosif,-202.9,-104.9,-20.5,0 --zombie Explo --zombie Beach_002 --zpaf 0x100,40,1,0,1.0,1,1 --melee --sound"
  "zombie_type_explosive_head|ZOMBI --headless --wog M10_TowerBeachtoTowerSAS1 --start -206,-108,-20.3,90 --input 90~. --every 30 --zapply LD_SPW_Beach_002 --zombie LD_SPW_Beach_002 --zpaf 0x100,40,1,6,0.5,0.5,2 --melee --sound"
  "zombie_type_super|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -9,46.3,50.4,180 --input 420~. --every 60 --zapply SUPER_ZOMBIE --zombie SUPER --omniscient SUPER --melee --gore"
  "zombie_type_super_death|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -9,46.3,50.4,180 --input 180~. --every 60 --zapply SUPER_ZOMBIE --zombie SUPER --omniscient SUPER --zpaf 0x100,1000,1,0,1.5,1,1 --melee --gore"
  "zombie_type_screamer|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketSAS1 --start -19.5,90.0,0.05,90 --input 900~. --every 60 --zapply Spawn_Mission2_SuperScream --zombie Scream --omniscient SuperScream --melee --sound --gore"
  "zombie_type_stuck|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketIN --start 202.0,183.0,2.2,194 --input 120~.;150~W;90~.;200~S;160~. --every 60 --zapply Spawn_Mission_02UnderRideau --zombie UnderRideau --zpaf 0x100,77,1,0,5.0,1,1 --zpaf 0x100,400,1,0,10.0,1,1 --melee --sound"
  "zombie_screamer_bus_filter|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketSAS1 --start -19.5,90.0,0.05,90 --input 900~. --every 1000 --zapply Spawn_Mission2_SuperScream --zombie Scream --omniscient SuperScream --melee --sound --sound-filters"
  "zombie_type_jammer|ZOMBI --headless --wog M15_PalacetoPalaceSAS1 --start -302.6,103.5,9.5,90 --input 660~. --every 60 --zombie SPW_Zombie_Nurse.obj --omniscient SPW_Zombie_Nurse.obj --zpaf 0x100,400,1,0,1.0,10,1 --melee --sound --gore"
  "zombie_type_jammer_death|ZOMBI --headless --wog M15_PalacetoPalaceSAS1 --start -302.6,103.5,9.5,90 --input 420~. --every 60 --zombie SPW_Zombie_Nurse.obj --omniscient SPW_Zombie_Nurse.obj --zpaf 0x100,2000,1,0,1.0,10,1 --melee --sound --gore"
  "zombie_type_explosive_corpse|ZOMBI --headless --wog M10_TowerBeachtoTowerSAS1 --start -206,-108,-20.3,90 --input 360~. --every 30 --zapply LD_SPW_Beach_002 --zapply LD_Spawner_Explosif --zplace LD_Spawner_Explosif,-202.9,-104.9,-20.5,0 --zombie Explo --zombie Beach_002 --zpaf 0x100,300,1,6,0.5,0.1,1 --zpaf 0x100,40,1,0,2.0,1,1 --melee --sound"
  "pistol_shot|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity --input 60~.;40~RMB;2~RMB+LMB;10~RMB;2~RMB+LMB;60~RMB --every 4 --melee --sound"
  "pistol_shot_hud|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity --input 60~.;40~RMB;2~RMB+LMB;10~RMB;2~RMB+LMB;60~RMB --every 1000 --hud"
  "pistol_empty|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity --input 60~.;40~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;2~RMB+LMB;22~RMB;30~RMB --every 6 --melee --sound"
  "pistol_zombie|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,6.3,55.5,270 --local-second 8 --give WPN_HandGunBrowningMP_Entity --input 60~.;14~RMB~0,1;26~RMB;2~RMB+LMB;60~RMB --every 20 --melee --zombie Roaming_00"
  "crossbow_zombie|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,6.3,55.5,270 --local-second 0 --give WPN_Crossbow_Entity,1,9 --input 60~.;14~RMB~0,1;26~RMB;2~RMB+LMB;100~RMB --every 10 --melee --zombie Roaming_00"
  "crossbow_world|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,6.3,55.5,0 --give WPN_Crossbow_Entity,1,9 --input 60~.;14~RMB~0,1;26~RMB;2~RMB+LMB;100~RMB --every 10 --melee --ray-eye 80,30"
  "scope_crossbow|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,7.3,55.5,270 --give WPN_Crossbow_Entity,1,9 --input 60~.;80~RMB+Space;30~RMB;30~. --every 100 --drc"
  "scope_remington|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,7.3,55.5,270 --give WPN_Remington770_Entity,5,10 --input 60~.;80~RMB+Space;30~RMB;30~. --every 100 --drc"
  "scope_remington_sound|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,7.3,55.5,270 --give WPN_Remington770_Entity,5,10 --input 60~.;80~RMB+Space;30~RMB;30~. --every 1000 --drc --sound"
  "scope_remington_set|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,7.3,55.5,270 --give WPN_Remington770_Entity,5,10 --input 60~.;60~RMB+Space;40~RMB+W;2~RMB+W+LMB;150~RMB+W;2~RMB+R;200~RMB;30~.;60~W --every 10 --drc --melee"
  "scope_remington_look|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,7.3,55.5,270 --give WPN_Remington770_Entity,5,10 --input 60~.;60~RMB+Space;40~RMB+Space~0,-10;20~RMB+Space;30~RMB+Space~40,0;20~RMB+Space;2~RMB+Space+LMB;40~RMB+Space --every 10 --view --melee"
  "pistol_headshots|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,6.3,55.5,270 --local-second 8 --give WPN_HandGunBrowningMP_Entity --input 60~.;14~RMB~0,1;26~RMB;2~RMB+LMB;262~RMB;2~RMB+LMB;60~RMB --every 60 --melee --zombie Roaming_00 --sound"
  "pistol_body|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,6.3,55.5,270 --local-second 0 --give WPN_HandGunBrowningMP_Entity --input 60~.;34~RMB~0,1;6~RMB;2~RMB+LMB;2~RMB~0,1;32~RMB;2~RMB+LMB;2~RMB~0,1;28~RMB;2~RMB+LMB;2~RMB~0,1;32~RMB;2~RMB+LMB;2~RMB~0,1;32~RMB;2~RMB+LMB;60~RMB --every 60 --melee --zombie Roaming_00"
  "pistol_critical|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,5.8,55.5,270 --local-second 14 --give WPN_HandGunBrowningMP_Entity --input 60~.;6~RMB~0,1;140~RMB;2~RMB+LMB;40~RMB --every 60 --melee --zombie Roaming_00"
  "pistol_critical_forced|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,5.8,55.5,270 --local-second 0 --crit-roll --give WPN_HandGunBrowningMP_Entity --input 60~.;6~RMB~0,1;140~RMB;2~RMB+LMB;40~RMB --every 60 --melee --zombie Roaming_00"
  "pistol_critical_jammer|ZOMBI --headless --wog M15_PalacetoPalaceSAS1 --start -303.2,104.4,9.5,112.4 --crit-roll --give WPN_HandGunBrowningMP_Entity --input 20~.;6~RMB;42~RMB;2~RMB+LMB;60~RMB --every 30 --melee --zombie SPW_Zombie_Nurse.obj --omniscient SPW_Zombie_Nurse.obj"
  "pistol_far|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,-12,55.5,90 --local-second 4 --give WPN_HandGunBrowningMP_Entity --input 60~.;8~RMB~0,1;32~RMB;2~RMB+LMB;60~RMB --every 60 --melee --zombie Roaming_00"
  "rifle_shot_reload|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_LeeEnfield_Entity,5,10 --input 80~.;40~RMB;2~RMB+LMB;140~RMB;10~.;300~R --every 10 --melee --sound"
  "shotgun_reload|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_ShotGun01_Entity,1,6 --input 80~.;500~R --every 10 --melee --sound"
  "shotgun_benelli_reload|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_BenelliM4_Entity,5,6 --input 80~.;400~R --every 10 --melee"
  "shotgun_reload_aim|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_ShotGun01_Entity,1,6 --input 80~.;100~R;100~RMB;20~. --every 5 --melee"
  "shotgun_shots|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_ShotGun01_Entity,4,6 --input 80~.;40~RMB;2~RMB+LMB;100~RMB;2~RMB+LMB;100~RMB;2~RMB+LMB;100~RMB;2~RMB+LMB;60~RMB --every 5 --melee"
  "rifle_shots|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_Remington770_Entity,5,5 --input 80~.;40~RMB;2~RMB+LMB;150~RMB;2~RMB+LMB;150~RMB;2~RMB+LMB;150~RMB;2~RMB+LMB;60~RMB --every 10 --melee"
  "rifle_lee_shots|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_LeeEnfield_Entity,5,5 --input 80~.;40~RMB;2~RMB+LMB;150~RMB;2~RMB+LMB;150~RMB;2~RMB+LMB;150~RMB;2~RMB+LMB;60~RMB --every 10 --melee"
  # the fire modes' rumble and sounds (docs/gameplay/firearms.md 8.6): an automatic's held burst, its release and a
  # one-frame tap; an automatic emptied by a held burst, then pressed again; the pump shotgun's last round and dry click
  "auto_burst|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_MP5_Entity,30,0 --input 60~pad:on;45~pad:lt=255;40~pad:lt=255~pad:rt=255;40~pad:lt=255;1~pad:lt=255~pad:rt=255;40~pad:lt=255;60~pad:on --every 20 --melee --sound --rumble"
  "auto_burst_empty|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_AK47_Entity,5,0 --input 60~pad:on;45~pad:lt=255;60~pad:lt=255~pad:rt=255;20~pad:lt=255;2~pad:lt=255~pad:rt=255;30~pad:lt=255 --every 1000 --melee --sound --rumble"
  "shotgun_empty|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_ShotGun01_Entity,1,0 --input 80~pad:on;40~pad:lt=255;2~pad:lt=255~pad:rt=255;100~pad:lt=255;2~pad:lt=255~pad:rt=255;60~pad:lt=255 --every 1000 --sound --rumble"
  "pistol_reload_sprint|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity,3,9 --input 60~.;10~R;40~.;60~W+LShift --every 5 --melee"
  "pistol_reload_sprint_late|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity,3,9 --input 60~.;10~R;100~.;60~W+LShift --every 5 --melee"
  "shotgun_reload_sprint|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_ShotGun01_Entity,1,6 --input 80~.;10~R;120~.;60~W+LShift --every 5 --melee"
  "hunter_reload_one|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HunterShotGun_Entity,1,4 --input 80~.;300~R --every 5 --melee --sound"
  "hunter_reload_both|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HunterShotGun_Entity,0,4 --input 80~.;350~R --every 5 --melee --sound"
  "hunter_reload_aim|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HunterShotGun_Entity,0,4 --input 80~.;130~R;100~RMB;20~. --every 5 --melee"
  "hunter_reload_sprint|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HunterShotGun_Entity,0,4 --input 80~.;10~R;110~.;60~W+LShift --every 5 --melee"
  "hunter_shots_reload|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HunterShotGun_Entity,2,4 --input 80~.;40~RMB;2~RMB+LMB;60~RMB;2~RMB+LMB;60~RMB;10~.;350~R --every 5 --melee"
  "pistol_reload|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity,3,9 --input 60~.;240~R;30~. --every 6 --melee --sound"
  "pistol_reload_hud|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity,3,9 --input 60~.;240~R;30~. --every 1000 --hud"
  "pistol_reload_auto|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity,0,9 --input 60~.;40~RMB;2~RMB+LMB;300~RMB;30~. --every 6 --melee --sound"
  "pistol_reload_none|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity,3,0 --input 60~.;60~R;30~. --every 30 --melee"
  "inventory_rebirth|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --input 120~. --every 20 --melee --inventory --torch"
  "inventory_give|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 101,15 --give-item 1,8,30 --give-item 101,9,90 --give-item 6,1,120 --input 180~. --every 30 --melee --inventory"
  # Two single-item stacks: signal launches, bounce/rest, next grenade, then the bat.
  "throwable_grenade_repeat|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 81,1 --give-item 81,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;140~.;45~RMB;2~RMB+LMB;300~. --every 10 --inventory --melee --motion Projectile_ --sound"
  "throwable_molotov_flight|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 82,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;160~. --every 5 --inventory --melee --motion Projectile_ --sound"
  # The launch: 19 x the opening-angle curve at the view's pitch (0x1006B530: the owner's puppet's
  # sight, vt+0x2C), flown by MOTION's gravity (0,0,-20): a level flare lands ~13 m out.
  "throwable_flare_range|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,-12,55.5,90 --profile rebirth --give-item 85,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;80~. --every 5 --melee --motion Projectile_"
  # Three flares thrown level, 20 degrees up and 20 down: the curve's three speeds.
  "throwable_pitch_velocity|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 85,1 --give-item 85,1 --give-item 85,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;100~.;10~.~0,-11;45~RMB;2~RMB+LMB;100~.;20~.~0,11;45~RMB;2~RMB+LMB;100~. --every 1000 --melee"
  # Sprint held while aiming: no run while the aim is wanted (0x100ED280), so all three flares
  # leave the hand and are replaced, then the bat comes out (throwables.md 8).
  "throwable_sprint_aim|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 85,1 --give-item 85,1 --give-item 85,1 --input 60~.;1~WheelDown;90~.;45~W+LShift+RMB;2~W+LShift+RMB+LMB;100~W+LShift+RMB;2~W+LShift+RMB+LMB;100~W+LShift+RMB;2~W+LShift+RMB+LMB;120~W+LShift+RMB;90~. --every 10 --melee --inventory"
  # The last flare with no other stack, bat or Browning (the new profile): the spent item stays
  # in use, empty hands and the RELOAD prompt, as 0x100E5060 leaves it (known-bugs.md #201).
  "throwable_last_no_fallback|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile new --give-item 85,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;200~. --every 30 --melee --inventory --hud"
  # At 7 fps the throw's ratio steps 0.2857 -> 0.4286 over the flare's 0.3-0.4 release window:
  # no projectile, the flare kept (known-bugs.md #203, the original's frame order).
  "throwable_release_low_fps|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --fps 7 --give-item 85,1 --input 7~.;1~WheelDown;14~.;7~RMB;1~RMB+LMB;21~RMB;14~. --every 1 --melee"
  # Backpack slot 3 -> quick slot 1; the inventory's selection timer needs time between moves.
  "throwable_flare_quickslot|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1 --give-item 532,1 --give-item 85,1 --input 200~.;1~Tab;100~.;1~D;420~.;1~S;20~.;1~1;20~.;1~Tab;150~.;1~1;100~.;45~RMB;2~RMB+LMB;160~. --every 10 --inventory --melee --motion Projectile_ --sound"
  "grenade_damage|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 7,-7,55.5,90 --zplace Roaming_00,3.99,5,55.5,270 --profile rebirth --give-item 81,1 --input 60~.;1~WheelDown;89~.;1~.~0,200;45~RMB;2~RMB+LMB;450~. --every 20 --melee --sound --gore --motion Projectile_ --zombie Roaming_00"
  "grenade_props_impulse|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 7,-7,55.5,90 --zplace Roaming_00,3.99,5,55.5,270 --profile rebirth --give-item 81,1 --input 60~pad:on;1~pad:on~WheelDown;89~pad:on;1~pad:on~0,200;45~pad:lt=255;2~pad:lt=255~pad:rt=255;300~pad:on --every 10 --motion Package --rumble --sound"
  "grenade_props|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketIN --start 191.3,177.5,2.2,270 --profile rebirth --give-item 81,1 --input 60~.;1~WheelDown;89~.;1~.~0,200;45~RMB;2~RMB+LMB;420~. --every 10 --melee --sound --motion PFB_GPE_PHY_OfficeChair.obj"
  # Molotovs, fire, burning, water and the props (docs/gameplay/throwables.md 9-11). A molotov
  # broken on the room's far wall 3.1 m up: its burning liquid falls 0.2 s a metre, then the 6 s fire
  "molotov_wall|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 82,1 --input 60~.;1~WheelDown;89~.;1~.~0,-60;45~RMB;2~RMB+LMB;720~. --every 15 --explosions --melee --sound"
  # A molotov 2.7 m ahead in the subway: the player in its fire, a zombie set alight (the flinch, the
  # burn's ticks, its death by fire, the flames out after it, the BlackBurnt fade)
  "molotov_burn_zombie|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 7,-7,55.5,90 --zplace Roaming_00,3.99,5,55.5,270 --profile rebirth --give-item 82,1 --input 60~.;1~WheelDown;89~.;1~.~0,200;45~RMB;2~RMB+LMB;1200~. --every 30 --melee --gore --zombie Roaming_0 --explosions"
  # From the front swamp's bank: a flare and a molotov put out in the water (no flare, no fire)
  "flare_water_out|ZOMBI --headless --wog M04M05_FrontSwamptoFrontGates --start -115,-30,-4.9,180 --profile rebirth --give-item 85,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;300~. --every 4 --motion Projectile_ --explosions --sound"
  "molotov_water_out|ZOMBI --headless --wog M04M05_FrontSwamptoFrontGates --start -115,-30,-4.9,180 --profile rebirth --give-item 82,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;300~. --every 4 --motion Projectile_ --explosions --sound"
  # A swamp barrel shot twice with the Browning: 77 HP, its leak, the second shot, the RedBarrel fire
  "barrel_shot|ZOMBI --headless --wog M04M05_FrontSwamptoFrontGates --start -16,28.26,0,180 --give WPN_HandGunBrowningMP_Entity,3,0 --input 60~.;1~.~0,75;60~RMB;2~RMB+LMB;20~RMB;2~RMB+LMB;600~. --every 20 --destructibles --explosions --melee --sound"
  # The subway's gas tank shot once: 77 HP, 10 a second leaking, destroyed 2 s later, the TankGas
  # explosion on the player and two zombies, its minimap danger on and off
  "tank_leak|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 8.44,-1,55.5,90 --give WPN_HandGunBrowningMP_Entity,3,0 --drc-level 2 --input 60~.;1~.~0,75;60~RMB;2~RMB+LMB;300~. --every 10 --destructibles --explosions --melee --sound --minimap"
  # The Tower beach's barrel hit twice (--opaf): its fire sets off the gas tank 2.9 m away
  "barrel_chain|ZOMBI --headless --wog M10_TowerBeachtoTowerSAS1 --start -217.54,-63.5,-16,90 --opaf E4201952,0x101,77,1,1 --opaf E4201952,0x101,77,1,1.5 --input 600~. --every 30 --destructibles --explosions --melee --sound"
  "mine_place_return|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 303,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;402~. --teleport 5,-83.73,1,57.914,90 --teleport 7,-83.73,-4.8,57.914,90 --every 10 --mines --inventory --melee --sound"
  "mine_gas_station|ZOMBI --headless --wog M11_GasStationSAS1toGasStation --profile rebirth --start -150,97.85,-2.1,0 --input 360~. --teleport 2,-143.74,97.85,-2.1,0 --every 10 --mines --melee --sound"
  "mine_catacombs|ZOMBI --headless --wog M13_ChurchSewertoChurchCatacombs --profile rebirth --start 26.5,43.7,-9.64,90 --input 90~.;45~E;225~. --teleport 3,42.03,43.43,-9.64,0 --every 10 --mines --inventory --interact --melee --sound"
  "mine_zombie|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,1,55.5,90 --zplace Roaming_00,3.99,9,55.5,270 --omniscient Roaming_00 --zombie Roaming_00 --profile rebirth --give-item 303,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;500~. --teleport 4,3.99,-4,55.5,90 --every 10 --mines --melee --gore --sound"
  "mine_bullet|ZOMBI --headless --wog M11_GasStationSAS1toGasStation --start -147.5,97.8529,-2.1003,0 --give WPN_HandGunBrowningMP_Entity,3,0 --input 60~.;1~.~0,114;60~RMB;2~RMB+LMB;150~. --every 10 --mines --melee --sound"
  "mine_saves|check_mines.py"
  "world_loader|check_world_loader.py"
  # The loader's prefetch of the later slots (OT-0061, streaming.md 3.1): the groups of three states' trees sorted by
  # slot, the idle step's walk with every unit done at once (the groups in the set's order, each group's worlds
  # loaded and initialised once) and the walk cut by a request and taken up again, on the data
  "prefetch_plan|zd_dump --check-prefetch M01M02_SafeHouseRoomSASS M02_SupermarketSAS1 M06_PalacetoPalaceSAS1"
  # The window's asynchronous loader walking those groups while it is idle: the Palace's storage room opened after the
  # whole walk, after 15 frames (the walk cut), and with ZD_PREFETCH=0; the first visit's worker time printed
  "prefetch_first_visit|check_prefetch.py"
  "flare_lifetime|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 85,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;4600~. --every 120 --melee --sound --gore"
  "flare_attraction|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 7,-7,55.5,90 --zplace Roaming_00,3.99,5,55.5,270 --profile rebirth --give-item 85,1 --input 60~.;1~WheelDown;90~.;45~RMB;2~RMB+LMB;730~. --every 30 --melee --sound --zombie Roaming_00"
  "inventory_wheel|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --input 60~.;1~WheelDown;100~.;45~RMB;2~RMB+LMB;30~RMB;2~RMB+LMB;30~RMB;20~.;1~WheelUp;80~.;1~WheelDown;100~. --every 10 --melee --inventory --hud"
  "inventory_wheel_kept|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --input 40~.;1~WheelDown;80~. --every 10 --melee --inventory"
  "inventory_pickup|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -47.7,-11.41,57.93,180 --profile rebirth --input 30~.;40~E;560~. --every 30 --interact --inventory --hud"
  "inventory_pickup_floor|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start 12.23,-12.30,55.5,0 --profile rebirth --input 20~.~0,26;30~.;40~E;30~. --every 30 --interact --inventory"
  "inventory_pickup_subway|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -11.45,37.12,50.35,0 --profile rebirth --input 20~.~0,26;30~.;40~E;30~. --every 30 --interact --inventory"
  "inventory_pickup_upstairs|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -44.91,-37.40,62.95,180 --profile rebirth --input 20~.~0,8;30~.;40~E;30~. --every 30 --interact --inventory"
  "inventory_pickup_full|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -47.7,-11.41,57.93,180 --profile rebirth --give-item 202,1 --give-item 203,1 --give-item 204,1 --give-item 205,1 --give-item 206,1 --give-item 207,1 --give-item 208,1 --input 30~.;40~E;120~. --every 30 --interact --inventory --hud"
  "inventory_script_tests|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 1,5,60 --input 360~. --every 360 --seq"
  "inventory_quest_items|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 101,15,10 --give-item 520,1,30 --give-item 532,1,60 --give-item 101,3,90 --input 120~. --every 30 --seq --inventory --missions --mission activate,1,1,0.1"
  "inventory_backpack|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --input 200~.;1~Tab;150~.;1~Tab;150~. --every 25 --drc --seq --anim"
  # a pad (docs/player.md, The pad): Back (group 4: action 25) opens the backpack, B (group 1: the menus' 0x119) closes it
  "inventory_pad_close|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --input 200~pad:on;1~pad:Back;150~pad:on;1~pad:B;100~pad:on --every 50 --drc"
  # the pad's double presses (groups 23 / 24, 0x10005B80 read before its update, docs/gameplay/inventory.md 9.4):
  # in the screen D-pad left makes the pistol quick slot 1 ("24"), left again a frame later quick slot 3
  # ("35"); in the game left twice takes quick slot 3's pistol out (action 13 the frame after action 11's)
  "inventory_pad_quickslots|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --input 200~.;1~Tab;100~.;3~D;20~.;4~pad:on;3~pad:left;5~pad:on;3~pad:left;30~pad:on;1~Tab;100~.;4~pad:on;3~pad:left;5~pad:on;3~pad:left;100~pad:on --every 6000 --drc --inventory --hud"
  # the X (inventory.md 9.4, The close button): the left button pressed and released on the zone +0x5D0 closes the backpack
  "inventory_close_button|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --input 200~.;1~Tab;100~pointer=0.75,0.24;5~LMB~pointer=0.75,0.24;60~pointer=0.75,0.24 --every 50 --drc --mouse"
  # the carousel (inventory.md 9.4, The carousel): Tab, V twice (12 → 20 → 21), C three times (→ 20 → 12 → 32): the icons and titles
  # A dropped item put on the ground (0x100DEA90 -> 0x100DECD0, inventory.md 7.3): R on the Browning's rounds and on
  # the 870 (its drop sound, laid on its side), and the rounds left in the subway before its exit (gone with the area)
  "inventory_drop_ammo|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --give-item 101,15,50 --input 200~.;1~Tab;100~.;3~D;20~.;1~1;20~.;3~S;20~.;1~R;60~.;1~Tab;100~. --every 6000 --inventory --pickups Pick_Ammo"
  "inventory_drop_gun|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --give-item 2,1,50 --input 200~.;1~Tab;100~.;3~D;20~.;1~1;20~.;3~S;20~.;1~R;60~.;1~Tab;100~. --every 6000 --inventory --pickups Pick_Weapon --sound"
  "inventory_drop_area|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --profile rebirth --start -34.17,-44.4,60.9,270 --give-item 520,1,30 --give-item 532,1,40 --give-item 101,15,50 --teleport 8,-34.17,-50.4,60.9,270 --input 200~.;1~Tab;100~.;3~D;20~.;1~1;20~.;3~S;20~.;1~R;60~.;1~Tab;150~.;2~E;240~.;2~Enter;200~. --every 6000 --pickups Pick_Ammo --flow"
  "inventory_drop_leftover|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 101,18,30 --give-item 202,1,32 --give-item 203,1,34 --give-item 204,1,36 --give-item 205,1,38 --give-item 206,1,40 --give-item 207,1,42 --give-item 101,22,50 --give-item 101,18,55 --give-item 101,5,60 --input 120~. --every 6000 --inventory --pickups Pick_Ammo_Handgun"
  # The resources manager (loot.md 8): the supermarket's deal at the first frame with an inventory, map 5's
  # two items handed to its spawners, the second picked up after the script made area 1 the macro map's place
  "ressources_deliver|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketSAS1 --profile rebirth --teleport 1,-101.175,59.6,0.05,90 --input 62~.;30~E;60~. --every 6000 --ressources --pickups Ammo_Handgun"
  # A death deals again; after the rebirth's map and the gauges, 4 s later, the CCTV log for 2 s
  "ressources_death_log|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --profile rebirth --start -11,-14.278,60.92,180 --paf 0x1008001,1000,2 --paf-count 1 --input 500~.;2~Enter;1900~. --every 6000 --ressources --hud"
  # M02's park hub analysed by the scanner: its area (1) scanned for the manager
  "ressources_hub_scanned|ZOMBI --headless --wog M02_SupermarketSAS1 --drc-level 2,10 --mission activate,2,4,0.1 --teleport 0.3,-130.0,61.0,-4.2,90 --teleport 12,-114.0,67.03,0.2,270 --teleport 16,-72.81,83.6,0.5,270 --input 60~.;40~c;3~c~0,-10;257~c;300~.;120~.;40~c;10~c~0,-10;200~c;300~. --every 3000 --scanner --ressources"
  "inventory_carousel|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --input 200~.;1~Tab;100~.;1~V;60~.;1~V;60~.;1~C;60~.;1~C;60~.;1~C;60~. --every 50 --drc --hud"
  "inventory_mouse_hold|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --input 200~.;1~Tab;150~.;1~Tab;150~.;1~Esc;60~.;1~Esc;60~. --every 100 --mouse --drc"
  # the controller is made afresh with each actor (deviations.md T345): the touch zones in use after a rebirth's reinit come back to the
  # first life's count (9: the manager's six, the minimap's two, the inventory's whole-window zone), not 18 (nine leaked a reinit,
  # and after about fourteen the backpack's drag and the mashing never got a zone)
  "mouse_rebirth_zones|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --profile rebirth --start -11,-14.278,60.92,180 --paf 0x1008001,1000,2 --paf-count 1 --input 500~.;2~Enter;1000~. --every 100000 --mouse-zones"
  "mouse_area_zones|ZOMBI --headless --wog M02_SupermarketSAS1 --opening --area-change M02_SupermarketSAS1toSupermarketEXT,15,6 --input 1500~. --every 100000 --mouse-zones"
  # and the backpack's drag after the area change (the drag starts on the slot, 0 then 3; 24 zones in use with the backpack open)
  "mouse_area_drag|ZOMBI --headless --wog M02_SupermarketSAS1 --opening --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --give-item 101,20,50 --area-change M02_SupermarketSAS1toSupermarketEXT,15,6 --input 900~.;1~Tab;100~pointer=0.431,0.522;10~LMB~pointer=0.431,0.522;10~LMB~pointer=0.530,0.608;3~pointer=0.530,0.608;20~pointer=0.480,0.608;10~LMB~pointer=0.480,0.608;10~LMB~pointer=0.480,0.522;3~pointer=0.480,0.522;20~pointer=0.480,0.522 --every 100000 --mouse-zones --inventory"
  # Tab after a loot: the loot's end (282) signals the first person (list 9001) on the third-person puppet, which the
  # swap back leaves off with that signal in its kit; at the backpack's kneel the puppet is the actor's again, its
  # signals ignored in the update it takes over in (0x10071CC0, +0x2F4) and its kit run in that pass (0x601010):
  # the kneel's camera stays in the third person (the anim line's cam offset), not back at the eye
  "inventory_backpack_after_loot|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --teleport 0.5,4.318,-20.2,60.932,-90 --input 60~.;6~E;150~.;1~Tab;60~.;1~Tab;150~. --every 10 --drc --anim"
  # the SUB's dead body looted with the roamer placed behind: its punch's prepare takes the puncher slot, which closes the
  # loot screen (0x101FD4B0 -> 0x102ACC70(0, 0), no exit), and its punch's paf starts the third-person hit, behaviour 7
  # (0x100E16D0), which aborts the loot's interaction: the kneel ends (34 gone from frame 642), no stuck kneel
  "loot_body_punched|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -25.2,-12.6,60.95,270 --profile rebirth --give-item 520,1 --give-item 532,1 --zplace Roaming_00,-25.2,-8.5,60.95,270 --input 60~.;6~E;700~. --every 20 --drc --interact --melee"
  "inventory_backpack_displays|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --input 200~.;1~Tab;150~.;1~Tab;150~. --every 100 --drc --displays"
  "inventory_touch|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --input 200~.;1~Tab;100~pointer=0.45,0.5;5~pointer=0.45,0.5~2,1;3~pointer=0.46,0.51;2~LMB~pointer=0.46,0.51;3~LMB~pointer=0.5,0.52~5,1;2~pointer=0.5,0.52;20~pointer=0.5,0.52 --every 100 --mouse"
  # the drag and drop with the mouse (inventory.md 9.4, *The drag and drop*): the torch to an empty slot, the ammunition
  # onto the pistol (13/13, 13 left), the pistol onto the bat in hand (refused), a click selecting the pistol and 1 its
  # quick slot, the pistol dropped below the slots (its quick slot cleared)
  "inventory_drag|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --give-item 101,20,50 --input 200~.;1~Tab;100~pointer=0.431,0.522;10~LMB~pointer=0.431,0.522;10~LMB~pointer=0.530,0.608;3~pointer=0.530,0.608;20~pointer=0.480,0.608;10~LMB~pointer=0.480,0.608;10~LMB~pointer=0.480,0.522;3~pointer=0.480,0.522;20~pointer=0.480,0.522;10~LMB~pointer=0.480,0.522;10~LMB~pointer=0.431,0.608;3~pointer=0.431,0.608;20~pointer=0.480,0.522;2~LMB~pointer=0.480,0.522;5~pointer=0.480,0.522;2~1~pointer=0.480,0.522;20~pointer=0.480,0.522;10~LMB~pointer=0.480,0.522;10~LMB~pointer=0.5,0.8;3~pointer=0.5,0.8;20~pointer=0.5,0.8 --every 6000 --mouse --inventory"
  # a locker's key card dragged onto the backpack (the quest items take it, the locker empty)
  "inventory_drag_loot|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 532,1 --teleport 0.5,4.318,-20.2,60.932,-90 --input 60~.;6~E;150~.;5~pointer=0.431,0.522;10~LMB~pointer=0.431,0.522;10~LMB~pointer=0.30,0.48;2~pointer=0.30,0.48;30~pointer=0.30,0.48 --every 6000 --loot CasierHaut --drc --mouse --inventory"
  "inventory_keys|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --give-item 101,15,50 --input 200~.;1~Tab;100~.;3~D;20~.;1~1;20~.;3~S;20~.;1~R;20~.;3~A;20~.;1~1;40~.;3~D;20~.;3~W;20~.;1~2;20~.;1~Tab;100~.;1~2;60~. --every 25 --drc --inventory --hud"
  "inventory_loot_log|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 101,5,10 --give-item 202,1,20 --give-item 6,1,30 --give-item 101,3,40 --give-item 203,1,50 --input 620~. --every 100 --inventory --hud"
  "loot_badge_door|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 532,1 --teleport 0.5,4.318,-20.2,60.932,-90 --teleport 10,-33.8,-15.535,60.94,180 --input 60~.;6~E;200~.;6~E;100~.;2~Tab;240~.;60~.;6~E;200~. --every 6000 --loot CasierHaut --doors --interact --drc"
  # the game flow (docs/gameplay/flow/plan.md 2): the session's start, the level scripts' sequences, the missions and their banners
  "flow_session|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --opening --input 30~. --every 30 --flow"
  # The render parameters (docs/formats/postprocess.md, Timed cross-fades): the Nightmare's world blocks (2 s fades)
  # cross-fading from the defaults as the level starts, the kit's applied ones at once
  "cinematic_church_tracks|zd_bink --event-bindings CineEVT_RTC_RebirthChurch"
  "cinematic_params_fall|zd_bink --event-param-check CineEVT_RTC_MNm__M01_Nightmare_Fall MNm__M01_Nightmare_Fall_CINE.wor 1,144,154,201,342,439,445"
  "cinematic_params_capture|zd_bink --event-param-check CineEVT_RTC_CBrkLnChurch_MeetChavs CBrkLnChurch_MeetChavs_RTC_CINE.wor 1,150,300,450,600,750,900"
  "render_params_nightmare|ZOMBI --headless --wog M00_Nightmare --opening --input 200~. --every 200 --render-params"
  # The SFX manager's fades (docs/formats/postprocess.md, The fades): M00's exit, the title's fade to black (its frame
  # 264), black through the airlock's load (the reset's), M01's 2 s fade in at its start
  "fade_title_airlock|ZOMBI --headless --wog M00_Nightmare --start -21.87,-37.3,-40.1,270 --opening --input 30~.;2~E;700~. --every 700 --render-params --flow"
  # the same airlock's load: the game flow's loading text on the menu movie at its loading's end, hidden at the
  # set-up (0x101A0D00 -> 0x101A4420 / 0x101A6BC0; docs/gameplay/flow/streaming.md 4, The loading text)
  "loading_text_airlock|ZOMBI --headless --wog M00_Nightmare --start -21.87,-37.3,-40.1,270 --opening --input 30~.;2~E;700~. --every 700 --hud --flow"
  "flow_seq_safehouse|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --opening --input 600~. --every 600 --seq"
  "flow_seq_nightmare_zone|ZOMBI --headless --wog M00_Nightmare --start 46.32,-18.70,1.0,0 --opening --input 120~. --every 120 --seq"
  "missions_nightmare|ZOMBI --headless --wog M00_Nightmare --opening --input 720~. --every 720 --missions --hud"
  "missions_generator|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 660~. --every 660 --missions --mission activate,1,2,1 --custom-bits GPE_Generator,1,0,4"
  "missions_complete|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 420~. --every 420 --missions --mission activate,19,1,0.1"
  "flow_area_nightmare|ZOMBI --headless --wog M00_Nightmare --start -21.87,-37.3,-40.1,270 --opening --input 30~.;2~E;720~. --every 30 --flow --missions --mdf-active 0xADD19835,0x45,1,1,2.5"
  "flow_area_cinematic|check_area_cinematic.py"
  "video_loading_async|check_loading_video.py"
  "video_loading_sounds|check_loading_sounds.py"
  # no load (a new game, an area change, a save continued) starts the pad's page flip; the weapon's draw is the load's one page-turn-like sound (docs/gameplay/notebook.md 5)
  "load_no_page_flip|check_load_no_page_flip.py"
  # a level state's commit inside the viewer's own --play start (the constructor) leaves the viewer a live sound world, not the replaced one
  "play_start_commit|check_play_start_commit.py"
  "flow_area_subway|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -34.17,-50.4,60.9,270 --mission activate,2,1,0.1 --input 30~.;2~E;240~.;2~Enter;60~. --every 30 --flow --missions"
  "streaming_palace_kitchen|ZOMBI --headless --wog M06_PalacetoPalaceSAS1 --start -238.97,105.5,3.0,90 --input 30~.;40~S;30~.;40~W;2~E;150~. --every 30 --flow --doors"
  "streaming_safehouse_m02|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -48.5,1.4,57.9,0 --mission activate,2,1,0.1 --mission validate,2,1,0.5 --input 300~. --every 60 --flow --seq --missions --doors"
  # package 6: the Nightmare through its trigger zones in order (its spawners' methods), the airlock, the Safe House.
  # At teleport 7 (the shaft's top) the fall cinematic starts action 505 (behaviour 0x23, frames 422-1058), which carries
  # the player down the shaft; the route waits for it and its weapon raise (to 1155), then goes on from teleport 8
  # at 20 s (the same points, 12 s later; E and the title's stand-in 12 s later too)
  "flow_nightmare_run|ZOMBI --headless --wog M00_Nightmare --opening --teleport 3,46.3,-19.46,1.73,180 --teleport 4,27.0,-18.9,-0.09,180 --teleport 5,20.2,-18.85,-0.09,180 --teleport 6,0.9,-30.6,1.4,180 --teleport 7,-2.81,-25.82,0.7,180 --teleport 20,-0.4,-23.9,-29.4,180 --teleport 21,-3.0,-24.65,-29.8,90 --teleport 22,-0.76,-7.76,-32.16,180 --teleport 23,-17.4,-7.8,-36.7,180 --teleport 24,-22.0,-11.7,-36.7,270 --teleport 25,-21.9,-16.8,-36.7,270 --teleport 26,-22.4,-23.5,-40.1,270 --teleport 27,-22.3,-26.3,-40.1,270 --teleport 28,-22.3,-33.0,-40.1,270 --teleport 29,-21.87,-37.3,-40.1,270 --input 1770~.;2~E;900~. --every 60 --flow --seq --missions --zombies --mdf-active 0xADD19835,0x45,1,1,31.5"
  # The shaft entered on foot (two approaches, no teleport near it): the fall cinematic places the player, the airlock opens
  "john_doe_persistence|check_john_doe_persistence.py"
  "nightmare_shaft|check_nightmare_shaft.py"
  # package 6: the Safe House's first dialogues with their voices (the radio's clicks, the scripts waiting on them), and the subtitles
  "dialogs_safehouse|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --opening --input 2400~. --every 1200 --seq --missions --dialogs --sound"
  "dialogs_subtitles|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --opening --input 1200~. --every 1200 --dialogs --sound --subtitles"
  # The rebirth film's line (CineEvt_RebirthVIDEO's cue at 564: CineTXT_Rebirth's rank 2, a variant group, sub 0)
  "dialogs_rebirth_film|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -11,-14.278,60.92,180 --paf 0x1008001,1000,2 --paf-count 1 --input 500~.;2~Enter;700~. --every 1200 --flow --dialogs"
  # The mission's reminder once the rebirth's wake-up hands the controls back (0x102E8B50 -> 0x102E72C0)
  "dialogs_rebirth_reminder|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -11,-14.278,60.92,180 --mission activate,2,1,0.1 --paf 0x1008001,1000,2 --paf-count 1 --input 500~.;2~Enter;1300~. --every 3000 --flow --dialogs --missions"
  # The dialogues the gamecode starts itself (docs/gameplay/flow/dialogues.md 8): the first-time item lines and their
  # save, John Doe's handover skip, the objectives' voice lines, the level change ending the voice
  "dialogue_sources|check_dialogue_sources.py"
  # The death screen taken off the HUD_MENU movie at the death's exit (0x1019EE40 -> 0x101A6A40) and the jamming off
  "ui_death_screen_exit|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -11,-14.278,60.92,180 --paf 0x1008001,1000,2 --paf-count 1 --input 500~.;2~Enter;300~. --every 3000 --flow --hud"
  "horde_m03|ZOMBI --headless --wog M03M04_SafeHouseRoomSASS --start -74.01,10.3,57.91,0 --mission activate,3,1,0.1 --mission validate,3,1,0.2 --zpaf 0x100032,1000,6,6,16,1,40 --input 3100~. --every 600 --seq --missions"
  # package 6: M01 run through its objectives (the kit, the generator, the CCTV brief looked at, the previous tenant's
  # room, the bat, John Doe killed and looted (the bug-out bag), back to the room)
  "m01_run|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 520,1,400 --custom-bits GPE_Generator,1,0,10 --teleport 20,-78.82,2.08,57.92,0 --teleport 30,-47.03,-7.8,57.91,0 --give-item 6,1,1920 --zpaf 0x100032,1000,6,6,34,1,1 --loot-zombie 38 --teleport 44,-78.82,2.08,57.92,0 --input 2700~. --every 900 --seq --missions --flow"
  "m02_safehouse|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give-item 520,1,400 --custom-bits GPE_Generator,1,0,10 --teleport 20,-78.82,2.08,57.92,0 --teleport 30,-47.03,-7.8,57.91,0 --give-item 6,1,1920 --zpaf 0x100032,1000,6,6,34,1,1 --loot-zombie 38 --teleport 44,-78.82,2.08,57.92,0 --teleport 50,-36.65,-0.78,60.91,270 --teleport 52,-33.6,-15.5,60.94,180 --give-item 523,1,3500 --teleport 62,-34.17,-50.4,60.9,270 --input 3130~.;2~E;498~.;2~E;140~.;2~E;300~.;2~Enter;300~. --every 900 --seq --missions --flow --doors"
  "m02_supermarket|ZOMBI --headless --wog M02_SupermarketSAS1 --drc-level 2,10 --mission activate,2,4,0.1 --teleport 0.3,-130.0,61.0,-4.2,90 --teleport 12,-114.0,67.03,0.2,270 --teleport 16,-72.81,83.6,0.5,270 --input 60~.;40~c;3~c~0,-10;257~c;300~.;120~.;40~c;10~c~0,-10;200~c;300~. --every 300 --scanner --missions --dialogs"
  # package 6, the scanner (docs/gameplay/scanner.md 8): after the kit (the pad's level 2), C held and the
  # view turned down onto a Safe House ammunition box (detected in 0.5 s, the HUD's scanner and tags); M02's
  # supermarket Prepper door scanned from SAS1, the view turned up onto it (analysed, the hack armed with the
  # Prepper's line, 5 s later hacked and open)
  "scanner_pickup|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -47.7,-11.41,57.93,180 --give-item 520,1,30 --input 100~.;10~.~0,10;10~.;40~c;4~c~0,10;106~c;60~. --every 60 --scanner --hud"
  # two Safe House wood planks half a metre apart (docs/gameplay/scanner.md 4): the first scanned, the view
  # turned onto the second, which takes the focus once nearer the centre (the scanned one is no longer
  # favoured once its scan is over); turned during the first's scan, that one keeps the focus until done
  "scanner_pick_nearest|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -47.7,-11.41,57.93,0 --give-item 520,1,30 --input 100~.;12~.~0,10;10~.;40~c;40~c;10~c~4,1;60~c --every 6000 --scanner"
  "scanner_pick_during_scan|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -47.7,-11.41,57.93,0 --give-item 520,1,30 --input 100~.;12~.~0,10;10~.;40~c;5~c;10~c~4,1;60~c --every 6000 --scanner"
  # the Safe House room's zombie, the view on its torso (Spine1 + 0.2 m along its horizon, 0x101D8B20):
  # focused and detected at level 2 (the pickable's own point, at its feet, isn't the zombie's)
  "scanner_zombie|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -47.7,-11.41,57.93,0 --give-item 520,1,30 --input 100~.;40~c;45~c~-4,1;60~c --every 6000 --scanner"
  # the virucide (docs/gameplay/scanner.md 4.1, 8, zombie_types.md 13): the auto-injector (507) held from the start,
  # empty as M06's pickup gives it (m_Pickable_CapacityCount 0), so the subway's zombies roll it at their spawn at
  # 0.4 + 0.05 x the registrations since the last carrier: the first roll counts ten (0.9) and a fourth without a
  # carrier would be past 1, so carriers whatever the random table gives; the scanner's opening lights them green
  # and, at level 3, the office zombie's analysis too when its own roll made it one
  "scanner_virucide|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -3.31,-17.5,60.95,270 --drc-level 2,10 --drc-level 3,105 --give-item 507,0,0 --input 110~.;100~c;30~. --every 6000 --scanner"
  # the pad raised and lowered with the sounds: the scanner's loop, and no landing once the actor's first-person
  # puppet is back (0x100DB340 reads the actor's puppet of kind 0, the third-person one while it's swapped in)
  "scanner_lowered_sound|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -47.7,-11.41,57.93,180 --drc-level 2,10 --input 60~.;90~c;90~. --every 6000 --scanner --sound"
  # the scanner's HUD on an analysed container and zombie (0x101D9960, 0x101DA670, 0x101DA1B0): the subway's
  # locker ("Rack") at level 3, its contents' line "Key Card"; a virucide carrier, M06's lab patient (its spawner's
  # policy), "Infected (Virucide Positive)" with its loot's line "Empty"
  "scanner_container_hud|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --teleport 0.5,4.318,-20.2,60.932,-90 --drc-level 2,10 --drc-level 3,80 --input 60~.;40~c;30~c~0,10;60~c --every 6000 --scanner --hud"
  "scanner_virucide_hud|ZOMBI --headless --wog M06_BunkerDocLabSASStoBunkerDocLab --teleport 0.5,-42.4,-42.3,0.1,254 --drc-level 2,10 --drc-level 3,50 --input 60~.;30~c;20~c~0,4;60~c;30~. --every 6000 --scanner --hud"
  # the scripts' scanner tests (docs/gameplay/scanner.md 7): M06's lab, the doc's patient (SPW_ZombieAScanner)
  # analysed at level 3, Test_ZombieScanState (0x1023DAE0, m_ScanType 5) completes SEQ_M06_Retour_Labo's step 7
  # and validates the mission's objective 6. The patient roams a 0.5 m disc (m_RoamingRadius 0.5: the hub roams
  # for any radius above 1e-7, 0x100B4880) and the scripted input holds the view still, so --zroam pins it at
  # its spawn (a fixture: zombies.md 5.11)
  "scanner_script_scan_state|ZOMBI --headless --wog M06_BunkerDocLabSASStoBunkerDocLab --teleport 0.5,-42.4,-42.3,0.1,254 --drc-level 2,10 --drc-level 3,50 --zroam SPW_ZombieAScanner,0 --zombie SPW_ZombieAScanner --input 60~.;30~c;20~c~0,4;200~c;30~. --every 6000 --scanner --missions"
  # the minimap's lists (docs/gameplay/minimap.md 2): the Safe House room's objectives listed at their start
  # and off as theirs aren't active, its four floors, its area texts; the player's floor -1 and its plan
  # rendered; M01's first objective listed as it's activated
  "minimap_lists|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 400~. --every 6000 --minimap"
  # the minimap's manual sonar (minimap.md 4.4): the pad at level 2, T after the 3 s cycle: the sonar's
  # start, the zombie's dot and its sound, its end
  "minimap_sonar|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -3.31,-17.5,60.95,270 --drc-level 2,10 --input 200~.;2~t;200~. --every 6000 --minimap"
  # the scanner's mark on the minimap (minimap.md 5): the virucide's carrier analysed at level 3 is marked;
  # the automatic sonar from level 3 (4.4)
  "minimap_markers|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -3.31,-17.5,60.95,270 --drc-level 2,10 --drc-level 3,105 --give-item 507,1,0 --input 110~.;100~c;150~. --every 6000 --minimap"
  # the same zombie scanned at level 2, where zombies are only detected: detected for good (state 2), its
  # mark the loot zombie's all the same (0x101DBA40 marks a persistent pickable whichever result, minimap.md 5)
  "minimap_markers_detected|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -3.31,-17.5,60.95,270 --drc-level 2,10 --give-item 507,1,0 --input 110~.;100~c;150~. --every 6000 --minimap --scanner"
  # The Gas Station device jams on approach. One Browning hit destroys it and clears the static.
  "minimap_radio_jammer|ZOMBI --headless --wog M11_GasStationSAS1toGasStation --start -158,97.16,-2.1,180 --give WPN_HandGunBrowningMP_Entity,3,0 --input 60~.;1~.~0,150;60~RMB;2~RMB+LMB;180~. --drc-level 2,10 --give-item 520,1 --give-item 532,1 --every 60 --sound --bullets --ray-eye 119,5"
  # the Safe House's manhole to the supermarket (macro_map_travel's input): the level change drops the Safe
  # House's floors, whose plans' destructors take their entries out by their gone references (0x102DCAD0),
  # and lists the supermarket's three floors alone (minimap.md 2)
  "minimap_travel|ZOMBI --headless --wog M01M02_SafeHouseRoomToSUB --start -77.91,-8.42,58.03,240 --give-item 520,1,0 --give-item 532,1,0 --drc-level 2,10 --shortcut 2,20 --input 30~.;20~0,10;5~.;1~e;60~.;20~pad:lx=32000;60~.;1~e;30~.;1~e;110~.;1~enter;300~. --every 6000 --minimap"
  # the opening's second objective's icon (minimap.md 4.5) following the player's walk (miniMapObj_0's
  # place each frame), its arrow (miniMapObjArrow_0) from the corridor's teleport, and back in the room the
  # arrow's element freed under the wrong name (#181) with its clip hidden (miniMapObjArrow_0.visible = 0)
  "minimap_objective_arrow|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --drc-level 2,10 --teleport 13.0,-62.0,-10.0,57.93,180 --teleport 14.0,-83.72,-5.06,57.91,100 --input 720~.;60~W;120~. --every 6000 --minimap --hud"
  # the macro map (docs/gameplay/flow/macro_map.md): macro_map_carousel Tab and V five times to "6 - MY
  # MAP" (application 24), the stick's scroll, Q's close
  # The shipped M09 OUT FROM CCTV sequence completes 18.2 at app 27's closing state.
  "cctv_office_mission|ZOMBI --headless --wog M09_SafeHouseRoomSASS --profile rebirth --drc-level 3,5 --give-item 520,1,5 --give-item 532,1,5 --mission activate,18,2,0.25 --teleport 8,-79,2.14,57.95,0 --input 540~.;1~E;150~.;1~Q;260~. --interact --drc --seq --missions --every 6000"
  "macro_map_carousel|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --give-item 520,1,30 --give-item 532,1,40 --input 200~.;1~Tab;100~.;1~V;60~.;1~V;60~.;1~V;60~.;1~V;60~.;1~V;60~.;30~pad:ly=32000;30~.;1~q;60~. --every 6000 --macro-map --drc --hud"
  # macro_map_unlock the supermarket's locked manhole ("UNLOCK SHORTCUT"): E opens the mashing (application
  # 30, mode 1), E mashed until it succeeds: the manhole unlocked (0x101B3AB0), the shortcut discovered (the
  # sewer flags of its levels), its prompt "TAKE SHORTCUT"
  "macro_map_unlock|ZOMBI --headless --wog M02_SupermarketSASS --start -41.9,104.2,0.0,300 --give-item 520,1,0 --give-item 532,1,0 --drc-level 2,10 --input 30~.;20~0,12;5~.;1~e;40~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;1~e;3~.;60~. --every 6000 --macro-map --drc --interact"
  # macro_map_travel the Safe House's manhole (E: the travel), the supermarket's shortcut discovered
  # (--shortcut), the stick's pick of level 1, E's popup, E's yes, a second later the snapshot and the level
  # change in mode 3, the supermarket's arrival restoring the map's state (0x10214A30) before its script
  # sets the current place
  "macro_map_travel|ZOMBI --headless --wog M01M02_SafeHouseRoomToSUB --start -77.91,-8.42,58.03,240 --give-item 520,1,0 --give-item 532,1,0 --drc-level 2,10 --shortcut 2,20 --input 30~.;20~0,10;5~.;1~e;60~.;20~pad:lx=32000;60~.;1~e;30~.;1~e;110~.;1~enter;100~. --every 6000 --macro-map --flow --drc"
  "scanner_pad_turn|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -47.7,-11.41,57.93,180 --drc-level 2,10 --input 60~.;60~c;10~c~40,0;80~c --every 10 --view"
  "scanner_hack|ZOMBI --headless --wog M02_SupermarketSAS1 --drc-level 2,10 --teleport 0.3,-130.0,61.0,-4.2,90 --input 60~.;40~c;3~c~0,-10;257~c;600~. --every 120 --scanner --doors --dialogs"
  # the same hack's blinking red lamps: a beep each second from the arming to the hack (SynchronizedBlink)
  "door_hack_blink|ZOMBI --headless --wog M02_SupermarketSAS1 --drc-level 2,10 --teleport 0.3,-130.0,61.0,-4.2,90 --input 60~.;40~c;3~c~0,-10;257~c;100~. --every 120 --scanner --seq --sound"
  "pistol_zoom|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity --input 60~.;40~RMB;40~. --every 2 --melee --sound"
  "pistol_recoil|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --give WPN_HandGunBrowningMP_Entity --input 60~.;40~RMB;2~RMB+LMB;18~RMB;2~RMB+LMB;18~RMB;2~RMB+LMB;18~RMB;2~RMB+LMB;18~RMB;2~RMB+LMB;60~RMB --every 3 --melee"
  "physics_rays|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,3.3,55.5,270 --local-second 4 --input 60~. --every 60 --ray-eye 60,30 --ray-eye 60,30,0x52801,8 --ray 60,3.99,3.6,57,0,0,-3 --ray 60,3.99,3.6,55.6,0,-10,0,0x52801,5 --ray 60,3.99,3.6,57,0,0,-3,1,3"
  "physics_rays_room|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 60~. --every 60 --ray-eye 60,40 --ray 60,-60,8,58.5,0,0,-2"
  "motion_overlap|zd_physics --motion-overlap-check"
  # the library's rays with the query flags' 0x2 (the hits from inside and the exits) against a sphere and a capsule
  # (0x8EF7A8, 0x8EF094, 0x8EECD8), and the entity-list cast of the ragdoll's push ray (0x87E910, motion.md 4.4)
  "motion_ray_exits|zd_physics --motion-ray-exits-check"
  # MPR (0x91ACF0) on a non-finite pair: the exe's loops never end on it (the freeze of the user's live play, a burning zombie's
  # ragdoll box centred at z NaN), the guard of deviation 15 ends them with no overlap; 30,000 random finite pairs answer the same with
  # and without it (the check kills its own unguarded run after 10 s)
  "mpr_non_finite|check_mpr_non_finite.py"
  "motion_mpr_sweep|zd_physics --motion-mpr-sweep"
  # the library's triangle-against-box overlap test (0x8CD280, the per-triangle test of the box-mesh overlap 0x91EE90) against the exe's own answers on 6,000 synthetic cases (tools/motion_tribox_golden.py)
  "motion_tribox|zd_physics --motion-tribox-check tools/motion_tribox_golden.txt"
  # the triangle-mesh routines against the exe's own answers on 160 invented meshes built by the exe's loader under the emulator
  # (tools/motion_mesh_golden.py): the AABB trees (0x889880) byte for byte, their box walk (0x886F40) and segment walk (0x886F60)
  # in order (3,840 and 5,760 queries), and the sphere and box overlaps of a mesh (the pairs' vt+8, 0x91CF20 / 0x91EE90, a
  # query's, and their vt+4, 0x91C940 / 0x91E730, a zone's: 3,840 cases)
  "motion_mesh|zd_physics --motion-mesh-check tools/motion_mesh_golden.txt"
  # the pairs a body ignores while it overlaps (0x726080: a .mtn-flag-0x800 body leaving keyframed or switching its collision on; the post-frame's re-test 0x72A600), in a MOTION world of the manager's classes
  "motion_ignore|zd_physics --motion-ignore-check"
  # the sphere/capsule pair routines (0x925C90, 0x926680, 0x92D100) against the exe's own results on 416 synthetic pairs
  "motion_pairs|zd_physics --motion-pairs-check tools/motion_pairs_golden.txt"
  # the broadphase's k-d tree (0x8E2610: its build, joins, moves and leaves, its splits, collapses and rotations, its box walk 0x9132D0 and segment walk 0x913A60) against the exe's own tree run under the emulator (tools/motion_tree_golden.py): the hash of the tree's words after each update and the proxies of each walk in order, 30 scenarios
  "motion_tree|zd_physics --motion-tree-check tools/motion_tree_golden.txt"
  # LyN's sweep-and-prune manager (0xB7ED10 .. 0xB85B00: the references, their endpoints in three sorted lists, the pair bits and each reference's pairs in order, the queue, the suspended references and the frame's trim) against the exe's own manager run under the emulator (tools/snp_golden.py): the hash of the manager's words after each change and the pairs of references in order, 40 scenarios
  "snp|zd_physics --snp-check tools/snp_golden.txt"
  # the DYN's max-step walk (the mesh reaper 0x6B87A0 and the edge adjacency 0x52A5D0) and its sphere-against-triangle sweep (Wml 0xBBA750) against the exe's own results: 1,780 walks and 5,000 sweeps on invented meshes
  "reaper_golden|zd_physics --reaper-check tools/reaper_golden.txt"
  # K3D_geometric's ray cast (0x512940: the sound fields' area ray, with its octree walk, cached triangle and scaled transforms) against the exe's own results on 3,600 casts of invented meshes (tools/geo_ray_golden.py)
  "geo_ray|zd_physics --geo-ray-check tools/geo_ray_golden.txt"
  # the same pairs in a library world: a sphere or capsule dropped on a static sphere or capsule comes to rest on it (3 cm)
  "motion_pairs_settle|zd_physics --motion-pairs-settle"
  # the CCD pass (docs/formats/motion_library.md 7): the constraint's rows, its points, and the sphere/capsule
  # contact queries against spheres, capsules, boxes and triangles, against the exe's own results on 1,680
  # synthetic cases (tools/motion_ccd_golden.py)
  "motion_ccd|zd_physics --motion-ccd-check tools/motion_ccd_golden.txt"
  # a capsule or a sphere shot at 40-80 m/s at a 1 cm wall: held with the shape's CCD flag, through without it
  "motion_ccd_world|zd_physics --motion-ccd-world"
  "motion_check|zd_physics --motion-check"
  "motion_files|zd_physics --motion Fixed_Part_skeleton.mtn --motion PFB_GPE_PHY_DetergentDrum.mtn"
  "motion_zombie_bones|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,5.5,55.5,-90 --input 70~. --every 35 --zombie Roaming_00 --motion Third_Z"
  "physics_stand|zd_physics --wog M01M02_SafeHouseRoomSASS --frames 60 --quiet"
  # the DYN's pair test reads the object's sector range (0x602FE0): the room's floors out of it, the player falls through
  "physics_range|zd_physics --wog M01M02_SafeHouseRoomSASS --frames 60 --quiet --cob-out-of-range DEC_MAP"
  "physics_wall|zd_physics --wog M01M02_SafeHouseRoomSASS --speed -3,0 --frames 120 --quiet"
  "motion_drop|zd_physics --wog M01M02_SafeHouseRoomSASS --motion-drop --frames 400"
  "motion_ragdoll_zcmd|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,5.5,55.5,-90 --input 300~. --every 10 --zombie Roaming_00 --zcmd 1:0x32,0;1:0x33,1.0 --motion zombie --sound"
  "zombie_ragdoll_kill|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,9,55.5,270 --local-second 4 --zombie Roaming_00 --zpaf 0x100032,400,6,6,9,1,1 --input 960~. --every 60 --melee --sound --motion zombie"
  "zombie_ragdoll_getup|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start 3.99,9,55.5,270 --local-second 4 --zombie Roaming_00 --zpaf 0x100032,65,6,6,9,0.55,4 --input 960~. --every 120 --melee --motion zombie"
  "player_corpse_push|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -0.57,6.5,55.5,270 --input 150~.;100~W;60~. --every 10 --motion Casual_Third_Z_M_Fat"
  # The floating zones (docs/gameplay/water.md 2): the front swamp's props in the water at load
  # (their buoyancy, the zone's ripples), and a zombie killed in 1.2 m of water (its ragdoll's
  # entry, the splash's sound, the corpse floating up)
  "water_prop_float|ZOMBI --headless --wog M04M05_FrontSwamptoFrontGates --start -126,-28,-5,270 --input 300~. --every 30 --motion Water"
  "water_corpse_float|ZOMBI --headless --wog M04M05_FrontSwamptoFrontGates --start -126,-28,-5,270 --input 600~. --every 30 --motion Trader_Third --zplace Template(\$95D)_7,-124,-36,-7.6,90 --zpaf 0x100032,400,6,6,2,1,1 --sound"
  # The characters' water (docs/gameplay/water.md 3-5): the player falls into 1.2 m of swamp water
  # (the splash, the ripple, the deep entry, behaviour 0x58 and the bag over the head) and wades
  # out east (the deep exit, the water footsteps by depth, the bag put back); a zombie wading
  # after it (its ripple, its hands' splashes, the water walk's speed); a BRQ water curtain's
  # water on the lens; a zombie killed in the swamp (its living ripple replaced by the blood under
  # the water at its death, held while it floats)
  "water_player_deep|ZOMBI --headless --wog M04M05_FrontSwamptoFrontGates --start -126,-28,-5,0 --input 240~.;300~W --every 15 --water --sound"
  "water_zombie_wade|ZOMBI --headless --wog M04M05_FrontSwamptoFrontGates --start -126,-28,-5,270 --input 400~. --every 30 --water --zombie Template(\$95D)_7 --zplace Template(\$95D)_7,-124,-36,-7.6,90 --gore"
  "water_lens_curtain|ZOMBI --headless --wog MBukPaBRQ_TopoDAYNIGHT --start -3.44,44.65,-7.5,0 --input 240~. --every 20 --water"
  "water_corpse_blood_fx|ZOMBI --headless --wog M04M05_FrontSwamptoFrontGates --start -126,-28,-5,270 --input 1200~. --every 300 --water --zombie Template(\$95D)_7 --zplace Template(\$95D)_7,-124,-36,-7.6,90 --zpaf 0x100032,400,6,6,2,1,1 --gore"
  "motion_chain|zd_physics --wog M01M02_SafeHouseRoomSASS --motion-chain --frames 300"
  "motion_chain_powered|zd_physics --wog M01M02_SafeHouseRoomSASS --motion-chain powered --frames 150"
  # the level's props (MOTION package 6): at rest from the start, pushed by the player's zone
  "props_rest|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --input 600~. --every 60 --motion PHY --sound"
  "prop_package_push|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -3.72,5.2,55.5,270 --input 30~.;90~W;60~. --every 10 --motion PFB_GPE_PHY_Package.obj --sound"
  "prop_cone_push|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -0.50,6.2,55.5,270 --input 30~.;90~W;60~. --every 10 --motion WetFloorCone.obj --sound"
  "prop_drum_push|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -47.8,-5.77,57.92,180 --input 30~.;120~W;30~. --every 10 --motion DetergentDrum --sound"
  "strip_curtain_walk|ZOMBI --headless --wog M08_SupermarketEXTtoSupermarketIN --start 184.663,179.654,2.179,15.4 --input 30~.;90~W;120~. --every 20 --motion RideauPlastique"
  "freezer_carcass_walk|ZOMBI --headless --wog M08_SupermarketEXTtoSupermarketIN --start 203.418,187.850,2.180,121.5 --input 30~.;90~W;120~. --every 10 --motion RottenMeat_Base"
  # the weapons' hits on the props (MOTION package 7: the queries on MOTION's bodies): a pistol shot
  # pushes the package (0x1003C2E0), a bat swing knocks the office chair (0x100675AC)
  "pistol_prop_push|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -3.72,5.2,55.5,270 --give WPN_HandGunBrowningMP_Entity --input 60~.;32~RMB~0,5;6~RMB;2~RMB+LMB;60~RMB --every 10 --melee --motion PFB_GPE_PHY_Package.obj"
  "bat_prop_knock|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketIN --start 191.3,177.5,2.2,270 --give WPN_BaseballBat_Entity --input 60~.;40~RMB;2~RMB+LMB;100~RMB --every 10 --melee --gore --motion PFB_GPE_PHY_OfficeChair.obj"
  # what holds each prop at 5 s (--motion-support: FLOAT over nothing, SUNK into a surface), in the
  # subway and in the supermarket, where the hanging bottles are static litter (known-bugs.md #104)
  "props_support_subway|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --input 300~. --every 300 --motion-support PHY"
  "props_support_supermarket|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketIN --start 202.0,183.0,2.2,194 --input 300~. --every 300 --motion-support PHY"
  # SLib type-1 pitch insert (0x5F6B90): the scan-door beep is x3.174098, not the raw card sample.
  "sound_door_hack_pitch|zd_sound --kit GPE_Door_Metal_Prepper_Beep.snk --item 2 --seconds 2.5 --every 1.033333 --render /tmp/zdecomp-regress-door-hack-pitch.wav"
  "sound_pitch_steps|zd_sound --kit 8B00FDA5 --item 0 --switch Material=Concrete --global 11=3 --seconds 2 --every 0.4 --render /tmp/zdecomp-regress-pitch-steps.wav"
  "sound_steps|zd_sound --kit 8B00FDA5 --item 0 --switch Material=Concrete --global 11=3"
  "sound_filter_distance|zd_sound --inspect-set Wea_Imp_Bullet_Dirt"
  # the Safe House loudspeaker's voices inherit their model set's aux sends: the room's reverb (aux 0) and aux 1
  "sound_intercom_sends|zd_sound --inspect-set VO_ACT2_M04_WORL_02_PREP_SAF_0006870"
  "sound_room_reverb|zd_sound --wog M01M02_SafeHouseRoomSASS --source-set GPE_Alarm_Warning --source -80,4,59 --source-only --camera -76,4,59 --stop-source-at 3.3 --seconds 4.25 --render /tmp/zdecomp-regress-sound-room-reverb.wav"
  "sound_room_mix|check_room_mix.py"
  "ambience_area_boundaries|check_area_ambience.py"
  # a zone-mode kit tests its activator's position: the Front Gates' distant screams (an object activator with no key) never play
  "sound_zone_activator|check_zone_activator.py"
  # the Brick Lane street's sets are all gone from the SAS3 metro 15 s after the player leaves the street
  "sound_underground_ambience|check_underground_ambience.py"
  "nursery_followups|check_nursery_followups.py"
  "sound_propagation_flags|check_audio_propagation_flags.py"
  "sound_lab_fence|check_lab_fence_audio.py"
  "sound_ravens_music|check_ravens_music.py"
  # M10 Tower catacombs (known-bugs / T333): the crawler of LD_SPW_Canalisation, the music 0.7 s after it and no stinger up
  # front (the stinger kit's object is in an inactive sector); the stinger when the player reaches it; the Boouh scare's
  # own stinger from its own sector; the outro at the kill
  "sound_tunnel_crawler|check_tunnel_crawler.py"
  "sound_helmet_ejection|check_helmet_ejection.py"
  "sound_propagation_clear|zd_sound --wog M01M02_SafeHouseRoomSASS --source-set Wea_Imp_Bullet_Dirt --source -76,8,59 --source-only --camera -76,4,59 --seconds 2 --probe-propagation --render /tmp/zdecomp-regress-sound-propagation-clear.wav"
  "sound_propagation_wall|zd_sound --wog M01M02_SafeHouseRoomSASS --source-set Wea_Imp_Bullet_Dirt --source -72,4,59 --source-only --camera -76,4,59 --seconds 2 --probe-propagation --render /tmp/zdecomp-regress-sound-propagation-wall.wav"
  # a sorted sequence's stop (docs/formats/sound.md, Play modes): the Prepper pad's scanner loop stopped at 1.5 s
  # plays its StartStop set's stop file, HUD_DRC_Scanner_Stop_01, the empty slot's hold left by the mode flag 0x40
  "sound_sequence_stop|zd_sound --kit HUD_DRC_Scanner.snk --item 1 --seconds 2.5 --stop-at 1.5 --render /tmp/zdecomp-regress-sound-sequence-stop.wav"
  # The other play modes (docs/formats/sound.md, Play modes): a random sequence's loop count (the recovery breath),
  # the gapless chains (modes 2 and 3) with their stops, and the world's pause fade and reinit
  "sound_chain_source|zd_sound --selftest-chain"
  "sound_play_modes|check_play_modes.py"
  # The sound fields' global update, the bind progressions (every type, sampled over its box) and the aux slot 1 echo
  # (docs/formats/sound.md, Sound fields, Runtime)
  "sound_snf_global|check_snf_global.py"
  "sound_snf_binds_market|zd_sound --wog M02_SupermarketEXTtoSupermarketSAS1 --scan-binds"
  "sound_snf_binds_nightmare|zd_sound --wog M00_Nightmare --scan-binds"
  # The type 4 (perimeter) shape: the Tower beach's UnderPerimeter binds and the Brick Lane street's, sampled over their
  # boxes, and the listener walked across them (the beds' levels)
  "sound_snf_binds_tower|zd_sound --wog M10_TowerBeachtoTowerSAS1 --scan-binds"
  "sound_snf_binds_gas|zd_sound --wog M11_GasStationtoGasStationSAS1 --scan-binds"
  "sound_snf_perimeter|check_snf_perimeter.py"
  "sound_echo|zd_sound --selftest-echo"
  # SLib random draws and gain tables (Sound/SLib/Resources/Set.cpp: the weighted draw 0x5CA5E0, the random multi-player's pick 0x5EB6F0, the
  # start delay 0x5C9510, the pitch insert 0x5F6C10) and the gain tables (linearToMb 0x5C2C30, log10 0x5C4BB0) against the exe's own
  # functions on the shared table, 8,259 results with the cursor at many starts, to the bit (tools/sound_rng_golden.py)
  "sound_rng|zd_sound --rng-check tools/sound_rng_golden.txt"
  # The sound kits' pieces against the exe's own code under an x86 emulator (tools/sound_kit_golden.py): the random point of an event zone
  # (0x775940: the localizer mode 1's place for a sound, 900 results, the boxes to the bit)
  "sound_kit|zd_sound --kit-check tools/sound_kit_golden.txt"
  # The sets' insert type 27 (SA-026): a zombie voice heard from the side or behind the listener gets the micro's angle curves (Curves_Mic_Vol,
  # Curves_Mic_Filt: -12 dB and 5 kHz behind); a set without the insert is not moved by the angle
  "sound_mic_angle|zd_sound --selftest-mic-angle"
  # SLib's object events (SA-012: 0xC31AA0 cases 0xE .. 0x12): the sets that follow an object are stopped or held by their flags (0x100 / 0x200 /
  # 0x400 for the object's death and apply, 0x800 / 0x1000 for its sector)
  "sound_object_events|zd_sound --selftest-object-events"
  # Propagation's keyed probes (SA-016, 0x5CFC50 / 0x5D06E0 / 0x5D00C0): the sounds that follow one object share one probe, kept 5 s after the last
  # of them (taken back by a new one), 0x40 of them at most
  "sound_keyed_probes|zd_sound --selftest-keyed-probes"
  # The probe's perceived point (0x5D0310: the sound is heard from where the path leaves the listener, turned towards it a cycle at a time)
  # and the followers by angle (0x5CF960 / 0x5CD610: probes within 15 degrees of a leader share its direction for up to 2 s; SA-016)
  "sound_propagation_followers|zd_sound --selftest-propagation-followers"
  # The probe made ahead of any sound (slib::ai vt+0x150 = 0xC33640 -> 0x5CD200, SA-021): the door's first shake makes its keyed probe at
  # the frame of its Shake sound, a second shake none (selftest above: the grace list, the cap)
  "sound_door_probe|check_sound_door_probe.py"
  # The sound manager's list of fields across an area change (SA-019, SoundAreaForManager's BeforeDestroy_CB 0x102A5F00): the new state's only
  "sound_manager_fields|check_sound_manager_fields.py"
  # The gamecode's sound classes and fields no shipped data reaches (SA-017, 018, 028, 029, 030, 034): the camera control TV, the chill manager and
  # effect, the ravens' impact effects, the language slot, the unread, empty and stale fields; the DLL's code and the data
  "sound_gamecode_census|check_sound_gamecode_census.py"
  # Dialogue ducking (SA-001, SA-011): the kit SND_Dialog_Ducking of _kit_interne is a run-time object whose kit modifier is stepped at its
  # object's turn; while a line plays the music, ambience, zombies, GPE, weapons and player buses sit at SMX_DIALOG_Ducking's offsets
  "sound_dialogue_ducking|check_dialogue_ducking.py"
  # The Prepper's wake-up voice in the Safe House (the loudspeaker: no speaker object, the set's sends to the room's reverb and echo slots, the
  # room mix's reverb; live report 2026-11-24): the data path of the line, not the effects' loudness (SA-024)
  "sound_wake_intercom|check_wake_intercom.py"
  # a set whose file carries spare bytes after its sections (PC_Fs_Male_Walk_Wood, 0x208 bytes for sections of 0x160) loads: the exe reads a resource by its header's sizes
  "sound_walk_wood|zd_sound --inspect-set PC_Fs_Male_Walk_Wood"
  # the spans the shipped items play (0x8368F0, census.md 3): exactly the door punch's plays a part of its track list
  "animation_item_spans|zd_dump --check-item-spans"
  # the scene-mix group states the sound kits' mode 7 reads (0x5C8A20, 0x5DF210, 0x6E1770) and the custom play limit (0x6E1690)
  "sound_mix_state|zd_sound --selftest-mix-state"
  # the scene mixes' mixer pieces (docs/sound_audit/gaps.md, area A: SA-002 the exclusive-ducking cap, SA-003 tag 19, SA-004 per-file
  # levels and excluded files, SA-005 the no-effect class 3 and the slot's fade-out, SA-006 group inserts 0 and 2, SA-007 the 3D curves,
  # SA-008 the sends, SA-009 the Doppler and cone inserts, SA-022 the stop request) against the exe's arithmetic, and every shipped
  # mix's tags 14, 17, 18, 19 and 20 against an independent walk of the data (tools/sound_smx_tags.py)
  "sound_mixer|zd_sound --selftest-mixer"
  "sound_scene_mix_tags|check_scene_mix_tags.py"
  # SLib's voices (docs/sound_audit/gaps.md, area F): every default.cfg key the exe reads and its default (SA-023), the urgent fade of a stolen
  # set (0x5C8500), the 90-channel polyphony budget (0x5D18B0), the emulation of quiet sets (0x5C8CC0), the wall clock apart from the frame
  # time (SA-033, 0x5C1EC0) and an instance's playback clock (SA-020, slib::ai vt+0x7C)
  "sound_voices|zd_sound --selftest-voices"
  # what the shipped sound data reaches: the insert types, user-insert targets, group inserts, histories, kit modes and limit kinds (docs/formats/sound.md, Not done)
  "sound_census|zd_sound --scan-census"
  # Every shipped sound kit's trigger method against the registered ones (docs/deviations.md T283): the unregistered ones are listed
  "sound_kit_triggers|ZOMBI --headless --kit-triggers"
  "sound_propagation_door_closed|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -77.5,11.156,57.922,0 --input 252~. --every 1000 --sound-probe Zmb_Bsc_M1_Vox_Hit_Door_LightGrowl.set,-73,11.156,59.2 --sound-probe-every 60 --sound-wav /tmp/zdecomp-regress-zombie-door-closed.wav"
  "sound_propagation_door_open|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --start -77.5,11.156,57.922,0 --input 30~.;2~E;220~. --every 1000 --doors --sound-probe Zmb_Bsc_M1_Vox_Hit_Door_LightGrowl.set,-73,11.156,59.2 --sound-probe-every 60 --sound-wav /tmp/zdecomp-regress-zombie-door-open.wav"
  # The music (docs/formats/sound.md, Music): the Nightmare's escape through flow_nightmare_run's
  # teleports, the exit door's outro at the E press; the subway's anxiety when the roamer sees the
  # player (the chill faded out under it), held by the pause menu and back; the death's music, the
  # recap's, and the rebirth's reinit ending it
  "sound_music_nightmare_exit|ZOMBI --headless --wog M00_Nightmare --opening --teleport 3,46.3,-19.46,1.73,180 --teleport 4,27.0,-18.9,-0.09,180 --teleport 5,20.2,-18.85,-0.09,180 --teleport 6,0.9,-30.6,1.4,180 --teleport 7,-2.81,-25.82,0.7,180 --teleport 20,-0.4,-23.9,-29.4,180 --teleport 21,-3.0,-24.65,-29.8,90 --teleport 22,-0.76,-7.76,-32.16,180 --teleport 23,-17.4,-7.8,-36.7,180 --teleport 24,-22.0,-11.7,-36.7,270 --teleport 25,-21.9,-16.8,-36.7,270 --teleport 26,-22.4,-23.5,-40.1,270 --teleport 27,-22.3,-26.3,-40.1,270 --teleport 28,-22.3,-33.0,-40.1,270 --teleport 29,-21.87,-37.3,-40.1,270 --input 1770~.;2~E;900~. --every 300 --music --sound-sources"
  # Open the alarm door from the street, then place the player in the warehouse sound-field area.
  "sound_music_supermarket|ZOMBI --headless --wog M02_SupermarketEXTtoSupermarketIN --start 16.55,109.55,1,90 --teleport 8,202,183,2.2,194 --input 75~.;2~E;700~. --every 60 --music --seq --interact --sound-sources"
  # The shipped object volumes drive the vending machine and metal junk sounds.
  "sound_trigger_nightmare_foley|ZOMBI --headless --wog M00_Nightmare --opening --teleport 3,1.155,-6.207,-33.299,0 --teleport 5,-21.777,-26.785,-40.176,0 --input 450~. --every 60 --sound-sources"
  "sound_music_anxiety_pause|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -5.01,8.13,55.5,-20 --input 300~.;1~Esc;240~.;1~Esc;240~. --every 30 --music --flow"
  "sound_music_death_rebirth|ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --start -11,-14.278,60.92,180 --paf 0x1008001,1000,2 --paf-count 1 --input 500~.;2~Enter;700~. --every 120 --flow --music"
  "video_decode|zd_bink"
  # The full-screen Bink worker (0x6AF890) at a 60 Hz clock: one late update skips frames, the last
  # frame's time ends the clip
  "video_bink_worker|zd_bink --worker-check LOGO_UBI_ZOMBIU.bik"
  # 0x842CB0 between keys (m_snapFlags 0x20) and copying a scale (0x10), on synthetic keys
  "video_eve_snapshot|zd_bink --snapshot-check"
  "video_front_end_boot|ZOMBI --headless --front-end-probe"
  "video_front_end_skip|ZOMBI --headless --front-end-skip-probe"
  # CP02: a fresh New Game through M00's exit to the Safe House, the Prepper Pad taken, then the generator: the
  # generator's lights off until it runs, on after (the probe exits 1 otherwise)
  "front_opening_generator|ZOMBI --headless --front-end-opening-probe"
  "video_front_end_start_music|ZOMBI --headless --front-end-probe --front-end-frames 55 --sound"
  "video_front_end_idle_camera|ZOMBI --headless --front-end-idle-probe"
  # The start screen's idle movie (OT-1193, 0x101AE920 / 0x101A7800 / 0x101A7690): the 30 s idle time, what does and
  # doesn't reset it, any key or pad button and the film's end back to the start screen, the music off and on
  "front_end_attract|check_front_attract.py"
  # Which device the movies' glyphs are drawn for (docs/player.md, The pad; deviations.md T356): the start screen's
  # prompt with and without a pad, the last device used, a door prompt shown after the keyboard and after the stick
  "glyph_device|check_glyph_device.py"
  "video_front_end_options|ZOMBI --headless --front-end-options-probe --front-end-frames 160"
  "ui_cursor_mouse|ZOMBI --headless --front-end-mouse-probe --front-end-frames 160"
  "ui_pause_navigation|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --input 120~.;1~Esc;20~.;1~Down;20~.;1~Enter;60~.;1~Esc;60~.;1~Esc;30~.;30~W --flow --hud --every 20"
  "ui_pause_sounds|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --input 120~.;1~Esc;20~.;1~Down;20~.;1~Enter;60~.;1~Enter;60~.;1~Right;20~.;1~Esc;60~.;1~Esc;60~.;1~Enter;30~.;1~Esc;30~.;1~Esc;30~.;30~W --sound --flow --every 20"
  "ui_pause_quit_menu|ZOMBI --headless --front-end-input 29~.;1~Enter;40~.;1~Enter;60~.;1~Enter;40~.;1~Enter;150~.;1~Enter;100~.;1~Esc;20~.;1~Up;20~.;1~Enter;20~.;1~Left;20~.;1~Enter;150~.;1~Up;20~.;1~Enter;30~.;1~Left;20~.;1~Enter;60~. --front-end-frames 760"
  "ui_pause_quit_top|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --input 120~.;1~Esc;20~.;1~Up;20~.;1~Enter;20~.;1~Left;20~.;1~Enter;100~. --flow --every 100"
  "ui_pause_quit_start|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --input 120~.;1~Esc;20~.;1~Up;20~.;1~Enter;20~.;1~Left;20~.;1~pad:Start;40~.;30~W --flow --hud --every 20"
  "ui_pause_focus|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --profile rebirth --input 120~.;30~unfocused;30~. --flow --every 30"
  "ui_pause_dialog_gate|ZOMBI --headless --wog M01M02_SafeHouseRoomSASS --input 300~.;1~Esc;600~.;1~Esc;600~. --every 1500 --dialogs --sound --flow"
  "video_front_end_remap|ZOMBI --headless --front-end-remap-probe --front-end-frames 240"
  "ui_menu_wrap|ZOMBI --headless --front-end-input 29~.;1~Enter;40~.;1~Up;10~.;30~Down;20~.;1~Down;20~.~1,0~pointer=0.15,0.4;20~.~pointer=0.15,0.4 --front-end-frames 200"
  "ui_menu_remap_clamp|ZOMBI --headless --front-end-input 29~.;1~Enter;40~.;1~Down;10~.;1~Enter;60~.;1~Down;10~.;1~Down;10~.;1~Enter;60~.;1~Down;10~.;1~Down;10~.;1~Enter;60~.;300~Down;20~.;300~Up;20~.;1~LMB~pointer=0.5,0.97;20~.;1~LMB~pointer=0.5,0.97;20~.;1~LMB~pointer=0.5,0.02;20~. --front-end-frames 1400"
  "ui_menu_slots_banner|ZOMBI --headless --front-end-input 29~.;1~Enter;40~.;1~Enter;60~.;1~Down;20~.;1~Up;20~.;1~Enter;20~.;1~Down;20~.;1~Left;20~.;1~Right;20~.;1~Left;20~.;1~Enter;40~. --front-end-frames 400 --sound"
  "video_newgame_skip_sound|ZOMBI --headless --front-end-input 29~.;1~Enter;40~.;1~Enter;60~.;1~Enter;40~.;1~Enter;150~.;1~Enter;300~W;100~. --front-end-frames 720 --sound"
  # The same new game left to play, with the subtitles option on: the intro voice's subtitle events reach the video movie (HUD_VIDEO)
  "video_intro_subtitles_text|ZOMBI --headless --front-end-input 29~.;1~Enter;40~.;1~Enter;60~.;1~Enter;40~.;1~Enter;1000~. --front-end-frames 1200 --sound --dialogs --subtitles"
  "ui_menu_credits_music|ZOMBI --headless --front-end-input 29~.;1~Enter;40~.;1~Down;10~.;1~Enter;60~.;1~Up;10~.;1~Enter;120~.;1~Esc;120~. --front-end-frames 600 --sound"
  "ui_menu_display_default|ZOMBI --headless --front-end-input 29~.;1~Enter;40~.;1~Down;10~.;1~Enter;60~.;1~Down;10~.;1~Down;10~.;1~Down;10~.;1~Enter;60~.;1~Down;20~.;1~Down;20~.;1~Down;20~.;1~Down;20~.;1~Down;20~.;1~Right;20~.;1~Delete;20~.;1~Esc;80~. --front-end-frames 560"
  # Closing a popup must unregister its mouse hit target before hovering Display values.
  "ui_menu_hover_after_popup|ZOMBI --headless --front-end-input 29~.;1~Enter;40~.;1~Up;10~.;1~Enter;10~.;1~Esc;10~.;1~Up;10~.;1~Enter;60~.;1~Down;10~.;1~Down;10~.;1~Down;10~.;1~Enter;60~.;1~Down;10~.;1~Down;10~.;60~.~1,1~pointer=0.40,0.55;1~Down;10~.;60~.~1,1~pointer=0.40,0.55 --front-end-frames 480"
  "ui_menu_hover_value|ZOMBI --headless --front-end-input 29~.;1~Enter;40~.;1~Down;10~.;1~Enter;60~.;1~Down;10~.;1~Down;10~.;1~Down;10~.;1~Enter;60~.;1~.~1,1~pointer=0.15,0.30;10~.~pointer=0.15,0.30;1~.~1,1~pointer=0.15,0.35;10~.~pointer=0.15,0.35;1~.~1,1~pointer=0.15,0.40;10~.~pointer=0.15,0.40;1~.~1,1~pointer=0.15,0.45;10~.~pointer=0.15,0.45;1~.~1,1~pointer=0.15,0.50;10~.~pointer=0.15,0.50;1~.~1,1~pointer=0.15,0.55;10~.~pointer=0.15,0.55;1~LMB~pointer=0.15,0.55;10~.~pointer=0.15,0.55;1~LMB~pointer=0.6,0.55;10~.~pointer=0.6,0.55;40~Right~pointer=0.6,0.55 --front-end-frames 500"
  "video_event_lists|zd_bink --event-lists-check"
  "video_event_play_all|zd_bink --event-play-all-check"
  "video_event_components|zd_bink --event-components-check"
  "all_event_components|zd_bink --all-event-components-check"
  "video_intro_transport|zd_bink --transport-check CineEVT_INTRO.tre"
  # The sound clock (SA-020: 0x770B90, 0x770770, 0x6FF170, 0x839CD0): the event's first sound track is advanced first, takes the playback
  # position of its sound, and every other track follows it. The audio started at once, and 30 frames late (the picture waits); a transport
  # given a sound that loops every half second (the other tracks are walked back with it)
  "video_sound_clock_intro|zd_bink --event-sound-clock-check CineEVT_INTRO 1,30,31,32,60,120,300 0"
  "video_sound_clock_late_audio|zd_bink --event-sound-clock-check CineEVT_INTRO 1,30,31,32,60,120,300 30"
  "video_sound_clock_loop|zd_bink --transport-sound-check CineEVT_INTRO.tre 0.5"
  "video_audio_tracks|zd_bink --audio-audit"
  "video_cctv_event|zd_bink --event-play-check CineEVT_CCTVmonitor_MB_M01_BOB_Intro"
  "video_cina_bucket15|zd_bink --cina-play-check CineEvt_seauanim 15"
  "video_cina_bucket34|zd_bink --cina-play-check CineEvt_seauanim 34"
  "video_outro_audit|zd_bink --event-audit CineEVT_Outro_EvacFinal.tre"
  "video_outro_pose|zd_bink --cina-play-check CineEVT_Outro_EvacFinal 1"
  "video_bunker_pose_start|zd_bink --event-pose-check CineEVT_BK_CBukBunker_DocPiqure 8"
  "video_bunker_pose_later|zd_bink --event-pose-check CineEVT_BK_CBukBunker_DocPiqure 100"
  "video_outro_pose_blend|zd_bink --event-pose-check CineEVT_Outro_EvacFinal 575"
  # The ending film's zombie crowd walks: the animation cues' spec flag 4 moves the object by the magic box (0x841F30); the
  # walkers are sampled at frames 1, 290 and 727, and the check fails when fewer than ten moved or one ends off its authored spot
  "video_outro_walk|zd_bink --event-walk-check CineEVT_Outro_EvacFinal 290 727"
  # The rebirth wake-up's camera holds each of its four shots (cue flag 0x10, 0x83E2F0/0x83FF60)
  # and cuts at event frames 50, 90 and 130 (60 Hz): sampled on both sides of each cut
  "video_rebirth_camera_cuts|zd_bink --cina-play-check CineEVT_RTC_Rebirth_FirstSurvival 1,49,51,89,91,129,131,190"
  "fire_check|zd_fire --check"
  # FIRe's tessellator against ZOMBI.exe's own code (docs/formats/fire.md 8.7): fills, strokes and the
  # scale's routines, every vertex to the bit
  "fire_tess|zd_fire --tess-check tools/fire_tess_golden.txt"
  # what the nine movies' shapes ask of it, and the branches they reach (the golden cases must reach
  # them too)
  "fire_tess_shapes|zd_fire --shapes"
  "fire_tess_reached|zd_fire --tess-all --tess-coverage"
  # FIRe's gradient ramp texture against the exe's own code (docs/formats/fire.md 8.9): every size and texel
  # of invented gradients, run under an emulator; and what the shipped movies' gradients and masks are
  "fire_ramp|zd_fire --ramp-check tools/fire_ramp_golden.txt"
  # FIRe's number arithmetic and conversions against the exe's own code (docs/formats/fire.md 8.11): the
  # formatter, the decimal parser, the power-of-ten scaler and +, -, *, / at the x87's three precisions,
  # run under an emulator on invented numbers
  "fire_number|zd_fire --number-check tools/fire_number_golden.txt"
  # FIRe's 16.16 matrices against the exe's own code (docs/formats/fire.md 8.13): the concatenation, the inverse,
  # the point and vector transforms and the stage's matrix, run under an emulator on invented matrices
  "fire_matrix|zd_fire --matrix-check tools/fire_matrix_golden.txt"
  "fire_gradients_census|zd_fire --gradients"
  "fire_masks|zd_fire --masks"
  "texts_check|zd_dump --check-texts"
  "fire_draws|zd_fire --movie HUD --draws"
  # the text layout of the other movies' fields (docs/formats/fire.md 4: wrapping, alignment, the
  # pen's rounding, the clip of overflowing text), as their timelines place them
  "fire_draws_menu|zd_fire --movie HUD_MENU --draws"
  "fire_draws_commander|zd_fire --movie HUD_COMMANDER --draws"
  "fire_draws_asymetric|zd_fire --movie HUD_ASYMETRIC --draws"
  "fire_draws_drc_application|zd_fire --movie HUD_DRC_APPLICATION --draws"
  # the same turn without a window: autoflip's answers, the pair of masks the draw hands the device (a mask around the
  # masked page, a nested mask inside it) and no script error (setMask used to raise one and stop the script)
  "fire_notebook_flip_run|zd_fire --run HUD_DRC_APPLICATION --frames 2 --event setInitalizeEvent 0 0 --event displayNotebookEvent 1 --event addNotebookPagesEvent start --event addNotebookPagesEvent '' --event addNotebookPagesEvent news_0 --event addNotebookPagesEvent '' --event addNotebookPagesEvent end --event setSummaryEntriesEvent '' NEWSPAPERS '' '' '' '' --event UpdateNotebookEvent -100.00 -192.00 --frames 5 --call mc_notebook.autoflip --get mc_notebook.preflip --call mc_notebook.autoflip --get mc_notebook.flip --frames 3 --draws"
  # the markup of every language of every text line (the HTML the movies' text fields would parse, fire.md 8.10): tags,
  # attributes, the <img> sources and the one file that holds them (Multiplayer_texts.txd), the entities
  "text_markup|zd_dump --check-text-markup"
  # every text line (.oli) the .txd files list parses with its 32 languages (the four version 1 lines of Tuto.txd and the 240
  # lines whose last languages follow the data section's size included), and every variant an entry names is an entry of
  # its own file (OT-0016, OT-0018)
  "text_lines|zd_dump --check-text-lines"
  # every .lig parses; the lights with the flag 0x10000 (the torch's spots) are given their kept values back by the
  # light modifier's init (0x505910, docs/player.md Shadow): the totals and that each one is restored
  "lights_initial|zd_dump --check-lights"
  "fire_run_all|zd_fire --run-all 300"
  "fire_run_prompt|zd_fire --run HUD --frames 2 --event setInitalizeEvent 0 0 --event setKeyMappingEvent 2 E --event displayActiveTextEvent 1 0 OPEN '' '' '' --frames 1 --tree mc_cross_hud.cross_hud.button_down --tree mc_cross_hud.cross_hud.mc_down --frames 7 --tree mc_cross_hud.cross_hud.button_down --tree mc_cross_hud.cross_hud.mc_down --frames 10 --tree mc_cross_hud.cross_hud.button_down --tree mc_cross_hud.cross_hud.mc_down --get mc_cross_hud.cross_hud.button_down.easing --event displayActiveTextEvent 0 0 '' '' '' '' --frames 15 --get mc_cross_hud.cross_hud.button_down._y --get mc_cross_hud.cross_hud.button_down._alpha --get mc_cross_hud.cross_hud._visible"
  # FIRe's own mouse feed (docs/formats/fire.md 8.12): a pointer move in the stage's pixels reads back as _xmouse /
  # _ymouse (0 before the first), a press and a release too
  "fire_pointer|zd_fire --run HUD_DRC_APPLICATION --frames 2 --get _xmouse --get _ymouse --pointer move 640 360 --get _xmouse --get _ymouse --pointer press 100 50 --get _xmouse --get _ymouse --pointer release 853 479 --get _xmouse --get _ymouse"
  "nav_nmob_delay|zd_nav --nmob-delay-check"
  "nav_moving_lift|check_moving_navigation.py"
  "dyn_lift_ride|check_lift_ride.py"
  "nav_lift_arrival|check_lift_arrival.py"
  "dyn_lift_puppets|check_lift_puppets.py"
  "nav_check|zd_nav --check"
  "nav_paths|zd_nav --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --path 3.992,2.135,56.021:-20,8,61.3 --path 3.992,2.135,56.021:-60,-5,58.5 --path -60,-5,58.5:-27.8,12.55,61.3 --path 3.992,2.135,56.021:25,-20,52 --project 25,-20,55 --project 0,0,60 --tris"
  "nav_sweep|zd_nav --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --sweep 300"
  # Pilot's segment-link geometry against the numbers ZOMBI.exe's own code makes of the same inputs
  # (tools/pilot_edge_golden.py, an x86 emulator), then the 18 sound-layer segment links in the states
  # that load them: what is made, a path across one, the propagation probe's cutoff with and without
  "nav_edge_geometry|zd_nav --edge-golden-check tools/pilot_edge_golden.txt"
  "sound_navlinks|check_sound_navlinks.py"
)
# The Vulkan backend's SPIR-V check (docs/after-finishing/vulkan-backend.md, section 5; tools/check_vulkan_spirv.py): only in a build
# configured with -DZD_VULKAN=ON, which has the finishing tool and the finished modules beside the app. No GPU is needed.
[[ -x $BIN/zd_spirv_finish && -d $BIN/shaders/vulkan ]] && TEXTS+=("vulkan_spirv|check_vulkan_spirv.py")

run_render() {
  local name=$1 env=$2 args=$3
  [[ -n $ONLY && $name != *$ONLY* ]] && return
  local save_dir=$(mktemp -d -t "zd-regress-$name")
  local a=(${=args})
  a=("${(@)a//\~/ }")  # the input scripts' spaces are written as ~ above
  local e=(${=env})
  e=("${(@)e//\~/ }")
  if [[ -n $env ]]; then
    env ZD_SAVE_DIR=$save_dir ZD_CONFIG_DIR=$save_dir/config ${e[@]} $APP --data $DATA --size 1280x720 ${a[@]} --screenshot $OUT/$name.png > $OUT/$name.log 2>&1
  else
    ZD_SAVE_DIR=$save_dir ZD_CONFIG_DIR=$save_dir/config $APP --data $DATA --size 1280x720 ${a[@]} --screenshot $OUT/$name.png > $OUT/$name.log 2>&1
  fi
  rm -rf "$save_dir"
  echo "rendered $name"
}

run_text() {
  local name=$1 cmd=$2
  [[ -n $ONLY && $name != *$ONLY* ]] && return
  local save_dir=$(mktemp -d -t "zd-regress-$name")
  local a=(${=cmd})
  local tool=${a[1]}
  local rest=(${a[2,-1]})
  rest=("${(@)rest//\~/ }")
  # stdout is block-buffered into the pipe and stderr isn't, so mixing them put a warning wherever
  # stdout's buffer happened to flush, even inside a line: stderr goes after stdout instead
  local filter=" ms\b|[0-9]+ archives|^[0-9-]+ [0-9:.]+ "
  {
    if [[ $tool == check_data_census.py || $tool == check_abi_null_slots.py || $tool == check_pause_gate.py || $tool == check_zombie_difficulty.py || $tool == check_zombie_kit_families.py || $tool == check_chase_voice.py || $tool == check_weapon_level_switch.py || $tool == check_dialogue_sources.py || $tool == check_uturn.py || $tool == check_hit_feedback.py || $tool == check_idle_variation.py || $tool == check_script_methods.py || $tool == check_front_gates_fire.py || $tool == check_vault_vent.py || $tool == check_fauna.py || $tool == check_sequencer_bypass.py || $tool == check_ending.py || $tool == check_circus_drop.py || $tool == check_circus_presentation.py || $tool == check_final_presentation.py || $tool == check_object_scale.py || $tool == check_credits.py || $tool == check_survivor_corpse.py || $tool == check_crossbow_head.py || $tool == check_torch_handoff.py || $tool == check_torch_cutscene.py || $tool == check_palace_fire.py || $tool == check_corpse_attachments.py || $tool == check_rain_death.py || $tool == check_dee_letters.py || $tool == check_fatal_fall.py || $tool == check_john_doe_persistence.py || $tool == check_nightmare_death.py || $tool == check_new_game_survivor.py || $tool == check_circus.py || $tool == check_event_execs.py || $tool == check_nursery_environment.py || $tool == check_nursery_star_projector.py || $tool == check_horde_trigger.py || $tool == check_room_mix.py || $tool == check_nursery_approach.py || $tool == check_mission_items.py || $tool == check_nursery_manager.py || $tool == check_audio_propagation_flags.py || $tool == check_lab_fence_audio.py || $tool == check_helmet_ejection.py || $tool == check_aim_footsteps.py || $tool == check_moving_navigation.py || $tool == check_lift_ride.py || $tool == check_lift_arrival.py || $tool == check_lift_puppets.py || $tool == check_zombie_fall.py || $tool == check_window_encounter.py || $tool == check_window_audio.py || $tool == check_door_bullets.py || $tool == check_tower_audio.py || $tool == check_helicopter_attachments.py || $tool == check_tower_tomb.py || $tool == check_corpses.py || $tool == check_ragdoll_slots.py || $tool == check_shove.py || $tool == check_molotov_held.py || $tool == check_weather_loading.py || $tool == check_bunker.py || $tool == check_virucide.py || $tool == check_grab_counter.py || $tool == check_live_encounters.py || $tool == check_sondra.py || $tool == check_equip_aim.py || $tool == check_raise_aim.py || $tool == check_subway_keycard.py || $tool == check_mounted_weapon.py || $tool == check_save_records.py || $tool == check_save_weapons.py || $tool == check_area_cinematic.py || $tool == check_survivor_look.py || $tool == check_survivor_sequence.py || $tool == check_drc_stick.py || $tool == check_survivor_arms.py || $tool == check_hand_ik.py || $tool == check_door_attachments.py || $tool == check_door_rebirth.py || $tool == check_area_ambience.py || $tool == check_zone_activator.py || $tool == check_underground_ambience.py || $tool == check_weather.py || $tool == check_scr.py || $tool == check_scr_worlds.py || $tool == check_nursery_followups.py || $tool == check_death.py || $tool == check_zombie_outfits.py || $tool == check_rebirth_wake.py || $tool == check_loading_video.py || $tool == check_nightmare_shaft.py || $tool == check_shutter_slide.py || $tool == check_loading_sounds.py || $tool == check_john_doe.py || $tool == check_items_drop.py || $tool == check_ressources.py || $tool == check_lost_items.py || $tool == check_notebook.py || $tool == check_game_manual.py || $tool == check_character_id.py || $tool == check_mission_recap.py || $tool == check_weapon_level.py || $tool == check_quest_items.py || $tool == check_backpack_capture.py || $tool == check_kill_credit.py || $tool == check_mission_restore.py || $tool == check_cinematic_skip.py || $tool == check_door_bash_noise.py || $tool == check_score_awards.py || $tool == check_mines.py || $tool == check_bed.py || $tool == check_workbench.py || $tool == check_door_minigames.py || $tool == check_wake_resume.py || $tool == check_wake_landing.py || $tool == check_survival_death.py || $tool == check_door_tries.py || $tool == check_grab_exclusive.py || $tool == check_play_modes.py || $tool == check_snf_global.py || $tool == check_snf_perimeter.py || $tool == check_str_drawn.py || $tool == check_hanged_loot.py || $tool == check_loot_slot_stall.py || $tool == check_interest_points.py || $tool == check_zombie_passive_ai.py || $tool == check_surface_noise.py || $tool == check_chicken_profile.py || $tool == check_pad_upgrades.py || $tool == check_pad_methods.py || $tool == check_drc_apps.py || $tool == check_zone_pairs.py || $tool == check_sound_navlinks.py || $tool == check_movers.py || $tool == check_circus_arms.py || $tool == check_wound_offset.py || $tool == check_world_loader.py || $tool == check_prefetch.py || $tool == check_dyn_cut.py || $tool == check_effect_motion.py || $tool == check_anti_penetration.py || $tool == check_reload_fire.py || $tool == check_ravens_music.py || $tool == check_dialogue_ducking.py || $tool == check_wake_intercom.py || $tool == check_scene_mix_tags.py || $tool == check_player_ui.py || $tool == check_sound_door_probe.py || $tool == check_sound_manager_fields.py || $tool == check_sound_gamecode_census.py || $tool == check_hud_reset.py || $tool == check_swamp_footsteps.py || $tool == check_sas1_collision.py || $tool == check_burner_halo.py || $tool == check_load_no_page_flip.py || $tool == check_tunnel_crawler.py || $tool == check_drc_tutorials.py || $tool == check_shot_release.py || $tool == check_scope_switch.py || $tool == check_crt_rand.py || $tool == check_ai_director.py || $tool == check_section_ld.py || $tool == check_hanged_scare.py || $tool == check_cctv_filter.py || $tool == check_debug_features.py || $tool == check_console.py || $tool == check_play_start_commit.py || $tool == check_vent_grab_gap.py || $tool == check_weather_weapon_switch.py || $tool == check_lockpick.py || $tool == check_front_attract.py || $tool == check_aim_assist.py || $tool == check_crosshair_hostile.py || $tool == check_shelter_rugs.py || $tool == check_zombie_actor_fields.py || $tool == check_world_volumes.py || $tool == check_material_classes.py || $tool == check_nursery_plaster.py || $tool == check_nursery_fall_post.py || $tool == check_render_volumes.py || $tool == check_cast_shadow_only.py || $tool == check_infected_survivor.py || $tool == check_door_revisit.py || $tool == check_door_async_load.py || $tool == check_sequencer_save.py || $tool == check_mpr_non_finite.py || $tool == check_forward_smog.py || $tool == check_rnm_lightmap.py || $tool == check_glyph_device.py || $tool == check_spot_shadow_banding.py || $tool == check_eye_post.py || $tool == check_startup_error.py || $tool == check_exe_options.py || $tool == check_forward_sort_order.py || $tool == check_texture_filters.py || $tool == check_minimap_lag.py || $tool == check_render_thread.py || $tool == check_render_thread_stopwatch.py || $tool == check_shader_manifest.py || $tool == check_kit_census.py || $tool == check_vulkan_spirv.py || $tool == check_net_transport.py || $tool == check_coop_spike.py || $tool == check_coop_join.py || $tool == check_coop_world.py ]]; then
      local sound_bin=$BIN/zd_sound
      [[ $sound_bin == /* ]] || sound_bin=$ROOT/$sound_bin
      local dump_bin=$BIN/zd_dump
      [[ $dump_bin == /* ]] || dump_bin=$ROOT/$dump_bin
      ZD_SAVE_DIR=$save_dir ZD_CONFIG_DIR=$save_dir/config ZD_ZOMBI=$APP ZD_SOUND=$sound_bin ZD_DUMP=$dump_bin ZD_DATA=$DATA $PYTHON tools/$tool 2> $OUT/$name.stderr | grep -v -E "$filter"
    elif [[ $tool == ZOMBI ]]; then
      # ZOMBI --headless <Data> ...: the mode comes before the data directory
      local mode=${rest[1]}
      rest=(${rest[2,-1]})
      ZD_SAVE_DIR=$save_dir ZD_CONFIG_DIR=$save_dir/config $APP $mode $DATA ${rest[@]} 2> $OUT/$name.stderr | grep -v -E "$filter"
    else
      ZD_SAVE_DIR=$save_dir ZD_CONFIG_DIR=$save_dir/config $BIN/$tool $DATA ${rest[@]} 2> $OUT/$name.stderr | grep -v -E "$filter"
    fi
    grep -v -E "$filter" $OUT/$name.stderr
  } > $OUT/$name.txt
  rm -rf "$save_dir"
  rm -f $OUT/$name.stderr
  echo "ran $name"
}

# The cases run JOBS at a time, in batches; each one's old outputs are removed first, and only
# the cases that ran are compared (a subset never compares stale outputs of an earlier run)
SELECTED=()
RUNNING=0
launch() {
  "$@" &
  (( ++RUNNING >= JOBS )) && { wait; RUNNING=0; }
}
if [[ $KIND != texts ]]; then
  for r in $RENDERS; do
    IFS='|' read -r n e a <<< "$r"
    [[ -n $ONLY && $n != *$ONLY* ]] && continue
    SELECTED+=$n
    rm -f $OUT/$n.png $OUT/$n.log
    launch run_render "$n" "$e" "$a"
  done
fi
if [[ $KIND != renders ]]; then
  for t in $TEXTS; do
    IFS='|' read -r n c <<< "$t"
    [[ -n $ONLY && $n != *$ONLY* ]] && continue
    SELECTED+=$n
    rm -f $OUT/$n.txt
    launch run_text "$n" "$c"
  done
fi
wait
printf '%s\n' $SELECTED > $OUT/.selected

if [[ $MODE == base ]]; then
  mkdir -p out/regress/base
  REFUSED=()
  for n in $SELECTED; do
    if [[ $ALLOW_FAILING -eq 0 ]] && ! $PYTHON tools/regress_compare.py --scan $OUT/$n.txt > /dev/null; then
      REFUSED+=$n
      mkdir -p out/regress/base_rejected
      mv -f $OUT/$n.* out/regress/base_rejected/
      continue
    fi
    mv -f $OUT/$n.* out/regress/base/ 2> /dev/null
  done
  rm -rf $OUT
  for n in $REFUSED; do
    echo "REFUSED  $n: the check failed, so its output is not a baseline ($($PYTHON tools/regress_compare.py --scan out/regress/base_rejected/$n.txt))"
  done
  if [[ ${#REFUSED} -gt 0 ]]; then
    echo "${#REFUSED} case(s) not stored (the outputs are in out/regress/base_rejected; --allow-failing stores them anyway)"
    exit 1
  fi
  echo "baselines stored in out/regress/base"
  exit 0
fi
exec $PYTHON tools/regress_compare.py out/regress/base out/regress/new "${ZD_REGRESS_PIXELS:-300}" $OUT/.selected
