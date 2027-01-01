#include <algorithm>
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Coop/CoopLink.h"

#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Gear/Logging/Log.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Puppet/Outfits/EnumManagers.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"

// PlayerManager (source): the game's player manager, the Mng_Player model (class rabbids::PlayerManager, DLL
// registration 0x102DE340): its construction from the model's data, the survivor's identity (the name database, the
// DNA's texts), the player's actor and camera made and placed at the spawn, the keyboard and mouse read as actions, and
// the controller's input for the frame. The same file holds `Player`, one of the manager's four player slots: its
// weapon experience, its camera slots and the GamePad flags the views manager lays out from, and the Prepper pad's
// level. The rest of the manager is in PlayerManagerInput.cpp, PlayerManagerLists.cpp and PlayerManagerMiniMap.cpp;
// docs/player.md (Camera, The views, PC controls), docs/gameplay/inventory.md 13.
// Was: player_manager.cpp, player_cameras.cpp, player_drc_level.cpp.

namespace Rabbids {

namespace {

// The keyboard table and the key reads (DLL 0x10355000, read by 0x10001710, 0x10001840, 0x10001960)
constexpr i32 kKeySlotCount = 128;   // the table's slots (m_PadMapping_KeyboardMouse has 128 rows)
constexpr i32 kKeyTab = 9;           // DAT_10355078: Tab, which does not count as changed with a Shift held
constexpr i32 kKeyLeftShift = 160;   // DAT_10355080
constexpr i32 kKeyRightShift = 161;  // DAT_10355084

// The action ids beyond the gameplay's (below action::kCount): the menus' group 1 (0x100..0x120, 0x10007220) and the
// keyboard's group 2 (0x200..0x220), each a range of kGroupActionCount actions (PlayerManager::kMenuActionBase,
// kGroup2ActionBase and kGroupActionCount, PlayerManager.h), and the menu stick's four keys (0x10004EA0)
constexpr u32 kMenuStickUpAction = 0x111;
constexpr u32 kMenuStickDownAction = 0x112;
constexpr u32 kMenuStickLeftAction = 0x113;
constexpr u32 kMenuStickRightAction = 0x114;

// The action sets and their masks (0x1000A7B0, 0x101997A0): an action's id is the group in its bits above the low
// byte and its index in the low byte, whose bit is looked up in two 32-bit words
constexpr u32 kActionGroupBits = 0xFFFFFF00u;  // the id's bits above its low byte (zero: group 0)
constexpr u32 kActionIndexMask = 0xFFu;        // the id's low byte
constexpr i32 kHighestActionBit = 31;          // the search for the group's highest set bit starts here
constexpr i32 kGroupBitBias = 7;               // group = highest set bit - 7 (0x100 is bit 8: group 1)
constexpr i32 kLastActionSet = 3;              // the sets 0..3
constexpr u32 kBitsPerMaskWord = 32;           // an action index below 32 is in word 0, below 64 in word 1
constexpr u32 kBitIndexMask = 31u;

// Distance when no player is found: FLT_MAX (0x102DB110)
constexpr f32 kNoPlayerDistance = 3.402822e+38f;

// The reveal's blink "at its end" after init: 99.0 (+0x1198, 0x102DD2B0)
constexpr f32 kRevealTimeIdle = 99.0f;

// The save's loading mode in which the placed player model exists, single-player (0x102DD1E0)
constexpr i32 kLoadedModeSinglePlayer = 3;

// The name database's template ids by gender (0x102DA4C0, 0x1026E3A0): 1 and 3 male, 2 and 4 female [I: only the
// parity is traced; 1 is the casual man (Casual_First_H_M_Reg_Test), 2 the casual woman]
constexpr i32 kMaleTemplate = 1;
constexpr i32 kFemaleTemplate = 2;
constexpr i32 kMaleTemplateAlt = 3;
constexpr i32 kFemaleTemplateAlt = 4;

// CharacterIdInfos' age class "old" (m_Age, 0x102DA4C0): the old age range instead of the young one
constexpr i32 kAgeClassOld = 1;

// The picks of a name database row's spawn data (Survivor::spawn: family, template, shape, head, skin set / colour,
// materials / colours, voice; 0x1026E3A0) and the number of voices
constexpr size_t kSpawnTemplate = 1;
constexpr size_t kSpawnShape = 2;
constexpr size_t kSpawnVoice = 10;
constexpr u32 kVoiceCount = 3;

// The menus' text ids of the survivor's sex (0x102DA680) [I: named by use; the ids' texts are the localisation's]
constexpr i32 kSexTextMan = 5;
constexpr i32 kSexTextWoman = 6;

// The outfit kinds of puppetTemplate (0x102DB3C0): the family's offset and the first survivor's fallback templates
constexpr i32 kPuppetKindFirstPerson = 1;
constexpr i32 kPuppetKindThirdPerson = 2;

// The modifier types the new-character preview copies from the template to the placed survivor (0x102D9470, vt+0xAC)
constexpr i32 kModifierSkeleton = 6;
constexpr i32 kModifierTable = 7;
constexpr i32 kModifierShapeManager = 0x45;
constexpr i32 kModifierSoundKit = 0x16;

// Body parts of the cinematic survivor's Shape_Manager (0x1027B7F0): the backpack (0x102DCDC0), and the part the
// preview hides (0x1027B7F0(1, 0)) [I: not named by the DLL]
constexpr u32 kBodyPartBackpack = 8;
constexpr u32 kBodyPartHiddenInPreview = 1;

// The first survivor's shape in the spawn data of a game without a save (docs/player.md, The arms; the M01a save's)
constexpr i32 kDefaultSurvivorShape = 18;

// The two puppet contexts of the actor (the first- and the third-person's, 0x1025C270)
constexpr i32 kPuppetContextCount = 2;

// The game player's weapon handling (0x1019AB40, 0x1019AC20): the six categories 0..5, the levels 0..4
constexpr u32 kLastWeaponCategory = u32(Player::kWeaponCategoryCount) - 1;
constexpr u32 kLastWeaponLevel = 4;

// The quest items' Prepper pad (0x10211820, 0x102AA510): the item type whose count is the pad's level
constexpr i32 kQuestItemPrepperPad = 0x208;

i32 execGetPlayerObject(ai::Model* model, const reflx::MethodParams* params) {
    // 0x102D7470 -> 0x102DF010 -> 0x102DB1E0 -> 0x1019A080:
    // a valid active player slot's actor object, returned via OBJ_ObjRefGet.
    auto* manager = dynamic_cast<PlayerManager*>(model);
    if (!manager) return 0;
    const auto stock = methodStock(params);
    const u32 index = !stock.empty() ? stockWord(stock, 0) : 0;
    const Player* player = manager->player(index);
    OBJ* actor = player && player->actor ? player->actor->object : nullptr;

    if (!actor) return 0;

    // [I, T108] PC returns OBJRef* into the 32-bit SCR stack. This 64-bit
    // host returns the live object's serial; SCR_ObjRefResolve turns it into a
    // world-local object token after checking the object's lifetime.
    return i32(actor->debugSerialGet());
}

i32 execUnlockUplayEndGame(ai::Model*, const reflx::MethodParams*) {
    // 0x1002DF20 -> 0x101CB1F0, which on PC is `mov eax, 1; ret 4`: the ending's two cues change
    // nothing (no award, profile or flow write); only the trigger's run answers 1, not -2.
    return 1;
}

reflx::Method g_scrMethods[] = {
    {"Exec_GetPlayerObject", 0, 0, &execGetPlayerObject},
    {"Exec_UnlockUplayEndGame", 0, 0, &execUnlockUplayEndGame},  // registration 0x102DE340
};

// The keyboard table's slots as Windows virtual keys (DLL 0x10355000, read by 0x10001710);
// negative entries are mouse button masks (slots 106 / 107, MWUp / MWDn, the wheel's 8 / 16), 0
// unused (slot 102, bound to Look, is the mouse's movement). Code, not data: the bindings per slot are Mng_Player's.
// Sixteen slots to a row, slot 0 first.
constexpr i32 kSlotKeys[kKeySlotCount] = {
    27,  112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 38,  40,  37,  //
    39,  42,  145, 19,  64,  15,  61,  8,   45,  36,  34,  33,  46,  35,  9,   20,  //
    160, 161, 162, 163, 164, 165, 49,  50,  51,  52,  53,  54,  55,  56,  57,  48,  //
    65,  66,  67,  68,  69,  70,  71,  72,  73,  74,  75,  76,  77,  78,  79,  80,  //
    81,  82,  83,  84,  85,  86,  87,  88,  89,  90,  28,  29,  58,  26,  60,  62,  //
    63,  16,  32,  97,  98,  99,  100, 101, 102, 103, 104, 105, 96,  109, 107, 110, //
    111, 144, 106, 14,  116, 13,  0,   -1,  -4,  -2,  -8,  -16, 0,   0,   0,   0,   //
    0,   0,   0,   0,   0,   0,   146, 151, 148, 0,   0,   0,   0,   0,   0,   0,   //
};

// The first survivor's first- and third-person bodies, the templates without a save's spawn data
// or a characters manager (the outfit managers' pick, 0x102BD420, otherwise)
constexpr const char* kCasualMan = "Casual_First_H_M_Reg_Test.obj";
constexpr const char* kCasualManThird = "Casual_Third_H_M_Reg_TEST.obj";

PlayerManager* g_instance = nullptr;

}  // namespace

void PlayerManager::methodsRegister() { Rabbids::methodsRegister(kClassName, g_scrMethods); }

void Player::dnaSet(const reflx::View& source) {
    const reflx::Node* dna = source.rawNode();
    characterDna = dna ? *dna : reflx::Node{};
}

PlayerManager::PlayerManager(const reflx::View& mng) {
    // 0x102D75F0: DAT_103952F4
    g_instance = this;

    Tuning tuning(mng, kClassName);
    forceUseNetworkPlayer_ = mng.boolField("m_ForceUseNetworkPlayer").value_or(false);  // +0x44
    m_KeyPlayableModelObject = tuning.readUint("m_KeyPlayableModelObject");                     // PC_Actor.obj
    cameraModel_ = tuning.readUint("m_KeyCameraModelObject");                                   // CineCAM_mesh.obj
    m_KeyRebirthCinePlayerModel = tuning.readKey("m_KeyRebirthCinePlayerModel");
    m_YoungAgeMin = tuning.readInt("m_YoungAgeMin");
    youngAgeMax_ = tuning.readInt("m_YoungAgeMax");
    oldAgeMin_ = tuning.readInt("m_OldAgeMin");
    oldAgeMax_ = tuning.readInt("m_OldAgeMax");
    m_Uplay_ScoreToBite = tuning.readUint("m_Uplay_ScoreToBite");          // registration 0x102DEA2C
    m_LoadingSoundBank = tuning.readKey("m_LoadingSoundBank");          // +0x1018: SND_Menu_Music_Loading.obj
    m_LocalizationMenuBank = tuning.readKey("m_LocalizationMenuBank");  // +0x1000: the menus' texts' owner

    for (size_t i = 0, n = mng.arraySize("m_ItemDiscoveryDialogs"); i < n; i++) {
        const reflx::View row = mng.element("m_ItemDiscoveryDialogs", i);  // +0x1008, 8 bytes a row
        ItemDiscoveryDialog dialog;
        dialog.itemType = row.i32Field("m_ItemType").value_or(0);
        dialog.txdRank = row.i32Field("m_TxdRank").value_or(0);
        m_ItemDiscoveryDialogs.push_back(dialog);
    }

    m_crvMiniMapRevealBlink = tuning.readKey("m_crvMiniMapRevealBlink");  // +0xFF8: MiniMapRevealBlink.crv

    for (size_t i = 0, n = mng.arraySize("m_WogList"); i < n; i++) {
        const reflx::View wog = mng.element("m_WogList", i);
        wogList_.push_back({enumValue(wog, "m_Family"), wog.keyField("m_WogKey").value_or(0)});
    }

    for (size_t i = 0, n = mng.arraySize("m_NameDatabase"); i < n; i++) {
        const reflx::View entry = mng.element("m_NameDatabase", i);
        m_NameDatabase.push_back({entry.structField("m_SpawnData"), entry.boolField("m_CanBeReUsed").value_or(false),
                                  entry.boolField("m_HasBeenUsed").value_or(false), false,
                                  entry.stringField("m_cJob").value_or(""),
                                  entry.boolField("m_HasBeenUsed").value_or(false)});
        // The shipped first three alternate M/F/M; later entries' gender is selected by the
        // data's template table (1 or 3 male, 2 or 4 female) in survivorNext.
    }

    // 0x102DA810 indexes these three packed UTF-16 tables for the survivor's
    // display name when CharacterIdInfos has no explicit profile name.
    auto names = [&](const char* field, std::vector<std::string>& out) {
        for (size_t i = 0, n = mng.arraySize(field); i < n; ++i) {
            out.push_back(mng.stringElement(field, i).value_or(""));
        }
    };

    names("m_cFemaleFirstNameTab", femaleNames_);
    names("m_cMaleFirstNameTab", maleNames_);
    names("m_cLastNameTab", lastNames_);

    // The keyboard and mouse table: per key slot, the actions it drives (0x102DDC30)
    const size_t slots = mng.arraySize("m_PadMapping_KeyboardMouse");
    bindings_.resize(slots);
    for (size_t slotIndex = 0; slotIndex < slots; slotIndex++) {
        const reflx::View binding = mng.element("m_PadMapping_KeyboardMouse", slotIndex);
        for (size_t i = 0, n = binding.arraySize("m_BindedActions"); i < n; i++) {
            if (auto boundAction = binding.keyElement("m_BindedActions", i))
                bindings_[slotIndex].push_back(*boundAction);
        }
    }

    if (slots != kKeySlotCount) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9008,
                       "rabbids::PlayerManager: %zu keyboard slots, expected 128", slots);
    }

    // The pads' tables: per button group, its actions (the HUD's icons, 0x1012F200)
    auto pad = [&](const char* name, std::vector<std::vector<u32>>& out) {
        out.resize(mng.arraySize(name));
        for (size_t group = 0; group < out.size(); group++) {
            const reflx::View binding = mng.element(name, group);
            for (size_t i = 0, n = binding.arraySize("m_BindedActions"); i < n; i++) {
                if (auto boundAction = binding.keyElement("m_BindedActions", i)) out[group].push_back(*boundAction);
            }
        }
    };

    pad("m_PadMapping_Xbox360Pad", padXbox360_);
    pad("m_PadMapping_WiiUPaddle", padWiiUPaddle_);
    pad("m_PadMapping_WiiUDRC", padWiiUDRC_);
    pad("m_PadMapping_WiiUMoteWithNunchuck", padWiiUMote_);
}

