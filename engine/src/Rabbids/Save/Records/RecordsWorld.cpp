#include "Rabbids/Save/Records/Records.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

// RecordsWorld (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   records_world.cpp              (no class of its own)
//   records_options.cpp            (no class of its own)


namespace rabbids_save {

void worldRecordsRegister() {
    {
        // 0x101CAD00
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::World";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"mapId", reflx::hashName("mapId"), 0x00200420, 0x6E64E0F4, 0},
            {"lootInventories", reflx::hashName("lootInventories"), 0x00201420, 0xE1DB1987, 0},
            {"sequencerLDComplete", reflx::hashName("sequencerLDComplete"), 0x00201420, 0xD0DEC7B3, 0},
            {"doors", reflx::hashName("doors"), 0x00201420, 0xBBE42966, 0},
            {"spawnerTemplates", reflx::hashName("spawnerTemplates"), 0x00201420, 0xAA3C45D0, 0},
            {"activatorEvents", reflx::hashName("activatorEvents"), 0x00201420, 0xA1ECF7AC, 0},
            {"pickableObjects", reflx::hashName("pickableObjects"), 0x00201420, 0xE1BF04FB, 0},
            {"ladders", reflx::hashName("ladders"), 0x00201420, 0x11B8A3CB, 0},
            {"C4Walls", reflx::hashName("C4Walls"), 0x00201420, 0xA510DE7F, 0},
            {"mountedWeapons", reflx::hashName("mountedWeapons"), 0x00201420, 0xDC124D2B, 0},
            {"hub", reflx::hashName("hub"), 0x00201420, 0x3A81B340, 0},
            {"hordes", reflx::hashName("hordes"), 0x00201420, 0xBA327518, 0},
            {"scannerPickables", reflx::hashName("scannerPickables"), 0x00201420, 0x4F2A9ACF, 0},
            {"dialogsByMission", reflx::hashName("dialogsByMission"), 0x00201420, 0x5EE16FA9, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"inventory", reflx::hashName("inventory"), 0x00200420, 0xFA18F00B, 0},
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
            {"ownerKey", reflx::hashName("ownerKey"), 0x00200427, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"complete", reflx::hashName("complete"), 0x00200400, 0x00000000, 0},
            {"details", reflx::hashName("details"), 0x00201402, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"state", reflx::hashName("state"), 0x00200402, 0x00000000, 0},
            {"unlockedBlockers", reflx::hashName("unlockedBlockers"), 0x00200406, 0x00000000, 0},
            {"code", reflx::hashName("code"), 0x00200405, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"dontRespawn", reflx::hashName("dontRespawn"), 0x00200400, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"done", reflx::hashName("done"), 0x00200400, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"taken", reflx::hashName("taken"), 0x00200400, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"unfold", reflx::hashName("unfold"), 0x00200400, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"scanned", reflx::hashName("scanned"), 0x00200400, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"ammoRemaining", reflx::hashName("ammoRemaining"), 0x00200405, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"explosed", reflx::hashName("explosed"), 0x00200400, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"state", reflx::hashName("state"), 0x00200406, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"state", reflx::hashName("state"), 0x00200406, 0x00000000, 0},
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
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"index", reflx::hashName("index"), 0x00200406, 0x00000000, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }
}

}  // namespace rabbids_save


