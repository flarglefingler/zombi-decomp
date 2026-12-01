// CharactersCyclingManager: builds the characters' bodies (rabbids::CharactersCyclingManager, hash 0x83AC1D0B).
//   - a zombie's outfit (bodyMake, zombieMake, specialMake) and a dead player's (playerZombieMake): a copy of an outfit
//     template with the zombie fixed part's modifiers put in (fixedPartInsert) and a voice (voiceMerge);
//   - the survivor's puppet (puppetMake): the survivor copied with the player fixed part's modifiers;
//   - the registries the outfit managers and the look's lists add themselves to (outfits_, lists_, heads_, ...).
// Specified in docs/gameplay/zombies.md 3.1, 3.2 and docs/player.md (Objects).

#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"

#include "Gear/Logging/Log.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Outfits/EnumManagers.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

namespace {

CharactersCyclingManager* g_instance = nullptr;

// The component classes 0x102BD620, 0x102BD720 and 0x102BC930 copy
constexpr i32 kZde = 0x13;
constexpr i32 kMtn = 0x44;
constexpr i32 kDyn = 0x15;
constexpr i32 kActionKit = 0xF;
constexpr i32 kAi = 0x45;
constexpr i32 kSoundKit = 0x16;

// The ids of the fixed parts' modifiers within their class (docs/gameplay/zombies.md 3.1: the zombie fixed part's
// ZDEs 11, 4, 13, 14, its MTN 0 the capsule and 1 the ragdoll's skeleton, its AI 0 the BunnyPuppet, 1 SoundLimit and
// 2 AimingHelper)
constexpr i32 kZdeId11 = 0xB;
constexpr i32 kZdeId4 = 4;
constexpr i32 kZdeId13 = 0xD;
constexpr i32 kZdeId14 = 0xE;

// The places of the zombie fixed part's modifiers in the body's list (0x102BD620) that are not small digits
constexpr i32 kAimingHelperPlace = 0xB;  // its AI 2, AimingHelper
constexpr i32 kVoiceFixedKitPlace = 0x10;  // its sound kit 1, after the voice's kit (0x102BD720)

// The places of the player fixed part's sound kits in the survivor's puppet (0x102BC930)
constexpr i32 kPlayerSoundKit0Place = 0xD;
constexpr i32 kPlayerSoundKit1Place = 0xE;

// The kinds of survivor puppet puppetMake (0x102BC930) is asked for
constexpr i32 kPuppetFirstPerson = 1;
constexpr i32 kPuppetThirdPerson = 2;

// An EnumObjectManager's m_MngType (0x102BC8B0)
constexpr i32 kManagerOutfits = 1;
constexpr i32 kManagerAccessories = 2;
constexpr i32 kManagerHeads = 4;

// The families the voices and outfits single out (0x102BCC80, 0x102BD4A0, 0x102BCAB0)
constexpr i32 kFamilyArmored = 0x16;  // 22: the armored special, whose voice is drawn from the armored banks
constexpr i32 kFamilyBeefEaters = 0x1B;  // the BeefEaters, whose outfit 2 is "Blue", not the female one
constexpr i32 kFemaleOutfit = 2;  // the outfit whose body takes a female voice

// A dead player's character kit uses the outfit manager family + 2 (uninfected former survivor) or + 3 (infected)
// (0x102DB3C0, 0x102BD420)
constexpr i32 kUninfectedManagerOffset = 2;
constexpr i32 kInfectedManagerOffset = 3;

// [I] The id of our own coded log message "no outfit manager for the family" (bodyMake, 0x102BCAB0): the DLL's own
// message, if it has one, isn't traced
constexpr i32 kLogNoOutfitManager = 9005;

std::vector<u32> keys(const reflx::View& view, const char* name) {
    std::vector<u32> out;
    for (size_t i = 0, count = view.arraySize(name); i < count; i++) {
        if (auto key = view.keyElement(name, i)) out.push_back(*key);
    }

    return out;
}

}  // namespace