PlayerManager::~PlayerManager() {
    if (g_instance == this) g_instance = nullptr;

    // [I] Its actor no longer tells it of its destruction (the worlds' swap can leave two managers,
    // docs/deviations.md T220)
    if (actor_) actor_->setManager(nullptr);
    for (SonarActor* sonarActor : sonarActors_) sonarActor->listedIn = nullptr;
}

void PlayerManager::init() {
    // vt+0x14 (0x102DD2B0). Run at the modifier's init and again at every WOR_Reinit (AiNative/AiNativeModifier.cpp).
    // Of its work: the sound helper (+0x11A4) on m_LoadingSoundBank's object (+0x1018, 0x10039B30),
    // which the camera's death flag plays from (0x10191E10)
    loadingSounds_.init(g_ai_EngineInterface->objectGet(m_LoadingSoundBank));

    // The lists the world's objects register in are emptied (their counts set to 0; the objects
    // register again from their own starts, which a reinit re-arms). The elements are not told: a
    // door keeps its flag 0x20 ("listed", 0x10152090), which no reset or init clears
    // (0x10157F80, 0x101574C0), so after a reinit no door is in the list again (docs/known-bugs.md)
    floors_.clear();       // +0x1170 count, the 0x14-byte rows destroyed (0x102DD170)
    objectives_.clear();   // +0x112C (0x101E1310)
    dangers_.clear();      // +0x113C (0x10293B30)
    doors_.clear();        // +0x111C
    for (SonarActor* sonarActor : sonarActors_) sonarActor->listedIn = nullptr;
    sonarActors_.clear();  // +0x115C

    // (+0x1164, +0x1170's neighbour, set to 0: nothing here is that word)
    //
    // The minimap's floor events are due (+0x1194 := 1) and the reveal's blink is at its end
    // (+0x1198 := 99.0, +0x119C := 0: not waiting, not blinking)
    floorsChanged_ = true;
    revealTime_ = kRevealTimeIdle;
    revealWaiting_ = false;
    revealBlinking_ = false;
    //
    // The rest, traced 2026-11-12 and with no effect here: 0x102DB9C0 keeps references to the objects
    // of the manager's keys (+0x9C, +0x34, +0x38, +0x40, +0x3C into +0x1024..+0x1048) once each is
    // loaded, which the lookups by key do on demand here; +0x10BC and +0x10C0 are the
    // PlayableActor and the second class (0x820B6D9E) found in the objects of the keys at +0x103C
    // and +0x102C (0x10140FB0, 0x102D73A0), which the player's copy (below) finds the same way;
    // 0x101BE360 and 0x101BE750 copy the universe's per-survivor 'used' bytes (the universe
    // +0xA4 + 0xD70 list) into the name database (+0xDD of each row) and four option bytes into
    // +0x104C..+0x104F (the online part), which the save's 'used' list passed to survivorNext
    // and the unmirrored online part stand in for
}

