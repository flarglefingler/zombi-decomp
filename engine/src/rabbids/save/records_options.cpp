#include "rabbids/save/records.h"
#include "rabbids/interfaces.h"
#include "rabbids/reflx/reflection.h"

namespace rabbids_save {

void zd_OptionsRecordsRegister() {
    {
        // 0x101B52D0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Options";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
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
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101B50F0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Global";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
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
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101B58B0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::UPlay";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"Unlock", reflx::hashName("Unlock"), 0x00201000, 0x00000000, 4},
            {"Buyed", reflx::hashName("Buyed"), 0x00201000, 0x00000000, 4},
            {"OptionsChoise", reflx::hashName("OptionsChoise"), 0x00201002, 0x00000000, 4},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C8650
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::VersusScoreboard";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"m_score", reflx::hashName("m_score"), 0x00201420, 0x4DEA4E1D, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C8510
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Versus";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"m_version", reflx::hashName("m_version"), 0x00200406, 0x00000000, 0},
            {"m_lastSurvivorUserIdx", reflx::hashName("m_lastSurvivorUserIdx"), 0x00200405, 0x00000000, 0},
            {"m_lastKingUserIdx", reflx::hashName("m_lastKingUserIdx"), 0x00200405, 0x00000000, 0},
            {"m_firstTime", reflx::hashName("m_firstTime"), 0x00200400, 0x00000000, 0},
            {"m_scoreboard", reflx::hashName("m_scoreboard"), 0x00200420, 0x69A25A37, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }
}

}  // namespace rabbids_save