CharactersCyclingManager::CharactersCyclingManager(const reflx::View& manager) {
    Tuning tuning(manager, kClassName);
    m_PlayerPuppetFixedPartThird = tuning.readKey("m_PlayerPuppetFixedPartThird");
    m_PlayerPuppetFixedPartFirst = tuning.readKey("m_PlayerPuppetFixedPartFirst");
    m_ZombiePuppetFixedPart = tuning.readKey("m_ZombiePuppetFixedPart");
    m_SoundBanks = keys(manager, "m_SoundBanks");
    m_FemaleSoundBanks = keys(manager, "m_FemaleSoundBanks");
    m_ArmoredSoundBanks = keys(manager, "m_ArmoredSoundBanks");
    m_CharacterMaleSoundBankWogs = keys(manager, "m_CharacterMaleSoundBankWogs");
    m_CharacterFemaleSoundBankWogs = keys(manager, "m_CharacterFemaleSoundBankWogs");
    for (size_t i = 0, count = manager.arraySize("m_SpecialsZombies"); i < count; i++) {
        const reflx::View entry = manager.element("m_SpecialsZombies", i);  // rabbids::CharacterInfos
        specials_.emplace_back(entry.i32Field("m_Family").value_or(0), entry.keyField("m_ZombiePuppet").value_or(0));
    }
}

u32 CharactersCyclingManager::soundBankWog(i32 kind, i32 voice) const {
    // 0x102BD260
    const std::vector<u32>* list = (kind == 3 || kind == 1)   ? &m_CharacterMaleSoundBankWogs
                                   : (kind == 4 || kind == 2) ? &m_CharacterFemaleSoundBankWogs
                                                              : nullptr;

    if (!list || voice < 0 || size_t(voice) >= list->size()) return 0;  // DAT_10397C98

    return (*list)[size_t(voice)];
}

CharactersCyclingManager::~CharactersCyclingManager() {
    if (g_instance == this) g_instance = nullptr;
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->characters() == this) {
        aiManager->charactersSet(nullptr);
    }
}

void CharactersCyclingManager::reset() {
    // 0x102BD840
    heads_ = accessories_ = nullptr;  // +0xD8 .. +0xEC (and +0xF0)
    mta_ = nullptr;
    colors_ = nullptr;
    skinSets_ = nullptr;
    textileSets_ = nullptr;  // +0xE8
    materialAssociations_ = nullptr;  // +0xEC
    outfits_.clear();  // (0x1012C2C0 on the two maps)
    lists_.clear();
    maleVoice_ = femaleVoice_ = 0;  // +0xF8, +0xFC
    g_zd_Random.state = u32(localSecond());  // 0x103019D0: tm_sec
}

void CharactersCyclingManager::init() {
    // vt+0x0C (0x102BD810): the AI manager's +0x8C
    g_instance = this;
    if (AIManager* aiManager = AIManager::instance()) aiManager->charactersSet(this);
}

CharactersCyclingManager* CharactersCyclingManager::instance() {
    if (const AIManager* aiManager = AIManager::instance(); aiManager && aiManager->characters()) {
        return aiManager->characters();
    }

    return g_instance;
}

void CharactersCyclingManager::enumObjectManagerAdd(EnumObjectManager* manager) {
    // 0x102BC8B0
    if (!manager) return;

    switch (manager->type()) {
        case kManagerOutfits:
            outfits_.emplace(manager->id(), manager);
            break;  // (an id already there keeps its manager)
        case kManagerHeads:
            heads_ = manager;
            break;
        case kManagerAccessories:
            accessories_ = manager;
            break;
        default:
            break;
    }
}

void CharactersCyclingManager::enumObjectManagerRemove(EnumObjectManager* manager) {
    for (auto it = outfits_.begin(); it != outfits_.end();) {
        it = it->second == manager ? outfits_.erase(it) : std::next(it);
    }

    if (heads_ == manager) heads_ = nullptr;
    if (accessories_ == manager) accessories_ = nullptr;
}

void CharactersCyclingManager::enumListAdd(EnumListEnumManager* manager) {
    // 0x102BC860
    if (manager) lists_.emplace(manager->type(), manager);
}

i32 CharactersCyclingManager::listPick(i32 type, i32 list) const {
    // 0x102BD180
    auto it = lists_.find(type);

    return it == lists_.end() ? 0 : it->second->pick(list);
}

i32 CharactersCyclingManager::familyManagerId(i32 family) {
    // 0x102BCEA0: the DLL's table, family -> the family's outfit manager id (m_MngId); 0 for any other family
    switch (family) {
        case 0:
            return 3;
        case 1:
            return 4;
        case 2:
            return 5;
        case 3:
            return 2;
        case 4:
            return 6;
        case 5:
            return 1;
        case 10:
            return 10;
        case 0xB:
            return 9;
        case 0xC:
            return 0xB;
        case 0xD:
            return 8;
        case kFamilyArmored:
            return 0x44;
        case 0x17:
            return 0x46;
        case 0x18:
            return 7;
        case 0x19:
            return 0x45;
        case 0x1A:
            return 0x12;
        case kFamilyBeefEaters:
            return 0x10;
        case 0x1C:
            return 0x11;
        case 0x1D:
            return 0x13;
        case 0x1E:
            return 0x14;
        case 0x1F:
            return 0x15;
        case 0x20:
            return 0x37;
        case 0x21:
            return 0x36;
        case 0x22:
            return 0x38;
        case 0x23:
            return 0x43;
        case 0x24:
            return 0x41;
        case 0x25:
            return 0x42;
        default:
            return 0;
    }
}