void PlayerManager::start() {
    // 0x102DD1E0
    Universe* universe = Universe::instance();
    if (!universe || universe->loading().loadedMode() != kLoadedModeSinglePlayer) return;
    SaveManager& saves = universe->saves();
    saves.coopSurvivorMake();  // ours: a co-op guest's new survivor, if the session's kit step did not pick it
    saves.coopLoadoutMake();  // ... and its gear

    // 0x102DD1E0 calls 0x102D9470 whenever the placed model is loaded in
    // single-player, independently of the new-character flag. That flag only
    // controls the following name/DNA save. In particular the first survivor
    // needs the cinematic body even though the default profile has it clear.
    const GameFlow* flow = GameFlow::instance();
    OBJ* cinePlayer = cinePlayerObject();

    // The host's early createPlayer path can prepare this same placed object before
    // WOR_Reinit. Reinit resets its Shape_Manager, so the pointer alone cannot
    // say whether 0x102D9470's preview still exists [I, T120].
    Shape_Manager* cineShape = cinePlayer ? instanceOf<Shape_Manager>(cinePlayer) : nullptr;
    if (cinePlayer && (cinePlayer != preparedCinePlayer_ || !cineShape || !cineShape->puppetAssigned()) &&
        (!flow || !(flow->flags() & GameFlow::kFlagMultiplayer))) {
        cinePreview(cinePlayer, saves);
    }

    newCharacterSettle(saves);

    // Ours (co-op, coop.md 12.43): an actor made before the session's survivor was settled (the host's early createPlayer) takes the
    // settled one's family, template and look while it has no puppet yet, so its arms and the body the others see are the same survivor
    if (CoopLink::active() && actor_ && !actor_->puppet())
        actor_->survivorAppearanceSet(saves.family(), saves.kind(), survivorSpawnData());
}

void PlayerManager::newCharacterSettle(SaveManager& saves) {
    if (saves.newCharacter()) {
        // 0x101BD1A0: the new survivor's identity (0x102DA4C0, after the preview's picks), then
        // 0x101BFCC0: the name index, the identity, the spawn data, newCharacter cleared
        const reflx::View dna = saves.characterDna();
        const reflx::View ids = dna.structField("idInfos");
        Identity identity;

        identity.woman = ids.boolField("m_IsWoman").value_or(false);
        identity = survivorIdentityDraw(saves.survivorIndex(), enumValue(dna.structField("m_SpawnData"), "m_Template"),
                                        identity);

        identity.job = saves.coopInitialJob(identity.job);
        saves.newCharacterIdentitySet(identity.firstName, identity.lastName, identity.job, identity.age,
                                      identity.woman);
        saves.newCharacterClear();
    }
}

PlayerManager::Identity PlayerManager::survivorIdentityDraw(u32 index, i32 templateId, Identity identity) const {
    // 0x102DA4C0
    if (templateId == kMaleTemplate || templateId == kMaleTemplateAlt) {
        identity.woman = false;
    } else if (templateId == kFemaleTemplate || templateId == kFemaleTemplateAlt) {
        identity.woman = true;
    }

    // (a table's size 0 would divide by zero in the DLL; the shipped tables hold 100 names each)
    auto draw = [](size_t size) -> i32 {
        const u32 value = g_zd_Random.step();
        return size ? i32(value % u32(size)) : 0;
    };

    identity.firstName = draw((identity.woman ? femaleNames_ : maleNames_).size());
    identity.lastName = draw(lastNames_.size());

    const reflx::View tables = index < m_NameDatabase.size() ? m_NameDatabase[index].spawn : reflx::View{};
    size_t jobs = tables.arraySize("m_cJobTabIdInTxd");
    if (!jobs) jobs = tables.arraySize("m_cJobTab");
    if (jobs) identity.job = draw(jobs);

    const bool old = tables.i32Field("m_Age").value_or(0) == kAgeClassOld;
    const i32 ageMin = old ? oldAgeMin_ : m_YoungAgeMin;
    const i32 ageMax = old ? oldAgeMax_ : youngAgeMax_;
    const u32 randomStep = g_zd_Random.step();
    const i32 range = ageMax - ageMin < 0 ? ageMin - ageMax : ageMax - ageMin;

    identity.age = (range ? i32(randomStep % u32(range)) : 0) + ageMin;
    return identity;
}

std::string PlayerManager::survivorAge(const reflx::View& dna) {
    // 0x102DA650
    return std::to_string(dna.structField("idInfos").i32Field("m_Age").value_or(0));
}

std::string PlayerManager::survivorJob(const reflx::View& dna) const {
    // 0x102DA720
    return survivorJob(dna.u32Field("name").value_or(0), dna.structField("idInfos").u32Field("m_Job").value_or(0));
}

std::vector<PlayerManager::Profession> PlayerManager::professions(bool woman) const {
    std::vector<Profession> choices;
    for (size_t i = 0; i < m_NameDatabase.size(); ++i) {
        const auto& spawn = m_NameDatabase[i].spawn;
        for (size_t t = 0; t < spawn.arraySize("m_TemplateTab"); ++t) {
            const auto entry = spawn.element("m_TemplateTab", t);
            const i32 model = entry.valid() ? entry.i32Field("m_value").value_or(0)
                                            : i32(spawn.keyElement("m_TemplateTab", t).value_or(0));
            if (woman ? model != kFemaleTemplate && model != kFemaleTemplateAlt
                      : model != kMaleTemplate && model != kMaleTemplateAlt) continue;
            size_t jobs = spawn.arraySize("m_cJobTabIdInTxd");
            if (!jobs) jobs = std::max<size_t>(1, spawn.arraySize("m_cJobTab"));
            for (size_t j = 0; j < jobs; ++j) {
                const auto label = survivorJob(u32(i), u32(j));
                if (label.empty()) continue;
                choices.push_back({i32(i), model, i32(j), label});
            }
        }
    }
    std::stable_sort(choices.begin(), choices.end(),
                     [](const Profession& a, const Profession& b) { return a.label < b.label; });
    choices.erase(std::unique(choices.begin(), choices.end(),
                              [](const Profession& a, const Profession& b) { return a.label == b.label; }),
                  choices.end());
    return choices;
}

std::string PlayerManager::survivorJob(u32 index, u32 job) const {
    if (index >= m_NameDatabase.size()) return "Unknown";
    const NameEntry& entry = m_NameDatabase[index];
    if (job < entry.spawn.arraySize("m_cJobTabIdInTxd")) {
        const i32 id = i32(entry.spawn.keyElement("m_cJobTabIdInTxd", job).value_or(0));
        return StringStruct::textOf(object, 1, id, 0);  // 0x10006150 / 0x10010D10 on +0x1C
    }

    if (job < entry.spawn.arraySize("m_cJobTab")) return entry.spawn.stringElement("m_cJobTab", job).value_or("");
    return entry.job;
}

std::string PlayerManager::survivorSex(const reflx::View& dna) const {
    // 0x102DA680
    const bool woman = dna.structField("idInfos").boolField("m_IsWoman").value_or(false);
    return StringStruct::textOf(object, 1, woman ? kSexTextWoman : kSexTextMan, 0);  // 0x10006150 / 0x10010D10 on +0x1C
}

OBJ* PlayerManager::cinePlayerObject() const {
    // +0x1024 (m_KeyRebirthCinePlayerModel): the placed CinePj_Survivor.obj of _kit_PC_character
    return m_KeyRebirthCinePlayerModel ? g_ai_EngineInterface->levelObjectGet(m_KeyRebirthCinePlayerModel) : nullptr;
}

