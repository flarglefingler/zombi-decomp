// rabbids::ItemsDropManager (registered 0x102CB8F0, constructor 0x102C99D0): the zombies' random
// items. The class decides the player's need (health, ammunition or neither, 0x102CAD20) five
// seconds after the last zombie registered, then deals items into the registered bodies' loot
// (0x102CA290, in the steps below). docs/gameplay/loot.md 6.1.
// Was: items_drop_manager.cpp (moved only).
#include "Rabbids/Gameplay/Loot/ItemsDropManager.h"

#include <algorithm>
#include <bit>
#include <cstdlib>

#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Library/MsvcRuntime.h"

namespace Rabbids {

namespace {

// The seen types the drops may take (0x102CB0F0, tested by 0x102C4B30): the first type and the
// one past the last of each range
//                              first  past the last
constexpr i32 kSeenRanges[5][2] = {
    {1, 0x17},       // the weapons 1..0x16
    {0x51, 0x56},    // the throwing weapons 0x51..0x55
    {0x65, 0x6F},    // the ammunition 0x65..0x6E
    {0xC9, 0xD7},    // the medicines and food 0xC9..0xD6
    {0x12D, 0x131},  // more medicines and food 0x12D..0x130
};

// The decision's delay: five seconds after the last zombie registered (0x102CB0F0)
constexpr f32 kDecisionDelay = 5.0f;

// The inventory's types counted when the need is decided: its entries of a type 0..0x21A (0x1024A3A0)
constexpr i32 kInventoryTypeEnd = 0x21A;

// A gun is a type 1..0x55 but 4 and 6 (0x102CAD20: u32(type - 1) < 0x55). [I] untraced: which items
// the types 4 and 6 are (the code keeps them out of the guns)
constexpr u32 kGunTypeCount = 0x55;
constexpr i32 kGunTypeNotListedA = 4;
constexpr i32 kGunTypeNotListedB = 6;

// A medicine or food is a type 0xCA..0xD6 (u32(type - 0xCA) < 0xD)
constexpr i32 kMedicineTypeFirst = 0xCA;
constexpr u32 kMedicineTypeCount = 0xD;

// The ammunition types 0x65..0x6E (10 of them, 0x102CA290): their quantity is a percent of the
// pickup's m_Pickable_CapacityMax
constexpr i32 kAmmunitionTypeFirst = 0x65;
constexpr u32 kAmmunitionTypeCount = 10;

// An ammunition's quantity is kept in a byte (0x102CA290: & 0xFF)
constexpr i32 kQuantityMask = 0xFF;

// An entry that's gone leaves the list; more than 0x14 (20) such misses end the dealing (0x102CA290)
constexpr i32 kMaxMisses = 0x14;

// The `sum` of normalise() that asks for the values' own sum (0x102CA150)
constexpr f32 kOwnSum = -1.0f;

// normalise()'s SSE loop: blocks of 8 values, two lanes of 4 (0x102CA150)
constexpr size_t kBlockSize = 8;
constexpr size_t kLaneCount = 4;

// The stages of a drop's record (tools only, FlowEvent::a): a zombie registered, the need decided,
// an item dealt
constexpr i32 kDropRegistered = 1;
constexpr i32 kDropDecided = 2;
constexpr i32 kDropDealt = 3;

// The game player 0 (0x102DBCF0(0), the players list's +0x10C8) and its actor with an inventory
// (+0x44 vt+0x12C, +0xDB0)
Player* gamePlayer() {
    PlayerManager* playerManager = PlayerManager::instance();
    return playerManager ? playerManager->player(0) : nullptr;
}

// 0x102C4B30: with the game player, the type seen (0x1019A210)
bool seenTest(i32 type) {
    const Player* player = gamePlayer();
    return player && player->itemIsSeen(type);
}

// An object's BunnyActor (0x10049490) when it isn't a previous survivor's (+0xE7A), and its loot
// container (0x10093150); null else
AI_InteractiveObjectCallback* zombieLoot(OBJ* object) {
    if (!object) return nullptr;
    const BunnyActor* bunny = instanceOf<BunnyActor>(object);
    if (!bunny || bunny->playerZombie()) return nullptr;
    return instanceOf<AI_InteractiveObjectCallback>(object);
}

// Tools only (ZOMBI --headless --drops): a drop's record; `detail` and `amount` are what the stage
// says (the special flag, the need and the count, the type and the quantity)
void dropLog(i32 stage, OBJ* object, i32 detail, i32 amount) {
    FlowEvent event;
    event.kind = FlowEvent::kDrop;
    event.a = stage;
    event.b = detail;
    event.c = amount;
    event.object = object;
    flowLogAdd(event);
}

}  // namespace

ItemsDropManager::NeedData ItemsDropManager::needRead(const reflx::View& values) {
    NeedData need;
    const reflx::View itemCount = values.structField("m_NbItemsProba");
    need.curve = curveGet(itemCount.keyField("m_ProbaCurve").value_or(0));
    need.simulate = itemCount.boolField("m_SimulateProba").value_or(false);
    need.nbZombies = itemCount.i32Field("m_NbZombies").value_or(0);
    for (size_t i = 0, probaCount = itemCount.arraySize("m_Probas"); i < probaCount; i++)
        need.probas.push_back(std::bit_cast<f32>(itemCount.keyElement("m_Probas", i).value_or(0)));

    const reflx::View categoryProba = values.structField("m_CategoryProba");
    need.categories = {
        categoryProba.f32Field("m_Medipack_Food_Prob").value_or(0), categoryProba.f32Field("m_Ammo_Prob").value_or(0),
        categoryProba.f32Field("m_ShootingWeapon_Prob").value_or(0),
        categoryProba.f32Field("m_ThrowingWeapon_Prob").value_or(0), categoryProba.f32Field("m_Trap_Prob").value_or(0)};
    static constexpr const char* kLists[kCategoryCount] = {"m_Medipack_Food_TypeProba", "m_Ammo_TypeProba",
                                                           "m_Shooting_Weapon_TypeProba", "m_Throwing_Weapon_TypeProba",
                                                           "m_Trap_TypeProba"};

    for (size_t category = 0; category < kCategoryCount; category++) {
        for (size_t i = 0, typeCount = values.arraySize(kLists[category]); i < typeCount; i++) {
            const reflx::View entry = values.element(kLists[category], i);
            need.types[category].push_back({entry.i32Field("m_ItemType").value_or(-1),
                                            entry.f32Field("m_Weight").value_or(0),
                                            entry.i32Field("m_Quantity").value_or(0)});
        }
    }

    const reflx::View maxBySpawn = values.structField("m_NbMaxItemsBySpawn");
    need.maxBySpawn = {
        maxBySpawn.i32Field("m_Nb_Max_Medipack_Food").value_or(-1), maxBySpawn.i32Field("m_Nb_Max_Ammo").value_or(-1),
        maxBySpawn.i32Field("m_Nb_Max_ShootingWeapon").value_or(-1),
        maxBySpawn.i32Field("m_Nb_Max_ThrowingWeapon").value_or(-1), maxBySpawn.i32Field("m_Nb_Max_Trap").value_or(-1)};

    return need;
}

ItemsDropManager::ItemsDropManager(const reflx::View& values) {
    // 0x102C99D0 (the lists empty, +0x288 1) and 0x102CB8F0's fields
    const reflx::View decision = values.structField("m_DecisionSettings");
    m_DecisionSettings = decision.f32Field("m_HealthRatio_Min_Need_Health").value_or(0);
    m_AmmonRatio_Min_Need_Ammo = decision.f32Field("m_AmmonRatio_Min_Need_Ammo").value_or(0);
    m_NbAmmoMin = decision.i32Field("m_NbAmmoMin").value_or(0);
    m_CorpseRatio = decision.f32Field("m_CorpseRatio").value_or(0);
    m_PlayerNeeds = values.i32Field("m_PlayerNeeds").value_or(2);
    m_Need_HP_Data[0] = needRead(values.structField("m_Need_HP_Data"));
    m_Need_HP_Data[1] = needRead(values.structField("m_Need_Ammo_Data"));
    m_Need_HP_Data[2] = needRead(values.structField("m_Undefined_Data"));
    m_AmmoQuantity_Curve = curveGet(values.keyField("m_AmmoQuantity_Curve").value_or(0));
    m_NbMaxItemsbyZombie = values.u32Field("m_NbMaxItemsbyZombie").value_or(0);
    m_CurrentWeaponsFactor = values.f32Field("m_CurrentWeaponsFactor").value_or(0);
}

ItemsDropManager::~ItemsDropManager() {
    // 0x102C9CA0: the AI manager's +0xA0 cleared
    if (AIManager* aiManager = AIManager::instance()) aiManager->itemsDropSet(nullptr);
}

ItemsDropManager* ItemsDropManager::instance() {
    const AIManager* aiManager = AIManager::instance();
    return aiManager ? aiManager->itemsDrop() : nullptr;
}

void ItemsDropManager::reset() {
    // 0x102CB690
    seenPending_ = true;
    seen_.clear();
    ordinary_.clear();
    special_.clear();
    guns_.clear();
    gunEntries_.clear();
    gunRounds_.clear();
    if (AIManager* aiManager = AIManager::instance()) aiManager->itemsDropSet(this);
    timer_ = 0;
    corpses_ = 0;
}

void ItemsDropManager::zombieRegister(OBJ* object) {
    // 0x102C9F40
    if (!object) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJRef* ref = ai.OBJ_ObjRefGet(object);
    const BunnyActor* bunny = instanceOf<BunnyActor>(object);  // 0x10049490

    if (!bunny || bunny->playerZombie() || !instanceOf<AI_InteractiveObjectCallback>(object)) return;  // 0x10093150
    (bunny->special() ? special_ : ordinary_).push_back(ref);  // 0x10054120
    dropLog(kDropRegistered, object, bunny->special(), 0);
    timer_ = 0;
    if (bunny->keepCadaver()) corpses_++;
}

void ItemsDropManager::update(f32 dt) {
    // 0x102CB0F0
    if (seenPending_) {
        // The types the drops may take, those the player has seen (0x102C4B30): the weapons 1..0x16,
        // the throwing ones 0x51..0x55, the ammunition 0x65..0x6E, the medicines and food
        // 0xC9..0xD6, 0x12D..0x130
        seenPending_ = false;
        for (const auto& range : kSeenRanges) {
            for (i32 type = range[0]; type < range[1]; type++)
                if (seenTest(type)) seen_.push_back(type);
        }
    }

    timer_ += dt;
    if (timer_ < kDecisionDelay) {
        simulationUpdate();
        return;
    }

    Player* player = gamePlayer();
    PlayableActor* actor = player ? player->actor : nullptr;
    if (actor && actor->inventory()) {
        const i32 count = i32(special_.size() + ordinary_.size());
        if (count < 1) {
            simulationUpdate();
            return;
        }

        m_PlayerNeeds = decide();  // +0x40
        dropLog(kDropDecided, nullptr, m_PlayerNeeds, count);
        if (0 <= m_PlayerNeeds && m_PlayerNeeds < 3 && m_Need_HP_Data[size_t(m_PlayerNeeds)].curve)
            deal(m_Need_HP_Data[size_t(m_PlayerNeeds)], count);  // 0x102CA290
        timer_ = 0;
    }

    ordinary_.clear();
    special_.clear();
    corpses_ = 0;
    simulationUpdate();  // 0x102CB020
}

i32 ItemsDropManager::decide() {
    // 0x102CAD20
    guns_.clear();
    gunEntries_.clear();
    gunRounds_.clear();
    medicines_ = 0;
    Player* player = gamePlayer();
    PlayableActor* actor = player ? player->actor : nullptr;
    if (!actor) return 2;
    Inventory* inventory = actor->inventory();
    if (inventory) {
        // The inventory's entries, as many as those of a type 0..0x21A (0x1024A3A0): a gun (1..0x55
        // but 4 and 6) listed with its entry, a medicine or food (0xCA..0xD6) counted
        const i32 entryCount = inventory->countInRange(0, kInventoryTypeEnd);
        for (i32 entry = 0; entry < entryCount; entry++) {
            const i32 type = inventory->itemType(entry);
            if (u32(type - 1) < kGunTypeCount) {
                if (type != kGunTypeNotListedA && type != kGunTypeNotListedB) {
                    guns_.push_back(type);
                    gunEntries_.push_back(entry);
                }
            } else if (u32(type - kMedicineTypeFirst) < kMedicineTypeCount) {
                medicines_++;
            }
        }

        // Each gun's rounds (its slots', 0x101F6DD0) and ammunition (0x101F6CD0)
        const DRCManager* drcManager = DRCManager::instance();
        const AppInventory* appInventory = drcManager ? drcManager->inventory() : nullptr;  // 0x102AABF0(0xC)
        for (const i32 gun : guns_) {
            const i32 rounds = appInventory ? appInventory->weaponRounds(gun) : -1;
            const i32 ammunition = appInventory ? appInventory->ammunition(Inventory::ammunitionTypeOf(gun)) : -1;
            gunRounds_.push_back(rounds + ammunition);
        }
    }

    // The health (0x10255200(0) over 0x10255240(0)) below its ratio without a medicine: the health
    if (actor->healthOf(false) / actor->maxHealth() < m_DecisionSettings && medicines_ == 0) return 0;

    // The ammunition when every gun's rounds are at most max(m_NbAmmoMin, its pickup's count ×
    // the ratio) (a gun whose pickup doesn't resolve isn't asked)
    bool ammunitionNeeded = !guns_.empty();
    for (size_t i = 0; i < guns_.size() && inventory; i++) {
        OBJ* object = inventory->itemObject(gunEntries_[i]);  // SCR_ObjRefResolve
        const PickableObject* pickable = object ? instanceOf<PickableObject>(object) : nullptr;  // 0x100D9000
        if (!pickable) continue;
        const i32 scaled = i32(f32(pickable->capacityCount()) * m_AmmonRatio_Min_Need_Ammo);
        const i32 threshold = std::max(m_NbAmmoMin, scaled);
        if (threshold < gunRounds_[i]) {
            ammunitionNeeded = false;
            break;
        }
    }

    return ammunitionNeeded ? 1 : 2;
}

void ItemsDropManager::countProbabilities(const NeedData& need, std::vector<f32>& out, i32 count) const {
    // 0x102CAB40 (appended to `out`; its count isn't tested: 0 makes one)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i32 sampleCount = i32(m_NbMaxItemsbyZombie) * count + 1;
    const f32 step = 1.0f / f32(sampleCount);
    f32 x = 0, sum = 0;

    for (i32 i = 0; i < sampleCount; i++) {
        const f32 atStart = ai.MTH_FloatCurve(need.curve, x);  // 0x10011490
        x = x + step;
        f32 atEnd = ai.MTH_FloatCurve(need.curve, x);
        if (1.0f - atEnd < 0.0f) atEnd = 1.0f;
        const f32 mean = (atEnd + atStart) * 0.5f;
        out.push_back(mean);
        sum = mean + sum;
    }

    if (0.0f < sum) {
        for (f32& probability : out) probability = (1.0f / sum) * probability;
        return;
    }

    out.clear();
}

void ItemsDropManager::normalise(std::vector<f32>& values, f32 sum) {
    // 0x102CA150. Its own sum as the SSE loop makes it: from 8 values, two lanes of four over each
    // block of 8 (a[i] the block's i-th, b[i] its 4 + i-th) added lane by lane, c = b + a, then
    // (c2 + c0) + (c3 + c1); the rest one by one
    if (sum == kOwnSum) {
        const size_t count = values.size();
        if (count == 0) return;
        f32 total = 0;
        size_t i = 0;
        if (kBlockSize <= count) {
            f32 laneA[kLaneCount] = {}, laneB[kLaneCount] = {};
            for (; i < count - count % kBlockSize; i += kBlockSize) {
                for (size_t lane = 0; lane < kLaneCount; lane++) {
                    laneA[lane] = laneA[lane] + values[i + lane];
                    laneB[lane] = laneB[lane] + values[i + kLaneCount + lane];
                }
            }

            f32 laneSum[kLaneCount];
            for (size_t lane = 0; lane < kLaneCount; lane++) laneSum[lane] = laneB[lane] + laneA[lane];
            total = (laneSum[2] + laneSum[0]) + (laneSum[3] + laneSum[1]);
        }

        for (; i < count; i++) total = total + values[i];
        sum = total;
    }

    if (0.0f < sum) {
        for (f32& value : values) value = (1.0f / sum) * value;
    }
}

void ItemsDropManager::weightsAdjust(std::vector<f32>& weights, const std::vector<WeightedItem>& list) const {
    // 0x102C9FD0: each held gun's ammunition: the first entry of that type not boosted yet × the
    // factor; then every entry of a type not seen (+0x270) 0
    std::vector<bool> boosted(list.size(), false);
    for (const i32 gun : guns_) {
        const i32 ammunition = Inventory::ammunitionTypeOf(gun);  // 0x10053670
        for (size_t i = 0; i < list.size(); i++) {
            if (list[i].type == ammunition && !boosted[i]) {
                weights[i] = m_CurrentWeaponsFactor * weights[i];
                boosted[i] = true;
                break;
            }
        }
    }

    for (size_t i = 0; i < list.size(); i++) {
        if (std::find(seen_.begin(), seen_.end(), list[i].type) == seen_.end()) weights[i] = 0;
    }
}

i32 ItemsDropManager::capacityMax(i32 type) const {
    // 0x102CB3E0: with the game player's actor's inventory, the type's template pickup's
    // m_Pickable_CapacityMax
    Player* player = gamePlayer();
    const PlayableActor* actor = player ? player->actor : nullptr;
    const Inventory* inventory = actor ? actor->inventory() : nullptr;

    if (!inventory) return 0;
    i32 count = 0;
    i32 capacity = 0;
    if (!inventory->templatePickable(type, &count, &capacity, nullptr, nullptr)) return 0;

    return capacity;
}

void ItemsDropManager::deal(const NeedData& need, i32 count) {
    // 0x102CA290: the count with the kept bodies weighed by m_CorpseRatio
    count = (i32(f32(corpses_) * m_CorpseRatio) - corpses_) + count;
    const i32 items = itemCountDraw(need, count);
    if (items < 1) return;

    std::vector<i32> counts(kCategoryCount, 0);
    if (!categoriesDraw(need, items, counts)) return;

    const std::vector<Drop> drops = dropsDraw(need, counts);
    if (drops.empty()) return;

    const i32 given = dropsToSpecial(drops);
    dropsToRandom(drops, given);
}

i32 ItemsDropManager::itemCountDraw(const NeedData& need, i32 count) {
    // 0x102CA290: the item counts' probabilities (0x102CAB40), then the table's next value picks
    // the count: the first whose cumulated probability passes it
    std::vector<f32> probas;
    countProbabilities(need, probas, count);  // 0x102CAB40
    if (count < 1) return 0;

    const u32 at = g_zd_RandomTable.cursor++ & g_zd_RandomTable.kIndexMask;
    const f32 draw = g_zd_RandomTable.values[at];
    const i32 maxItems = i32(m_NbMaxItemsbyZombie) * count + 1;
    i32 items = 0;
    f32 acc = 0;

    for (;;) {
        acc = acc + (size_t(items) < probas.size() ? probas[size_t(items)] : 0.0f);
        if (!(acc <= draw)) break;
        items++;
        if (maxItems <= items) return 0;
    }

    return items;
}

bool ItemsDropManager::categoriesDraw(const NeedData& need, i32 items, std::vector<i32>& counts) {
    // 0x102CA290: the categories' draws: each a category by its probability; a category with a
    // maximum that's reached dropped out and the rest normalised again
    std::vector<f32> categories(need.categories.begin(), need.categories.end());
    f32 sum = 0;
    for (const f32 probability : categories) sum = sum + probability;
    std::vector<i32> maxima(need.maxBySpawn.begin(), need.maxBySpawn.end());
    if (!(0.0f < sum)) return false;
    normalise(categories, sum);
    f32 left = 1.0f;

    for (i32 item = 0; item < items; item++) {
        const f32 draw = g_zd_RandomTable.next();
        f32 cumulated = 0;
        for (size_t category = 0; category < kCategoryCount; category++) {
            cumulated = cumulated + categories[category];
            if (draw < cumulated) {
                counts[category]++;
                const i32 maxItems = maxima[category];
                if (0 < maxItems && maxItems <= counts[category]) {
                    left = left - categories[category];
                    if (0.0f < left) {
                        categories[category] = 0;
                        normalise(categories, left);
                        left = 1.0f;
                    }
                }

                break;
            }
        }
    }

    return true;
}

std::vector<ItemsDropManager::Drop> ItemsDropManager::dropsDraw(const NeedData& need, const std::vector<i32>& counts) {
    // 0x102CA290: each category's items: a type by the weights (the guns' ammunition favoured, the
    // unseen types out); an ammunition's quantity from m_AmmoQuantity_Curve at the next value (in
    // percent of the type's m_Pickable_CapacityMax, at least 1), another's its m_Quantity
    std::vector<Drop> drops;

    for (size_t category = 0; category < kCategoryCount; category++) {
        const std::vector<WeightedItem>& list = need.types[category];
        std::vector<f32> weights;
        for (const WeightedItem& item : list) weights.push_back(item.weight);  // 0x102CA0E0
        weightsAdjust(weights, list);                                           // 0x102C9FD0
        normalise(weights, kOwnSum);
        for (i32 k = counts[category]; 0 < k; k--) {
            const u32 first = g_zd_RandomTable.cursor;
            g_zd_RandomTable.cursor++;
            f32 remaining = g_zd_RandomTable.values[first & g_zd_RandomTable.kIndexMask];
            for (size_t i = 0; i < weights.size(); i++) {
                remaining = remaining - weights[i];
                if (remaining <= 0.0f) {
                    const i32 type = list[i].type;
                    i32 quantity = list[i].quantity;
                    if (u32(type - kAmmunitionTypeFirst) < kAmmunitionTypeCount && m_AmmoQuantity_Curve) {
                        const u32 second = g_zd_RandomTable.cursor;
                        g_zd_RandomTable.cursor = first + 2;  // the cursor skips the type's draw and this one
                        const f32 percent = g_AIFunctionTable->MTH_FloatCurve(
                            m_AmmoQuantity_Curve, g_zd_RandomTable.values[second & g_zd_RandomTable.kIndexMask]);
                        const i32 capacity = capacityMax(type);  // 0x102CB3E0

                        quantity = i32(f32(u32(capacity)) * percent * 0.01f) & kQuantityMask;  // percent of the max
                        if (quantity == 0) quantity = 1;
                    }

                    drops.push_back({type, quantity});
                    break;
                }
            }
        }
    }

    return drops;
}

i32 ItemsDropManager::dropsToSpecial(const std::vector<Drop>& drops) {
    // 0x102CA290: the special zombies first, one drop each in their order
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 given = 0;
    for (size_t z = 0; z < special_.size() && given < i32(drops.size()); z++) {
        OBJ* zombie = ai.SCR_ObjRefResolve(special_[z]);
        AI_InteractiveObjectCallback* loot = zombieLoot(zombie);
        if (!loot) continue;
        loot->add(drops[size_t(given)].type, drops[size_t(given)].quantity);  // vt+0x54
        dropLog(kDropDealt, zombie, drops[size_t(given)].type, drops[size_t(given)].quantity);
        (void)loot->itemTotal();  // vt+0x5C
        given++;
    }

    return given;
}

void ItemsDropManager::dropsToRandom(const std::vector<Drop>& drops, i32 given) {
    // 0x102CA290: then a list at random (both: the table's next value below 0.5 the special ones),
    // an entry of it by the generator: its loot takes the next drop and leaves the list at
    // m_NbMaxItemsbyZombie items; an entry that's gone leaves it (more than 20 such misses end the
    // dealing)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 misses = 0;
    while (given < i32(drops.size())) {
        if (special_.empty() && ordinary_.empty()) break;
        std::vector<OBJRef*>* list = nullptr;
        if (ordinary_.empty()) {
            list = &special_;
        } else if (special_.empty()) {
            list = &ordinary_;
        } else {
            list = &ordinary_;
            if (g_zd_RandomTable.next() < 0.5f) list = &special_;
        }

        const i32 size = i32(list->size());
        const i32 pick = i32(g_zd_Random.step()) % std::abs(size);
        OBJ* zombie = ai.SCR_ObjRefResolve((*list)[size_t(pick)]);
        AI_InteractiveObjectCallback* loot = zombieLoot(zombie);
        bool remove = true;
        bool dealt = false;

        if (loot) {
            loot->add(drops[size_t(given)].type, drops[size_t(given)].quantity);  // vt+0x54
            dropLog(kDropDealt, zombie, drops[size_t(given)].type, drops[size_t(given)].quantity);
            dealt = true;
            remove = m_NbMaxItemsbyZombie <= u32(loot->itemTotal());  // vt+0x5C
        }

        if (remove) {
            // The first entry equal to the picked one out
            const auto entry = std::find(list->begin(), list->end(), (*list)[size_t(pick)]);
            list->erase(entry);
        }

        if (dealt)
            given++;
        else
            misses++;
        if (kMaxMisses < misses || i32(drops.size()) <= given) break;
    }
}

void ItemsDropManager::simulationUpdate() {
    // 0x102CB020
    for (NeedData& need : m_Need_HP_Data) {
        if (!need.simulate || !need.curve || need.nbZombies < 1) continue;
        need.simulate = false;
        need.probas.clear();
        countProbabilities(need, need.probas, need.nbZombies);
        need.nbZombies = 0;
    }
}

}  // namespace Rabbids