namespace rabbids_save {

void optionsRecordsRegister() {
    {
        // 0x101B52D0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Options";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"commandLineSave", reflx::hashName("commandLineSave"), 0x00201002, 0x00000000, 32},
            {"isInvertedYaxis", reflx::hashName("isInvertedYaxis"), 0x00200400, 0x00000000, 0},
            {"isLeftHanded", reflx::hashName("isLeftHanded"), 0x00200400, 0x00000000, 0},
            {"noVibration", reflx::hashName("noVibration"), 0x00200400, 0x00000000, 0},
            {"noAimingAssist", reflx::hashName("noAimingAssist"), 0x00200400, 0x00000000, 0},
            {"noCrosshair", reflx::hashName("noCrosshair"), 0x00200400, 0x00000000, 0},
            {"noSubtitles", reflx::hashName("noSubtitles"), 0x00200400, 0x00000000, 0},
            {"padSensitivity", reflx::hashName("padSensitivity"), 0x00200406, 0x00000000, 0},
            {"brightness", reflx::hashName("brightness"), 0x00200406, 0x00000000, 0},
            {"soundOutput", reflx::hashName("soundOutput"), 0x00200406, 0x00000000, 0},
            {"uplayalreadyasked", reflx::hashName("uplayalreadyasked"), 0x00200406, 0x00000000, 0},
            {"uplayaccepted", reflx::hashName("uplayaccepted"), 0x00200400, 0x00000000, 0},
            {"FOV", reflx::hashName("FOV"), 0x00200406, 0x00000000, 0},
            {"mouseSensitivity", reflx::hashName("mouseSensitivity"), 0x00200406, 0x00000000, 0},
            {"invertMouse", reflx::hashName("invertMouse"), 0x00200400, 0x00000000, 0},
            {"antialiasing", reflx::hashName("antialiasing"), 0x00200400, 0x00000000, 0},
            {"fullscreen", reflx::hashName("fullscreen"), 0x00200400, 0x00000000, 0},
            {"resolutionH", reflx::hashName("resolutionH"), 0x00200406, 0x00000000, 0},
            {"resolutionW", reflx::hashName("resolutionW"), 0x00200406, 0x00000000, 0},
            {"VSync", reflx::hashName("VSync"), 0x00200400, 0x00000000, 0},
            {"languageAudio", reflx::hashName("languageAudio"), 0x00200406, 0x00000000, 0},
            {"languageText", reflx::hashName("languageText"), 0x00200406, 0x00000000, 0},
            {"volume", reflx::hashName("volume"), 0x00200406, 0x00000000, 0},
            {"PS4PrepperOnController", reflx::hashName("PS4PrepperOnController"), 0x00200400, 0x00000000, 0},
            {"PCControllerIconsHelp", reflx::hashName("PCControllerIconsHelp"), 0x00200406, 0x00000000, 0},
            {"HasEnteredMenuOnce", reflx::hashName("HasEnteredMenuOnce"), 0x00200400, 0x00000000, 0},
            {"keyBindings", reflx::hashName("keyBindings"), 0x00201006, 0x00000000, 165},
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
            {"version", reflx::hashName("version"), 0x00200406, 0x00000000, 0},
            {"uplay", reflx::hashName("uplay"), 0x00200420, 0xD32ABE3D, 0},
            {"options", reflx::hashName("options"), 0x00200420, 0x837390CE, 0},
            {"globalAchievements", reflx::hashName("globalAchievements"), 0x00200406, 0x00000000, 0},
            {"survivorHighScore", reflx::hashName("survivorHighScore"), 0x00200406, 0x00000000, 0},
            {"progressionMaskChicken", reflx::hashName("progressionMaskChicken"), 0x00200406, 0x00000000, 0},
            {"progressionMaskNormal", reflx::hashName("progressionMaskNormal"), 0x00200406, 0x00000000, 0},
            {"progressionMaskSurvival", reflx::hashName("progressionMaskSurvival"), 0x00200406, 0x00000000, 0},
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
            {"Unlock", reflx::hashName("Unlock"), 0x00201000, 0x00000000, 4},
            {"Buyed", reflx::hashName("Buyed"), 0x00201000, 0x00000000, 4},
            {"OptionsChoise", reflx::hashName("OptionsChoise"), 0x00201002, 0x00000000, 4},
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
            {"m_score", reflx::hashName("m_score"), 0x00201420, 0x4DEA4E1D, 0},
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
            {"m_version", reflx::hashName("m_version"), 0x00200406, 0x00000000, 0},
            {"m_lastSurvivorUserIdx", reflx::hashName("m_lastSurvivorUserIdx"), 0x00200405, 0x00000000, 0},
            {"m_lastKingUserIdx", reflx::hashName("m_lastKingUserIdx"), 0x00200405, 0x00000000, 0},
            {"m_firstTime", reflx::hashName("m_firstTime"), 0x00200400, 0x00000000, 0},
            {"m_scoreboard", reflx::hashName("m_scoreboard"), 0x00200420, 0x69A25A37, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }
}

}  // namespace rabbids_save
