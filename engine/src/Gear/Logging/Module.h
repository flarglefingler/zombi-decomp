#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Gear/Types.h"

// Module: the registry of the modules a log line belongs to (its tag), the severity, and the per-module levels the ZD_LOG
// switch sets (one concept of Gear/Logging).
//
// The tag is the `[Tag]` of a coded line ("[Pilot]WAR9001: ...", docs/after-finishing/lyn-log-codes.md). The original's
// own spellings are kept (`WORld`, `ViD`, `BIGfile`, `TOOdynpool`: the capitals are the module's three-letter code);
// the modules of the port's own lines (Pilot, AI, COB, MOTION, ...) and the ones the plain lines and the trace channels
// are filed under (Host, Gear, Rabbids...) follow. A name that is ours has a row in docs/names.csv; nothing of the exe
// has a module table: the tag is a string in each call there (a `Module` is how this port finds the string again).
//
// Levels are ours (the exe has none: docs/after-finishing/wave8-logging-parity.md, 2.3): ZD_LOG=Pilot=ERR,K3D=WAR,*=MSG
// lists `Tag=LEVEL` entries, the level one of MSG, WAR, ERR, FAT (or the words msg, info, warning, warn, error, fatal, in
// any case), and `*` the level of every module the list does not name (wherever it stands; a module named twice has
// the later level). A record reaches a sink only when its severity is at least its module's level. A module ZD_LOG gives
// no level has none of its own: each sink's default applies (LogSink.h), which is what keeps every line that is
// written today written. The tags compare without regard to case.
namespace Gear {

// How serious a line is: the original's four words (MSG WAR ERR FAT), in order. Also the unit of a level.
enum class Severity : u8 { Msg, Warning, Error, Fatal };

// The modules, in the order of kModuleRows (Module.cpp)
enum class Module : u8 {
    // The original's tags (lyn-log-codes.md section 3), named like the folder of LyN that has the code
    Actions,        // ACT
    BigFile,        // BIGfile
    Bink,           // Bink
    Config,         // ConFiG
    Events,         // EVE
    Flexi,          // Flexi
    Grid,           // GRI
    Groups,         // GRP
    K3D,            // K3D
    Localisation,   // LOC
    LiveMoveBank,   // LiveMoveBank
    Loading,        // Loading
    Objects,        // OBJ
    Particles,      // PAR
    Sdp,            // SDP
    Snf,            // SNF
    Snk,            // SNK
    Subtitles,      // SUB
    Script,         // Script
    Sound,          // Sound
    Tables,         // TBL
    DynamicPool,    // TOOdynpool
    Vegetation,     // VEG
    Visibility,     // VIS
    Vid,            // ViD
    World,          // WORld
    Zones,          // ZON
    // The tags only this port writes
    Pilot,          // Pilot
    AiNative,       // AI
    CollisionObject,  // COB
    Motion,         // MOTION
    Fire,           // FIRe
    Rabbids,        // Rabbids
    Texts,          // TXT
    Skeleton,       // SKL
    SaveGame,       // SAV
    EdgeAnimation,  // Edge
    Shaders,        // Shaders (the shader cache of wave 8d has no line yet: a place for it)
    // Where a line with no module of its own goes
    Gear,           // Gear
    Host,           // Host
    Count
};

constexpr size_t kModuleCount = size_t(Module::Count);

// The module's tag as the lines spell it ("WORld")
const char* moduleTag(Module module);

// The module with this tag (any case), false when there is none
bool moduleFromTag(const char* tag, Module* module);

// The module with this tag, Module::Host when none has it: how logCoded(const char* tag...) files a line
Module moduleOfTag(const char* tag);

// The three-letter word of a severity: "MSG", "WAR", "ERR", "FAT"
const char* severityWord(Severity severity);

// What ZD_LOG says: the level of each module it names, none for the others
struct LogLevels {
    std::optional<Severity> level[kModuleCount];
};

// Reads a ZD_LOG value. The entries it cannot read (no `=`, a tag or a level that no module or level has) are left out and
// added to `rejected` when given.
LogLevels parseLogLevels(const char* text, std::vector<std::string>* rejected = nullptr);

// The level ZD_LOG gave `module` (the switch is read once, at the first ask: an entry it cannot read is written to
// stderr as "warning: ZD_LOG: ..."), none when it did not name it
std::optional<Severity> explicitLevel(Module module);

}  // namespace Gear