void PlayerManager::cinePreview(OBJ* cinePlayer, SaveManager& saves) {
    // 0x102D9470. The name database entry's +0xE4 key (a third-person object of its own) is 0 in
    // all 29 shipped entries, so the template is always the outfit manager's (0x102BD420(family + 2,
    // template, shape)).
    OBJ* model = puppetTemplate(kPuppetKindThirdPerson, saves.family(), saves.kind());
    if (!model) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // [I, T102] The modifiers are copied from a duplicate of the template, which is then
    // destroyed; the DLL copies them from the template itself.
    OBJ* preview = ai.OBJ_Duplicate(model);
    if (!preview) return;

    // vt+0xAC: the copies a previous preview inserted go first, then the skeleton, the table and
    // the Shape_Manager at 0, 1 and 2 (vt+0xA0)
    cinePlayer->mdfCopiesRemove();
    cinePlayer->mdfCopy(preview, kModifierSkeleton, 0, 0);
    cinePlayer->mdfCopy(preview, kModifierTable, 0, 1);
    cinePlayer->mdfCopy(preview, kModifierShapeManager, 0, 2);

    // The survivor's voice: the characters manager's sound bank object's (0x102BCE30: its +0xF4's
    // object) sound kits of ID 0 and 1 at 3 and 4
    if (const CharactersCyclingManager* cyclingManager = CharactersCyclingManager::instance()) {
        if (const ai::Model* bank = cyclingManager->soundBankObject(); bank && bank->object) {
            cinePlayer->mdfCopy(bank->object, kModifierSoundKit, 0, 3);
            cinePlayer->mdfCopy(bank->object, kModifierSoundKit, 1, 4);
        }
    }

    ai.OBJ_ControlOldPosSet(cinePlayer, 1);
    cinePlayer->reinit();  // vt+0xB0

    Shape_Manager* shapes = instanceOf<Shape_Manager>(cinePlayer);  // 0x100717C0
    if (shapes) {
        // RenderControlChange_CB (0x102788D0) hooked on its own AI modifier for 0x17FFFF and
        // 0x16FFFF (0x1000B280): the head and accessory follow the object's apply and render
        if (shapes->modifier) {
            g_ai_EngineInterface->callbackAdd(shapes->modifier, ai::kCallbackRenderOff, shapes->modifier,
                                              &Shape_Manager::renderControlChanged);
            g_ai_EngineInterface->callbackAdd(shapes->modifier, ai::kCallbackRenderOn, shapes->modifier,
                                              &Shape_Manager::renderControlChanged);
        }

        // 0x1026E7C0 / 0x1027B0D0(data, 1): the DNA's spawn data and its picks; 0x10278FD0(0,
        // object, 2, newCharacter); 0x1027B930 copies the resolved fields back
        const Shape_Manager::SpawnData look = survivorSpawnData();
        shapes->spawnDataSet(look);
        shapes->picksMake(look.shape, -1, look.head, look.skinSet, look.skinColor, 0);
        shapes->puppetSetup(nullptr, cinePlayer, 2, saves.newCharacter());
        saves.newCharacterLookSet(shapes->spawnDataGet());

        // Body part 1 hidden (0x1027B7F0(1, 0)); the saved backpack's size shown
        // (0x101BCCE0 -> 0x10210B00 -> 0x102DCDC0); the head and accessory neither applied nor
        // rendered (0x10278EB0(0, 0)): the copied Neck head and its table link stay (release()
        // would destroy them); +0xF1 set, so no channel call is queued or rain switched on
        shapes->partsShow(kBodyPartHiddenInPreview, false);
        cineBackpackShow(APPQuestItems::backpackSize(saves.backpackItem()));
        shapes->partsControlSet(false, false);
        shapes->noChannelsSet();
        preparedCinePlayer_ = cinePlayer;
    }

    ai.OBJ_DestroyRequest(preview);
}

void PlayerManager::cineBackpackShow(i32 level) {
    // 0x102DCDC0: with the cinematic survivor (+0x1024) and its Shape_Manager (0x100717C0), body
    // part 8 shown for a size of 0 or more (0x1027B7F0(8, level >= 0)) and its material level
    // that size (0x1027B660(8, 0, level))
    cineBackpackLevel_ = level;
    OBJ* cine = cinePlayerObject();
    Shape_Manager* shapes = cine ? instanceOf<Shape_Manager>(cine) : nullptr;
    if (!shapes) return;
    shapes->partsShow(kBodyPartBackpack, -1 < level);
    if (-1 < level) shapes->partMaterialLevelSet(kBodyPartBackpack, 0, level);
}

PlayerManager* PlayerManager::instance() { return g_instance; }

u32 PlayerManager::wogOf(i32 family) const {
    // 0x102DB6C0: the first entry of that family's value
    for (const WogData& wog : wogList_) {
        if (wog.family == family) return wog.wog;
    }

    return 0;  // DAT_10397C98
}

std::vector<u8> PlayerManager::survivorUsed() const {
    std::vector<u8> result;
    result.reserve(m_NameDatabase.size());
    for (const NameEntry& entry : m_NameDatabase) result.push_back(entry.used);
    return result;
}

void PlayerManager::survivorUsedSet(const std::vector<u8>& used) {
    for (size_t i = 0; i < m_NameDatabase.size() && i < used.size(); i++) m_NameDatabase[i].used = used[i] != 0;
}

void PlayerManager::survivorUsedReset() {
    // A new game starts from the data's flags, as retail does (the maintainer's retail check of 2026-11-23: after
    // Continue, quit and delete the slot, the new game's Nightmare death gives the second survivor). Without this
    // the flags stay as the process left them: a new game (0x101BB750) copies the shipped default profile, whose
    // characters list is empty, so the restore at the manager's reinit (0x101BE360 -> 0x102DC840) copies nothing.
    // How the exe resets them is not traced (docs/deviations.md 19).
    for (NameEntry& entry : m_NameDatabase) entry.used = entry.usedInData;
}

std::string PlayerManager::survivorName(const reflx::View& dna) const {
    // 0x102DA810: PlayerDna's explicit name first, then its CharacterIdInfos.
    if (const auto profile = dna.stringField("profileName"); profile && !profile->empty()) return *profile;
    const reflx::View identity = dna.structField("idInfos");
    const bool woman = identity.boolField("m_IsWoman").value_or(false);
    const auto& first = woman ? femaleNames_ : maleNames_;
    const u32 firstIndex = identity.u32Field("m_FirstName").value_or(0);
    const u32 lastIndex = identity.u32Field("m_LastName").value_or(0);
    const std::string firstName = firstIndex < first.size() ? first[firstIndex] : "Unknown";
    const std::string lastName = lastIndex < lastNames_.size() ? lastNames_[lastIndex] : "Unknown";

    return firstName + " " + lastName;
}

namespace {
i32 survivorFamilyAt(const reflx::View& spawn, size_t index) {
    const reflx::View element = spawn.element("m_FamilyTab", index);
    return element.valid() ? element.i32Field("m_value").value_or(-1)
                           : i32(spawn.keyElement("m_FamilyTab", index).value_or(0));
}
}  // namespace

std::vector<i32> PlayerManager::survivorFamilies() const {
    std::vector<i32> families;
    for (const auto& entry : m_NameDatabase) {
        for (size_t i = 0; i < entry.spawn.arraySize("m_FamilyTab"); ++i) {
            const i32 family = survivorFamilyAt(entry.spawn, i);
            if (family > 0 && std::find(families.begin(), families.end(), family) == families.end())
                families.push_back(family);
        }
    }
    return families;
}

