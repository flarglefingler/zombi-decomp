#pragma once

#include <array>
#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::ItemsDropManager (hash 0x7F91DAD7, size 0x290, registration 0x102CB8F0, constructor
// 0x102C99D0, vtable 0x1034C8C8; base rabbids::AIMng; MNG_ItemsDrop.obj in _kit_interne, the AI
// manager's +0xA0, set by its reset): the zombies' random items. A zombie registers at its start
// (0x1009B4D0 -> 0x102C9F40) unless its spawner gave it its items only (m_ItemPolicy 1) or it's a
// previous survivor's; five seconds after the last one registered, the player's need is decided
// (health, ammunition or neither, 0x102CAD20) and that need's data deals items into the registered
// bodies' loot (0x102CA290): how many over the curve of the zombies' count, of which categories,
// of which types the player has seen, the special zombies first, at most m_NbMaxItemsbyZombie each.
// docs/gameplay/loot.md 6.1.
// Was: items_drop_manager.h / items_drop_manager.cpp (moved only).
namespace Rabbids {

class ItemsDropManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ItemsDropManager";

    // 0x102C99D0 with the reflected fields (the instance's over rabbids_ItemsDropManager.rflxi)
    explicit ItemsDropManager(const reflx::View& values);
    ~ItemsDropManager() override;

    // The AI manager's +0xA0, null without one
    static ItemsDropManager* instance();

    // vt+0x10 (0x102CB690): the seen types to list again (+0x288), the lists emptied, the AI manager's
    // +0xA0 this, the timer and the corpses' count 0
    void reset() override;

    // vt+0x1C (0x102CB0F0): once after the reset the seen types listed (+0x270); the timer (+0x280)
    // counted; past 5 s, with the game player's actor and inventory and a zombie registered, the need
    // (+0x40) decided and its data dealt, the timer 0; then the lists emptied and the corpses' count 0;
    // each update the simulation's probabilities (0x102CB020)
    void update(f32 dt) override;

    // 0x102C9F40: a zombie's object (not a previous survivor's, with a loot container) into the special
    // zombies' list (+0x22C, 0x10054120) or the others' (+0x21C), the timer 0, a body that's kept
    // (m_KeepCadaver) counted (+0x284)
    void zombieRegister(OBJ* object);

private:
    // The item categories of a need's data: medicines and food, ammunition, shooting weapons,
    // throwing weapons, traps (the five m_CategoryProba entries, type lists and maxima)
    static constexpr size_t kCategoryCount = 5;

    // rabbids::WeightedItem (0xC)
    struct WeightedItem {
        i32 type = -1;       // +0 m_ItemType
        f32 weight = 0;      // +4 m_Weight
        i32 quantity = 0;    // +8 m_Quantity
    };

    // rabbids::PlayerNeedsData (0x98)
    struct NeedData {
        // m_NbItemsProba (rabbids::ProbabilitiesNbItems, +0)
        MathCurve* curve = nullptr;  // +0 m_ProbaCurve
        bool simulate = false;       // +8 m_SimulateProba
        i32 nbZombies = 0;           // +0xC m_NbZombies
        std::vector<f32> probas;     // +0x10 m_Probas

        // m_CategoryProba (rabbids::ProbabilitesItemsCategories, +0x20): medicines and food,
        // ammunition, shooting weapons, throwing weapons, traps
        std::array<f32, kCategoryCount> categories{};

        // +0x34..+0x74: m_Medipack_Food_TypeProba, m_Ammo_, m_Shooting_Weapon_, m_Throwing_Weapon_,
        // m_Trap_TypeProba
        std::array<std::vector<WeightedItem>, kCategoryCount> types;

        // m_NbMaxItemsBySpawn (rabbids::NbMaxItemsCategoriesBySpawn, +0x84), −1 none
        std::array<i32, kCategoryCount> maxBySpawn{};
    };

    static NeedData needRead(const reflx::View& values);

    // 0x102CAD20: 0 the health (below m_HealthRatio_Min_Need_Health without a medicine), 1 the
    // ammunition (every gun's rounds and ammunition at most max(m_NbAmmoMin, its pickup's count ×
    // m_AmmonRatio_Min_Need_Ammo)), else 2; the guns, their inventory entries, their rounds and the
    // medicines counted on the way
    i32 decide();

