#include "Rabbids/Save/Records/Records.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

// RecordsWorld (source): the registration of the world records and of the options records with the engine's
// reflection.
//
// worldRecordsRegister() describes the records of the per-map state that the profile stream keeps (rabbids_save::World
// and what it lists: the loot inventories, the doors, the spawners, the ladders, the C4 walls, the hordes, ...; every
// one of them holds an AIModelRef, the key of the object it belongs to). optionsRecordsRegister() describes the
// records that are not part of a profile: rabbids_save::Global (the version, the options, the uplay unlocks and the
// progression masks), rabbids_save::Options (the pad, the video and the sound settings and the key bindings),
// rabbids_save::UPlay and the Versus scoreboard. Each block mirrors one registration function of the DLL (its address
// is the comment on top of the block); a row is {name, hash of the name, type word (Records.h), class hash of a
// nested record, fixed array count}. The values are the DLL's [V]; the names of the constants are ours.
// The profile records and the constructor and the reader of the records: RecordsProfile.cpp and Records.cpp.
// Spec: docs/formats/reflection.md.
// Was: records_world.cpp (the world records), records_options.cpp (the options records); both without a class of their
// own.

namespace rabbids_save {
namespace {

// Class hashes of the records this file registers and that other fields point at ("rabbids_save::X" hashes to
// kClassHashX; the address is the DLL's registration function of the record). The records of the profile file that
// this file points at are named in Records.h.
constexpr u32 kClassHashLootInventory = 0xE1DB1987;      // rabbids_save::LootInventory (0x101CA8B0)
constexpr u32 kClassHashAIModelRef = 0x7AFB6CB5;         // rabbids_save::AIModelRef (0x101CA300)
constexpr u32 kClassHashSequencerLD = 0xD0DEC7B3;        // rabbids_save::SequencerLD (0x101CAB70)
constexpr u32 kClassHashDoor = 0xBBE42966;               // rabbids_save::Door (0x101CA590)
constexpr u32 kClassHashSpawnerTemplate = 0xAA3C45D0;    // rabbids_save::SpawnerTemplate (0x101CAC50)
constexpr u32 kClassHashActivatorEvent = 0xA1ECF7AC;     // rabbids_save::ActivatorEvent (0x101CA380)
constexpr u32 kClassHashPickableObject = 0xE1BF04FB;     // rabbids_save::PickableObject (0x101CA960)
constexpr u32 kClassHashLadder = 0x11B8A3CB;             // rabbids_save::Ladder (0x101CA800)
constexpr u32 kClassHashHubCctv = 0x3A81B340;            // rabbids_save::HUB_CCTV (0x101CA6A0)
constexpr u32 kClassHashSaveMountedWeapon = 0xDC124D2B;  // rabbids_save::SaveMountedWeapon (0x101CAA10)
constexpr u32 kClassHashC4Wall = 0xA510DE7F;             // rabbids_save::C4Wall (0x101CA430)
constexpr u32 kClassHashHorde = 0xBA327518;              // rabbids_save::Horde (0x101CA750)
constexpr u32 kClassHashScannerPickable = 0x4F2A9ACF;    // rabbids_save::ScannerPickable (0x101CAAC0)
constexpr u32 kClassHashDialogByMission = 0x5EE16FA9;    // rabbids_save::DialogByMission (0x101CA4E0)
constexpr u32 kClassHashOptions = 0x837390CE;            // rabbids_save::Options (0x101B52D0)
constexpr u32 kClassHashUPlay = 0xD32ABE3D;              // rabbids_save::UPlay (0x101B58B0)
constexpr u32 kClassHashVersusScoreboard = 0x69A25A37;   // rabbids_save::VersusScoreboard (0x101C8650)

// Array counts of the fixed-size fields of rabbids_save::Options (0x101B52D0) and rabbids_save::UPlay (0x101B58B0).
// [I] The DLL registers only the counts; what the entries are is read from the field names.
constexpr u32 kOptionsCommandLineLength = 32;  // commandLineSave: the bytes of the saved command line
constexpr u32 kOptionsKeyBindingCount = 165;   // keyBindings: the key binding table
constexpr u32 kUPlaySlotCount = 4;             // Unlock, Buyed, OptionsChoise: the entries of each list

}  // namespace

// One block per record, in the order the engine is told of them. The blocks stay in one function on purpose: cut into
// one function per record, the compiler lays the exception cleanup out differently (cleanup_tucheck.py: CHANGED), so
// the original shape is kept.
void worldRecordsRegister() {
    {
        // 0x101CAD00
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::World";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"mapId", reflx::hashName("mapId"), kFieldClass, kClassHashEnumRef, 0},
            {"lootInventories", reflx::hashName("lootInventories"), kFieldClassVector, kClassHashLootInventory, 0},
            {"sequencerLDComplete", reflx::hashName("sequencerLDComplete"), kFieldClassVector, kClassHashSequencerLD,
             0},
            {"doors", reflx::hashName("doors"), kFieldClassVector, kClassHashDoor, 0},
            {"spawnerTemplates", reflx::hashName("spawnerTemplates"), kFieldClassVector, kClassHashSpawnerTemplate, 0},
            {"activatorEvents", reflx::hashName("activatorEvents"), kFieldClassVector, kClassHashActivatorEvent, 0},
            {"pickableObjects", reflx::hashName("pickableObjects"), kFieldClassVector, kClassHashPickableObject, 0},
            {"ladders", reflx::hashName("ladders"), kFieldClassVector, kClassHashLadder, 0},
            {"C4Walls", reflx::hashName("C4Walls"), kFieldClassVector, kClassHashC4Wall, 0},
            {"mountedWeapons", reflx::hashName("mountedWeapons"), kFieldClassVector, kClassHashSaveMountedWeapon, 0},
            {"hub", reflx::hashName("hub"), kFieldClassVector, kClassHashHubCctv, 0},
            {"hordes", reflx::hashName("hordes"), kFieldClassVector, kClassHashHorde, 0},
            {"scannerPickables", reflx::hashName("scannerPickables"), kFieldClassVector, kClassHashScannerPickable, 0},
            {"dialogsByMission", reflx::hashName("dialogsByMission"), kFieldClassVector, kClassHashDialogByMission, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CA8B0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::LootInventory";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"inventory", reflx::hashName("inventory"), kFieldClass, kClassHashInventoryContent, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CA300
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::AIModelRef";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"ownerKey", reflx::hashName("ownerKey"), kFieldObjectKey, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CAB70
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::SequencerLD";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"complete", reflx::hashName("complete"), kFieldBool, kClassHashNone, 0},
            {"details", reflx::hashName("details"), kFieldU8Vector, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CA590
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Door";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"state", reflx::hashName("state"), kFieldU8, kClassHashNone, 0},
            {"unlockedBlockers", reflx::hashName("unlockedBlockers"), kFieldU32, kClassHashNone, 0},
            {"code", reflx::hashName("code"), kFieldI32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CAC50
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::SpawnerTemplate";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"dontRespawn", reflx::hashName("dontRespawn"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CA380
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::ActivatorEvent";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"done", reflx::hashName("done"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CA960
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PickableObject";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"taken", reflx::hashName("taken"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CA800
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Ladder";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"unfold", reflx::hashName("unfold"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CA6A0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::HUB_CCTV";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"scanned", reflx::hashName("scanned"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CAA10
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::SaveMountedWeapon";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"ammoRemaining", reflx::hashName("ammoRemaining"), kFieldI32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CA430
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::C4Wall";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"explosed", reflx::hashName("explosed"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CA750
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Horde";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"state", reflx::hashName("state"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CAAC0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::ScannerPickable";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"state", reflx::hashName("state"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101CA4E0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::DialogByMission";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), kFieldClass, kClassHashAIModelRef, 0},
            {"index", reflx::hashName("index"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }
}

// Same shape as worldRecordsRegister(): one block per record, kept in one function for the same reason.
void optionsRecordsRegister() {
    {
        // 0x101B52D0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Options";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"commandLineSave", reflx::hashName("commandLineSave"), kFieldU8Array, kClassHashNone,
             kOptionsCommandLineLength},
            {"isInvertedYaxis", reflx::hashName("isInvertedYaxis"), kFieldBool, kClassHashNone, 0},
            {"isLeftHanded", reflx::hashName("isLeftHanded"), kFieldBool, kClassHashNone, 0},
            {"noVibration", reflx::hashName("noVibration"), kFieldBool, kClassHashNone, 0},
            {"noAimingAssist", reflx::hashName("noAimingAssist"), kFieldBool, kClassHashNone, 0},
            {"noCrosshair", reflx::hashName("noCrosshair"), kFieldBool, kClassHashNone, 0},
            {"noSubtitles", reflx::hashName("noSubtitles"), kFieldBool, kClassHashNone, 0},
            {"padSensitivity", reflx::hashName("padSensitivity"), kFieldU32, kClassHashNone, 0},
            {"brightness", reflx::hashName("brightness"), kFieldU32, kClassHashNone, 0},
            {"soundOutput", reflx::hashName("soundOutput"), kFieldU32, kClassHashNone, 0},
            {"uplayalreadyasked", reflx::hashName("uplayalreadyasked"), kFieldU32, kClassHashNone, 0},
            {"uplayaccepted", reflx::hashName("uplayaccepted"), kFieldBool, kClassHashNone, 0},
            {"FOV", reflx::hashName("FOV"), kFieldU32, kClassHashNone, 0},
            {"mouseSensitivity", reflx::hashName("mouseSensitivity"), kFieldU32, kClassHashNone, 0},
            {"invertMouse", reflx::hashName("invertMouse"), kFieldBool, kClassHashNone, 0},
            {"antialiasing", reflx::hashName("antialiasing"), kFieldBool, kClassHashNone, 0},
            {"fullscreen", reflx::hashName("fullscreen"), kFieldBool, kClassHashNone, 0},
            {"resolutionH", reflx::hashName("resolutionH"), kFieldU32, kClassHashNone, 0},
            {"resolutionW", reflx::hashName("resolutionW"), kFieldU32, kClassHashNone, 0},
            {"VSync", reflx::hashName("VSync"), kFieldBool, kClassHashNone, 0},
            {"languageAudio", reflx::hashName("languageAudio"), kFieldU32, kClassHashNone, 0},
            {"languageText", reflx::hashName("languageText"), kFieldU32, kClassHashNone, 0},
            {"volume", reflx::hashName("volume"), kFieldU32, kClassHashNone, 0},
            {"PS4PrepperOnController", reflx::hashName("PS4PrepperOnController"), kFieldBool, kClassHashNone, 0},
            {"PCControllerIconsHelp", reflx::hashName("PCControllerIconsHelp"), kFieldU32, kClassHashNone, 0},
            {"HasEnteredMenuOnce", reflx::hashName("HasEnteredMenuOnce"), kFieldBool, kClassHashNone, 0},
            {"keyBindings", reflx::hashName("keyBindings"), kFieldU32Array, kClassHashNone, kOptionsKeyBindingCount},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101B50F0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Global";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"version", reflx::hashName("version"), kFieldU32, kClassHashNone, 0},
            {"uplay", reflx::hashName("uplay"), kFieldClass, kClassHashUPlay, 0},
            {"options", reflx::hashName("options"), kFieldClass, kClassHashOptions, 0},
            {"globalAchievements", reflx::hashName("globalAchievements"), kFieldU32, kClassHashNone, 0},
            {"survivorHighScore", reflx::hashName("survivorHighScore"), kFieldU32, kClassHashNone, 0},
            {"progressionMaskChicken", reflx::hashName("progressionMaskChicken"), kFieldU32, kClassHashNone, 0},
            {"progressionMaskNormal", reflx::hashName("progressionMaskNormal"), kFieldU32, kClassHashNone, 0},
            {"progressionMaskSurvival", reflx::hashName("progressionMaskSurvival"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101B58B0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::UPlay";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"Unlock", reflx::hashName("Unlock"), kFieldBoolArray, kClassHashNone, kUPlaySlotCount},
            {"Buyed", reflx::hashName("Buyed"), kFieldBoolArray, kClassHashNone, kUPlaySlotCount},
            {"OptionsChoise", reflx::hashName("OptionsChoise"), kFieldU8Array, kClassHashNone, kUPlaySlotCount},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C8650
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::VersusScoreboard";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"m_score", reflx::hashName("m_score"), kFieldClassVector, kClassHashUserScore, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C8510
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Versus";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"m_version", reflx::hashName("m_version"), kFieldU32, kClassHashNone, 0},
            {"m_lastSurvivorUserIdx", reflx::hashName("m_lastSurvivorUserIdx"), kFieldI32, kClassHashNone, 0},
            {"m_lastKingUserIdx", reflx::hashName("m_lastKingUserIdx"), kFieldI32, kClassHashNone, 0},
            {"m_firstTime", reflx::hashName("m_firstTime"), kFieldBool, kClassHashNone, 0},
            {"m_scoreboard", reflx::hashName("m_scoreboard"), kFieldClass, kClassHashVersusScoreboard, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }
}

}  // namespace rabbids_save
