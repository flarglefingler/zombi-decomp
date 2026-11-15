#include "rabbids/save/records.h"
#include "rabbids/interfaces.h"
#include "rabbids/reflx/reflection.h"

namespace rabbids_save {

void zd_ProfileRecordsRegister() {
    {
        // 0x101B6A40
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Item";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"type", reflx::hashName("type"), 0x00200405, 0x00000000, 0},
            {"count", reflx::hashName("count"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101B67D0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::InventoryContent";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"items", reflx::hashName("items"), 0x00201420, 0xBBBEB291, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101B6850
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::InventoryLayout";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"nb_slot", reflx::hashName("nb_slot"), 0x00200406, 0x00000000, 0},
            {"nb_holster", reflx::hashName("nb_holster"), 0x00200406, 0x00000000, 0},
            {"items", reflx::hashName("items"), 0x00201420, 0xF666FD99, 0},
            {"hotkeyAssignments", reflx::hashName("hotkeyAssignments"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101B6960
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::InventoryLayoutItem";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"type", reflx::hashName("type"), 0x00200405, 0x00000000, 0},
            {"count", reflx::hashName("count"), 0x00200405, 0x00000000, 0},
            {"countMax", reflx::hashName("countMax"), 0x00200405, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101B6D60
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::QuestItem";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"type", reflx::hashName("type"), 0x00200405, 0x00000000, 0},
            {"count", reflx::hashName("count"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101B6F20
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::QuestItemsState";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"items", reflx::hashName("items"), 0x00201420, 0x3CF9DB31, 0},
            {"missionItems", reflx::hashName("missionItems"), 0x00201420, 0x3CF9DB31, 0},
            {"lostItems", reflx::hashName("lostItems"), 0x00201420, 0x4C23AD8F, 0},
            {"backPackItem", reflx::hashName("backPackItem"), 0x00200420, 0x3CF9DB31, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101B6E10
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::QuestItemLost";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"items", reflx::hashName("items"), 0x00201420, 0x3CF9DB31, 0},
            {"world", reflx::hashName("world"), 0x00200420, 0x6E64E0F4, 0},
            {"position", reflx::hashName("position"), 0x00200430, 0x00000000, 0},
            {"id", reflx::hashName("id"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101B6AF0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::MacromapState";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"visibleLevelParts", reflx::hashName("visibleLevelParts"), 0x00201406, 0x00000000, 0},
            {"visibleShelter", reflx::hashName("visibleShelter"), 0x00201406, 0x00000000, 0},
            {"visibleSewer", reflx::hashName("visibleSewer"), 0x00201406, 0x00000000, 0},
            {"visibleLinks", reflx::hashName("visibleLinks"), 0x00201406, 0x00000000, 0},
            {"visibleNames", reflx::hashName("visibleNames"), 0x00201406, 0x00000000, 0},
            {"visiblePins", reflx::hashName("visiblePins"), 0x00201406, 0x00000000, 0},
            {"zombiePlayerLevel", reflx::hashName("zombiePlayerLevel"), 0x00200406, 0x00000000, 0},
            {"objectiveLevel", reflx::hashName("objectiveLevel"), 0x00200406, 0x00000000, 0},
            {"missionItemsLevel", reflx::hashName("missionItemsLevel"), 0x00200406, 0x00000000, 0},
            {"currentShelter", reflx::hashName("currentShelter"), 0x00200406, 0x00000000, 0},
            {"currentLevel", reflx::hashName("currentLevel"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4490
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PlayerInventoryState";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"currentItem", reflx::hashName("currentItem"), 0x00200405, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4380
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PlayerDna";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"name", reflx::hashName("name"), 0x00200406, 0x00000000, 0},
            {"profileName", reflx::hashName("profileName"), 0x00200434, 0x00000000, 0},
            {"idInfos", reflx::hashName("idInfos"), 0x00200420, 0xCB88DFBD, 0},
            {"m_SpawnData", reflx::hashName("m_SpawnData"), 0x00200420, 0x1E566E25, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4590
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PlayerState";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"newCharacter", reflx::hashName("newCharacter"), 0x00200400, 0x00000000, 0},
            {"character", reflx::hashName("character"), 0x00200420, 0x1416FF10, 0},
            {"loadedMapId", reflx::hashName("loadedMapId"), 0x00200420, 0x6E64E0F4, 0},
            {"loadedWog", reflx::hashName("loadedWog"), 0x00200427, 0x00000000, 0},
            {"health", reflx::hashName("health"), 0x00200410, 0x00000000, 0},
            {"kills", reflx::hashName("kills"), 0x00200406, 0x00000000, 0},
            {"playTime", reflx::hashName("playTime"), 0x00200410, 0x00000000, 0},
            {"inventoryLayout", reflx::hashName("inventoryLayout"), 0x00200420, 0xC94A6FE0, 0},
            {"inventoryState", reflx::hashName("inventoryState"), 0x00200420, 0x34FAA6D0, 0},
            {"xp", reflx::hashName("xp"), 0x00200420, 0x7A08BE9E, 0},
            {"score", reflx::hashName("score"), 0x00200420, 0xF0CE03BC, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4820
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PlayerStats";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"deaths", reflx::hashName("deaths"), 0x00200406, 0x00000000, 0},
            {"combinedPlayTime", reflx::hashName("combinedPlayTime"), 0x00200410, 0x00000000, 0},
            {"highScore", reflx::hashName("highScore"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4980
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PlayerZombie";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"world", reflx::hashName("world"), 0x00200420, 0x6E64E0F4, 0},
            {"position", reflx::hashName("position"), 0x00200430, 0x00000000, 0},
            {"inventory", reflx::hashName("inventory"), 0x00200420, 0xFA18F00B, 0},
            {"CharacterDNA", reflx::hashName("CharacterDNA"), 0x00200420, 0x1416FF10, 0},
            {"ScoreWhenDead", reflx::hashName("ScoreWhenDead"), 0x00200406, 0x00000000, 0},
            {"backpackLevel", reflx::hashName("backpackLevel"), 0x00200405, 0x00000000, 0},
            {"m_IsInfected", reflx::hashName("m_IsInfected"), 0x00200400, 0x00000000, 0},
            {"fakePlayerZombie", reflx::hashName("fakePlayerZombie"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4160
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Player";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"state", reflx::hashName("state"), 0x00200420, 0xF0A0148F, 0},
            {"stats", reflx::hashName("stats"), 0x00200420, 0xF0A01499, 0},
            {"questItemsState", reflx::hashName("questItemsState"), 0x00200420, 0x629142CE, 0},
            {"weaponProgression", reflx::hashName("weaponProgression"), 0x00200420, 0x838152F3, 0},
            {"lastZombie", reflx::hashName("lastZombie"), 0x00200420, 0xA79FD809, 0},
            {"zombifiedMapId", reflx::hashName("zombifiedMapId"), 0x00200420, 0x6E64E0F4, 0},
            {"zombifiedWog", reflx::hashName("zombifiedWog"), 0x00200427, 0x00000000, 0},
            {"macromapState", reflx::hashName("macromapState"), 0x00200420, 0xB7E778EB, 0},
            {"DRC_Level", reflx::hashName("DRC_Level"), 0x00200405, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4900
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PlayerXP";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"weaponsXP", reflx::hashName("weaponsXP"), 0x00201406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4C90
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::WeaponState";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"weaponType", reflx::hashName("weaponType"), 0x00200405, 0x00000000, 0},
            {"known", reflx::hashName("known"), 0x00200400, 0x00000000, 0},
            {"perks", reflx::hashName("perks"), 0x00201420, 0x0333801E, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4C10
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::WeaponProgression";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"weapons", reflx::hashName("weapons"), 0x00201420, 0x003606BF, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4B60
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::WeaponPerkState";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"perkType", reflx::hashName("perkType"), 0x00200405, 0x00000000, 0},
            {"active", reflx::hashName("active"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C4510
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PlayerScore";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"currentScore", reflx::hashName("currentScore"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C7030
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Profile";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"version", reflx::hashName("version"), 0x00200406, 0x00000000, 0},
            {"gameover", reflx::hashName("gameover"), 0x00200400, 0x00000000, 0},
            {"easyMode", reflx::hashName("easyMode"), 0x00200400, 0x00000000, 0},
            {"survivorMode", reflx::hashName("survivorMode"), 0x00200400, 0x00000000, 0},
            {"allowFriendZombies", reflx::hashName("allowFriendZombies"), 0x00200400, 0x00000000, 0},
            {"player", reflx::hashName("player"), 0x00200420, 0x66214D0A, 0},
            {"worlds", reflx::hashName("worlds"), 0x00201420, 0xD3B9E736, 0},
            {"shortcuts", reflx::hashName("shortcuts"), 0x00200420, 0x4C3B0EFF, 0},
            {"missionProgression", reflx::hashName("missionProgression"), 0x00200420, 0xC84AA764, 0},
            {"playerManager", reflx::hashName("playerManager"), 0x00200420, 0x884C0D62, 0},
            {"tutorials", reflx::hashName("tutorials"), 0x00200420, 0xD0A07B57, 0},
            {"ressourceDistribution", reflx::hashName("ressourceDistribution"), 0x00200420, 0x5EAB2ED1, 0},
            {"HUBStatus", reflx::hashName("HUBStatus"), 0x00200420, 0xE466E7A2, 0},
            {"gamemanual", reflx::hashName("gamemanual"), 0x00200420, 0x570F1B04, 0},
            {"notebook", reflx::hashName("notebook"), 0x00200420, 0xE9BA6F2A, 0},
            {"achievements", reflx::hashName("achievements"), 0x00200406, 0x00000000, 0},
            {"reserved1", reflx::hashName("reserved1"), 0x00200406, 0x00000000, 0},
            {"reserved2", reflx::hashName("reserved2"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C7980
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Shortcuts";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"unlockedShortcuts", reflx::hashName("unlockedShortcuts"), 0x00201405, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C6D70
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Objective";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"objectiveId", reflx::hashName("objectiveId"), 0x00200420, 0x6E64E0F4, 0},
            {"active", reflx::hashName("active"), 0x00200400, 0x00000000, 0},
            {"validated", reflx::hashName("validated"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C6A70
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Mission";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"missionId", reflx::hashName("missionId"), 0x00200420, 0x6E64E0F4, 0},
            {"active", reflx::hashName("active"), 0x00200400, 0x00000000, 0},
            {"validated", reflx::hashName("validated"), 0x00200400, 0x00000000, 0},
            {"objectives", reflx::hashName("objectives"), 0x00201420, 0x8D8786A7, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C6B80
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::MissionProgression";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"missions", reflx::hashName("missions"), 0x00201420, 0x098F4AF8, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C7450
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::ProfileInfo";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"version", reflx::hashName("version"), 0x00200406, 0x00000000, 0},
            {"gameover", reflx::hashName("gameover"), 0x00200400, 0x00000000, 0},
            {"dead", reflx::hashName("dead"), 0x00200400, 0x00000000, 0},
            {"easyMode", reflx::hashName("easyMode"), 0x00200400, 0x00000000, 0},
            {"survivorMode", reflx::hashName("survivorMode"), 0x00200400, 0x00000000, 0},
            {"playTime", reflx::hashName("playTime"), 0x00200410, 0x00000000, 0},
            {"score", reflx::hashName("score"), 0x00200406, 0x00000000, 0},
            {"dateAndTime", reflx::hashName("dateAndTime"), 0x00200420, 0xE966502D, 0},
            {"deaths", reflx::hashName("deaths"), 0x00200406, 0x00000000, 0},
            {"head", reflx::hashName("head"), 0x00200406, 0x00000000, 0},
            {"visitedLevelParts", reflx::hashName("visitedLevelParts"), 0x00200406, 0x00000000, 0},
            {"reserved1", reflx::hashName("reserved1"), 0x00200406, 0x00000000, 0},
            {"reserved2", reflx::hashName("reserved2"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C6740
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::CharacterSave";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"seen", reflx::hashName("seen"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C6FB0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PlayerManagerSave";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"characters", reflx::hashName("characters"), 0x00201420, 0x42DA4D90, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C7A00
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Tutorial";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"tutorialId", reflx::hashName("tutorialId"), 0x00200420, 0x6E64E0F4, 0},
            {"count", reflx::hashName("count"), 0x00200402, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C7AB0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Tutorials";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"content", reflx::hashName("content"), 0x00201420, 0x5B8D1F65, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C7730
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Ressource";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"qty", reflx::hashName("qty"), 0x00200406, 0x00000000, 0},
            {"ressourceType", reflx::hashName("ressourceType"), 0x00200406, 0x00000000, 0},
            {"mapId", reflx::hashName("mapId"), 0x00200406, 0x00000000, 0},
            {"areaId", reflx::hashName("areaId"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C7840
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::RessourceDistribution";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"ressourceDistribution", reflx::hashName("ressourceDistribution"), 0x00201420, 0xA2E9BFA0, 0},
            {"deeLettersUnlocked", reflx::hashName("deeLettersUnlocked"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C78F0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::ScannedHUB";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"scannedHub", reflx::hashName("scannedHub"), 0x00201405, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C6F00
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PageNotebook";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"m_PageId", reflx::hashName("m_PageId"), 0x00200420, 0x6E64E0F4, 0},
            {"m_Pageacquired", reflx::hashName("m_Pageacquired"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C6C00
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Notebook";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"m_letterDeeList", reflx::hashName("m_letterDeeList"), 0x00201420, 0x45C0219B, 0},
            {"m_newspapersList", reflx::hashName("m_newspapersList"), 0x00201420, 0x45C0219B, 0},
            {"m_queenLettersList", reflx::hashName("m_queenLettersList"), 0x00201420, 0x45C0219B, 0},
            {"m_prophecyNotesList", reflx::hashName("m_prophecyNotesList"), 0x00201420, 0x45C0219B, 0},
            {"m_survivorNotesList", reflx::hashName("m_survivorNotesList"), 0x00201420, 0x45C0219B, 0},
            {"m_variousItemsList", reflx::hashName("m_variousItemsList"), 0x00201420, 0x45C0219B, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C6E50
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PageGameManual";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"m_PageId", reflx::hashName("m_PageId"), 0x00200420, 0x6E64E0F4, 0},
            {"m_Pageacquired", reflx::hashName("m_Pageacquired"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C6930
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::GameManual";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"m_controlList", reflx::hashName("m_controlList"), 0x00201420, 0xDB771297, 0},
            {"m_survivalRulesList", reflx::hashName("m_survivalRulesList"), 0x00201420, 0xDB771297, 0},
            {"m_prepperPadList", reflx::hashName("m_prepperPadList"), 0x00201420, 0xDB771297, 0},
            {"m_backpackList", reflx::hashName("m_backpackList"), 0x00201420, 0xDB771297, 0},
            {"m_safehouseList", reflx::hashName("m_safehouseList"), 0x00201420, 0xDB771297, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C67C0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::DateAndTime";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"year", reflx::hashName("year"), 0x00200406, 0x00000000, 0},
            {"month", reflx::hashName("month"), 0x00200406, 0x00000000, 0},
            {"day", reflx::hashName("day"), 0x00200406, 0x00000000, 0},
            {"hour", reflx::hashName("hour"), 0x00200406, 0x00000000, 0},
            {"min", reflx::hashName("min"), 0x00200406, 0x00000000, 0},
            {"sec", reflx::hashName("sec"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101C8000
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::UserScore";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"m_name", reflx::hashName("m_name"), 0x00200434, 0x00000000, 0},
            {"m_winTvAssault", reflx::hashName("m_winTvAssault"), 0x00201006, 0x00000000, 2},
            {"m_loseTvAssault", reflx::hashName("m_loseTvAssault"), 0x00201006, 0x00000000, 2},
            {"m_TotalTvPointsAssault", reflx::hashName("m_TotalTvPointsAssault"), 0x00201006, 0x00000000, 2},
            {"m_winDrcAssault", reflx::hashName("m_winDrcAssault"), 0x00201006, 0x00000000, 2},
            {"m_loseDrcAssault", reflx::hashName("m_loseDrcAssault"), 0x00201006, 0x00000000, 2},
            {"m_TotalDrcPointsAssault", reflx::hashName("m_TotalDrcPointsAssault"), 0x00201006, 0x00000000, 2},
            {"m_winAssault", reflx::hashName("m_winAssault"), 0x00201006, 0x00000000, 2},
            {"m_loseAssault", reflx::hashName("m_loseAssault"), 0x00201006, 0x00000000, 2},
            {"m_TotalPointsAssault", reflx::hashName("m_TotalPointsAssault"), 0x00201006, 0x00000000, 2},
            {"m_winTvDomination", reflx::hashName("m_winTvDomination"), 0x00201006, 0x00000000, 2},
            {"m_loseTvDomination", reflx::hashName("m_loseTvDomination"), 0x00201006, 0x00000000, 2},
            {"m_TotalTvPointsDomination", reflx::hashName("m_TotalTvPointsDomination"), 0x00201006, 0x00000000, 2},
            {"m_winDrcDomination", reflx::hashName("m_winDrcDomination"), 0x00201006, 0x00000000, 2},
            {"m_loseDrcDomination", reflx::hashName("m_loseDrcDomination"), 0x00201006, 0x00000000, 2},
            {"m_TotalDrcPointsDomination", reflx::hashName("m_TotalDrcPointsDomination"), 0x00201006, 0x00000000, 2},
            {"m_winDomination", reflx::hashName("m_winDomination"), 0x00201006, 0x00000000, 2},
            {"m_loseDomination", reflx::hashName("m_loseDomination"), 0x00201006, 0x00000000, 2},
            {"m_TotalPointsDomination", reflx::hashName("m_TotalPointsDomination"), 0x00201006, 0x00000000, 2},
            {"m_infectedKilled", reflx::hashName("m_infectedKilled"), 0x00201006, 0x00000000, 2},
            {"m_MatchesPlayedDeathMatch", reflx::hashName("m_MatchesPlayedDeathMatch"), 0x00201006, 0x00000000, 2},
            {"m_score", reflx::hashName("m_score"), 0x00201006, 0x00000000, 2},
            {"m_MatchesPlayedSurvival", reflx::hashName("m_MatchesPlayedSurvival"), 0x00201006, 0x00000000, 2},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x102FE2B0
        reflx::zd_RecordDescriptor record;
        record.name = "data::EnumRef";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"m_value", reflx::hashName("m_value"), 0x00200405, 0x00000000, 0},
            {"m_enumKey", reflx::hashName("m_enumKey"), 0x00200427, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x1026EAE0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids::CharacterIdInfos";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"m_FirstName", reflx::hashName("m_FirstName"), 0x00200406, 0x00000000, 0},
            {"m_LastName", reflx::hashName("m_LastName"), 0x00200406, 0x00000000, 0},
            {"m_Job", reflx::hashName("m_Job"), 0x00200406, 0x00000000, 0},
            {"m_Age", reflx::hashName("m_Age"), 0x00200406, 0x00000000, 0},
            {"m_IsWoman", reflx::hashName("m_IsWoman"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x1026EE60
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids::Entity_ChoosenSpawnData_Extended";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"m_Family", reflx::hashName("m_Family"), 0x00200420, 0x6E64E0F4, 0},
            {"m_Template", reflx::hashName("m_Template"), 0x00200420, 0x6E64E0F4, 0},
            {"m_ShapeIdx", reflx::hashName("m_ShapeIdx"), 0x00200405, 0x00000000, 0},
            {"m_HeadId", reflx::hashName("m_HeadId"), 0x00200420, 0x6E64E0F4, 0},
            {"m_SkinSet", reflx::hashName("m_SkinSet"), 0x00200420, 0x6E64E0F4, 0},
            {"m_SkinColor", reflx::hashName("m_SkinColor"), 0x00200420, 0x6E64E0F4, 0},
            {"m_UpBodyMat", reflx::hashName("m_UpBodyMat"), 0x00200420, 0x6E64E0F4, 0},
            {"m_UpBodyColor", reflx::hashName("m_UpBodyColor"), 0x00200420, 0x6E64E0F4, 0},
            {"m_LowBodyMat", reflx::hashName("m_LowBodyMat"), 0x00200420, 0x6E64E0F4, 0},
            {"m_LowBodyColor", reflx::hashName("m_LowBodyColor"), 0x00200420, 0x6E64E0F4, 0},
            {"m_AccessoryIdx", reflx::hashName("m_AccessoryIdx"), 0x00200405, 0x00000000, 0},
            {"m_bHasHat", reflx::hashName("m_bHasHat"), 0x00200400, 0x00000000, 0},
            {"m_BankSoundIndex", reflx::hashName("m_BankSoundIndex"), 0x00200405, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }
}

}  // namespace rabbids_save
