#pragma once

#include <map>
#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::CharactersCyclingManager (MNG_CharactersCycling.obj's AI, in the kit world _kit_interne;
// hash 0x83AC1D0B, registration 0x102BD9F0, size 0x100, vtable 0x1034BA50): the characters' bodies.
// It makes the zombies' (0x102BCBE0: a family's random outfit with the zombie fixed part's
// modifiers, its voice, its actor) and gives the player's puppet its fixed part and sound bank
// object (0x102BC930; docs/player.md, Objects). The outfit managers and the look's lists register
// with it (rabbids::EnumObjectManager, rabbids::EnumListEnumManager). Its reset reseeds the
// gamecode's random generator with the local time's second. docs/gameplay/zombies.md 3.1, 3.2.
namespace Rabbids {

class EnumObjectManager;
class EnumListEnumManager;
class EnumMtaManager;
class EnumColorManager;
class EnumSkinSetManager;
class EnumTextileSetManager;
class MaterialAssociationManager;

// Ours (co-op): the look a zombie's body was made with, which the host names to the guests so each shows the zombie as the host's
// spawner made it: the family and outfit its body was copied from, and the Shape_Manager's resolved picks
struct ZombieLook {
    bool known = false;
    i32 family = 0;
    i32 manager = 0;  // the family's outfit manager (Shape_Manager +0xB4)
    i32 outfit = 0;   // +0xB8
    Shape_Manager::SpawnData data;
    bool operator==(const ZombieLook& other) const {
        return family == other.family && manager == other.manager && outfit == other.outfit &&
               data.shape == other.data.shape && data.head == other.data.head && data.skinSet == other.data.skinSet &&
               data.skinColor == other.data.skinColor;
    }
};

class CharactersCyclingManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::CharactersCyclingManager";

    explicit CharactersCyclingManager(const reflx::View& manager);
    ~CharactersCyclingManager() override;

    // vt+0x10 (0x102BD840): the heads' and accessories' managers (+0xD8, +0xF0) and the maps (+0xC8,
    // +0xD0) emptied, the voices' counters (+0xF8, +0xFC) 0, and the gamecode's random generator
    // (DAT_1035C010) reseeded with the local time's second (0x103019D0: _localtime64's tm_sec)
    void reset() override;

    // vt+0x0C (0x102BD810): the AI manager's +0x8C
    void init() override;

    // [I] How the gamecode reaches the manager isn't traced for every caller: the AI manager's
    // +0x8C when there's one, else the one in the world.
    static CharactersCyclingManager* instance();

    // m_PlayerPuppetFixedPartFirst's key (0x102BC930 reads the fixed parts at +0x88 and +0x90).
    u32 playerPuppetFixedPartFirst() const { return m_PlayerPuppetFixedPartFirst; }

    // m_PlayerPuppetFixedPartThird's key (+0x88): the third-person puppet's (0x102BC930(…, 2))
    u32 playerPuppetFixedPartThird() const { return m_PlayerPuppetFixedPartThird; }

    // 0x102BC930(template, kind): the survivor's puppet of the kind (1 first person, 2 third person):
    // the template copied (its vt+0x80(0)), with the fixed part of the kind's modifiers copied in by
    // class and ID at their places in the list (vt+0xA0): the ZDEs 11, 4, 13, 14 at 2..5, the MTNs
    // 0 and 1 at 6 and 7, the DYN 0 at 2, the action kit 0 at 9, the AI 0 at 3; with a sound bank
    // object (+0xF4), its object's sound kits 0 and 1 at 13 and 14; then vt+0xB0; null for another
    // kind or without the fixed part; between them OBJ_ControlOldPosSet(1) (the old transform kept, bit 0x100).
    OBJ* puppetMake(OBJ* survivor, i32 kind) const;

    // +0xF4: the survivor's sound bank object, whose object's sound kits the puppet gets
    // (0x102BC930); set by its init (0x102BD710). Null until one is loaded.
    void setSoundBankObject(ai::Model* bank) { soundBankObject_ = bank; }
    ai::Model* soundBankObject() const { return soundBankObject_; }

    // 0x102BD260(kind, voice): the survivor's voice kit (a .wog) of a character kind (the DNA's: 1 and
    // 3 m_CharacterMaleSoundBankWogs, 2 and 4 m_CharacterFemaleSoundBankWogs) and voice index; the null
    // key for another kind. [I] The DLL doesn't check the index (0..2 from the draw)
    u32 soundBankWog(i32 kind, i32 voice) const;

