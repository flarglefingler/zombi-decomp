#include "Gear/Logging/Trace.h"

#include <cstdarg>
#include <cstdio>

#include "Gear/Logging/DebugSwitches.h"

// Trace: the channels' table (each channel's switch and stream), the once-read switch values and the writer behind
// Gear::trace. The channels and their meaning are in Trace.h; the switches are declared in DebugSwitchTable.cpp.
// Was: trace.cpp (and its header trace.h).

namespace Gear {

namespace {

struct Row {
    const char* switchName;
    bool standardOutput;
};

// In the order of Channel; each row is {switchName, standardOutput} (true: the text goes to stdout, else stderr)
constexpr Row kRows[] = {
    {"ZD_SCR_TRACE", false},        {"ZD_SCR_TRACE_RULE", false},      {"ZD_EVE_TRACE", false},
    {"ZD_FIRE_TRACE", false},       {"ZD_FIRE_LOCALIZE_TRACE", false}, {"ZD_LOG_UNLOADED", false},
    {"ZD_SND_LOG", false},          {"ZD_PROP_TRACE", false},          {"ZD_CCD_TRACE", false},
    {"ZD_ZONE_TRACE", false},       {"ZD_TRIGGER_TRACE", false},       {"ZD_TRIGGER_TRACE_UNBOUND", false},
    {"ZD_MOVER_TRACE", false},      {"ZD_INTEREST_TRACE", false},      {"ZD_DIRECTOR_TRACE", true},
    {"ZD_CHECKPOINT_TRACE", false}, {"ZD_SECTION_TRACE", true},        {"ZD_SOUND_FIELDS_TRACE", false},
    {"ZD_DOOR_SAVE_TRACE", false},  {"ZD_LOOT_TRACE", true},           {"ZD_BINK_INFO", false},
};
static_assert(sizeof(kRows) / sizeof(kRows[0]) == size_t(Channel::Count), "a row for every channel");

// Each switch read once, at the first ask
const char* const* values() {
    static const struct Values {
        const char* text[size_t(Channel::Count)];

        Values() {
            for (size_t channelIndex = 0; channelIndex < size_t(Channel::Count); channelIndex++) {
                text[channelIndex] = switchGet(kRows[channelIndex].switchName);
            }
        }
    } snapshot;

    return snapshot.text;
}

}  // namespace

bool traceOn(Channel channel) { return values()[size_t(channel)] != nullptr; }

const char* traceText(Channel channel) { return values()[size_t(channel)]; }

const char* traceSwitch(Channel channel) { return kRows[size_t(channel)].switchName; }

void trace(Channel channel, const char* fmt, ...) {
    if (!traceOn(channel)) return;

    std::FILE* stream = kRows[size_t(channel)].standardOutput ? stdout : stderr;
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stream, fmt, args);
    va_end(args);
}

}  // namespace Gear
