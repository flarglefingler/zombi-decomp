// The console's variables over the ZD_* environment variables the code reads with getenv when it
// needs them (docs/devconsole.md, Variables; docs/engine.md, Debug environment variables). The
// environment variable stays the first value; setting the console variable sets it for this
// process (and a restarted one, which inherits it). Those read every frame change at once; those
// read when the level loads are kNeedsRestart.

#include "devconsole/env_vars.h"

namespace devconsole {

void registerEnvVars(Registry& r) {
    using T = zd_ConVar::Type;
    // Read every frame (or every use)
    r.add(bindEnv("no_shafts", "ZD_NO_SHAFTS", T::Bool, "Skips the volumetric light shafts", 0));
    r.add(bindEnv("fog", "ZD_FOG", T::String, "Forces the fog on: \"density,max\" (empty: the settings')", 0));
    r.add(bindEnv("force_refraction", "ZD_FORCE_REFRACTION", T::String,
                  "Refraction on wherever the camera is, with these +0x16C flags (e.g. 2; empty: the settings')", 0));
    r.add(bindEnv("log_view", "ZD_LOG_VIEW", T::Bool, "Logs the combined view settings every frame", 0));
    r.add(bindEnv("snd_log", "ZD_SND_LOG", T::Bool, "Logs every sound the level's emitters and the events' sound tracks start", 0));
    r.add(bindEnv("no_mouse_capture", "ZD_NO_MOUSE_CAPTURE", T::Bool, "Play mode looks by dragging instead of capturing the mouse", 0));
    // Read when the level loads (the scene, the renderer's set-up, the sound's)
    r.add(bindEnv("hide", "ZD_HIDE", T::String,
                  "Hides the objects whose name contains one of the texts (\"a,b\"), and their children", kNeedsRestart));
    r.add(bindEnv("show_hidden", "ZD_SHOW_HIDDEN", T::Bool, "Draws the objects the level hides at load (scripts show them)",
                  kNeedsRestart));
    r.add(bindEnv("no_shadows", "ZD_NO_SHADOWS", T::Bool,
                  "No spot shadow maps (the level's lights at the next load; the torch's at once)", kNeedsRestart));
    r.add(bindEnv("first_layer", "ZD_FIRST_LAYER", T::Bool, "Draws only each material's first active layer", kNeedsRestart));
    r.add(bindEnv("srgb_color_maps", "ZD_SRGB_COLOR_MAPS", T::Bool, "Also sRGB-decodes the colour maps (the gamma-pipeline look)",
                  kNeedsRestart));
    r.add(bindEnv("no_env_capture", "ZD_NO_ENV_CAPTURE", T::Bool, "Environment lights without a cubemap draw nothing",
                  kNeedsRestart));
    r.add(bindEnv("pc_vignette", "ZD_PC_VIGNETTE", T::Bool, "The PC build's blank vignette (deviations.md #1)", kNeedsRestart));
    r.add(bindEnv("pc_normals", "ZD_PC_NORMALS", T::Bool, "The PC build's G-buffer normals, without the normal maps (deviations.md #2)",
                  kNeedsRestart));
    r.add(bindEnv("restore_lens_dirt", "ZD_RESTORE_LENS_DIRT", T::Bool, "Enhancement: stretch the PC's faint lens dirt (retired deviation #3)",
                  kNeedsRestart));
    r.add(bindEnv("lens_dirt_strength", "ZD_LENS_DIRT_STRENGTH", T::String, "Scales the restored lens dirt (with restore_lens_dirt)",
                  kNeedsRestart));
    r.add(bindEnv("no_sound", "ZD_NO_SOUND", T::Bool, "No sound", kNeedsRestart));
    r.add(bindEnv("dyn_brute", "ZD_DYN_BRUTE", T::Bool, "The DYN tests every triangle instead of walking the octree", kNeedsRestart));
    r.add(bindEnv("fire_trace", "ZD_FIRE_TRACE", T::String, "FIRe's ActionScript trace: 1 the actions, 2 the calls too", kNeedsRestart));
    // Read once, at their first use (core::debugTraces)
    r.add(bindEnv("scr_trace", "ZD_SCR_TRACE", T::Bool,
                  "Logs the SCR modifiers' rule flags, rule control, AI method calls and take-ins", kNeedsRestart));
    r.add(bindEnv("scr_trace_rule", "ZD_SCR_TRACE_RULE", T::String,
                  "Logs each run of the SCR rules whose name contains the text", kNeedsRestart));
    r.add(bindEnv("eve_trace", "ZD_EVE_TRACE", T::Bool,
                  "Logs the event modifiers' cues, snapshots, sound and script tracks, and their video frames", kNeedsRestart));
    r.add(bindEnv("fire_localize_trace", "ZD_FIRE_LOCALIZE_TRACE", T::Bool, "Logs FIRe's Localizer.getText calls",
                  kNeedsRestart));
}

}  // namespace devconsole