    // --- The managers' registrations ---
    // 0x102BC8B0: an EnumObjectManager by its m_MngType: 1 into +0xC8 by its m_MngId (the first of
    // an id wins), 4 the heads' (+0xD8), 2 the accessories' (+0xF0)
    void enumObjectManagerAdd(EnumObjectManager* m);
    void enumObjectManagerRemove(EnumObjectManager* m);  // [I] the manager's world dropped

    // 0x102BC860: an EnumListEnumManager into +0xD0 by its m_MngType (the first of a type wins)
    void enumListAdd(EnumListEnumManager* m);

    // 0x102C70D0 / 0x102C8040 / 0x102C8520: the materials' (+0xE0), skin sets' (+0xE4) and textile
    // sets' (+0xE8) managers
    void mtaManagerSet(EnumMtaManager* m) { mta_ = m; }
    void colorManagerSet(EnumColorManager* m) { colors_ = m; }
    void skinSetManagerSet(EnumSkinSetManager* m) { skinSets_ = m; }
    void textileSetManagerSet(EnumTextileSetManager* m) { textileSets_ = m; }
    void materialAssociationsSet(MaterialAssociationManager* m) { materialAssociations_ = m; }
    EnumMtaManager* mtaManager() const { return mta_; }
    EnumColorManager* colorManager() const { return colors_; }
    EnumSkinSetManager* skinSets() const { return skinSets_; }
    EnumTextileSetManager* textileSets() const { return textileSets_; }  // 0x102BD1F0's +0xE8
    MaterialAssociationManager* materialAssociations() const { return materialAssociations_; }  // +0xEC
    EnumObjectManager* heads() const { return heads_; }              // +0xD8
    EnumObjectManager* accessories() const { return accessories_; }  // +0xF0

    // 0x102BD180(type, list): the list manager of that type picks from `list` (0x102C6850); 0
    // without one
    i32 listPick(i32 type, i32 list) const;

    // --- The zombies' bodies (docs/gameplay/zombies.md 3.1) ---
    // 0x102BCBE0: the body (0x102BCAB0), a copy of the actor template (OBJ_Duplicate), the body
    // linked to its rabbids::Actor (0x1025C7C0), the body's Shape_Manager's picks (0x1027B110(shape,
    // variant, head, 0, 0, 0): the spawner's -1, -1, 0, a random variant and a picked head) and
    // set-up (0x10278FD0(0, body, 0, 1)); the actor's object, null when something is missing
    // Ours (co-op): `made` takes the look the body ended with (its family, outfit and the Shape_Manager's resolved picks) and
    // `forced`, when given, is a look to make it with instead of picking one (a guest makes the host's zombie as the host's was)
    OBJ* zombieMake(OBJ* actorTemplate, const std::vector<i32>& familySet, i32 outfit, i32 shape, i32 variant, i32 head,
                    const ZombieLook* forced = nullptr, ZombieLook* made = nullptr);

    // 0x10236ED0 -> 0x102DB3C0 / 0x102BD420 / 0x102BD4A0: a dead player's
    // character kit uses manager family+2 (human) or family+3 (infected).
    // The body's Shape_Manager takes the DNA's spawn data (0x1026D7E0, 0x1026E7C0, 0x1027B0D0(…, 0):
    // the survivor's shape, head, skin and outfit materials, no picks), its family (+0xB4), and its
    // set-up (0x10278FD0(0, body, 2 uninfected / 0 infected, no accessories))
    OBJ* playerZombieMake(OBJ* actorTemplate, i32 family, i32 outfit, const Shape_Manager::SpawnData& look,
                          bool infected);

    // 0x102BCAB0: a family of the set (the generator's next value modulo its size), its outfit
    // manager (+0xC8 by 0x102BCEA0's id), the outfit `outfit` of it (0x102C7850) or a weighted one
    // (0x102C78B0), copied (its vt+0x80(0)), the zombie fixed part's modifiers put in (0x102BD620),
    // the Shape_Manager's family and outfit (+0xB4, +0xB8), the voice (0x102BD720); the body, null
    // when something is missing
    OBJ* bodyMake(const std::vector<i32>& familySet, i32 outfit, const ZombieLook* forced = nullptr,
                  i32* familyMade = nullptr);

