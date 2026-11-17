#include "Rabbids/Player/PlayerManager/PlayerManager.h"

#include "Rabbids/Gameplay/sonar_actor.h"
#include "Gear/Logging/Log.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Flow/score_manager.h"
#include "Rabbids/Puppet/Outfits/EnumManagers.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"

// PlayerManager (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerManager.cpp                 (no class of its own)
//   PlayerManager.cpp                 (no class of its own)
//   PlayerManager.cpp               (no class of its own)

namespace Rabbids {

namespace {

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
constexpr i32 kSlotKeys[128] = {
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
    Tuning m(mng, kClassName);
    forceUseNetworkPlayer_ = mng.boolField("m_ForceUseNetworkPlayer").value_or(false);  // +0x44
    m_KeyPlayableModelObject = m.u("m_KeyPlayableModelObject");  // PC_Actor.obj
    cameraModel_ = m.u("m_KeyCameraModelObject");   // CineCAM_mesh.obj
    m_KeyRebirthCinePlayerModel = m.key("m_KeyRebirthCinePlayerModel");
    m_YoungAgeMin = m.i("m_YoungAgeMin");
    youngAgeMax_ = m.i("m_YoungAgeMax");
    oldAgeMin_ = m.i("m_OldAgeMin");
    oldAgeMax_ = m.i("m_OldAgeMax");
    m_Uplay_ScoreToBite = m.u("m_Uplay_ScoreToBite");  // registration 0x102DEA2C
    m_LoadingSoundBank = m.key("m_LoadingSoundBank");  // +0x1018: SND_Menu_Music_Loading.obj
    m_LocalizationMenuBank = m.key("m_LocalizationMenuBank");  // +0x1000: the menus' texts' owner
    for (size_t i = 0, n = mng.arraySize("m_ItemDiscoveryDialogs"); i < n; i++) {
        const reflx::View row = mng.element("m_ItemDiscoveryDialogs", i);  // +0x1008, 8 bytes a row
        ItemDiscoveryDialog dialog;
        dialog.itemType = row.i32Field("m_ItemType").value_or(0);
        dialog.txdRank = row.i32Field("m_TxdRank").value_or(0);
        m_ItemDiscoveryDialogs.push_back(dialog);
    }

    m_crvMiniMapRevealBlink = m.key("m_crvMiniMapRevealBlink");  // +0xFF8: MiniMapRevealBlink.crv
    for (size_t i = 0, n = mng.arraySize("m_WogList"); i < n; i++) {
        const reflx::View w = mng.element("m_WogList", i);
        wogList_.push_back({enumValue(w, "m_Family"), w.keyField("m_WogKey").value_or(0)});
    }

    for (size_t i = 0, n = mng.arraySize("m_NameDatabase"); i < n; i++) {
        const reflx::View entry = mng.element("m_NameDatabase", i);
        m_NameDatabase.push_back({entry.structField("m_SpawnData"), entry.boolField("m_CanBeReUsed").value_or(false),
                                  entry.boolField("m_HasBeenUsed").value_or(false), false,
                                  entry.stringField("m_cJob").value_or("")});
        // The shipped first three alternate M/F/M; later entries' gender is selected by the
        // data's template table (1 or 3 male, 2 or 4 female) in survivorNext.
    }

    // 0x102DA810 indexes these three packed UTF-16 tables for the survivor's
    // display name when CharacterIdInfos has no explicit profile name.
    auto names = [&](const char* field, std::vector<std::string>& out) {
        for (size_t i = 0, n = mng.arraySize(field); i < n; ++i)
            out.push_back(mng.stringElement(field, i).value_or(""));
    };

    names("m_cFemaleFirstNameTab", femaleNames_);
    names("m_cMaleFirstNameTab", maleNames_);
    names("m_cLastNameTab", lastNames_);

    // The keyboard and mouse table: per key slot, the actions it drives (0x102DDC30)
    const size_t slots = mng.arraySize("m_PadMapping_KeyboardMouse");
    bindings_.resize(slots);
    for (size_t s = 0; s < slots; s++) {
        const reflx::View b = mng.element("m_PadMapping_KeyboardMouse", s);
        for (size_t i = 0, n = b.arraySize("m_BindedActions"); i < n; i++)
            if (auto a = b.keyElement("m_BindedActions", i)) bindings_[s].push_back(*a);
    }

    if (slots != 128)
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9008,
                       "rabbids::PlayerManager: %zu keyboard slots, expected 128", slots);