PlayerManager::Survivor PlayerManager::survivorNext(i32 current, std::vector<u8>& used,
                                                    const SurvivorRestrict& restrict) {
    // 0x102D8FB0: starting after the old DNA's name index, skip only an entry that is
    // non-reusable and has already been used. The first three are non-reusable in the data.
    Survivor result;
    if (m_NameDatabase.empty()) return result;
    if (used.size() == m_NameDatabase.size()) survivorUsedSet(used);

    size_t index = size_t(current < 0 ? 0 : current) % m_NameDatabase.size();
    // (ours, co-op: the entry's family, the one the entry's table names)
    auto familyOf = [&](size_t i) -> i32 {
        const reflx::View& spawn = m_NameDatabase[i].spawn;
        if (!spawn.arraySize("m_FamilyTab")) return -1;

        return survivorFamilyAt(spawn, 0);
    };
    auto accepted = [&](size_t i) {
        const NameEntry& candidate = m_NameDatabase[i];
        if (i32(i) == restrict.excluded) return false;
        if (!restrict.families.empty() &&
            std::find(restrict.families.begin(), restrict.families.end(), familyOf(i)) == restrict.families.end())
            return false;

        return candidate.reusable || !candidate.used;
    };

    const bool chosen = restrict.uniform && restrict.chosenEntry >= 0 && size_t(restrict.chosenEntry) < m_NameDatabase.size();
    if (chosen) {
        index = size_t(restrict.chosenEntry);
    } else if (restrict.uniform) {
        // (ours, co-op: a draw among the accepted entries: a walk from a random start would favour the entry after the longest gap)
        std::vector<size_t> candidates;
        for (size_t i = 0; i < m_NameDatabase.size(); i++)
            if (accepted(i)) candidates.push_back(i);

        if (!candidates.empty()) index = candidates[g_zd_Random.step() % candidates.size()];
    } else {
        for (size_t i = 0; i < m_NameDatabase.size(); i++) {
            index = (index + 1) % m_NameDatabase.size();
            if (accepted(index)) break;
        }
    }

    NameEntry& entry = m_NameDatabase[index];
    result.index = u32(index);
    const reflx::View& data = entry.spawn;

    // 0x1026E3A0: for each nonempty table, a single choice consumes no random number;
    // multiple choices consume one DAT_1035C010 step. Empty tables keep the zero default,
    // except shape, whose default is -1. One final step chooses the voice modulo three.
    const char* tables[] = {"m_FamilyTab",     "m_TemplateTab",    "m_ShapeIdxTab",  "m_HeadIdTab",
                            "m_SkinSetTab",    "m_SkinColorTab",   "m_UpBodyMatTab", "m_UpBodyColorTab",
                            "m_LowBodyMatTab", "m_LowBodyColorTab"};

    result.spawn[kSpawnShape] = -1;
    for (size_t fieldIndex = 0; fieldIndex < std::size(tables); fieldIndex++) {
        const size_t count = data.arraySize(tables[fieldIndex]);
        if (!count) continue;
        const size_t choice = count == 1 ? 0 : size_t(g_zd_Random.step()) % count;
        const reflx::View element = data.element(tables[fieldIndex], choice);
        result.spawn[fieldIndex] = element.valid() ? element.i32Field("m_value").value_or(0)
                                                   : i32(data.keyElement(tables[fieldIndex], choice).value_or(0));
    }

    if (chosen) result.spawn[kSpawnTemplate] = restrict.chosenTemplate;
    result.spawn[kSpawnVoice] = i32(g_zd_Random.step() % kVoiceCount);
    result.woman =
        result.spawn[kSpawnTemplate] == kFemaleTemplate || result.spawn[kSpawnTemplate] == kFemaleTemplateAlt;
    entry.used = true;
    used = survivorUsed();

    return result;
}

bool PlayerManager::actionAllowed(i32 set, u32 actionId) {
    // 0x1000A7B0. The masks (the controller's +0x8 + 8 × set, then +0xC) as 0x101997A0 fills them
    // once: set 0 every bit of both words, set 1 0x7FFF3FFF (not bits 14, 15 and 31), set 2 0x1FF,
    // set 3 none
    // Rows: the sets 0..3; columns: word 0 (the actions 0..31) and word 1 (32..63)
    static constexpr u32 kMasks[4][2] = {{0xFFFFFFFFu, 0xFFFFFFFFu}, {0x7FFF3FFFu, 0}, {0x1FFu, 0}, {0, 0}};

    // The action's group: 0 below 0x100, else the highest set bit's index less 7
    i32 group = 0;
    if (actionId & kActionGroupBits) {
        i32 highestBit = kHighestActionBit;
        while (!((actionId >> highestBit) & 1u)) highestBit--;
        group = highestBit - kGroupBitBias;
    }

    if (set < 0 || set > kLastActionSet || set != group) return false;

    const u32 low = actionId & kActionIndexMask;
    const u32 actionBit = 1u << (low & kBitIndexMask);
    if (low < kBitsPerMaskWord) return (actionBit & kMasks[set][0]) != 0;
    if (low < 2 * kBitsPerMaskWord) return (actionBit & kMasks[set][1]) != 0;

    return false;  // (past 63 the DLL's masks are both 0)
}

bool slotKeyJustPressed(i32 slot, bool force) {
    // 0x100015C0
    if (!force && g_io_Interface && !g_io_Interface->windowActive()) return false;
    if (slot < 0 || slot >= kKeySlotCount) return false;

    const i32 key = kSlotKeys[slot];
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (key < 0) {
        // (a mouse button: -key, the wheel's included)
        return ai.IO_MouseButtonJustPressed(-key) != 0;
    }

    return ai.IO_KeyboardKeyJustPressed(key) != 0;
}

bool PlayerManager::actionKeyHeld(u32 actionId) const {
    // 0x10001A80's key half: the action's key (0x10001710: its slot in the action table, then
    // 0x10355000), a key by IO_KeyboardKeyPressed, a mouse button by IO_MouseButtonPressed
    const i32 slot = keySlot(i32(actionId));
    if (slot < 0 || slot >= kKeySlotCount) return false;

    const i32 key = kSlotKeys[slot];
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (key > 0) return ai.IO_KeyboardKeyPressed(key) != 0;
    if (key < 0) return ai.IO_MouseButtonPressed(-key) != 0;

    return false;
}

bool PlayerManager::actionKeyChanged(u32 actionId) const {
    // 0x10001840 | 0x10001960's key half: just pressed or just released, Tab not counting with a
    // Shift held (DAT_10355078 = 9, DAT_10355080 / 84 = 160 / 161)
    const i32 slot = keySlot(i32(actionId));
    if (slot < 0 || slot >= kKeySlotCount) return false;

    const i32 key = kSlotKeys[slot];
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (key > 0) {
        const bool shift =
            ai.IO_KeyboardKeyPressed(kKeyLeftShift) != 0 || ai.IO_KeyboardKeyPressed(kKeyRightShift) != 0;
        return (ai.IO_KeyboardKeyJustPressed(key) != 0 || ai.IO_KeyboardKeyJustReleased(key) != 0) &&
               !(key == kKeyTab && shift);
    }

    if (key < 0) return ai.IO_MouseButtonJustPressed(-key) != 0 || ai.IO_MouseButtonJustReleased(-key) != 0;
    return false;
}

Player* PlayerManager::nearestPlayer(Gear::Vec3 pos, f32* distance) {
    // 0x102DB110: the four slots (+0x10C4 active, +0x10C8 the player), each player's actor's object
    // (0x1019A080: +0x44's +0x1C) at its position (vt+0x18)
#pragma clang fp contract(off)
    Player* nearest = nullptr;
    f32 nearestDistanceSquared = kNoPlayerDistance;
    for (int i = 0; i < int(kSlotCount); i++) {
        Player* candidate = slot(i);
        if (!candidate || !candidate->actor || !candidate->actor->object) continue;

        const Gear::Vec3 at = candidate->actor->object->posGet();
        const f32 distanceSquared =
            (pos.x - at.x) * (pos.x - at.x) + (pos.y - at.y) * (pos.y - at.y) + (pos.z - at.z) * (pos.z - at.z);

        if (distanceSquared < nearestDistanceSquared) {
            nearestDistanceSquared = distanceSquared;
            nearest = candidate;
        }
    }

    *distance = nearest ? std::sqrt(nearestDistanceSquared) : kNoPlayerDistance;
    return nearest;
}

void PlayerManager::playersRemove() {
    // 0x102DC5B0: every active slot's player (0x10199C60, deleted) [I] kept, the live count taken down
    for (u32 index = 0; index < kSlotCount; index++) {
        if (slotActive_[index] && count_ > 0) count_--;
        slotActive_[index] = false;

        // Ours (co-op): the body of another machine's player goes with the level (the loader drops its objects), and the
        // link makes it again in the next one
        if (players_[index].remote) players_[index] = Player{};
    }

    CoopLink::playersReset();
}

void PlayerManager::playerAdd(u32 index, i32 pad, i32 type, bool flag) {
    // 0x102DC630: none with that pad already (a slot's +0x2C, the requests' first word), room left
    // (+0x10F4 + +0x10E4 < +0x10B8), then the request (0x1026B9C0, 0x102DA610, 0x102D92C0(index, ...)).
    // [I] The slot made now, by the caller's index: the game flow makes the local player's (slot 0, 0x1019CDE0's
    // single-player branch), a session the other players' (co-op, docs/after-finishing/coop.md 4)
    if (index >= kSlotCount || slotActive_[index]) return;
    slotActive_[index] = true;
    count_++;
    players_[index].index = i32(index);  // 0x102D92C0's index (+0x1C)
    players_[index].pad = pad;
    players_[index].type = type;
    players_[index].drc = flag;
}

