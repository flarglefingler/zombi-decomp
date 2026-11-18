#pragma once

#include "Gear/Types.h"

// Trace: the trace channels, one per ZD_*_TRACE (or ZD_*_LOG) switch, with the functions that test a channel
// (traceOn), read its switch's value (traceText), name its switch (traceSwitch) and write to its stream (trace).
// The reading is in Trace.cpp, where each channel's row says its switch and whether its text goes to stdout.
// Specified by docs/after-finishing/output-contract.md; the switches are declared in DebugSwitchTable.cpp.
// Was: trace.h (and its source trace.cpp).
//
// The trace channels: the developer text that a ZD_*_TRACE switch (or a ZD_*_LOG one) turns on, and which the check
// scripts read (docs/after-finishing/output-contract.md). One channel is one switch of DebugSwitchTable.cpp, read once at
// the first ask, with the stream its text goes to. A trace is not a diagnostic: it has no code and no severity, it is
// the text of a switch, written as the code gives it (the format carries its own newline). The switch names, the
// text and the stream of each channel are frozen with the scripts that match them.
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
    Count
};

// The channel's switch is set (an empty value counts, as the scripts set it with =1 or with nothing)
bool traceOn(Channel channel);

// The switch's value, null when it is not set
const char* traceText(Channel channel);

// The switch's name
const char* traceSwitch(Channel channel);

// Writes the text to the channel's stream when the channel is on: printf, with no newline added
void trace(Channel channel, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

}  // namespace Gear
