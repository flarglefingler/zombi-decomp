#include "Gear/Logging/Trace.h"

#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/LogSink.h"

// Trace: the channels' table (each channel's switch, stream and module), the once-read switch values and the writer behind
// Gear::trace. The channels and their meaning are in Trace.h; the switches are declared in DebugSwitchTable.cpp.
// Was: trace.cpp (and its header trace.h).

namespace Gear {

namespace {

struct Row {
    const char* switchName;
    bool standardOutput;
    Module module;
};

// In the order of Channel; each row is {switchName, standardOutput, module} (standardOutput: the text goes to stdout, else
// stderr; module: what the lines are filed under, Module.h)
constexpr Row kRows[] = {
    {"ZD_SCR_TRACE", false, Module::Script},
    {"ZD_SCR_TRACE_RULE", false, Module::Script},
    {"ZD_EVE_TRACE", false, Module::Events},
    {"ZD_FIRE_TRACE", false, Module::Fire},
    {"ZD_FIRE_LOCALIZE_TRACE", false, Module::Fire},
    {"ZD_LOG_UNLOADED", false, Module::World},
    {"ZD_SND_LOG", false, Module::Sound},
    {"ZD_PROP_TRACE", false, Module::Sound},
    {"ZD_CCD_TRACE", false, Module::Motion},
    {"ZD_ZONE_TRACE", false, Module::Zones},
    {"ZD_TRIGGER_TRACE", false, Module::Rabbids},
    {"ZD_TRIGGER_TRACE_UNBOUND", false, Module::Rabbids},
    {"ZD_MOVER_TRACE", false, Module::Rabbids},
    {"ZD_INTEREST_TRACE", false, Module::Rabbids},
    {"ZD_DIRECTOR_TRACE", true, Module::Rabbids},
    {"ZD_CHECKPOINT_TRACE", false, Module::Rabbids},
    {"ZD_SECTION_TRACE", true, Module::Rabbids},
    {"ZD_SOUND_FIELDS_TRACE", false, Module::Sound},
    {"ZD_DOOR_SAVE_TRACE", false, Module::Rabbids},
    {"ZD_LOOT_TRACE", true, Module::Rabbids},
    {"ZD_BINK_INFO", false, Module::Bink},
    {"ZD_CPU_PROFILE", false, Module::Gear},
    {"ZD_MPR_STATS", false, Module::Motion},
    {"ZD_CHECK_OBJECT_LISTS", false, Module::World},
    {"ZD_MOUSE_LOG", false, Module::Host},
    {"ZD_NAN_TRACE", false, Module::Gear},
    {"ZD_DEBUG", false, Module::Host},
    {"ZD_AUDIO_STATS", false, Module::Sound},
    {"ZD_LOAD_PROFILE", false, Module::Host},
    {"ZD_LOG_VIEW", false, Module::Host},
    {"ZD_LOG_SECTORS", false, Module::Host},
    {"ZD_LOG_ITEMS", false, Module::Host},
    {"ZD_LOG_FORWARD", false, Module::Host},
    {"ZD_LOG_FORWARD_FULL", false, Module::Host},
    {"ZD_LOG_SHADOW_POOL", false, Module::Host},
    {"ZD_LOG_MATANIM_PARAMS", false, Module::Host},
    {"ZD_LOG_LIGHT_KINDS", false, Module::Host},
    {"ZD_LOG_TRAILS", false, Module::Host},
    {"ZD_LOG_GPU_SPRITES", false, Module::Host},
    {"ZD_LOG_FLARE_VOLUMES", false, Module::Host},
    {"ZD_LOG_FLARES", false, Module::Host},
    {"ZD_LOG_HIDDEN", false, Module::Host},
    {"ZD_LOG_SKY", false, Module::Host},
    {"ZD_LOG_SUN_CULL", false, Module::Host},
    {"ZD_LOG_FIRE_DISPLAY", false, Module::Host},
    {"ZD_LIST_LODS", false, Module::Host},
    {"ZD_LIST_SHADOW_CASTERS", false, Module::Host},
    {"ZD_PICK", false, Module::Host},
    {"ZD_SHOW_COLLISION", false, Module::Host},
    {"ZD_SHOW_NAVMESH", false, Module::Host},
    {"ZD_ENV_DUMP", false, Module::Host},
    {"ZD_SHADOW_DUMP", false, Module::Host},
    {"ZD_PROFILE", false, Module::Host},
    {"ZD_PAD_LOG", false, Module::Host},
    {"ZD_FIND", false, Module::K3D},
    {"ZD_FIRE", false, Module::Host},
    {"ZD_NAV_PATH", false, Module::Host},
    {"ZD_COOP_TRACE", true, Module::Rabbids},  // CoopEvent
    {"ZD_COOP_TRACE", true, Module::Rabbids},  // Coop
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

void write(Channel channel, const char* fmt, va_list args) {
    const Row& row = kRows[size_t(channel)];
    logRecordList(row.module, Severity::Msg, RecordKind::Channel, row.standardOutput ? Stream::Stdout : Stream::Stderr,
                  fmt, args);
}

}  // namespace

std::array<std::atomic<bool>, size_t(Channel::Count)> g_forced{};  // traceForce's

bool traceOn(Channel channel) { return values()[size_t(channel)] != nullptr || g_forced[size_t(channel)]; }

const char* traceText(Channel channel) {
    const char* text = values()[size_t(channel)];
    return text ? text : g_forced[size_t(channel)] ? "1" : nullptr;
}

void traceForce(Channel channel, bool on) { g_forced[size_t(channel)] = on; }

const char* traceSwitch(Channel channel) { return kRows[size_t(channel)].switchName; }

Module traceModule(Channel channel) { return kRows[size_t(channel)].module; }

void trace(Channel channel, const char* fmt, ...) {
    if (!traceOn(channel)) return;

    va_list args;
    va_start(args, fmt);
    write(channel, fmt, args);
    va_end(args);
}

void traceWrite(Channel channel, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    write(channel, fmt, args);
    va_end(args);
}

}  // namespace Gear