void PlayerManager::playerSpawn(u32 index) {
    // 0x102D93A0: an active slot's player; 0x102DDBA0(&player) [I] not mirrored; state 1 (the
    // commander's model, +0x10C0) or m_ForceUseNetworkPlayer (the playable model, +0x10BC): the entity
    // manager's request of a copy, its callback 0x102DC1D0 making the player
    // [I] Only the local player's actor is made here: a remote player's body is made by the session
    if (index != kLocalSlot || !slotActive_[kLocalSlot]) return;

    // 0x601BC0 deletes the previous area's duplicated player and inventory before the next
    // set-up's 0x102D93A0 request. The host has no general duplicate sweep yet; retire this
    // player's copies here so rebirth gets the new DNA, inventory and puppet.
    if (actor_) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (Inventory* inventory = actor_->inventory()) {
            for (i32 i = 0; i < inventory->itemCount(); i++) {
                if (Weapon_Entity* weapon = inventory->weaponOf(i)) ai.OBJ_DestroyRequest(weapon->object);
                if (OBJ* item = inventory->itemObject(i)) ai.OBJ_DestroyRequest(item);
            }

            ai.OBJ_DestroyRequest(inventory->object);
        }

        if (Weapon_Entity* kick = actor_->frontKick()) ai.OBJ_DestroyRequest(kick->object);
        if (OBJ* torch = actor_->flashLightObject()) ai.OBJ_DestroyRequest(torch);

        for (int i = 0; i < kPuppetContextCount; i++) {
            if (OBJ* puppetObject = actor_->puppetContextObject(i)) {
                // 0x1025C270 releases the active puppet's Shape_Manager before destroying its
                // object. Our player replacement also retires the cached inactive puppet, whose
                // copied head is a separate world object linked through TBL_LinkCreate
                // (0x10278FD0). Give it the same 0x1027AF40 release path or that head remains
                // after the old puppet goes, detached from its table.
                if (Shape_Manager* shapes = instanceOf<Shape_Manager>(puppetObject)) shapes->release();
                ai.OBJ_DestroyRequest(puppetObject);
            }
        }

        if (camera_) ai.OBJ_DestroyRequest(camera_->object);
        ai.OBJ_DestroyRequest(actor_->object);
        actor_ = nullptr;
        camera_ = nullptr;
        players_[kLocalSlot].actor = nullptr;
        players_[kLocalSlot].cameras[0] = nullptr;  // the camera slot 0 (0x1019A7C0), its object just destroyed
    }

    // 0x102D93A0 requests a new actor for this set-up even when the old duplicate
    // was already removed by 0x601CF0 -> 0x601BC0. Its 0x100E2BD0 spawn must
    // apply the new player's 0x101BE380 inventory once, regardless of whether
    // there was still an actor to retire here.
    spawned_ = false;

    // (the tools' start override makes the player in a state without a MapOverwriter too: a test
    // switch, Abi/Inspection.h)
    if (players_[kLocalSlot].state == 1 || forceUseNetworkPlayer_ || hasStartOverride_) createPlayer();
}

void PlayerManager::actorDestroyed(PlayableActor* actor) {
    if (actor_ != actor) return;
    actor_ = nullptr;
    camera_ = nullptr;
    players_[kLocalSlot].actor = nullptr;

    // The copied camera may already have been freed by the same sweep; cameraSet would
    // try to toggle its controls. The next spawn binds a new camera and lays out the view.
    players_[kLocalSlot].cameras.fill(nullptr);
}

void PlayerManager::playerPlace(u32 index, const Gear::Mat4& placement) {
    // 0x102DC6D0: an active slot's player with an actor (+0x44): its network entity's vt+0x3C (none
    // here), else the actor's vt+0x58 with the matrix's position and axes (spawn() stands in)
    if (index != kLocalSlot || !slotActive_[kLocalSlot] || !actor_) return;

    // The override belongs to the session's first placement, not to a player's lifetime: rebirth
    // makes another actor, whose first placement must use the destination world's start.
    const bool useOverride = hasStartOverride_ && !startOverrideUsed_;
    if (useOverride) startOverrideUsed_ = true;
    spawn(useOverride ? startOverride_ : placement);
}

bool PlayerManager::createPlayer() {
    if (actor_) return true;

    // The new-character preview (0x102DD1E0 -> 0x102D9470 -> 0x101BFCC0)
    // writes its accessory choice back into the DNA before the playable
    // actor copies that DNA at 0x1026DED0. The host can reach this request
    // before the manager's ordinary Start callback, so complete that same
    // preview here while the new-character flag is still set.
    start();
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai::EngineInterface& engine = *g_ai_EngineInterface;

    // The actor and the camera, copies of the model objects (0x102DC1D0: OBJ_Duplicate, then the
    // object's instance of the class, 0x1001AE70 / 0x102D7300)
    OBJ* actorModel = engine.objectGet(m_KeyPlayableModelObject);
    OBJ* cameraModel = engine.objectGet(cameraModel_);
    if (!actorModel || !cameraModel) {
        Gear::logCoded("Rabbids", Gear::Severity::Error, 9001,
                       "rabbids::PlayerManager: no actor or camera model object ($k%08X, $k%08X)",
                       m_KeyPlayableModelObject, cameraModel_);
        return false;
    }

    PlayableActor* actor = instanceOf<PlayableActor>(ai.OBJ_Duplicate(actorModel));
    CAM_PlayableActorCamera* camera = instanceOf<CAM_PlayableActorCamera>(ai.OBJ_Duplicate(cameraModel));
    if (!actor || !camera) {
        Gear::logCoded("Rabbids", Gear::Severity::Error, 9007,
                       "rabbids::PlayerManager: the actor or the camera has no gamecode instance");
        return false;
    }

    camera->setTarget(actor);  // 0x10190970
    actor->setCamera(camera);  // actor +0xBC4

    actor->setManager(this);

    // 0x102DC1D0 -> 0x100E2BD0: the chosen DNA belongs to this actor's life.
    // A lazy third-person puppet must not read the next survivor's profile after death.
    const SaveManager* saves = &Universe::instance()->saves();
    actor->survivorAppearanceSet(saves->family(), saves->kind(), survivorSpawnData());

    // Slot 0's player (0x102D93A0's chain), which the actor points back to (+0x328).
    players_[kLocalSlot].dnaSet(saves->characterDna());
    players_[kLocalSlot].controller = this;
    controllerRenew();  // 0x102D90A0: a new controller with its own touch and zones
    players_[kLocalSlot].actor = actor;
    actor->setPlayer(&players_[kLocalSlot]);

    // 0x100E2BD0's front kick. (Its inventory and puppets are made at the spawn, spawn() below:
    // 0x100E2BD0 is the actor's vt+0x58, which 0x102DC6D0 runs at the placement, so PA+0xDB0 is 0
    // until then and the GamePad's applications wait for it.) The puppets are the DLL's SetupPuppets's
    // (0x100E2C7C at the spawn, 0x100DB2ED every frame): the first person's at the spawn, the third
    // person's when a view that has a camera of another context than 2 or 3 wants it (T100)
    actor->frontKickCreate();
    players_[kLocalSlot].cameraSet(0, camera);  // 0x1019A7C0(0, camera)
    actor_ = actor;
    camera_ = camera;

    return true;
}

HumanPuppet* PlayerManager::puppet() const { return actor_ ? actor_->puppet() : nullptr; }

OBJ* PlayerManager::puppetTemplate(i32 kind, i32 family, i32 outfit) const {
    // 0x102DB3C0 (with the game player's +0x3D0, the kind and the actor's spawn data): m_NameDatabase's
    // entry's template of the kind (m_FirstKey +0xE0, m_ThirdKey +0xE4) when it's loaded (0 in every
    // shipped entry), else the characters manager's outfit of the spawn data's family plus the kind
    // and its template (0x102BD420: the first survivor family 12 template 1, Casual_First_H_M_Reg_Test,
    // the casual woman template 2, Casual_First_F_M_Reg). The spawn data is the save's. Without
    // a save or a characters manager, the first survivor's templates by name
    if (family != 0) {
        if (const CharactersCyclingManager* cyclingManager = CharactersCyclingManager::instance()) {
            if (OBJ* outfitObject = cyclingManager->outfitTemplate(family + kind, outfit)) return outfitObject;
        }
    }

    // (a nested ternary: an if chain compiles to branches instead of selects)
    const char* name = kind == kPuppetKindFirstPerson   ? kCasualMan
                       : kind == kPuppetKindThirdPerson ? kCasualManThird
                                                        : nullptr;

    return name ? g_ai_EngineInterface->objectGetByName(name) : nullptr;
}

Shape_Manager::SpawnData PlayerManager::survivorSpawnData() const {
    const SaveManager* saves = Universe::instance() ? &Universe::instance()->saves() : nullptr;
    if (saves) {
        if (const reflx::View spawn = saves->spawnData(); spawn.valid()) return Shape_Manager::spawnDataOf(spawn);
    }

    Shape_Manager::SpawnData spawnData;
    spawnData.shape = kDefaultSurvivorShape;

    return spawnData;
}