OBJ* CharactersCyclingManager::zombieMake(OBJ* actorTemplate, const std::vector<i32>& familySet, i32 outfit, i32 shape,
                                          i32 variant, i32 head, const ZombieLook* forced, ZombieLook* made) {
    // 0x102BCBE0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 familyMade = 0;
    OBJ* body = bodyMake(familySet, outfit, forced, &familyMade);
    if (!body) return nullptr;

    OBJ* actorObject = ai.OBJ_Duplicate(actorTemplate);
    if (!actorObject) return nullptr;

    Actor* actor = instanceOf<Actor>(actorObject);  // 0x10090330 (hash 0xF3DCCF95)
    if (!actor) return nullptr;

    if (Puppet* puppet = instanceOf<Puppet>(body)) actor->puppetSet(puppet);  // 0x1025C7C0 (0x10140E70)
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body)) {  // 0x100717C0
        if (forced && forced->known)
            shapes->spawnDataForce(forced->data);  // ours (co-op): the host's picks, hat and accessory included
        else
            shapes->picksMake(shape, variant, head, 0, 0, 0);  // 0x1027B110(param_4, param_5, param_6, 0, 0, 0)
        shapes->puppetSetup(nullptr, body, 0, true);  // 0x10278FD0(0, body, 0, 1)
        if (made) *made = {true, familyMade, shapes->familyManager(), shapes->outfitId(), shapes->spawnDataGet()};
    }

    return actorObject;
}

OBJ* CharactersCyclingManager::outfitTemplate(i32 key, i32 outfit) const {
    // 0x102BD420
    auto it = outfits_.find(key);
    if (it == outfits_.end() || !it->second) return nullptr;

    return outfit ? it->second->objectById(outfit) : it->second->pick(&outfit);
}

OBJ* CharactersCyclingManager::playerZombieMake(OBJ* actorTemplate, i32 family, i32 outfit,
                                                const Shape_Manager::SpawnData& look, bool infected) {
    // 0x102DB3C0 first checks the selected name's m_ZombieKey. The shipped Mng_Player entries
    // have zero keys, so 0x102BD420 selects from the character kit's outfit manager at
    // family + mode (mode 3 for the infected former survivor, 2 for the uninfected fake).
    auto it = outfits_.find(family + (infected ? kInfectedManagerOffset : kUninfectedManagerOffset));
    if (it == outfits_.end()) return nullptr;

    OBJ* model = outfit ? it->second->objectById(outfit) : it->second->pick(&outfit);
    if (!model) return nullptr;

    OBJ* body = model->duplicate(false);
    if (!body) return nullptr;

    OBJ* fixedPart = m_ZombiePuppetFixedPart ? g_ai_EngineInterface->objectGet(m_ZombiePuppetFixedPart) : nullptr;
    fixedPartInsert(fixedPart, body);  // 0x102BD4A0 -> 0x102BD620

    OBJ* actorObject = g_AIFunctionTable->OBJ_Duplicate(actorTemplate);
    Actor* actor = actorObject ? instanceOf<Actor>(actorObject) : nullptr;
    if (!actor) {
        g_AIFunctionTable->OBJ_DestroyRequest(body);
        if (actorObject) g_AIFunctionTable->OBJ_DestroyRequest(actorObject);

        return nullptr;
    }

    if (Puppet* puppet = instanceOf<Puppet>(body)) actor->puppetSet(puppet);
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body)) {
        shapes->familyManagerSet(family);  // 0x102BD4A0, Shape_Manager +0xB4

        // 0x102BD4A0: 0x1026E7C0's ECX is the saved CharacterDNA (EBX at
        // 0x102BD542), which copies its entire m_SpawnData. The family word
        // goes into Shape_Manager +0xB4; the infected mode changes the outfit
        // template, not the saved head/skin selections here.
        shapes->spawnDataSet(look);
        shapes->puppetSetup(nullptr, body, infected ? 0 : 2, false);  // 0x10278FD0(0, body, kind, 0)
    }

    if (AIManager::instance() && instanceOf<BunnyPuppet>(body)) {
        voiceMerge(body, fixedPart, outfit != kFemaleOutfit || family == kFamilyBeefEaters, false);  // 0x102BD4A0
    }

    return actorObject;
}

