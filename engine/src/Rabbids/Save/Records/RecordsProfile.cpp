// RecordsProfile (source): the registration of the profile save's records with the engine's reflection.
//
// profileRecordsRegister() describes, one record after another, every class of the profile stream
// (rabbids_save::Profile and all it holds: the player, its inventory and quest items, the weapons, the missions, the
// notebook, the tutorials, the resources) and the three classes of other namespaces the stream embeds (data::EnumRef,
// rabbids::CharacterIdInfos, rabbids::Entity_ChoosenSpawnData_Extended). Each block mirrors one registration function
// of the DLL (its address is the comment on top of the block): the record's registered name and, per field in
// registration order, the field's name, the hash of the name, the type word (named in Records.h: kFieldU32,
// kFieldClassVector, ...), the class hash of a nested record (kClassHash<Record>, or kClassHashNone) and the fixed
// array count. The values are the DLL's [V]; the names of the constants are ours, the hash of a class is hashName() of
// its registered name (checked for every one below).
// The world and options records, and the constructor and the reader of the records: RecordsWorld.cpp and Records.cpp.
// Spec: docs/formats/reflection.md.

#include "Rabbids/Save/Records/Records.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

namespace rabbids_save {
namespace {

// Class hashes of the records this file registers and that other fields point at ("rabbids_save::X" hashes to
// kClassHashX; the address is the DLL's registration function of the record).
constexpr u32 kClassHashItem = 0xBBBEB291;                   // rabbids_save::Item (0x101B6A40)
constexpr u32 kClassHashInventoryLayout = 0xC94A6FE0;        // rabbids_save::InventoryLayout (0x101B6850)
constexpr u32 kClassHashInventoryLayoutItem = 0xF666FD99;    // rabbids_save::InventoryLayoutItem (0x101B6960)
constexpr u32 kClassHashQuestItem = 0x3CF9DB31;              // rabbids_save::QuestItem (0x101B6D60)
constexpr u32 kClassHashQuestItemsState = 0x629142CE;        // rabbids_save::QuestItemsState (0x101B6F20)
constexpr u32 kClassHashQuestItemLost = 0x4C23AD8F;          // rabbids_save::QuestItemLost (0x101B6E10)
constexpr u32 kClassHashMacromapState = 0xB7E778EB;          // rabbids_save::MacromapState (0x101B6AF0)
constexpr u32 kClassHashPlayerInventoryState = 0x34FAA6D0;   // rabbids_save::PlayerInventoryState (0x101C4490)
constexpr u32 kClassHashPlayerDna = 0x1416FF10;              // rabbids_save::PlayerDna (0x101C4380)
constexpr u32 kClassHashPlayerState = 0xF0A0148F;            // rabbids_save::PlayerState (0x101C4590)
constexpr u32 kClassHashPlayerStats = 0xF0A01499;            // rabbids_save::PlayerStats (0x101C4820)
constexpr u32 kClassHashPlayerZombie = 0xA79FD809;           // rabbids_save::PlayerZombie (0x101C4980)
constexpr u32 kClassHashPlayer = 0x66214D0A;                 // rabbids_save::Player (0x101C4160)
constexpr u32 kClassHashPlayerXP = 0x7A08BE9E;               // rabbids_save::PlayerXP (0x101C4900)
constexpr u32 kClassHashWeaponState = 0x003606BF;            // rabbids_save::WeaponState (0x101C4C90)
constexpr u32 kClassHashWeaponProgression = 0x838152F3;      // rabbids_save::WeaponProgression (0x101C4C10)
constexpr u32 kClassHashWeaponPerkState = 0x0333801E;        // rabbids_save::WeaponPerkState (0x101C4B60)
constexpr u32 kClassHashPlayerScore = 0xF0CE03BC;            // rabbids_save::PlayerScore (0x101C4510)
constexpr u32 kClassHashShortcuts = 0x4C3B0EFF;              // rabbids_save::Shortcuts (0x101C7980)
constexpr u32 kClassHashObjective = 0x8D8786A7;              // rabbids_save::Objective (0x101C6D70)
constexpr u32 kClassHashMission = 0x098F4AF8;                // rabbids_save::Mission (0x101C6A70)
constexpr u32 kClassHashMissionProgression = 0xC84AA764;     // rabbids_save::MissionProgression (0x101C6B80)
constexpr u32 kClassHashCharacterSave = 0x42DA4D90;          // rabbids_save::CharacterSave (0x101C6740)
constexpr u32 kClassHashPlayerManagerSave = 0x884C0D62;      // rabbids_save::PlayerManagerSave (0x101C6FB0)
constexpr u32 kClassHashTutorial = 0x5B8D1F65;               // rabbids_save::Tutorial (0x101C7A00)
constexpr u32 kClassHashTutorials = 0xD0A07B57;              // rabbids_save::Tutorials (0x101C7AB0)
constexpr u32 kClassHashRessource = 0xA2E9BFA0;              // rabbids_save::Ressource (0x101C7730)
constexpr u32 kClassHashRessourceDistribution = 0x5EAB2ED1;  // rabbids_save::RessourceDistribution (0x101C7840)
constexpr u32 kClassHashScannedHUB = 0xE466E7A2;             // rabbids_save::ScannedHUB (0x101C78F0)
constexpr u32 kClassHashPageNotebook = 0x45C0219B;           // rabbids_save::PageNotebook (0x101C6F00)
constexpr u32 kClassHashNotebook = 0xE9BA6F2A;               // rabbids_save::Notebook (0x101C6C00)
constexpr u32 kClassHashPageGameManual = 0xDB771297;         // rabbids_save::PageGameManual (0x101C6E50)
constexpr u32 kClassHashGameManual = 0x570F1B04;             // rabbids_save::GameManual (0x101C6930)
constexpr u32 kClassHashDateAndTime = 0xE966502D;            // rabbids_save::DateAndTime (0x101C67C0)
constexpr u32 kClassHashCharacterIdInfos = 0xCB88DFBD;       // rabbids::CharacterIdInfos (0x1026EAE0)

// rabbids::Entity_ChoosenSpawnData_Extended (0x1026EE60)
constexpr u32 kClassHashEntityChoosenSpawnDataExtended = 0x1E566E25;

// The array count of every counter of rabbids_save::UserScore (0x101C8000).
// [I] the meaning of the two entries is not traced (the DLL only registers the count).
constexpr u32 kScoreSlots = 2;

}  // namespace

// A row of a record's fields: {name, hash of the name, type word, class hash of the nested record, fixed count}.
//
// One block per record, in the order the engine is told of them. The blocks stay in one function on purpose: cut into
// one function per record, the compiler lays the exception cleanup out differently (cleanup_tucheck.py: CHANGED), so
// the original shape is kept.
void profileRecordsRegister() {
    {
        // 0x101B6A40
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Item";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"type", reflx::hashName("type"), kFieldI32, kClassHashNone, 0},
            {"count", reflx::hashName("count"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101B67D0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::InventoryContent";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"items", reflx::hashName("items"), kFieldClassVector, kClassHashItem, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101B6850
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::InventoryLayout";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"nb_slot", reflx::hashName("nb_slot"), kFieldU32, kClassHashNone, 0},
            {"nb_holster", reflx::hashName("nb_holster"), kFieldU32, kClassHashNone, 0},
            {"items", reflx::hashName("items"), kFieldClassVector, kClassHashInventoryLayoutItem, 0},
            {"hotkeyAssignments", reflx::hashName("hotkeyAssignments"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101B6960
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::InventoryLayoutItem";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"type", reflx::hashName("type"), kFieldI32, kClassHashNone, 0},
            {"count", reflx::hashName("count"), kFieldI32, kClassHashNone, 0},
            {"countMax", reflx::hashName("countMax"), kFieldI32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101B6D60
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::QuestItem";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"type", reflx::hashName("type"), kFieldI32, kClassHashNone, 0},
            {"count", reflx::hashName("count"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101B6F20
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::QuestItemsState";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"items", reflx::hashName("items"), kFieldClassVector, kClassHashQuestItem, 0},
            {"missionItems", reflx::hashName("missionItems"), kFieldClassVector, kClassHashQuestItem, 0},
            {"lostItems", reflx::hashName("lostItems"), kFieldClassVector, kClassHashQuestItemLost, 0},
            {"backPackItem", reflx::hashName("backPackItem"), kFieldClass, kClassHashQuestItem, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101B6E10
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::QuestItemLost";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"items", reflx::hashName("items"), kFieldClassVector, kClassHashQuestItem, 0},
            {"world", reflx::hashName("world"), kFieldClass, kClassHashEnumRef, 0},
            {"position", reflx::hashName("position"), kFieldVec3, kClassHashNone, 0},
            {"id", reflx::hashName("id"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101B6AF0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::MacromapState";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"visibleLevelParts", reflx::hashName("visibleLevelParts"), kFieldU32Vector, kClassHashNone, 0},
            {"visibleShelter", reflx::hashName("visibleShelter"), kFieldU32Vector, kClassHashNone, 0},
            {"visibleSewer", reflx::hashName("visibleSewer"), kFieldU32Vector, kClassHashNone, 0},
            {"visibleLinks", reflx::hashName("visibleLinks"), kFieldU32Vector, kClassHashNone, 0},
            {"visibleNames", reflx::hashName("visibleNames"), kFieldU32Vector, kClassHashNone, 0},
            {"visiblePins", reflx::hashName("visiblePins"), kFieldU32Vector, kClassHashNone, 0},
            {"zombiePlayerLevel", reflx::hashName("zombiePlayerLevel"), kFieldU32, kClassHashNone, 0},
            {"objectiveLevel", reflx::hashName("objectiveLevel"), kFieldU32, kClassHashNone, 0},
            {"missionItemsLevel", reflx::hashName("missionItemsLevel"), kFieldU32, kClassHashNone, 0},
            {"currentShelter", reflx::hashName("currentShelter"), kFieldU32, kClassHashNone, 0},
            {"currentLevel", reflx::hashName("currentLevel"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4490
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PlayerInventoryState";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"currentItem", reflx::hashName("currentItem"), kFieldI32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4380
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PlayerDna";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"name", reflx::hashName("name"), kFieldU32, kClassHashNone, 0},
            {"profileName", reflx::hashName("profileName"), kFieldString, kClassHashNone, 0},
            {"idInfos", reflx::hashName("idInfos"), kFieldClass, kClassHashCharacterIdInfos, 0},
            {"m_SpawnData", reflx::hashName("m_SpawnData"), kFieldClass, kClassHashEntityChoosenSpawnDataExtended, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4590
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PlayerState";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"newCharacter", reflx::hashName("newCharacter"), kFieldBool, kClassHashNone, 0},
            {"character", reflx::hashName("character"), kFieldClass, kClassHashPlayerDna, 0},
            {"loadedMapId", reflx::hashName("loadedMapId"), kFieldClass, kClassHashEnumRef, 0},
            {"loadedWog", reflx::hashName("loadedWog"), kFieldObjectKey, kClassHashNone, 0},
            {"health", reflx::hashName("health"), kFieldF32, kClassHashNone, 0},
            {"kills", reflx::hashName("kills"), kFieldU32, kClassHashNone, 0},
            {"playTime", reflx::hashName("playTime"), kFieldF32, kClassHashNone, 0},
            {"inventoryLayout", reflx::hashName("inventoryLayout"), kFieldClass, kClassHashInventoryLayout, 0},
            {"inventoryState", reflx::hashName("inventoryState"), kFieldClass, kClassHashPlayerInventoryState, 0},
            {"xp", reflx::hashName("xp"), kFieldClass, kClassHashPlayerXP, 0},
            {"score", reflx::hashName("score"), kFieldClass, kClassHashPlayerScore, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4820
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PlayerStats";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"deaths", reflx::hashName("deaths"), kFieldU32, kClassHashNone, 0},
            {"combinedPlayTime", reflx::hashName("combinedPlayTime"), kFieldF32, kClassHashNone, 0},
            {"highScore", reflx::hashName("highScore"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4980
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PlayerZombie";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"world", reflx::hashName("world"), kFieldClass, kClassHashEnumRef, 0},
            {"position", reflx::hashName("position"), kFieldVec3, kClassHashNone, 0},
            {"inventory", reflx::hashName("inventory"), kFieldClass, kClassHashInventoryContent, 0},
            {"CharacterDNA", reflx::hashName("CharacterDNA"), kFieldClass, kClassHashPlayerDna, 0},
            {"ScoreWhenDead", reflx::hashName("ScoreWhenDead"), kFieldU32, kClassHashNone, 0},
            {"backpackLevel", reflx::hashName("backpackLevel"), kFieldI32, kClassHashNone, 0},
            {"m_IsInfected", reflx::hashName("m_IsInfected"), kFieldBool, kClassHashNone, 0},
            {"fakePlayerZombie", reflx::hashName("fakePlayerZombie"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4160
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Player";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"state", reflx::hashName("state"), kFieldClass, kClassHashPlayerState, 0},
            {"stats", reflx::hashName("stats"), kFieldClass, kClassHashPlayerStats, 0},
            {"questItemsState", reflx::hashName("questItemsState"), kFieldClass, kClassHashQuestItemsState, 0},
            {"weaponProgression", reflx::hashName("weaponProgression"), kFieldClass, kClassHashWeaponProgression, 0},
            {"lastZombie", reflx::hashName("lastZombie"), kFieldClass, kClassHashPlayerZombie, 0},
            {"zombifiedMapId", reflx::hashName("zombifiedMapId"), kFieldClass, kClassHashEnumRef, 0},
            {"zombifiedWog", reflx::hashName("zombifiedWog"), kFieldObjectKey, kClassHashNone, 0},
            {"macromapState", reflx::hashName("macromapState"), kFieldClass, kClassHashMacromapState, 0},
            {"DRC_Level", reflx::hashName("DRC_Level"), kFieldI32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4900
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PlayerXP";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"weaponsXP", reflx::hashName("weaponsXP"), kFieldU32Vector, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4C90
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::WeaponState";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"weaponType", reflx::hashName("weaponType"), kFieldI32, kClassHashNone, 0},
            {"known", reflx::hashName("known"), kFieldBool, kClassHashNone, 0},
            {"perks", reflx::hashName("perks"), kFieldClassVector, kClassHashWeaponPerkState, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4C10
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::WeaponProgression";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"weapons", reflx::hashName("weapons"), kFieldClassVector, kClassHashWeaponState, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4B60
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::WeaponPerkState";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"perkType", reflx::hashName("perkType"), kFieldI32, kClassHashNone, 0},
            {"active", reflx::hashName("active"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C4510
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PlayerScore";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"currentScore", reflx::hashName("currentScore"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C7030
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Profile";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"version", reflx::hashName("version"), kFieldU32, kClassHashNone, 0},
            {"gameover", reflx::hashName("gameover"), kFieldBool, kClassHashNone, 0},
            {"easyMode", reflx::hashName("easyMode"), kFieldBool, kClassHashNone, 0},
            {"survivorMode", reflx::hashName("survivorMode"), kFieldBool, kClassHashNone, 0},
            {"allowFriendZombies", reflx::hashName("allowFriendZombies"), kFieldBool, kClassHashNone, 0},
            {"player", reflx::hashName("player"), kFieldClass, kClassHashPlayer, 0},
            {"worlds", reflx::hashName("worlds"), kFieldClassVector, kClassHashWorld, 0},
            {"shortcuts", reflx::hashName("shortcuts"), kFieldClass, kClassHashShortcuts, 0},
            {"missionProgression", reflx::hashName("missionProgression"), kFieldClass, kClassHashMissionProgression, 0},
            {"playerManager", reflx::hashName("playerManager"), kFieldClass, kClassHashPlayerManagerSave, 0},
            {"tutorials", reflx::hashName("tutorials"), kFieldClass, kClassHashTutorials, 0},
            {"ressourceDistribution", reflx::hashName("ressourceDistribution"), kFieldClass,
             kClassHashRessourceDistribution, 0},
            {"HUBStatus", reflx::hashName("HUBStatus"), kFieldClass, kClassHashScannedHUB, 0},
            {"gamemanual", reflx::hashName("gamemanual"), kFieldClass, kClassHashGameManual, 0},
            {"notebook", reflx::hashName("notebook"), kFieldClass, kClassHashNotebook, 0},
            {"achievements", reflx::hashName("achievements"), kFieldU32, kClassHashNone, 0},
            {"reserved1", reflx::hashName("reserved1"), kFieldU32, kClassHashNone, 0},
            {"reserved2", reflx::hashName("reserved2"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C7980
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Shortcuts";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"unlockedShortcuts", reflx::hashName("unlockedShortcuts"), kFieldI32Vector, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C6D70
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Objective";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"objectiveId", reflx::hashName("objectiveId"), kFieldClass, kClassHashEnumRef, 0},
            {"active", reflx::hashName("active"), kFieldBool, kClassHashNone, 0},
            {"validated", reflx::hashName("validated"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C6A70
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Mission";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"missionId", reflx::hashName("missionId"), kFieldClass, kClassHashEnumRef, 0},
            {"active", reflx::hashName("active"), kFieldBool, kClassHashNone, 0},
            {"validated", reflx::hashName("validated"), kFieldBool, kClassHashNone, 0},
            {"objectives", reflx::hashName("objectives"), kFieldClassVector, kClassHashObjective, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C6B80
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::MissionProgression";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"missions", reflx::hashName("missions"), kFieldClassVector, kClassHashMission, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C7450
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::ProfileInfo";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"version", reflx::hashName("version"), kFieldU32, kClassHashNone, 0},
            {"gameover", reflx::hashName("gameover"), kFieldBool, kClassHashNone, 0},
            {"dead", reflx::hashName("dead"), kFieldBool, kClassHashNone, 0},
            {"easyMode", reflx::hashName("easyMode"), kFieldBool, kClassHashNone, 0},
            {"survivorMode", reflx::hashName("survivorMode"), kFieldBool, kClassHashNone, 0},
            {"playTime", reflx::hashName("playTime"), kFieldF32, kClassHashNone, 0},
            {"score", reflx::hashName("score"), kFieldU32, kClassHashNone, 0},
            {"dateAndTime", reflx::hashName("dateAndTime"), kFieldClass, kClassHashDateAndTime, 0},
            {"deaths", reflx::hashName("deaths"), kFieldU32, kClassHashNone, 0},
            {"head", reflx::hashName("head"), kFieldU32, kClassHashNone, 0},
            {"visitedLevelParts", reflx::hashName("visitedLevelParts"), kFieldU32, kClassHashNone, 0},
            {"reserved1", reflx::hashName("reserved1"), kFieldU32, kClassHashNone, 0},
            {"reserved2", reflx::hashName("reserved2"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C6740
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::CharacterSave";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"seen", reflx::hashName("seen"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C6FB0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PlayerManagerSave";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"characters", reflx::hashName("characters"), kFieldClassVector, kClassHashCharacterSave, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C7A00
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Tutorial";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"tutorialId", reflx::hashName("tutorialId"), kFieldClass, kClassHashEnumRef, 0},
            {"count", reflx::hashName("count"), kFieldU8, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C7AB0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Tutorials";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"content", reflx::hashName("content"), kFieldClassVector, kClassHashTutorial, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C7730
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Ressource";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"qty", reflx::hashName("qty"), kFieldU32, kClassHashNone, 0},
            {"ressourceType", reflx::hashName("ressourceType"), kFieldU32, kClassHashNone, 0},
            {"mapId", reflx::hashName("mapId"), kFieldU32, kClassHashNone, 0},
            {"areaId", reflx::hashName("areaId"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C7840
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::RessourceDistribution";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"ressourceDistribution", reflx::hashName("ressourceDistribution"), kFieldClassVector, kClassHashRessource,
             0},
            {"deeLettersUnlocked", reflx::hashName("deeLettersUnlocked"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C78F0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::ScannedHUB";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"scannedHub", reflx::hashName("scannedHub"), kFieldI32Vector, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C6F00
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PageNotebook";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"m_PageId", reflx::hashName("m_PageId"), kFieldClass, kClassHashEnumRef, 0},
            {"m_Pageacquired", reflx::hashName("m_Pageacquired"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C6C00
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::Notebook";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"m_letterDeeList", reflx::hashName("m_letterDeeList"), kFieldClassVector, kClassHashPageNotebook, 0},
            {"m_newspapersList", reflx::hashName("m_newspapersList"), kFieldClassVector, kClassHashPageNotebook, 0},
            {"m_queenLettersList", reflx::hashName("m_queenLettersList"), kFieldClassVector, kClassHashPageNotebook, 0},
            {"m_prophecyNotesList", reflx::hashName("m_prophecyNotesList"), kFieldClassVector, kClassHashPageNotebook,
             0},
            {"m_survivorNotesList", reflx::hashName("m_survivorNotesList"), kFieldClassVector, kClassHashPageNotebook,
             0},
            {"m_variousItemsList", reflx::hashName("m_variousItemsList"), kFieldClassVector, kClassHashPageNotebook, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C6E50
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::PageGameManual";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"m_PageId", reflx::hashName("m_PageId"), kFieldClass, kClassHashEnumRef, 0},
            {"m_Pageacquired", reflx::hashName("m_Pageacquired"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C6930
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::GameManual";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"m_controlList", reflx::hashName("m_controlList"), kFieldClassVector, kClassHashPageGameManual, 0},
            {"m_survivalRulesList", reflx::hashName("m_survivalRulesList"), kFieldClassVector, kClassHashPageGameManual,
             0},
            {"m_prepperPadList", reflx::hashName("m_prepperPadList"), kFieldClassVector, kClassHashPageGameManual, 0},
            {"m_backpackList", reflx::hashName("m_backpackList"), kFieldClassVector, kClassHashPageGameManual, 0},
            {"m_safehouseList", reflx::hashName("m_safehouseList"), kFieldClassVector, kClassHashPageGameManual, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C67C0
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::DateAndTime";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"year", reflx::hashName("year"), kFieldU32, kClassHashNone, 0},
            {"month", reflx::hashName("month"), kFieldU32, kClassHashNone, 0},
            {"day", reflx::hashName("day"), kFieldU32, kClassHashNone, 0},
            {"hour", reflx::hashName("hour"), kFieldU32, kClassHashNone, 0},
            {"min", reflx::hashName("min"), kFieldU32, kClassHashNone, 0},
            {"sec", reflx::hashName("sec"), kFieldU32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x101C8000
        reflx::RecordDescriptor record;
        record.name = "rabbids_save::UserScore";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"m_name", reflx::hashName("m_name"), kFieldString, kClassHashNone, 0},
            {"m_winTvAssault", reflx::hashName("m_winTvAssault"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_loseTvAssault", reflx::hashName("m_loseTvAssault"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_TotalTvPointsAssault", reflx::hashName("m_TotalTvPointsAssault"), kFieldU32Array, kClassHashNone,
             kScoreSlots},
            {"m_winDrcAssault", reflx::hashName("m_winDrcAssault"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_loseDrcAssault", reflx::hashName("m_loseDrcAssault"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_TotalDrcPointsAssault", reflx::hashName("m_TotalDrcPointsAssault"), kFieldU32Array, kClassHashNone,
             kScoreSlots},
            {"m_winAssault", reflx::hashName("m_winAssault"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_loseAssault", reflx::hashName("m_loseAssault"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_TotalPointsAssault", reflx::hashName("m_TotalPointsAssault"), kFieldU32Array, kClassHashNone,
             kScoreSlots},
            {"m_winTvDomination", reflx::hashName("m_winTvDomination"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_loseTvDomination", reflx::hashName("m_loseTvDomination"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_TotalTvPointsDomination", reflx::hashName("m_TotalTvPointsDomination"), kFieldU32Array, kClassHashNone,
             kScoreSlots},
            {"m_winDrcDomination", reflx::hashName("m_winDrcDomination"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_loseDrcDomination", reflx::hashName("m_loseDrcDomination"), kFieldU32Array, kClassHashNone,
             kScoreSlots},
            {"m_TotalDrcPointsDomination", reflx::hashName("m_TotalDrcPointsDomination"), kFieldU32Array,
             kClassHashNone, kScoreSlots},
            {"m_winDomination", reflx::hashName("m_winDomination"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_loseDomination", reflx::hashName("m_loseDomination"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_TotalPointsDomination", reflx::hashName("m_TotalPointsDomination"), kFieldU32Array, kClassHashNone,
             kScoreSlots},
            {"m_infectedKilled", reflx::hashName("m_infectedKilled"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_MatchesPlayedDeathMatch", reflx::hashName("m_MatchesPlayedDeathMatch"), kFieldU32Array, kClassHashNone,
             kScoreSlots},
            {"m_score", reflx::hashName("m_score"), kFieldU32Array, kClassHashNone, kScoreSlots},
            {"m_MatchesPlayedSurvival", reflx::hashName("m_MatchesPlayedSurvival"), kFieldU32Array, kClassHashNone,
             kScoreSlots},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x102FE2B0
        reflx::RecordDescriptor record;
        record.name = "data::EnumRef";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"m_value", reflx::hashName("m_value"), kFieldI32, kClassHashNone, 0},
            {"m_enumKey", reflx::hashName("m_enumKey"), kFieldObjectKey, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x1026EAE0
        reflx::RecordDescriptor record;
        record.name = "rabbids::CharacterIdInfos";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"m_FirstName", reflx::hashName("m_FirstName"), kFieldU32, kClassHashNone, 0},
            {"m_LastName", reflx::hashName("m_LastName"), kFieldU32, kClassHashNone, 0},
            {"m_Job", reflx::hashName("m_Job"), kFieldU32, kClassHashNone, 0},
            {"m_Age", reflx::hashName("m_Age"), kFieldU32, kClassHashNone, 0},
            {"m_IsWoman", reflx::hashName("m_IsWoman"), kFieldBool, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }

    {
        // 0x1026EE60
        reflx::RecordDescriptor record;
        record.name = "rabbids::Entity_ChoosenSpawnData_Extended";
        record.hash = reflx::hashName(record.name);
        record.construct = &recordConstruct;
        record.fields = {
            {"m_Family", reflx::hashName("m_Family"), kFieldClass, kClassHashEnumRef, 0},
            {"m_Template", reflx::hashName("m_Template"), kFieldClass, kClassHashEnumRef, 0},
            {"m_ShapeIdx", reflx::hashName("m_ShapeIdx"), kFieldI32, kClassHashNone, 0},
            {"m_HeadId", reflx::hashName("m_HeadId"), kFieldClass, kClassHashEnumRef, 0},
            {"m_SkinSet", reflx::hashName("m_SkinSet"), kFieldClass, kClassHashEnumRef, 0},
            {"m_SkinColor", reflx::hashName("m_SkinColor"), kFieldClass, kClassHashEnumRef, 0},
            {"m_UpBodyMat", reflx::hashName("m_UpBodyMat"), kFieldClass, kClassHashEnumRef, 0},
            {"m_UpBodyColor", reflx::hashName("m_UpBodyColor"), kFieldClass, kClassHashEnumRef, 0},
            {"m_LowBodyMat", reflx::hashName("m_LowBodyMat"), kFieldClass, kClassHashEnumRef, 0},
            {"m_LowBodyColor", reflx::hashName("m_LowBodyColor"), kFieldClass, kClassHashEnumRef, 0},
            {"m_AccessoryIdx", reflx::hashName("m_AccessoryIdx"), kFieldI32, kClassHashNone, 0},
            {"m_bHasHat", reflx::hashName("m_bHasHat"), kFieldBool, kClassHashNone, 0},
            {"m_BankSoundIndex", reflx::hashName("m_BankSoundIndex"), kFieldI32, kClassHashNone, 0},
        };
        Rabbids::g_reflx_ClassRegistratorInterface->recordRegister(record);
    }
}

}  // namespace rabbids_save