    // 0x102BCC80: a special zombie (docs/gameplay/zombie_types.md 2): the body a copy of
    // m_SpecialsZombies' puppet for `special` (0x102BD340), the zombie fixed part's modifiers put
    // in (0x102BD620), a copy of the actor template linked to it (0x1025C7C0), the body's
    // Shape_Manager's family manager (+0xB4 = 0x102BCEA0(special)), picks and set-up, and its voice
    // (0x102BD720, male, the armored banks for 22) unless the body has its own voice kit (ID 0);
    // the actor's object, null when something is missing (what was made is destroyed)
    OBJ* specialMake(OBJ* actorTemplate, i32 special, const ZombieLook* forced = nullptr, ZombieLook* made = nullptr);

    // 0x102BCEA0: a family's outfit manager id (m_MngId)
    static i32 familyManagerId(i32 family);

    // 0x102BD420(key, …, &outfit): the outfit manager of `key` (+0xC8: the family plus the kind, 1
    // a survivor's first person, 2 its third person or an uninfected former survivor, 3 an infected
    // one), its outfit `outfit` (0x102C7850) or, for 0, a weighted pick (0x102C78A0); null without
    OBJ* outfitTemplate(i32 key, i32 outfit) const;

private:
    // 0x102BD620: the fixed part's modifiers copied into the body (vt+0xA0) by class and id at their
    // places, OBJ_ControlOldPosSet(1), vt+0xB0
    static void fixedPartInsert(OBJ* fixedPart, OBJ* body);

    // 0x102BD720: the voice's bank object (the armored ones at random, else the male or female
    // ones in turn), its sound kit 0 merged in (OBJ_MdfMergeById), then the fixed part's kit 1 at
    // 0x10 (vt+0xA0)
    void voiceMerge(OBJ* body, OBJ* fixedPart, bool male, bool armored);

    // The registration's fields (reflected: the game's own spelling), read by the constructor
    u32 m_PlayerPuppetFixedPartThird = 0;  // +0x88 m_PlayerPuppetFixedPartThird
    u32 m_PlayerPuppetFixedPartFirst = 0;  // +0x90 m_PlayerPuppetFixedPartFirst
    u32 m_ZombiePuppetFixedPart = 0;       // +0x80 m_ZombiePuppetFixedPart
    std::vector<u32> m_SoundBanks;         // +0x30 m_SoundBanks
    std::vector<u32> m_FemaleSoundBanks;   // +0x40 m_FemaleSoundBanks
    std::vector<u32> m_ArmoredSoundBanks;  // +0x50 m_ArmoredSoundBanks
    std::vector<u32> m_CharacterMaleSoundBankWogs;    // +0xA8 m_CharacterMaleSoundBankWogs (+0xAC data)
    std::vector<u32> m_CharacterFemaleSoundBankWogs;  // +0xB8 m_CharacterFemaleSoundBankWogs (+0xBC data)

    // +0x98 m_SpecialsZombies (rabbids::CharacterInfos {m_Family, m_ZombiePuppet}), in file order
    // (0x102BD340 takes the first of a family)
    std::vector<std::pair<i32, u32>> specials_;

    // Recovered state
    ai::Model* soundBankObject_ = nullptr;                        // +0xF4
    std::map<i32, EnumObjectManager*> outfits_;                   // +0xC8
    std::map<i32, EnumListEnumManager*> lists_;                   // +0xD0
    EnumObjectManager* heads_ = nullptr;                          // +0xD8
    EnumObjectManager* accessories_ = nullptr;                    // +0xF0
    EnumMtaManager* mta_ = nullptr;                               // +0xE0
    EnumColorManager* colors_ = nullptr;                          // +0xDC
    EnumSkinSetManager* skinSets_ = nullptr;                      // +0xE4
    EnumTextileSetManager* textileSets_ = nullptr;                // +0xE8
    MaterialAssociationManager* materialAssociations_ = nullptr;  // +0xEC
    i32 maleVoice_ = 0;                                           // +0xF8: the male voices' round-robin counter
    i32 femaleVoice_ = 0;                                         // +0xFC: the female voices' round-robin counter
};

}  // namespace Rabbids
