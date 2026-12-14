#pragma once

#include "Gear/Logging/Module.h"
#include "Gear/Types.h"

// Trace: the trace channels, one per ZD_*_TRACE (or ZD_*_LOG) switch, with the functions that test a channel
// (traceOn), read its switch's value (traceText), name its switch (traceSwitch) and its module (traceModule) and write
// its text (trace). The reading is in Trace.cpp, where each channel's row says its switch, its module and whether its
// text goes to stdout.
// Specified by docs/after-finishing/output-contract.md; the switches are declared in DebugSwitchTable.cpp.
// Was: trace.h (and its source trace.cpp).
//
// The trace channels: the developer text that a ZD_*_TRACE switch (or a ZD_*_LOG one) turns on, and which the check
// scripts read (docs/after-finishing/output-contract.md). One channel is one switch of DebugSwitchTable.cpp, read once at
// the first ask, with the stream its text goes to. A trace is not a diagnostic: it has no code, it is the text of a
// switch, written as the code gives it (the format carries its own newline). Its record (LogSink.h) is filed under the
// channel's module at the lowest severity, so that ZD_LOG and the file sink treat a channel like any other line. The
// switch names, the text and the stream of each channel are frozen with the scripts that match them.
//
//     if (Gear::traceOn(Gear::Channel::DoorSave)) ...             // a block that gathers more than one line
//     Gear::trace(Gear::Channel::DoorSave, "door save write %08X\n", key);   // writes only when the channel is on
//     const char* filter = Gear::traceText(Gear::Channel::Zone);  // a switch whose value filters ("1"/"all": every one)
namespace Gear {

enum class Channel : u8 {
    Scr,             // ZD_SCR_TRACE
    ScrRule,         // ZD_SCR_TRACE_RULE (the value is the rule filter)
    Eve,             // ZD_EVE_TRACE
    FireScript,      // ZD_FIRE_TRACE (the value is the level, 1 or 2)
    FireLocalize,    // ZD_FIRE_LOCALIZE_TRACE
    Unloaded,        // ZD_LOG_UNLOADED
    Sound,           // ZD_SND_LOG
    Propagation,     // ZD_PROP_TRACE
    Ccd,             // ZD_CCD_TRACE
    Zone,            // ZD_ZONE_TRACE (the value is the zone filter)
    Trigger,         // ZD_TRIGGER_TRACE (the value is the trigger filter)
    TriggerUnbound,  // ZD_TRIGGER_TRACE_UNBOUND
    Mover,           // ZD_MOVER_TRACE (the value is the mover filter)
    Interest,        // ZD_INTEREST_TRACE
    Director,        // ZD_DIRECTOR_TRACE (stdout)
    Checkpoint,      // ZD_CHECKPOINT_TRACE
    Section,         // ZD_SECTION_TRACE (stdout)
    SoundFields,     // ZD_SOUND_FIELDS_TRACE
    DoorSave,        // ZD_DOOR_SAVE_TRACE
    Loot,            // ZD_LOOT_TRACE (stdout)
    Bink,            // ZD_BINK_INFO
    // The diagnostics that were printed from their own sites (wave 8b: each has its switch and its text as before)
    Profile,         // ZD_CPU_PROFILE (Gear/Core/PerfReport.cpp, the window's line in Host/Platform/MacOS/App.mm)
    MprStats,        // ZD_MPR_STATS (LyN/MotionLibrary/Collision/Gjk.cpp, at exit)
    ObjectLists,     // ZD_CHECK_OBJECT_LISTS (LyN/World/ObjectLists.cpp, a difference or the count at exit)
    Mouse,           // ZD_MOUSE_LOG (Host/App/MouseLog.h)
    NanTrace,        // ZD_NAN_TRACE (nanTraceReport, Log.h)
    DebugFeatures,   // ZD_DEBUG (the line the window prints at the start; four other switches turn a feature on)
    AudioStats,      // ZD_AUDIO_STATS (LyN/Sound/SLib/Mixer/Mixer.cpp)
    // The diagnostics a switch turned on with a plain Info line (wave 8b-2): a windowed run's console leaves the plain
    // Info lines out, a channel is written whenever its switch asks. The text of each is what the Info line wrote.
    LoadProfile,  // ZD_LOAD_PROFILE: the level preparation, commit and renderer sweep timings (Host/Tools/Play, Host/Render/Metal)
    ViewSettings,  // ZD_LOG_VIEW: the combined view settings every frame (Host/Render/ViewSettings/ViewSettings.cpp, PostProcessing.mm)
    Sectors,  // ZD_LOG_SECTORS: the camera's sectors, the lights and shadow maps they leave out
    Items,  // ZD_LOG_ITEMS: the run-time items (the value filters by object name)
    ForwardList,  // ZD_LOG_FORWARD: the forward pass's draw list and the sort selector's count
    ForwardFull,  // ZD_LOG_FORWARD_FULL: the lights that overflow a forward draw's slots
    ShadowPool,  // ZD_LOG_SHADOW_POOL: the shadowed spots of the view's list against the pool's maps, when that changes
    MatAnimParams,  // ZD_LOG_MATANIM_PARAMS: each parameter a material layer's class does not mirror, once (LyN/K3D/MaterialAnimation)
    LightKinds,  // ZD_LOG_LIGHT_KINDS: the .lig +0x91 of the level's lights
    Trails,  // ZD_LOG_TRAILS: the run-time trails
    GpuSprites,  // ZD_LOG_GPU_SPRITES: the GPU sprite batches
    FlareVolumes,  // ZD_LOG_FLARE_VOLUMES: a flare its oriented volume and the world box decide differently
    Flares,  // ZD_LOG_FLARES: each flare's visibility after the last frame
    Hidden,  // ZD_LOG_HIDDEN: the objects whose hidden visuals change (the value is the name filter)
    Sky,  // ZD_LOG_SKY: the sky's flags as each view sets them
    SunCull,  // ZD_LOG_SUN_CULL: the sun cascades' culling thresholds
    FireDisplay,  // ZD_LOG_FIRE_DISPLAY: the FIRe display size the renderer fits the stage to
    Lods,  // ZD_LIST_LODS: every LOD set's instance and the levels the last frame drew
    ShadowCasters,  // ZD_LIST_SHADOW_CASTERS: the forward and SplashRabbids casters in each spot's frustum
    Pick,  // ZD_PICK: every draw at one pixel of the last frame
    ShowCollision,  // ZD_SHOW_COLLISION: the line the collision view prints when it is built
    ShowNavMesh,  // ZD_SHOW_NAVMESH: the line the navmesh view prints when it is built
    EnvDump,  // ZD_ENV_DUMP: where each environment light's capture was written
    ShadowDump,  // ZD_SHADOW_DUMP: where each spot shadow map was written
    GpuProfile,  // ZD_PROFILE: the passes' GPU times, a table every 120 frames
    PadLog,  // ZD_PAD_LOG: the gamepads' events
    Find,  // ZD_FIND: how an object whose name has the text was placed (the value is the text)
    FireMovie,  // ZD_FIRE: the line for the FIRe movie drawn over the scene (the value names it)
    NavPath,  // ZD_NAV_PATH: the path asked of navigation::Interface (the value is the request)
    CoopEvent,  // DEBUG LOG in the lobby, also included in the full trace
    Coop,  // ZD_COOP_TRACE (stdout): a co-op session's lines, the check scripts' input (docs/after-finishing/coop.md 5.7)
    Count
};

// The channel's switch is set (an empty value counts, as the scripts set it with =1 or with nothing)
bool traceOn(Channel channel);

// The switch's value, null when it is not set
const char* traceText(Channel channel);

// Ours (co-op's log switch, docs/after-finishing/coop.md 12.29): a channel turned on while the program runs, as if its switch
// were set (off again: as its switch says)
void traceForce(Channel channel, bool on);

// The switch's name
const char* traceSwitch(Channel channel);

// The module the channel's lines are filed under (Module.h): ZD_LOG can set a level for it, and the file sink keeps the text
Module traceModule(Channel channel);

// Writes the text to the channel's stream when the channel is on: printf, with no newline added. The text is one record
// (LogSink.h) of the channel's module at severity Msg: the console writes it to the channel's stream as it is, the file
// sink of a windowed run keeps a copy.
void trace(Channel channel, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

// The same without asking the switch: for a call site whose own test is the authority (a switch that has to be "on", not
// only set, a feature that four switches can turn on)
void traceWrite(Channel channel, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

}  // namespace Gear