void PlayerManager::spawn(const Gear::Mat4& start) {
    if (!actor_) return;

    // The transform (0x1025C850): the feet at the start's position, facing its sight, upright
    const Gear::Vec3 up = Gear::normalize({start.at(0, 2), start.at(1, 2), start.at(2, 2)});
    Gear::Vec3 sight{start.at(0, 1), start.at(1, 1), start.at(2, 1)};
    sight = Gear::normalize(sight - up * Gear::dot(sight, up));
    const Gear::Vec3 right = Gear::cross(sight, up);
    Gear::Mat4 placement = Gear::Mat4::identity();
    const Gear::Vec3 axes[3] = {right, sight, up};

    for (int column = 0; column < 3; column++) {
        placement.at(0, column) = axes[column].x;
        placement.at(1, column) = axes[column].y;
        placement.at(2, column) = axes[column].z;
        placement.at(column, 3) = start.at(column, 3);
    }

    // 0x100E2BD0, the first spawn: the save manager's player state applied (0x101BE380: its
    // inventory part, docs/gameplay/inventory.md 3.1) before the placement (0x1025C850). [I] The
    // viewer's teleport spawns again: only the first applies it
    const bool first = !spawned_;

    // 0x100E2BD0's start: the inventory (+0xDB0) made here, at the spawn, and the save's state
    // loaded into it in the same call: the quest items' readiness (0x10210C10, which waits for
    // +0xDB0) can only run after the load, so its backpack's slots in use (0x10211BA0 ->
    // 0x101F9E80) override the state's nb_slot (a reborn survivor's 10)
    if (first) actor_->inventoryCreate();

    // Then, without a puppet yet (+0xBC), its puppets (0x100E47B0): its first set-up, with the game
    // player's camera bound (0x102DC1D0's 0x1019A7C0, createPlayer) and the views as the placement
    // finds them. A resume cinematic's camera (Exec_StartCinematicCamera, from the set-up's first
    // frames) holds the TV's view by then, so the actor's puppet is the third person's, seen in no
    // view (0x102DF620: the views with the player's camera, none), until the camera gives the view
    // back; a puppet made before that, in a first-person view, would keep its view bit through the
    // swap and stand in the cinematic beside the bed (docs/player.md, The swap; gameplay/flow/saves.md 5)
    if (!actor_->puppet()) actor_->setupPuppets();

    // (then the front kick's weapon, +0x91C's copy: made with the actor, createPlayer, T71 (6))
    if (first && hasInventoryState_) actor_->inventoryLoad(inventoryState_);
    if (HumanPuppet* currentPuppet = actor_->puppet()) currentPuppet->setMatrix(placement);

    // The actor's object there too, the puppet's position and the fall's reference kept
    // (0x10255A20; the actor follows its puppet after every frame, AfterPhysics_CB)
    actor_->object->matrixSetM44(&placement);
    actor_->placed();

    // The game flow's spawn applies and renders the player's objects, which their files leave out
    // of the object pass (PC_Actor.obj 0x820CD1, the survivor 0x400C43, CineCAM_mesh.obj 0xC20C43:
    // no control bit 4) and the survivor out of the render (no bit 0x10): the actor's spawn is its
    // vt+0x58 (0x100E2BD0: the weapons, then 0x1025C850), which ends in vt+0x54 (0x1025B820:
    // the actor's apply and render, then the puppet's vt+0x84, HumanPuppet's 0x10071BF0: its
    // object's apply and render, its copies'). The survivor's table's shape objects, the
    // first-person arms, render only while the puppet does (0x632D10, 0x63DB30). [I] Who calls
    // vt+0x58 for the player and with what (the entity manager's duplicate, 0x102DC1D0) isn't
    // traced (docs/deviations.md T10): apply and render are taken as 1, and the actor's placement
    // above stands in for the rest of 0x1025C850
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    actor_->controlSet(true, true);  // vt+0x54 (0x1025B820)
    ai.OBJ_ControlApplySet(camera_->object, 1);
    camera_->cameraUpdate(0.0f);

    // 0x100E2BD0's end: behaviour 0x26 with the Browning when the inventory has one
    if (first) actor_->inventorySpawned();
    spawned_ = true;
}

void PlayerManager::teleport(const Gear::Mat4& to) {
    spawn(to);
    if (HumanPuppet* currentPuppet = actor_ ? actor_->puppet() : nullptr) currentPuppet->stopDyn();
}

void PlayerManager::readActions() {
    // Each slot's key through IO (0x10001A80: IO_KeyboardKeyPressed for a key, IO_MouseButtonPressed
    // for a mouse button), then each Xbox group through io::Interface's pad half.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    wasHeld_ = held_;
    held_.fill(false);
    padButtonHeld_.fill(false);
    changed_.fill(false);
    menuHeld_.fill(false);
    menuChanged_.fill(false);
    menuKeyHeld_.fill(false);
    menuKeyChanged_.fill(false);
    menuPadHeld_.fill(false);
    menuPadChanged_.fill(false);
    group2Held_.fill(false);
    group2Changed_.fill(false);
    if (g_io_Interface && !g_io_Interface->windowActive()) {
        readPadActions(ai.TIME_GetDT());  // also clears the pad bindings' transient state
        return;
    }

    // The "changed" test (0x10001840 | 0x10001960): just pressed or just released; Tab doesn't
    // count with a Shift held (DAT_10355078 = 9 with DAT_10355080 / 84 = 160 / 161)
    const bool shift = ai.IO_KeyboardKeyPressed(kKeyLeftShift) != 0 || ai.IO_KeyboardKeyPressed(kKeyRightShift) != 0;
    for (size_t slotIndex = 0; slotIndex < bindings_.size() && slotIndex < kKeySlotCount; slotIndex++) {
        const i32 key = kSlotKeys[slotIndex];

        // (a nested ternary: an if chain compiles to other instructions)
        const bool down = key > 0   ? ai.IO_KeyboardKeyPressed(key) != 0
                          : key < 0 ? ai.IO_MouseButtonPressed(-key) != 0
                                    : false;
        bool justChanged = false;

        if (key > 0) {
            justChanged = (ai.IO_KeyboardKeyJustPressed(key) != 0 || ai.IO_KeyboardKeyJustReleased(key) != 0) &&
                          !(key == kKeyTab && shift);
        } else if (key < 0) {
            justChanged = ai.IO_MouseButtonJustPressed(-key) != 0 || ai.IO_MouseButtonJustReleased(-key) != 0;
        }

        for (u32 boundAction : bindings_[slotIndex]) {
            const u32 menuIndex = boundAction - kMenuActionBase;
            if (menuIndex < kGroupActionCount) {
                if (down) menuHeld_[menuIndex] = menuKeyHeld_[menuIndex] = true;
                if (justChanged) menuChanged_[menuIndex] = menuKeyChanged_[menuIndex] = true;
            }

            const u32 group2Index = boundAction - kGroup2ActionBase;
            if (group2Index < kGroupActionCount) {
                if (down) group2Held_[group2Index] = true;
                if (justChanged) group2Changed_[group2Index] = true;
            }

            if (boundAction >= action::kCount) continue;

            // An action whose binding is a short trigger press (action 9, the push) reads its
            // listener's state, which the pad's read below sets, whatever its key does
            // (0x10005070, 0x10005A50); the key only feeds that listener's timer
            if (keyBypassed(boundAction)) continue;
            if (down) held_[boundAction] = true;
            if (justChanged) changed_[boundAction] = true;
        }
    }

    readPadActions(ai.TIME_GetDT());
}

bool PlayerManager::menuStick(Gear::Vec3* out) const {
    // 0x10004EA0 → 0x10004860 in the menus' set: stick 0 (1 with the sticks swapped, [DAT_10379E8C]
    // +0x10D1: [I] not mirrored, as for the move stick), z 0
    *out = {};
    if (actionSet_ != 1 || cinematicLocksInputs()) return false;
    if (g_io_Interface) g_io_Interface->padStick(out, players_[kLocalSlot].pad, options.leftHanded ? 1 : 0);

    // (the keys over the stick)
    auto keyHeld = [&](u32 menuAction) { return menuKeyHeld_[menuAction - kMenuActionBase]; };

    if (keyHeld(kMenuStickUpAction)) {
        out->y = 1;
    } else if (keyHeld(kMenuStickDownAction)) {
        out->y = -1;
    }

    if (keyHeld(kMenuStickRightAction)) {
        out->x = 1;
    } else if (keyHeld(kMenuStickLeftAction)) {
        out->x = -1;
    }

    out->z = 0;

    return true;
}