    // One item of a deal: its type and its quantity
    struct Drop {
        i32 type;
        i32 quantity;
    };

    // 0x102CA290: `count` zombies' worth of items dealt from `need`
    void deal(const NeedData& need, i32 count);

    // The steps of deal(), in its order (each cites its part of 0x102CA290)
    // How many items: the first count whose cumulated probability passes the table's next value;
    // 0 for none (also when the table's draw passes the last probability)
    i32 itemCountDraw(const NeedData& need, i32 count);

    // Each item's category by its probability, the categories whose maximum is reached left out;
    // false when the categories' probabilities sum to nothing
    bool categoriesDraw(const NeedData& need, i32 items, std::vector<i32>& counts);

    // Each category's items: a type by the weights, its quantity
    std::vector<Drop> dropsDraw(const NeedData& need, const std::vector<i32>& counts);

    // The special zombies first, one drop each in their order; the drops given
    i32 dropsToSpecial(const std::vector<Drop>& drops);

    // Then the rest at random, from `given` on
    void dropsToRandom(const std::vector<Drop>& drops, i32 given);

    // 0x102CAB40: the item counts' probabilities, m_NbMaxItemsbyZombie × count + 1 of them from the
    // curve (each the mean of two samples, the second at most 1), normalised
    void countProbabilities(const NeedData& need, std::vector<f32>& out, i32 count) const;

    // 0x102C9FD0: a category's weights: a type a held gun takes for ammunition (once) × the current
    // weapons' factor; a type not seen 0
    void weightsAdjust(std::vector<f32>& weights, const std::vector<WeightedItem>& list) const;

    // 0x102CA150: the values over `sum` (its own sum for −1)
    static void normalise(std::vector<f32>& values, f32 sum);

    // 0x102CB020: a need's simulation asked (m_SimulateProba with a curve and a zombies' count): its
    // m_Probas made for the count, the request cleared
    void simulationUpdate();

    // 0x102CB3E0: the type's template pickup's m_Pickable_CapacityMax (+0x438), 0 without
    i32 capacityMax(i32 type) const;

    // The reflected fields
    f32 m_DecisionSettings = 0.3f;     // +0x30 m_DecisionSettings.m_HealthRatio_Min_Need_Health
    f32 m_AmmonRatio_Min_Need_Ammo = 1.0f;       // +0x34 m_AmmonRatio_Min_Need_Ammo
    i32 m_NbAmmoMin = 4;             // +0x38 m_NbAmmoMin
    f32 m_CorpseRatio = 0.5f;        // +0x3C m_CorpseRatio
    i32 m_PlayerNeeds = 2;           // +0x40 m_PlayerNeeds: the last decision
    std::array<NeedData, 3> m_Need_HP_Data; // +0x44 m_Need_HP_Data, +0xDC m_Need_Ammo_Data, +0x17C m_Undefined_Data
    MathCurve* m_AmmoQuantity_Curve = nullptr;  // +0x174 m_AmmoQuantity_Curve
    u32 m_NbMaxItemsbyZombie = 2;    // +0x214 m_NbMaxItemsbyZombie
    f32 m_CurrentWeaponsFactor = 3;  // +0x218 m_CurrentWeaponsFactor

    // The state
    std::vector<OBJRef*> ordinary_;  // +0x21C (count +0x224)
    std::vector<OBJRef*> special_;   // +0x22C (count +0x234)
    std::vector<i32> guns_;             // +0x240 (count +0x244): the held guns' types
    std::vector<i32> gunEntries_;       // +0x250: their inventory entries
    std::vector<i32> gunRounds_;        // +0x260: their rounds and ammunition
    std::vector<i32> seen_;             // +0x270 (count +0x274): the droppable types seen
    i32 medicines_ = 0;                 // +0x27C
    f32 timer_ = 0;                     // +0x280
    i32 corpses_ = 0;                   // +0x284
    bool seenPending_ = true;           // +0x288
};

}  // namespace Rabbids