OBJ* CharactersCyclingManager::specialMake(OBJ* actorTemplate, i32 special, const ZombieLook* forced,
                                           ZombieLook* made) {
    // 0x102BCC80
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (special == -1) return nullptr;

    // 0x102BD340: the first entry of that family, its puppet's object when it's loaded
    OBJ* specialTemplate = nullptr;
    for (const auto& [family, key] : specials_) {
        if (family == special) {
            specialTemplate = key ? g_ai_EngineInterface->objectGet(key) : nullptr;
            break;
        }
    }

    if (!specialTemplate) return nullptr;

    OBJ* body = specialTemplate->duplicate(false);  // vt+0x80(0)
    if (!body) return nullptr;

    OBJ* fixedPart = m_ZombiePuppetFixedPart ? g_ai_EngineInterface->objectGet(m_ZombiePuppetFixedPart) : nullptr;
    fixedPartInsert(fixedPart, body);

    OBJ* actorObject = ai.OBJ_Duplicate(actorTemplate);
    if (!actorObject) {
        ai.OBJ_DestroyRequest(body);

        return nullptr;
    }

    Actor* actor = instanceOf<Actor>(actorObject);  // 0x10090330
    if (!actor) {
        ai.OBJ_DestroyRequest(body);
        ai.OBJ_DestroyRequest(actorObject);

        return nullptr;
    }

    if (Puppet* puppet = instanceOf<Puppet>(body)) actor->puppetSet(puppet);  // 0x1025C7C0
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body)) {  // 0x100717C0
        shapes->familyManagerSet(familyManagerId(special));  // +0xB4 = 0x102BCEA0
        if (forced && forced->known)
            shapes->spawnDataForce(forced->data);  // ours (co-op): the host's picks, hat and accessory included
        else
            shapes->picksMake(-1, -1, 0, 0, 0, 0);  // 0x1027B110
        shapes->puppetSetup(nullptr, body, 0, true);  // 0x10278FD0(0, body, 0, 1)
        if (made) *made = {true, special, shapes->familyManager(), shapes->outfitId(), shapes->spawnDataGet()};
    }

    // The voice (with the AI manager, DAT_1038D7B4): a rabbids::BunnyPuppet (0x1002DCE0) without a
    // sound kit of ID 0 of its own (OBJ_MDFGetByID(body, 0x16, 0)) gets the male round's, or the
    // armored banks' for 22 (0x102BD720(puppet, fixed part, 1, special == 0x16))
    if (AIManager::instance() && instanceOf<BunnyPuppet>(body) && !ai.OBJ_MDFGetByID(body, kSoundKit, 0)) {
        voiceMerge(body, fixedPart, true, special == kFamilyArmored);
    }

    return actorObject;
}

OBJ* CharactersCyclingManager::bodyMake(const std::vector<i32>& familySet, i32 outfit, const ZombieLook* forced,
                                        i32* familyMade) {
    // 0x102BCAB0
    const i32 familyCount = i32(familySet.size());
    if (familyCount < 1) return nullptr;

    const i32 family =
        forced && forced->known ? forced->family : familySet[size_t(i32(g_zd_Random.step()) % familyCount)];
    if (familyMade) *familyMade = family;
    if (forced && forced->known) outfit = forced->outfit;  // ours (co-op): the host's outfit, not a weighted pick

    // 0x102BD3A0: the outfit manager of the family, then the outfit by its id or by weight
    auto it = outfits_.find(familyManagerId(family));
    if (it == outfits_.end()) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, kLogNoOutfitManager,
                       "rabbids::CharactersCyclingManager: no outfit manager for family %d (id %d)", family,
                       familyManagerId(family));

        return nullptr;
    }

    i32 id = outfit;
    OBJ* outfitObject = outfit != 0 ? it->second->objectById(outfit) : it->second->pick(&id);
    if (!outfitObject) return nullptr;

    OBJ* body = outfitObject->duplicate(false);  // vt+0x80(0)
    if (!body) return nullptr;

    OBJ* fixedPart = m_ZombiePuppetFixedPart ? g_ai_EngineInterface->objectGet(m_ZombiePuppetFixedPart) : nullptr;
    fixedPartInsert(fixedPart, body);
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body)) {
        shapes->familySet(familyManagerId(family), id);  // +0xB4, +0xB8
    }

    // The voice, for a rabbids::BunnyPuppet (0x1002DCE0, hash 0xC69212B6): male unless the outfit is
    // 2 (the female one) of a family other than 0x1B (the BeefEaters, whose 2 is "Blue")
    if (AIManager::instance() && instanceOf<BunnyPuppet>(body)) {
        voiceMerge(body, fixedPart, id != kFemaleOutfit || family == kFamilyBeefEaters, false);
    }

    return body;
}