bool PlayerManager::menuStickRight(Gear::Vec3* out) const {
    // 0x10004EA0 for action 0x107 in the menus' set: the other stick than the move's, z 0
    *out = {};
    if (actionSet_ != 1 || cinematicLocksInputs()) return false;
    if (g_io_Interface) g_io_Interface->padStick(out, players_[kLocalSlot].pad, options.leftHanded ? 0 : 1);
    out->z = 0;

    return true;
}

bool PlayerManager::lookStick(Gear::Vec3* out) const {
    // 0x100050A0, reached through action 0x11 and its group check (0x1000A7B0).
    *out = {};
    if (actionSet_ != 0 || cinematicLocksInputs()) return false;
    if (g_io_Interface) g_io_Interface->padStick(out, players_[kLocalSlot].pad, options.leftHanded ? 0 : 1);
    if (options.invertY) out->y = -out->y;
    out->z = 0;

    return true;
}

bool PlayerManager::lookMouse(Gear::Vec3* out) const {
    // 0x10196E70(out, 1, 0x11). PC mouse availability is supplied by IO_MouseMove.
    *out = {};
    if (actionSet_ != 0 || cinematicLocksInputs()) return false;
    g_AIFunctionTable->IO_MouseMove(out);
    if (!options.invertMouse) out->y = -out->y;
    *out = *out * options.mouseMul();

    return true;
}

ControlInput PlayerManager::controlInput() {
    // The controller's update (vt+0x3C, 0x10197FE0) first: the platform to the movies
    initializeEventSend();
    readActions();

    // its touch: the frame's events, the pointer and the zones (PlayerManagerInput.cpp) [I: after
    // the actions' read here, where the pad pointer's bindings are this frame's]
    touchUpdate(g_AIFunctionTable->TIME_GetDT());
    ControlInput input;

    // 0x10004860: the dead-zoned left stick, with W/S and D/A over its axes (W and D win), while
    // the controller's set is the move's group, 0 (0x1000A7B0; in the scope's set 1 the explore
    // reads no move)
    if (g_io_Interface && actionSet_ == 0) {
        g_io_Interface->padStick(&input.stick, players_[kLocalSlot].pad, options.leftHanded ? 1 : 0);
    }

    if (held(action::Forward)) {
        input.stick.y = 1;
    } else if (held(action::Back)) {
        input.stick.y = -1;
    }

    if (held(action::Right)) {
        input.stick.x = 1;
    } else if (held(action::Left)) {
        input.stick.x = -1;
    }

    input.run = held(action::Run);

    // 0x100EEBC0: the U-turn's condition held (vt+0x1C) and changed (vt+0x20), i.e. just pressed
    input.uturn = held(action::UTurn) && changed(action::UTurn);

    // FUN_10196E70: IO_MouseMove, y flipped unless inverted, × mouseMul
    Gear::Vec3 move;
    g_AIFunctionTable->IO_MouseMove(&move);
    input.mouse = {move.x, move.y};
    if (!options.invertMouse) input.mouse.y = input.mouse.y * -1.0f;  // 0x10196E70, universe +0x10DC

    const f32 mouseMultiplier = options.mouseMul();
    input.mouse = {input.mouse.x * mouseMultiplier, input.mouse.y * mouseMultiplier};
    input.padSensitivity = options.padSensitivityCoef();
    input.aimPadHeld = padButtonHeld(action::Aim);  // 0x100EFA70's binding +0x48, vt+4

    // 0x100EFA70 reads action 0x11 only in gameplay set 0. Its sole menu-set
    // fallback is action 0x107 while application 7 is current (0x102ABD10).
    // Reading the device unconditionally also rotated the actor while that same
    // stick scrolled MissionRecap. The rotation controller still applies its curves.
    const DRCManager* drc = DRCManager::instance();
    const bool padLookAllowed = actionSet_ == 0 || (actionSet_ == 1 && drc && drc->current() == DRCManager::kSniper);

    // The look reads the mouse the same way (0x100F17F9..0x100F1802: 0x10196E70(out, 1, action) with
    // action 0x11, or 0x107 under the same sniper condition): with the game's window the active one
    // (0x10001BB0) and the action allowed in the current set (0x1000A7B0)
    if (!(g_io_Interface && g_io_Interface->windowActive() && padLookAllowed)) input.mouse = {};

    Gear::Vec3 look;
    if (g_io_Interface && padLookAllowed)
        g_io_Interface->padStick(&look, players_[kLocalSlot].pad, options.leftHanded ? 0 : 1);
    if (options.invertY) look.y = -look.y;  // 0x100050A0, after 0x10004860
    input.padLook = {look.x, look.y};

    // 0x100EEBC0 / 0x100EFA70 only call their move/look input callbacks when
    // 0x10288D60 allows input. 0x10196E70 applies the same gate to the mouse.
    // Keep reading the device each frame, but do not pass those axes to the
    // playable controller while a cinematic owns the input lock.
    if (cinematicLocksInputs()) {
        input.stick = {};
        input.padLook = {};
        input.mouse = {};
        input.run = false;
        input.uturn = false;
    }

    return input;
}

u32 Player::weaponLevel(u32 category) const {
    // 0x1019ABE0
    if (kLastWeaponCategory < category) return 0;

    const GameManager* gameManager = GameManager::instance();
    return gameManager ? gameManager->weaponLevel(category, weaponXp[category]) : 0;
}

void Player::weaponXpAdd(u32 category, i32 kills) {
    // 0x1019AB40
    if (kLastWeaponCategory < category) return;

    const GameManager* gameManager = GameManager::instance();
    const i32 before = gameManager ? i32(gameManager->weaponLevel(category, weaponXp[category])) : 0;  // 0x10289C40
    weaponXp[category] += kills;
    const i32 after = gameManager ? i32(gameManager->weaponLevel(category, weaponXp[category])) : 0;
    for (i32 i = before; i < after; i++) {
        if (ScoreManager* scoreManager = ScoreManager::instance()) {
            scoreManager->award(index, ScoreManager::kSkillLevel);  // 0x102A80E0(+0x1C, 8)
        }
    }
}

i32 Player::weaponProgress(u32 category) const {
    // 0x1019AC20
    if (kLastWeaponCategory < category) return -1;

    const GameManager* gameManager = GameManager::instance();
    if (!gameManager) return 0;

    i32 killsToNextLevel = 0;
    i32 xp = weaponXp[category];
    const u32 level = gameManager->weaponLevel(category, xp);  // 0x10289C40

    if (level != kLastWeaponLevel) {
        do {
            killsToNextLevel++;
            xp++;
            if (u32(gameManager->weaponMaxXp(category)) <= u32(xp)) return 0;  // 0x10289D20
        } while (level == gameManager->weaponLevel(category, xp));
    }

    return killsToNextLevel;
}

// The game player's camera slots and GamePad screen flag, which the views manager lays its views
// out from (Rabbids/Camera/ViewportManager.h; docs/player.md, Camera, The views).
void Player::cameraSet(u32 slot, CAM_BaseCamera* camera) {
    // 0x1019A7C0
    if (slot >= cameras.size()) return;
    if (CAM_BaseCamera* previousCamera = cameras[slot]) {
        previousCamera->object->controlApplySet(false);  // vt+0x6C
        previousCamera->object->controlRenderSet(false);  // vt+0x74
    }

    cameras[slot] = camera;
    if (camera) {
        camera->object->controlApplySet(true);
        camera->object->controlRenderSet(true);
    }

    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

CAM_PlayableActorCamera* Player::camera() const { return dynamic_cast<CAM_PlayableActorCamera*>(cameras[0]); }

void Player::minimapShownSet(bool on) {
    // 0x1019A900
    if (on == minimapShown) return;
    minimapShown = on;
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

void Player::drcDisplaySet(bool on) {
    // 0x1019A8E0
    if (on == drcDisplay) return;
    drcDisplay = on;
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

// The game player's Prepper pad level (+0x45C): docs/gameplay/inventory.md 13.
void Player::drcLevelSet(i32 level) {
    // 0x1019A820
    drcLevel = level;
    if (DRCManager* drc = DRCManager::instance()) {
        if (APPQuestItems* questItems = drc->questItems()) questItems->countSet(kQuestItemPrepperPad, drcLevel);
    }

    // 0x1019A390: with the DRC manager, the applications told: the quest items' pad (0x10210D90(0x208):
    // [I] its screen's line isn't mirrored), the scanner's levels (0x101DCFF0), the minimap's (0x101EDA10)
    if (DRCManager* drc = DRCManager::instance()) {
        if (auto* aim = dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim))) aim->levelsUpdate();
        if (auto* miniMap = dynamic_cast<MiniMap*>(drc->applicationAt(DRCManager::kMiniMap))) miniMap->levelRead();
    }
}

}  // namespace Rabbids
