#include "Gear/Logging/DebugSwitches.h"

// DebugSwitchTable: the table behind Gear::debugSwitches(), one DebugSwitch row (name, kind, area, description) for
// each ZD_* variable the engine reads. The names are frozen; `python3 tools/debug_switches.py check`
// compares this table with every name the sources read, and generates docs/debug_switches.md from it.
// Was: debug_switches.cpp (the table part of the old source).
//
// The table of every ZD_* environment variable the engine reads: its name (frozen: scripts and docs spell it), how its
// value is read and what it does. One row per line, in the order of the areas below; tools/debug_switches.py reads this
// file (docs/debug_switches.md is generated from it, and `check` compares it with the sources), so keep the shape.
//
// kind: set    the variable being present (even empty) turns it on
//       on     present, not empty and not "0"
//       number the value is read as a number
//       text   a name, a substring to match, or a small "a,b,c" spec the row says
//       list   a comma, space or semicolon separated list
//       path   a file, a folder or a prefix of file names
namespace Gear {

// clang-format off
const std::vector<DebugSwitch>& debugSwitches() {
    static const std::vector<DebugSwitch> table = {
        // The retail game's developer features (docs/debug_features.md)
        {"ZD_DEBUG", "list", "features", "the master switch: menu, launcher, cheats, displays, cheatson, displayson; all turns every tool on, -name takes one out"},
        {"ZD_DEBUG_MENU", "on", "features", "the DLL's developer menus (the pause menu's Debug and Cheat pages)"},
        {"ZD_MAP_LAUNCHER", "on", "features", "the top menu's MAP LAUNCHER row (the level list)"},
        {"ZD_CHEATS", "list", "features", "the Universe's cheat flags (m_CheatMode_*) on from the start: words such as god, buddha, ammo, or all"},
        {"ZD_DEBUG_DISPLAYS", "list", "features", "the Universe's display flags (m_DebugMode_*, m_DebugOptions_*) on from the start, or all"},
        {"ZD_REGION", "text", "features", "the exe's /Region: switch: EU, US, JP (the Japanese version) or GER"},
        {"ZD_EXE_FLAGS", "list", "features", "the exe's own command-line switches that reach this port, in its spelling (\"/maxdtframes:30\")"},

        // Saves and offline runs
        {"ZD_SAVE_DIR", "path", "saves", "the folder the game saves to; the headless mode and the tools point it at a temporary folder when it is unset"},
        {"ZD_CONFIG_DIR", "path", "saves", "the folder the game's configuration is read from and written to; isolated the same way"},

        // The log layer (Gear/Logging/Module.h, LogSink.h, LogFile.h)
        {"ZD_LOG", "list", "log", "per-module log levels as Tag=MSG, WAR, ERR or FAT entries (\"Pilot=ERR,K3D=WAR,*=MSG\": * is every module the list does not name): a line reaches a sink only at or above its module's level; the windowed game's stderr leaves out the plain status lines unless a level says otherwise (*=MSG)"},
        {"ZD_LOG_FILE", "path", "log", "the file this run writes its log lines to, each with the time; unset, the windowed game writes ~/Library/Logs/ZOMBI/ZOMBI-<date>-<time>.log (the last 10 kept) unless ZD_SAVE_DIR or ZD_CONFIG_DIR is set, and the headless mode, the tools, --screenshot and --front-end-play write none"},

        // The renderer's views and switches (docs/engine.md, Renderer)
        {"ZD_DEBUG_VIEW", "number", "render", "1 precomputed lighting, 2 live lights, 3 albedo, 4 normals, 7 the flare buffer, 8 lights per tile, 9 smog, 10 refraction perturbation"},
        {"ZD_SECTION_Z", "number", "render", "drops the geometry above this height"},
        {"ZD_TONEMAP", "set", "render", "the old Reinhard tone map (the PC build never draws hdr_Rendering.fx)"},
        {"ZD_NO_BLOOM", "set", "render", "skips the bloom"},
        {"ZD_NO_SFX", "set", "render", "skips the forward SplashRabbids draws"},
        {"ZD_NO_PARTICLES", "set", "render", "skips the particle draws"},
        {"ZD_NO_REFRACTION", "set", "render", "skips the refraction post effect"},
        {"ZD_NO_REMANENCE", "set", "render", "skips the remanence post effect"},
        {"ZD_NO_VIGNETTE_BLEND", "set", "render", "draws the vignette with its new texture alone (no cross-fade)"},
        {"ZD_NO_LIGHT_CULL", "set", "render", "every light on every pixel"},
        {"ZD_NO_FRUSTUM_CULL", "set", "render", "everything drawn, nothing culled by the frustum"},
        {"ZD_NO_SECTORS", "set", "render", "no sector visibility"},
        {"ZD_NO_OCCLUDERS", "set", "render", "the sectors' occluder polygons hide nothing"},
        {"ZD_NO_VIEW_DISTANCE", "set", "render", "the items' own view distances are not applied"},
        {"ZD_NO_SHAFTS", "set", "render", "skips the volumetric light shafts"},
        {"ZD_NO_SHADOWS", "set", "render", "no spot shadow maps (the level's lights at the next load, the torch's at once)"},
        {"ZD_NO_ENV_CAPTURE", "set", "render", "environment lights without a cubemap draw nothing"},
        {"ZD_NO_GPU_SPRITES", "set", "render", "the particles' GPU sprite path is off"},
        {"ZD_NO_TRAILS", "set", "render", "skips the trails"},
        {"ZD_NO_STATE_CACHE", "set", "render", "turns the encoder state cache off (every state set again)"},
        {"ZD_NO_RNM", "set", "render", "a type 3 lightmap entry's first map is drawn as a plain lightmap (as before OT-0132)"},
        {"ZD_FIRST_LAYER", "set", "render", "each material's first active layer only"},
        {"ZD_SRGB_COLOR_MAPS", "set", "render", "also sRGB-decodes the colour maps"},
        {"ZD_SMOG_SCALE", "number", "render", "the smog's thickness scale"},
        {"ZD_FOG", "text", "render", "forces the fog on: \"density,max\""},
        {"ZD_FORCE_AO", "text", "render", "forces the ambient occlusion on, with this contrast"},
        {"ZD_FORCE_FULLSCREEN_COLOR", "text", "render", "forces the fullscreen colour: \"r,g,b,a[,mask]\" in 0..255"},
        {"ZD_FORCE_REFRACTION", "text", "render", "refraction on wherever the camera is, with these +0x16C flags"},
        {"ZD_AO_LYNGAME", "set", "render", "computes the ambient occlusion as the engine's LyNGame project would (diagnostic)"},
        {"ZD_SHOW_COLLISION", "number", "render", "draws the COB and live MOTION shapes: 1 depth-tested, 2 through everything"},
        {"ZD_SHOW_NAVMESH", "number", "render", "draws the navmeshes of this layer (0 the zombies'; the subway also has 6 and 7)"},
        {"ZD_NAVMESH_DEPTH", "number", "render", "0 draws the navmesh through everything"},
        {"ZD_PC_NORMALS", "set", "render", "the PC build's ignored normal maps (deviations.md #2)"},
        {"ZD_RESTORE_VIGNETTE", "set", "render", "the Wii U vignette (the retired deviation #1; the default is the PC build's flat vignette)"},
        {"ZD_RESTORE_LENS_DIRT", "set", "render", "the enhancement that stretches the PC's lens dirt (retired deviation #3)"},
        {"ZD_LENS_DIRT_STRENGTH", "number", "render", "the lens dirt enhancement's strength"},
        {"ZD_SHADOW_REDRAW_ALL", "set", "render", "redraws every spot shadow map every frame"},
        {"ZD_LIST_COLLECTION_ORDER", "text", "render", "keeps the draws as collected: the letter f (forward list) and g (opaque list) choose which; e brings back the engine's own order of equal-distance items (the default is the exe's sector arrays' order, 0x47D820)"},
        {"ZD_PROFILE", "set", "render", "the passes' GPU times, a table every 120 frames"},
        {"ZD_RENDER_THREAD", "text", "render", "the render thread's order of the frame (docs/after-finishing/render-thread.md): 0 the draw at the frame's end, inline the exe's threaded order on one thread (the oracle), 1 the draw on the render thread; unset: the window draws on the render thread, --front-end-play and every headless run at the frame's end"},
        {"ZD_VR", "text", "render", "the 3D view in a headset through OpenXR (docs/after-finishing/vr.md), in a build with -DZD_VR=ON: 1 the headset, preview both eyes side by side in the window without one, look the same with a head that looks around; unset or 0 the window alone"},
        {"ZD_VR_SCALE", "number", "render", "the 3D view's size in a headset's eye image (0.25 to 1; when unset the GPU's time decides, and 1 in the preview)"},
        {"ZD_RENDER_BACKEND", "text", "render", "the GPU API the renderer draws through (docs/after-finishing/vulkan-backend.md): metal, the only backend this build has; any other name is an error that lists the backends that exist; unset takes the build's"},
        {"ZD_LOAD_PROFILE", "set", "render", "level preparation and commit timings, the kit visuals prepared and what each resource sweep let go"},
        {"ZD_CPU_PROFILE", "set", "render", "CPU phase times per frame (median, 95th, 99th, max)"},

        // The renderer's logs and dumps
        {"ZD_LOG_VIEW", "set", "render log", "logs the combined view settings every frame"},
        {"ZD_LOG_SECTORS", "set", "render log", "the camera's sectors and what it sees, when they change"},
        {"ZD_LOG_ITEMS", "text", "render log", "logs the run-time items: empty or 1 every one, else those whose object's name contains the text"},
        {"ZD_LOG_FLARE_VOLUMES", "set", "render log", "logs a flare that its oriented volume and the world box decide differently"},
        {"ZD_LOG_FLARES", "set", "render log", "each flare's visibility after the last frame"},
        {"ZD_LOG_FORWARD", "set", "render log", "the forward pass's draw list, and the count the sort selector gets (items, those that draw nothing among them, and which sort it runs)"},
        {"ZD_LOG_FORWARD_FULL", "set", "render log", "the lights that overflow a forward draw's spot and omni slots"},
        {"ZD_LOG_MATANIM_PARAMS", "set", "render log", "each material animation parameter a layer's class does not mirror, once: the class, the call and the id (M017)"},
        {"ZD_LOG_SHADOW_POOL", "set", "render log", "the shadowed spots of the view's list and the pool's maps they take, the lights left without, when that changes"},
        {"ZD_LOG_GPU_SPRITES", "set", "render log", "the GPU sprite batches"},
        {"ZD_LOG_HIDDEN", "text", "render log", "the objects whose name has the text, as their hidden visuals change (check_nursery_plaster.py)"},
        {"ZD_LOG_LIGHT_KINDS", "set", "render log", "the .lig's +0x91 of the level's lights, and of the shadowed ones (T221)"},
        {"ZD_LOG_SKY", "set", "render log", "the sky's flags as each view sets them"},
        {"ZD_LOG_SUN_CULL", "set", "render log", "the sun's cascade culling thresholds"},
        {"ZD_LOG_TRAILS", "set", "render log", "the run-time trails"},
        {"ZD_LOG_FIRE_DISPLAY", "set", "render log", "the FIRe display size the renderer fits the stage to"},
        {"ZD_LIST_LODS", "set", "render log", "every LOD set's instance"},
        {"ZD_LIST_SHADOW_CASTERS", "set", "render log", "the forward and SplashRabbids shadow casters in each spot's frustum"},
        {"ZD_PICK", "text", "render log", "x,y: every draw at that pixel of the last frame (from the top left)"},
        {"ZD_ENV_DUMP", "path", "render log", "prefix: each environment light's captured cube as rows of the faces"},
        {"ZD_SHADOW_DUMP", "text", "render log", "prefix[:text]: each spot shadow map this frame, as an image"},
        {"ZD_SHADOW_HASH", "path", "render log", "a file: each frame, after the shadow pass, a hash of each spot shadow map's texels"},

        // The window (docs/engine.md, The ZOMBI app)
        {"ZD_HIDE", "list", "viewer", "hides the objects whose name contains one of the texts (\"a,b\"), and their children"},
        {"ZD_SHOW_HIDDEN", "set", "viewer", "draws the objects the level hides at load"},
        {"ZD_NO_SOUND", "set", "viewer", "no sound"},
        {"ZD_FATAL_BOX", "text", "viewer", "print: a fatal-error box (start-up failure, uncaught exception, failed assert) is written to stderr as \"fatal-box: <title>: <text>\" instead of shown"},
        {"ZD_NO_MOUSE_CAPTURE", "set", "viewer", "play mode looks by dragging, the mouse is not held"},
        {"ZD_NO_SCENE_PREWARM", "set", "viewer", "the level's scene is not prepared ahead of the first frame"},
        {"ZD_ASYNC_LOADING", "set", "viewer", "a screenshot run loads the level asynchronously, as the game does"},
        {"ZD_HIDE_GAME_HUD", "set", "viewer", "the game's HUD is not drawn (to inspect the third-person puppet and corpses)"},
        {"ZD_CAPTURE", "number", "viewer", "writes a capture after this many seconds of run time"},
        {"ZD_PLAY_INPUT", "text", "viewer", "a scripted input for --screenshot, as --play-input"},
        {"ZD_PLAY_LOG", "set", "viewer", "logs the player every frame of a --play run"},
        {"ZD_FRONT_HOLD", "set", "viewer", "the front-end run holds its last Return press instead of repeating it"},
        {"ZD_PATH_SYNC", "set", "viewer", "the path display waits for each frame (to compare)"},
        {"ZD_PATH_FROZEN", "set", "viewer", "the path display's agents stand still"},
        {"ZD_NAV_PATH", "text", "viewer", "x,y,z:x,y,z: a path asked of navigation::Interface as the zombies ask it, logged and drawn in red with ZD_SHOW_NAVMESH"},
        {"ZD_SND_LIST", "set", "viewer", "lists the level's emitters and sound fields at the start"},
        {"ZD_LIST_PARTICLES", "set", "viewer", "lists every running particle system and its emitters"},
        {"ZD_OVERLAY", "on", "viewer", "the status overlay"},
        {"ZD_CONSOLE", "on", "viewer", "the developer console: the ` key opens it in the window, ZOMBI --headless --console runs its lines; commands for the Cheat and Debug pages of the gamecode (god, buddha, ...) and for the play options (teleport, give, area); ours, off unless set (docs/after-finishing/dev-console.md)"},
        {"ZD_MOUSE_LOG", "on", "viewer", "logs the mouse as the window reads it and as the game sees it"},
        {"ZD_PAD_LOG", "set", "viewer", "logs the gamepads' events"},
        {"ZD_FIRE", "text", "viewer", "a FIRe movie drawn over the scene: name or key, with options"},
        {"ZD_FIRE_PLAY", "set", "viewer", "the ZD_FIRE movie's timelines run"},

        // The benchmark (docs/performance_report.md)
        {"ZD_BENCH_COUNTERS", "set", "bench", "wraps Metal's encoder calls to count draws, state changes and bytes"},
        {"ZD_BENCH_LARGE", "set", "bench", "also prints the largest allocation sites"},
        {"ZD_BENCH_SITE_ADDRESSES", "set", "bench", "the frame's offset in its image after each site name, for atos"},
        {"ZD_BENCH_TICK", "number", "bench", "a line every N frames (default none): the run's trend, for soak runs"},

        // The tools' own switches
        {"ZD_FIND", "text", "tools", "zd_scene: instances whose object or mesh name contains the text, with their centres"},
        {"ZD_FIND_DIFFUSE", "text", "tools", "zd_scene: the materials that use this diffuse texture"},
        {"ZD_PROBE", "text", "tools", "zd_scene: x,y,z: the instances whose world bounds contain the point"},
        {"ZD_OCCLUDERS", "set", "tools", "zd_scene: the occluder polygons registered with the visibility manager"},
        {"ZD_SECTORS", "set", "tools", "zd_scene: the sectors a view from the camera reaches and the instances it keeps"},
        {"ZD_SECTORS_VERTICES", "set", "tools", "zd_scene: with ZD_SECTORS, each portal's polygon"},
        {"ZD_SECTOR_CAMERA", "text", "tools", "zd_scene: x,y,z: the camera ZD_SECTORS uses"},
        {"ZD_LIST_DECALS", "set", "tools", "zd_scene: every CrackDirt draw with its vertex alpha range"},
        {"ZD_LIST_FLARES", "set", "tools", "zd_scene: every flare"},
        {"ZD_LIST_LIGHTS", "set", "tools", "zd_scene: every light"},
        {"ZD_LIST_SFX", "text", "tools", "zd_scene: the SplashRabbids or refraction layers of the instances whose name has the text"},
        {"ZD_LIST_SHADOW_LAYERS", "set", "tools", "zd_dump: the layers that cast shadows"},
        {"ZD_PARTICLE_VOLUMES", "set", "tools", "zd_scene: one line per particle object with its volume, then the totals (data_census.py particles)"},
        {"ZD_RNM_CENSUS", "set", "tools", "zd_scene: one line per instance part with its lightmap kind, then the totals"},
        {"ZD_DUMP_VERTS", "text", "tools", "zd_scene: the world-space triangles of the instances whose object name has the text"},
        {"ZD_AS_LOADED", "set", "tools", "zd_scene builds the scene as a play session's asynchronous load places it"},
        {"ZD_DROP_DEBUG", "set", "tools", "zd_physics --motion-drop: the extra columns of each sample"},
        {"ZD_INSPECT_SET_PLAY", "set", "tools", "zd_sound --items: also each set's play mode and loop region"},
        {"ZD_SCAN_BINDS_VERBOSE", "set", "tools", "zd_sound's bind scan prints each jump's vertices and depths"},
        {"ZD_BINK_INFO", "set", "tools", "zd_bink: the clip's details"},
        {"ZD_FIRE_DISPLAY", "text", "tools", "zd_fire: WxH, the display --draws fits the stage to (the game's is 800x450)"},
        {"ZD_FIRE_RUN", "text", "tools", "the FIRe movie viewer's scripted steps"},
        {"ZD_FIRE_SCRIPTS", "set", "tools", "the FIRe movie viewer runs the movie's ActionScript"},
        {"ZD_FIRE_SET", "text", "tools", "\"path:prop=value,...;...\": movie element properties set before the first frame"},
        {"ZD_FIRE_ADVANCE", "number", "tools", "seconds the FIRe movie's clock runs before it is drawn"},
        {"ZD_FIRE_SOLO", "text", "tools", "a display path: every other child along it is hidden"},
        {"ZD_FIRE_COVERAGE", "path", "tools", "a file (%p the pid): the ActionScript actions and natives reached, written at exit"},
        {"ZD_CHECK_OBJECT_LISTS", "on", "tools", "compares the object lists' sweeps with the original sweeps and reports a difference"},

        // Loaders, deviations and experiments of the engine
        {"ZD_CHUNK_CACHE_MB", "number", "engine", "the archive chunk cache's budget in MB (experiments)"},
        {"ZD_PREFETCH", "text", "engine", "0: the window's loader does not prefetch the later slots while idle (as before the prefetch; a stopwatch comparison)"},
        {"ZD_REVERB_BOOST_DB", "number", "engine", "the room reverb model's output raised by this many dB instead of the default +10 (0 is the level before the 2026-11-24 calibration)"},
        {"ZD_DYN_BRUTE", "set", "engine", "the DYN tests every triangle (the octree is skipped)"},
        {"ZD_CUT_SKIP_REST", "set", "engine", "sets the DYN's SkipRest flag on a cutscene's objects as the trace says"},
        {"ZD_MPR_STATS", "set", "engine", "the MPR's most portal and refinement steps, at exit"},
        {"ZD_MPR_UNGUARDED", "set", "engine", "the MPR runs without its step guards"},
        {"ZD_NAV_NO_SEGMENT_LINKS", "set", "engine", "leaves the navigation's segment links out"},
        {"ZD_NO_PARTICLE_VOLUMES", "set", "engine", "every particle system's volume object as the exe makes it (a point)"},
        {"ZD_PARTICLE_OLD_ORDER", "set", "engine", "sorts a particle system at its object's position, as before the item's centre was traced"},
        {"ZD_PREWARM_OUTFITS", "set", "engine", "also prepares the Front Gates' outfit visuals ahead of the level (an experiment)"},
        {"ZD_NO_IDLE_VARIATIONS", "set", "engine", "the player's idle animation variations are off"},
        {"ZD_FIRE_ALPHA_LOCKS_PLACEMENT", "set", "engine", "FIRe: a scripted alpha locks the placement, as the exe's rule has it"},
        {"ZD_FIRE_QUEUE_BUCKETS", "set", "engine", "FIRe: a frame's constructors run ahead of its scripts as Flash 8 does"},
        {"ZD_FIRE_GC", "set", "engine", "FIRe: collects the ActionScript heap on every frame"},
        {"ZD_FIRE_DISPLAY_RATIO", "number", "engine", "FIRe: 0 draws the display at the target's size (the engine's old layout)"},
        {"ZD_ASPECT", "text", "engine", "the setting Aspect: letterbox (classic: the picture is 16:9 in black bars) or fill (the 3D view fills the window; the default); it overrides aspect.cfg in the config folder (docs/after-finishing/widescreen.md)"},
        {"ZD_LOOT_STALL_GUARD", "on", "engine", "closes a loot container that would stall the player's use (docs/gameplay/loot.md 10, a deviation of ours)"},
        {"ZD_PC_SCANNER_CORPSES", "text", "engine", "1: the scanner closes on the live list only, as the DLL does (deviation 12)"},
        {"ZD_AUDIO_STATS", "on", "engine", "the mixer's callback times and lock waits, per second and in total"},

        // Traces: text on stdout or stderr that the check scripts read (one channel each, Gear/Logging/Trace.h)
        {"ZD_SCR_TRACE", "set", "trace", "the SCR modifiers' rule flags, rule control, AI method calls and take-ins"},
        {"ZD_SCR_TRACE_RULE", "text", "trace", "each run of the SCR rules whose name contains the text"},
        {"ZD_EVE_TRACE", "set", "trace", "the event modifiers' cues, snapshots, sound and script tracks, and the video frames they hand the renderer"},
        {"ZD_FIRE_TRACE", "number", "trace", "FIRe's ActionScript trace: 1 the traces, 2 also every call"},
        {"ZD_FIRE_LOCALIZE_TRACE", "set", "trace", "FIRe's Localizer.getText calls"},
        {"ZD_LOG_UNLOADED", "set", "trace", "each object a lookup by key does not find because no world of the level state loads it, once"},
        {"ZD_SND_LOG", "set", "trace", "every sound the level's emitters, areas and event tracks start, and the SPY lines of the script sound natives"},
        {"ZD_PROP_TRACE", "set", "trace", "the sound propagation's rays and perceived points"},
        {"ZD_CCD_TRACE", "set", "trace", "the CCD pass's constraints and queries that reach half the hit limit"},
        {"ZD_ZONE_TRACE", "text", "trace", "the zone queries of the zones whose name has the text (1 or all: every zone)"},
        {"ZD_TRIGGER_TRACE", "text", "trace", "each trigger whose name has the text when its result changes (1 or all: every trigger)"},
        {"ZD_TRIGGER_TRACE_UNBOUND", "set", "trace", "a trigger whose operation has no class method"},
        {"ZD_MOVER_TRACE", "text", "trace", "the movers whose key or name has the text (1 or all: every mover): their events"},
        {"ZD_INTEREST_TRACE", "set", "trace", "each stimulus added to the interest manager"},
        {"ZD_DIRECTOR_TRACE", "set", "trace", "the AI director's start: the seed"},
        {"ZD_CHECKPOINT_TRACE", "set", "trace", "each rabbids::CheckPoint taken"},
        {"ZD_SECTION_TRACE", "set", "trace", "the section LD traversal's choices, paths, triggers and random draws"},
        {"ZD_SOUND_FIELDS_TRACE", "set", "trace", "the number of sound fields the manager holds, when it changes"},
        {"ZD_DOOR_SAVE_TRACE", "set", "trace", "each door record read and written, with its map, state, release bits and code"},
        {"ZD_LOOT_TRACE", "on", "trace", "the looting's frames and waits, with the wall time"},
        {"ZD_NAN_TRACE", "set", "trace", "the writers of positions and matrices report a non-finite value with the call stack"},
        {"ZD_NAN_TRAP", "set", "trace", "with ZD_NAN_TRACE: aborts there, for a debugger"},
    };
    return table;
}
// clang-format on

}  // namespace Gear