    // The pads' tables: per button group, its actions (the HUD's icons, 0x1012F200)
    auto pad = [&](const char* name, std::vector<std::vector<u32>>& out) {
        out.resize(mng.arraySize(name));
        for (size_t g = 0; g < out.size(); g++) {
            const reflx::View b = mng.element(name, g);
            for (size_t i = 0, n = b.arraySize("m_BindedActions"); i < n; i++)
                if (auto a = b.keyElement("m_BindedActions", i)) out[g].push_back(*a);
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
    for (SonarActor* a : sonarActors_) a->listedIn = nullptr;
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
    for (SonarActor* a : sonarActors_) a->listedIn = nullptr;
    sonarActors_.clear();  // +0x115C

    // (+0x1164, +0x1170's neighbour, set to 0: nothing here is that word)
    //
    // The minimap's floor events are due (+0x1194 := 1) and the reveal's blink is at its end
    // (+0x1198 := 99.0, +0x119C := 0: not waiting, not blinking)
    floorsChanged_ = true;
    revealTime_ = 99.0f;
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
    if (!universe || universe->loading().loadedMode() != 3) return;
    SaveManager& saves = universe->saves();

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
        (!flow || !(flow->flags() & GameFlow::kFlagMultiplayer)))
        cinePreview(cinePlayer, saves);
    if (saves.newCharacter()) {
        // 0x101BD1A0: the new survivor's identity (0x102DA4C0, after the preview's picks), then
        // 0x101BFCC0: the name index, the identity, the spawn data, newCharacter cleared
        const reflx::View dna = saves.characterDna();
        const reflx::View ids = dna.structField("idInfos");
        Identity identity;

        identity.woman = ids.boolField("m_IsWoman").value_or(false);
        identity = survivorIdentityDraw(saves.survivorIndex(), enumValue(dna.structField("m_SpawnData"), "m_Template"),
                                        identity);
        saves.newCharacterIdentitySet(identity.firstName, identity.lastName, identity.job, identity.age,
                                      identity.woman);
        saves.newCharacterClear();
    }
}

PlayerManager::Identity PlayerManager::survivorIdentityDraw(u32 index, i32 templateId, Identity identity) const {
    // 0x102DA4C0
    if (templateId == 1 || templateId == 3)
        identity.woman = false;
    else if (templateId == 2 || templateId == 4)
        identity.woman = true;

    // (a table's size 0 would divide by zero in the DLL; the shipped tables hold 100 names each)
    auto draw = [](size_t size) -> i32 {
        const u32 r = g_zd_Random.step();
        return size ? i32(r % u32(size)) : 0;
    };
    identity.firstName = draw((identity.woman ? femaleNames_ : maleNames_).size());
    identity.lastName = draw(lastNames_.size());
    const reflx::View tables = index < m_NameDatabase.size() ? m_NameDatabase[index].spawn : reflx::View{};
    size_t jobs = tables.arraySize("m_cJobTabIdInTxd");
    if (!jobs) jobs = tables.arraySize("m_cJobTab");
    if (jobs) identity.job = draw(jobs);
    const bool old = tables.i32Field("m_Age").value_or(0) == 1;
    const i32 lo = old ? oldAgeMin_ : m_YoungAgeMin, hi = old ? oldAgeMax_ : youngAgeMax_;
    const u32 r = g_zd_Random.step();
    const i32 range = hi - lo < 0 ? lo - hi : hi - lo;

    identity.age = (range ? i32(r % u32(range)) : 0) + lo;
    return identity;
}

std::string PlayerManager::survivorAge(const reflx::View& dna) {
    // 0x102DA650
    return std::to_string(dna.structField("idInfos").i32Field("m_Age").value_or(0));
}

std::string PlayerManager::survivorJob(const reflx::View& dna) const {
    // 0x102DA720
    const u32 index = dna.u32Field("name").value_or(0);
    if (index >= m_NameDatabase.size()) return "Unknown";
    const NameEntry& entry = m_NameDatabase[index];
    const u32 job = dna.structField("idInfos").u32Field("m_Job").value_or(0);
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
    return StringStruct::textOf(object, 1, woman ? 6 : 5, 0);  // 0x10006150 / 0x10010D10 on +0x1C
}

OBJ* PlayerManager::cinePlayerObject() const {
    // +0x1024 (m_KeyRebirthCinePlayerModel): the placed CinePj_Survivor.obj of _kit_PC_character
    return m_KeyRebirthCinePlayerModel ? g_ai_EngineInterface->levelObjectGet(m_KeyRebirthCinePlayerModel) : nullptr;
}

void PlayerManager::cinePreview(OBJ* cinePlayer, SaveManager& saves) {
    // 0x102D9470. The name database entry's +0xE4 key (a third-person object of its own) is 0 in
    // all 29 shipped entries, so the template is always the outfit manager's (0x102BD420(family + 2,
    // template, shape)).
    OBJ* model = puppetTemplate(2, saves.family(), saves.kind());
    if (!model) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // [I, T102] The modifiers are copied from a duplicate of the template, which is then
    // destroyed; the DLL copies them from the template itself.
    OBJ* preview = ai.OBJ_Duplicate(model);
    if (!preview) return;

    // vt+0xAC: the copies a previous preview inserted go first, then the skeleton, the table and
    // the Shape_Manager at 0, 1 and 2 (vt+0xA0)
    cinePlayer->mdfCopiesRemove();
    cinePlayer->mdfCopy(preview, 6, 0, 0);
    cinePlayer->mdfCopy(preview, 7, 0, 1);
    cinePlayer->mdfCopy(preview, 0x45, 0, 2);

    // The survivor's voice: the characters manager's sound bank object's (0x102BCE30: its +0xF4's
    // object) sound kits of ID 0 and 1 at 3 and 4
    if (const CharactersCyclingManager* ccm = CharactersCyclingManager::instance())
        if (const ai::Model* bank = ccm->soundBankObject(); bank && bank->object) {
            cinePlayer->mdfCopy(bank->object, 0x16, 0, 3);
            cinePlayer->mdfCopy(bank->object, 0x16, 1, 4);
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
        shapes->partsShow(1, false);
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
    shapes->partsShow(8, -1 < level);
    if (-1 < level) shapes->partMaterialLevelSet(8, 0, level);
}

PlayerManager* PlayerManager::instance() { return g_instance; }

u32 PlayerManager::wogOf(i32 family) const {
    // 0x102DB6C0: the first entry of that family's value
    for (const WogData& w : wogList_)
        if (w.family == family) return w.wog;
    return 0;  // DAT_10397C98
}

std::vector<u8> PlayerManager::survivorUsed() const {
    std::vector<u8> result;
    result.reserve(m_NameDatabase.size());
    for (const NameEntry& e : m_NameDatabase) result.push_back(e.used);
    return result;
}

void PlayerManager::survivorUsedSet(const std::vector<u8>& used) {
    for (size_t i = 0; i < m_NameDatabase.size() && i < used.size(); i++) m_NameDatabase[i].used = used[i] != 0;
}

std::string PlayerManager::survivorName(const reflx::View& dna) const {
    // 0x102DA810: PlayerDna's explicit name first, then its CharacterIdInfos.
    if (const auto profile = dna.stringField("profileName"); profile && !profile->empty()) return *profile;
    const reflx::View identity = dna.structField("idInfos");
    const bool woman = identity.boolField("m_IsWoman").value_or(false);
    const auto& first = woman ? femaleNames_ : maleNames_;
    const u32 fi = identity.u32Field("m_FirstName").value_or(0);
    const u32 li = identity.u32Field("m_LastName").value_or(0);
    const std::string a = fi < first.size() ? first[fi] : "Unknown";
    const std::string b = li < lastNames_.size() ? lastNames_[li] : "Unknown";

    return a + " " + b;
}

PlayerManager::Survivor PlayerManager::survivorNext(i32 current, std::vector<u8>& used) {
    // 0x102D8FB0: starting after the old DNA's name index, skip only an entry that is
    // non-reusable and has already been used. The first three are non-reusable in the data.
    Survivor result;
    if (m_NameDatabase.empty()) return result;
    if (used.size() == m_NameDatabase.size()) survivorUsedSet(used);
    size_t index = size_t(current < 0 ? 0 : current) % m_NameDatabase.size();
    for (size_t i = 0; i < m_NameDatabase.size(); i++) {
        index = (index + 1) % m_NameDatabase.size();
        const NameEntry& e = m_NameDatabase[index];
        if (e.reusable || !e.used) break;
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

    result.spawn[2] = -1;
    for (size_t fieldIndex = 0; fieldIndex < std::size(tables); fieldIndex++) {
        const size_t count = data.arraySize(tables[fieldIndex]);
        if (!count) continue;
        const size_t choice = count == 1 ? 0 : size_t(g_zd_Random.step()) % count;
        const reflx::View element = data.element(tables[fieldIndex], choice);
        result.spawn[fieldIndex] = element.valid() ? element.i32Field("m_value").value_or(0)
                                                   : i32(data.keyElement(tables[fieldIndex], choice).value_or(0));
    }

    result.spawn[10] = i32(g_zd_Random.step() % 3);
    result.woman = result.spawn[1] == 2 || result.spawn[1] == 4;
    entry.used = true;
    used = survivorUsed();

    return result;
}

bool PlayerManager::actionAllowed(i32 set, u32 action) {
    // 0x1000A7B0. The masks (the controller's +0x8 + 8 × set, then +0xC) as 0x101997A0 fills them
    // once: set 0 every bit of both words, set 1 0x7FFF3FFF (not bits 14, 15 and 31), set 2 0x1FF,
    // set 3 none
    static constexpr u32 kMasks[4][2] = {{0xFFFFFFFFu, 0xFFFFFFFFu}, {0x7FFF3FFFu, 0}, {0x1FFu, 0}, {0, 0}};

    // The action's group: 0 below 0x100, else the highest set bit's index less 7
    i32 group = 0;
    if (action & 0xFFFFFF00u) {
        i32 bit = 31;
        while (!((action >> bit) & 1u)) bit--;
        group = bit - 7;
    }

    if (set < 0 || set > 3 || set != group) return false;
    const u32 low = action & 0xFFu;
    const u32 bit = 1u << (low & 31);
    if (low < 32) return (bit & kMasks[set][0]) != 0;
    if (low < 64) return (bit & kMasks[set][1]) != 0;

    return false;  // (past 63 the DLL's masks are both 0)
}

bool slotKeyJustPressed(i32 slot, bool force) {
    // 0x100015C0
    if (!force && g_io_Interface && !g_io_Interface->windowActive()) return false;
    if (slot < 0 || slot >= 128) return false;
    const i32 key = kSlotKeys[slot];
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (key < 0) {
        // (a mouse button: -key, the wheel's included)
        return ai.IO_MouseButtonJustPressed(-key) != 0;
    }

    return ai.IO_KeyboardKeyJustPressed(key) != 0;
}

bool PlayerManager::actionKeyHeld(u32 action) const {
    // 0x10001A80's key half: the action's key (0x10001710: its slot in the action table, then
    // 0x10355000), a key by IO_KeyboardKeyPressed, a mouse button by IO_MouseButtonPressed
    const i32 slot = keySlot(i32(action));
    if (slot < 0 || slot >= 128) return false;
    const i32 key = kSlotKeys[slot];
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (key > 0) return ai.IO_KeyboardKeyPressed(key) != 0;
    if (key < 0) return ai.IO_MouseButtonPressed(-key) != 0;

    return false;
}

bool PlayerManager::actionKeyChanged(u32 action) const {
    // 0x10001840 | 0x10001960's key half: just pressed or just released, Tab not counting with a
    // Shift held (DAT_10355078 = 9, DAT_10355080 / 84 = 160 / 161)
    const i32 slot = keySlot(i32(action));
    if (slot < 0 || slot >= 128) return false;
    const i32 key = kSlotKeys[slot];
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (key > 0) {
        const bool shift = ai.IO_KeyboardKeyPressed(160) != 0 || ai.IO_KeyboardKeyPressed(161) != 0;
        return (ai.IO_KeyboardKeyJustPressed(key) != 0 || ai.IO_KeyboardKeyJustReleased(key) != 0) &&
               !(key == 9 && shift);
    }

    if (key < 0) return ai.IO_MouseButtonJustPressed(-key) != 0 || ai.IO_MouseButtonJustReleased(-key) != 0;
    return false;
}

Player* PlayerManager::nearestPlayer(Gear::Vec3 pos, f32* distance) {
    // 0x102DB110: the four slots (+0x10C4 active, +0x10C8 the player), each player's actor's object
    // (0x1019A080: +0x44's +0x1C) at its position (vt+0x18)
#pragma clang fp contract(off)
    Player* best = nullptr;
    f32 bestD2 = 3.402822e+38f;
    for (int i = 0; i < 4; i++) {
        Player* p = slot(i);
        if (!p || !p->actor || !p->actor->object) continue;
        const Gear::Vec3 at = p->actor->object->posGet();
        const f32 d2 =
            (pos.x - at.x) * (pos.x - at.x) + (pos.y - at.y) * (pos.y - at.y) + (pos.z - at.z) * (pos.z - at.z);

        if (d2 < bestD2) {
            bestD2 = d2;
            best = p;
        }
    }

    *distance = best ? std::sqrt(bestD2) : 3.402822e+38f;
    return best;
}

void PlayerManager::playersRemove() {
    // 0x102DC5B0: slot 0 (the one single player has); its player (0x10199C60, deleted) [I] kept
    if (active_ && count_ > 0) count_--;
    active_ = false;
}

void PlayerManager::playerAdd(u32 index, i32 pad, i32 type, bool flag) {
    // 0x102DC630: none with that pad already (a slot's +0x2C, the requests' first word), room left
    // (+0x10F4 + +0x10E4 < +0x10B8), then the request (0x1026B9C0, 0x102DA610, 0x102D92C0(index, ...)).
    // [I] Single player's one slot, made now
    if (index != 0 || active_) return;
    active_ = true;
    count_++;
    player_.pad = pad;
    player_.type = type;
    player_.drc = flag;
}

void PlayerManager::playerSpawn(u32 index) {
    // 0x102D93A0: an active slot's player; 0x102DDBA0(&player) [I] not mirrored; state 1 (the
    // commander's model, +0x10C0) or m_ForceUseNetworkPlayer (the playable model, +0x10BC): the entity
    // manager's request of a copy, its callback 0x102DC1D0 making the player
    if (index >= 4 || index != 0 || !active_) return;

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
        for (int i = 0; i < 2; i++)
            if (OBJ* p = actor_->puppetContextObject(i)) {
                // 0x1025C270 releases the active puppet's Shape_Manager before destroying its
                // object. Our player replacement also retires the cached inactive puppet, whose
                // copied head is a separate world object linked through TBL_LinkCreate
                // (0x10278FD0). Give it the same 0x1027AF40 release path or that head remains
                // after the old puppet goes, detached from its table.
                if (Shape_Manager* shapes = instanceOf<Shape_Manager>(p)) shapes->release();
                ai.OBJ_DestroyRequest(p);
            }
        if (camera_) ai.OBJ_DestroyRequest(camera_->object);
        ai.OBJ_DestroyRequest(actor_->object);
        actor_ = nullptr;
        camera_ = nullptr;
        player_.actor = nullptr;
        player_.cameras[0] = nullptr;  // the camera slot 0 (0x1019A7C0), its object just destroyed
    }

    // 0x102D93A0 requests a new actor for this set-up even when the old duplicate
    // was already removed by 0x601CF0 -> 0x601BC0. Its 0x100E2BD0 spawn must
    // apply the new player's 0x101BE380 inventory once, regardless of whether
    // there was still an actor to retire here.
    spawned_ = false;

    // (the tools' start override makes the player in a state without a MapOverwriter too: a test
    // switch, Abi/Inspection.h)
    if (player_.state == 1 || forceUseNetworkPlayer_ || hasStartOverride_) createPlayer();
}

void PlayerManager::actorDestroyed(PlayableActor* actor) {
    if (actor_ != actor) return;
    actor_ = nullptr;
    camera_ = nullptr;
    player_.actor = nullptr;

    // The copied camera may already have been freed by the same sweep; cameraSet would
    // try to toggle its controls. The next spawn binds a new camera and lays out the view.
    player_.cameras.fill(nullptr);
}

void PlayerManager::playerPlace(u32 index, const Gear::Mat4& m) {
    // 0x102DC6D0: an active slot's player with an actor (+0x44): its network entity's vt+0x3C (none
    // here), else the actor's vt+0x58 with the matrix's position and axes (spawn() stands in)
    if (index != 0 || !active_ || !actor_) return;

    // The override belongs to the session's first placement, not to a player's lifetime: rebirth
    // makes another actor, whose first placement must use the destination world's start.
    const bool useOverride = hasStartOverride_ && !startOverrideUsed_;
    if (useOverride) startOverrideUsed_ = true;
    spawn(useOverride ? startOverride_ : m);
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
    player_.dnaSet(saves->characterDna());
    player_.controller = this;
    controllerRenew();  // 0x102D90A0: a new controller with its own touch and zones
    player_.actor = actor;
    actor->setPlayer(&player_);

    // 0x100E2BD0's front kick. (Its inventory and puppets are made at the spawn, spawn() below:
    // 0x100E2BD0 is the actor's vt+0x58, which 0x102DC6D0 runs at the placement, so PA+0xDB0 is 0
    // until then and the GamePad's applications wait for it.) The puppets are the DLL's SetupPuppets's
    // (0x100E2C7C at the spawn, 0x100DB2ED every frame): the first person's at the spawn, the third
    // person's when a view that has a camera of another context than 2 or 3 wants it (T100)
    actor->frontKickCreate();
    player_.cameraSet(0, camera);  // 0x1019A7C0(0, camera)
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
    if (family != 0)
        if (const CharactersCyclingManager* ccm = CharactersCyclingManager::instance())
            if (OBJ* o = ccm->outfitTemplate(family + kind, outfit)) return o;
    const char* name = kind == 1 ? kCasualMan : kind == 2 ? kCasualManThird : nullptr;

    return name ? g_ai_EngineInterface->objectGetByName(name) : nullptr;
}

Shape_Manager::SpawnData PlayerManager::survivorSpawnData() const {
    const SaveManager* saves = Universe::instance() ? &Universe::instance()->saves() : nullptr;
    if (saves)
        if (const reflx::View spawn = saves->spawnData(); spawn.valid()) return Shape_Manager::spawnDataOf(spawn);
    Shape_Manager::SpawnData d;
    d.shape = 18;

    return d;
}

void PlayerManager::spawn(const Gear::Mat4& start) {
    if (!actor_) return;

    // The transform (0x1025C850): the feet at the start's position, facing its sight, upright
    const Gear::Vec3 up = Gear::normalize({start.at(0, 2), start.at(1, 2), start.at(2, 2)});
    Gear::Vec3 sight{start.at(0, 1), start.at(1, 1), start.at(2, 1)};
    sight = Gear::normalize(sight - up * Gear::dot(sight, up));
    const Gear::Vec3 right = Gear::cross(sight, up);
    Gear::Mat4 m = Gear::Mat4::identity();
    const Gear::Vec3 axes[3] = {right, sight, up};

    for (int c = 0; c < 3; c++) {
        m.at(0, c) = axes[c].x;
        m.at(1, c) = axes[c].y;
        m.at(2, c) = axes[c].z;
        m.at(c, 3) = start.at(c, 3);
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
    if (HumanPuppet* p = actor_->puppet()) p->setMatrix(m);

    // The actor's object there too, the puppet's position and the fall's reference kept
    // (0x10255A20; the actor follows its puppet after every frame, AfterPhysics_CB)
    actor_->object->matrixSetM44(&m);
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
    if (HumanPuppet* p = actor_ ? actor_->puppet() : nullptr) p->stopDyn();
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
    const bool shift = ai.IO_KeyboardKeyPressed(160) != 0 || ai.IO_KeyboardKeyPressed(161) != 0;
    for (size_t s = 0; s < bindings_.size() && s < 128; s++) {
        const i32 key = kSlotKeys[s];
        const bool down = key > 0   ? ai.IO_KeyboardKeyPressed(key) != 0
                          : key < 0 ? ai.IO_MouseButtonPressed(-key) != 0
                                    : false;
        bool changed = false;

        if (key > 0)
            changed = (ai.IO_KeyboardKeyJustPressed(key) != 0 || ai.IO_KeyboardKeyJustReleased(key) != 0) &&
                      !(key == 9 && shift);
        else if (key < 0)
            changed = ai.IO_MouseButtonJustPressed(-key) != 0 || ai.IO_MouseButtonJustReleased(-key) != 0;
        for (u32 a : bindings_[s]) {
            if (a - 0x100 < 0x21) {
                if (down) menuHeld_[a - 0x100] = menuKeyHeld_[a - 0x100] = true;
                if (changed) menuChanged_[a - 0x100] = menuKeyChanged_[a - 0x100] = true;
            }

            if (a - 0x200 < 0x21) {
                if (down) group2Held_[a - 0x200] = true;
                if (changed) group2Changed_[a - 0x200] = true;
            }

            if (a >= action::kCount) continue;

            // An action whose binding is a short trigger press (action 9, the push) reads its
            // listener's state, which the pad's read below sets, whatever its key does
            // (0x10005070, 0x10005A50); the key only feeds that listener's timer
            if (keyBypassed(a)) continue;
            if (down) held_[a] = true;
            if (changed) changed_[a] = true;
        }
    }

    readPadActions(ai.TIME_GetDT());
}

bool PlayerManager::menuStick(Gear::Vec3* out) const {
    // 0x10004EA0 → 0x10004860 in the menus' set: stick 0 (1 with the sticks swapped, [DAT_10379E8C]
    // +0x10D1: [I] not mirrored, as for the move stick), z 0
    *out = {};
    if (actionSet_ != 1 || cinematicLocksInputs()) return false;
    if (g_io_Interface) g_io_Interface->padStick(out, player_.pad, options.leftHanded ? 1 : 0);
    auto held = [&](u32 a) { return menuKeyHeld_[a - 0x100]; };  // (the keys over the stick)
    if (held(0x111))
        out->y = 1;
    else if (held(0x112))
        out->y = -1;
    if (held(0x114))
        out->x = 1;
    else if (held(0x113))
        out->x = -1;
    out->z = 0;

    return true;
}

bool PlayerManager::menuStickRight(Gear::Vec3* out) const {
    // 0x10004EA0 for action 0x107 in the menus' set: the other stick than the move's, z 0
    *out = {};
    if (actionSet_ != 1 || cinematicLocksInputs()) return false;
    if (g_io_Interface) g_io_Interface->padStick(out, player_.pad, options.leftHanded ? 0 : 1);
    out->z = 0;

    return true;
}

bool PlayerManager::lookStick(Gear::Vec3* out) const {
    // 0x100050A0, reached through action 0x11 and its group check (0x1000A7B0).
    *out = {};
    if (actionSet_ != 0 || cinematicLocksInputs()) return false;
    if (g_io_Interface) g_io_Interface->padStick(out, player_.pad, options.leftHanded ? 0 : 1);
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
    ControlInput c;

    // 0x10004860: the dead-zoned left stick, with W/S and D/A over its axes (W and D win), while
    // the controller's set is the move's group, 0 (0x1000A7B0; in the scope's set 1 the explore
    // reads no move)
    if (g_io_Interface && actionSet_ == 0) g_io_Interface->padStick(&c.stick, player_.pad, options.leftHanded ? 1 : 0);
    if (held(action::Forward))
        c.stick.y = 1;
    else if (held(action::Back))
        c.stick.y = -1;
    if (held(action::Right))
        c.stick.x = 1;
    else if (held(action::Left))
        c.stick.x = -1;
    c.run = held(action::Run);

    // 0x100EEBC0: the U-turn's condition held (vt+0x1C) and changed (vt+0x20), i.e. just pressed
    c.uturn = held(action::UTurn) && changed(action::UTurn);

    // FUN_10196E70: IO_MouseMove, y flipped unless inverted, × mouseMul
    Gear::Vec3 move;
    g_AIFunctionTable->IO_MouseMove(&move);
    c.mouse = {move.x, move.y};
    if (!options.invertMouse) c.mouse.y = c.mouse.y * -1.0f; // 0x10196E70, universe +0x10DC
    const f32 mul = options.mouseMul();
    c.mouse = {c.mouse.x * mul, c.mouse.y * mul};
    c.padSensitivity = options.padSensitivityCoef();
    c.aimPadHeld = padButtonHeld(action::Aim);  // 0x100EFA70's binding +0x48, vt+4

    // 0x100EFA70 reads action 0x11 only in gameplay set 0. Its sole menu-set
    // fallback is action 0x107 while application 7 is current (0x102ABD10).
    // Reading the device unconditionally also rotated the actor while that same
    // stick scrolled MissionRecap. The rotation controller still applies its curves.
    const DRCManager* drc = DRCManager::instance();
    const bool padLookAllowed = actionSet_ == 0 || (actionSet_ == 1 && drc && drc->current() == DRCManager::kSniper);

    // The look reads the mouse the same way (0x100F17F9..0x100F1802: 0x10196E70(out, 1, action) with
    // action 0x11, or 0x107 under the same sniper condition): with the game's window the active one
    // (0x10001BB0) and the action allowed in the current set (0x1000A7B0)
    if (!(g_io_Interface && g_io_Interface->windowActive() && padLookAllowed)) c.mouse = {};
    Gear::Vec3 look;
    if (g_io_Interface && padLookAllowed) g_io_Interface->padStick(&look, player_.pad, options.leftHanded ? 0 : 1);
    if (options.invertY) look.y = -look.y;  // 0x100050A0, after 0x10004860
    c.padLook = {look.x, look.y};

    // 0x100EEBC0 / 0x100EFA70 only call their move/look input callbacks when
    // 0x10288D60 allows input. 0x10196E70 applies the same gate to the mouse.
    // Keep reading the device each frame, but do not pass those axes to the
    // playable controller while a cinematic owns the input lock.
    if (cinematicLocksInputs()) {
        c.stick = {};
        c.padLook = {};
        c.mouse = {};
        c.run = false;
        c.uturn = false;
    }

    return c;
}

u32 Player::weaponLevel(u32 category) const {
    // 0x1019ABE0
    if (5 < category) return 0;
    const GameManager* g = GameManager::instance();
    return g ? g->weaponLevel(category, weaponXp[category]) : 0;
}

void Player::weaponXpAdd(u32 category, i32 n) {
    // 0x1019AB40
    if (5 < category) return;
    const GameManager* g = GameManager::instance();
    const i32 before = g ? i32(g->weaponLevel(category, weaponXp[category])) : 0;  // 0x10289C40
    weaponXp[category] += n;
    const i32 after = g ? i32(g->weaponLevel(category, weaponXp[category])) : 0;
    for (i32 i = before; i < after; i++)
        if (ScoreManager* s = ScoreManager::instance())
            s->award(index, ScoreManager::kSkillLevel);  // 0x102A80E0(+0x1C, 8)
}

i32 Player::weaponProgress(u32 category) const {
    // 0x1019AC20
    if (5 < category) return -1;
    const GameManager* g = GameManager::instance();
    if (!g) return 0;
    i32 n = 0;
    i32 xp = weaponXp[category];
    const u32 level = g->weaponLevel(category, xp);  // 0x10289C40

    if (level != 4) {
        do {
            n++;
            xp++;
            if (u32(g->weaponMaxXp(category)) <= u32(xp)) return 0;  // 0x10289D20
        } while (level == g->weaponLevel(category, xp));
    }

    return n;
}

// The game player's camera slots and GamePad screen flag, which the views manager lays its views
// out from (Rabbids/Camera/ViewportManager.h; docs/player.md, Camera, The views).
void Player::cameraSet(u32 slot, CAM_BaseCamera* camera) {
    // 0x1019A7C0
    if (slot >= cameras.size()) return;
    if (CAM_BaseCamera* old = cameras[slot]) {
        old->object->controlApplySet(false);   // vt+0x6C
        old->object->controlRenderSet(false);  // vt+0x74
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
    if (DRCManager* drc = DRCManager::instance())
        if (APPQuestItems* q = drc->questItems()) q->countSet(0x208, drcLevel);

    // 0x1019A390: with the DRC manager, the applications told: the quest items' pad (0x10210D90(0x208):
    // [I] its screen's line isn't mirrored), the scanner's levels (0x101DCFF0), the minimap's (0x101EDA10)
    if (DRCManager* drc = DRCManager::instance()) {
        if (auto* aim = dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim))) aim->levelsUpdate();
        if (auto* map = dynamic_cast<MiniMap*>(drc->applicationAt(DRCManager::kMiniMap))) map->levelRead();
    }
}

}  // namespace Rabbids