void CharactersCyclingManager::fixedPartInsert(OBJ* fixedPart, OBJ* body) {
    // 0x102BD620: (class, id within the class, place in the body's list)
    body->mdfCopy(fixedPart, kZde, kZdeId11, 1);
    body->mdfCopy(fixedPart, kZde, kZdeId4, 2);
    body->mdfCopy(fixedPart, kZde, kZdeId13, 3);
    body->mdfCopy(fixedPart, kZde, kZdeId14, 4);
    body->mdfCopy(fixedPart, kMtn, 0, 6);
    body->mdfCopy(fixedPart, kMtn, 1, 7);
    body->mdfCopy(fixedPart, kDyn, 0, 1);
    body->mdfCopy(fixedPart, kActionKit, 0, 1);
    body->mdfCopy(fixedPart, kAi, 1, 8);
    body->mdfCopy(fixedPart, kAi, 2, kAimingHelperPlace);
    body->mdfCopy(fixedPart, kAi, 0, 0);
    g_AIFunctionTable->OBJ_ControlOldPosSet(body, 1);
    body->reinit();  // vt+0xB0
}

void CharactersCyclingManager::voiceMerge(OBJ* body, OBJ* fixedPart, bool male, bool armored) {
    // 0x102BD720
    u32 bank = 0;
    bool found = false;
    if (armored) {
        if (!m_ArmoredSoundBanks.empty()) {
            const i32 bankCount = i32(m_ArmoredSoundBanks.size());
            bank = m_ArmoredSoundBanks[size_t(i32(g_zd_Random.step()) % bankCount)];
            found = true;
        }
    } else if (male) {
        if (!m_SoundBanks.empty()) {
            bank = m_SoundBanks[size_t(maleVoice_)];
            maleVoice_ = (maleVoice_ + 1) % i32(m_SoundBanks.size());
            found = true;
        }
    } else if (!m_FemaleSoundBanks.empty()) {
        bank = m_FemaleSoundBanks[size_t(femaleVoice_)];
        femaleVoice_ = (femaleVoice_ + 1) % i32(m_FemaleSoundBanks.size());
        found = true;
    }

    if (found) {
        OBJ* bankObject = bank ? g_ai_EngineInterface->objectGet(bank) : nullptr;
        g_AIFunctionTable->OBJ_MdfMergeById(body, bankObject, kSoundKit, 0);
    }

    body->mdfCopy(fixedPart, kSoundKit, 1, kVoiceFixedKitPlace);  // vt+0xA0
}

OBJ* CharactersCyclingManager::puppetMake(OBJ* survivor, i32 kind) const {
    // 0x102BC930
    if (!survivor) return nullptr;

    const u32 key = kind == kPuppetFirstPerson   ? m_PlayerPuppetFixedPartFirst
                    : kind == kPuppetThirdPerson ? m_PlayerPuppetFixedPartThird
                                                 : 0;  // +0x90 / +0x88
    OBJ* fixedPart = key ? g_ai_EngineInterface->objectGet(key) : nullptr;

    if (!fixedPart) return nullptr;

    OBJ* puppet = survivor->duplicate(false);
    if (!puppet) return nullptr;

    // (class, id within the class, place in the puppet's list)
    puppet->mdfCopy(fixedPart, kZde, kZdeId11, 2);
    puppet->mdfCopy(fixedPart, kZde, kZdeId4, 3);
    puppet->mdfCopy(fixedPart, kZde, kZdeId13, 4);
    puppet->mdfCopy(fixedPart, kZde, kZdeId14, 5);
    puppet->mdfCopy(fixedPart, kMtn, 0, 6);
    puppet->mdfCopy(fixedPart, kMtn, 1, 7);
    puppet->mdfCopy(fixedPart, kDyn, 0, 2);
    puppet->mdfCopy(fixedPart, kActionKit, 0, 9);
    puppet->mdfCopy(fixedPart, kAi, 0, 3);
    if (soundBankObject_) {
        puppet->mdfCopy(soundBankObject_->object, kSoundKit, 0, kPlayerSoundKit0Place);
        puppet->mdfCopy(soundBankObject_->object, kSoundKit, 1, kPlayerSoundKit1Place);
    }

    g_AIFunctionTable->OBJ_ControlOldPosSet(puppet, 1);  // (0x102BC930's own call: the old transform kept)
    puppet->reinit();

    return puppet;
}

}  // namespace Rabbids
