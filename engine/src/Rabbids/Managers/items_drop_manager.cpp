// rabbids::ItemsDropManager: the zombies' random items. docs/gameplay/loot.md 6.1.
#include "Rabbids/Managers/items_drop_manager.h"

#include <algorithm>
#include <bit>
#include <cstdlib>

#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Math/curves.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Props/pickable_object.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

namespace {

// The game player 0 (0x102DBCF0(0), the players list's +0x10C8) and its actor with an inventory
// (+0x44 vt+0x12C, +0xDB0)
Player* gamePlayer() {
    PlayerManager* pm = PlayerManager::instance();
    return pm ? pm->player(0) : nullptr;
}

// 0x102C4B30: with the game player, the type seen (0x1019A210)
bool seenTest(i32 type) {
    const Player* gp = gamePlayer();
    return gp && gp->itemIsSeen(type);
}

// An object's BunnyActor (0x10049490) when it isn't a previous survivor's (+0xE7A), and its loot
// container (0x10093150); null else
AI_InteractiveObjectCallback* zombieLoot(OBJ* object) {
    if (!object) return nullptr;
    const BunnyActor* b = instanceOf<BunnyActor>(object);
    if (!b || b->playerZombie()) return nullptr;
    return instanceOf<AI_InteractiveObjectCallback>(object);
}

// Tools only (ZOMBI --headless --drops): a drop's record
void dropLog(i32 a, OBJ* object, i32 b, i32 c) {
    FlowEvent e;
    e.kind = FlowEvent::kDrop;
    e.a = a;
    e.b = b;
    e.c = c;
    e.object = object;
    flowLogAdd(e);
}

}  // namespace

ItemsDropManager::NeedData ItemsDropManager::needRead(const reflx::View& v) {
    NeedData d;
    const reflx::View nb = v.structField("m_NbItemsProba");
    d.curve = curveGet(nb.keyField("m_ProbaCurve").value_or(0));
    d.simulate = nb.boolField("m_SimulateProba").value_or(false);
    d.nbZombies = nb.i32Field("m_NbZombies").value_or(0);
    for (size_t i = 0, n = nb.arraySize("m_Probas"); i < n; i++)
        d.probas.push_back(std::bit_cast<f32>(nb.keyElement("m_Probas", i).value_or(0)));
    const reflx::View cat = v.structField("m_CategoryProba");
    d.categories = {cat.f32Field("m_Medipack_Food_Prob").value_or(0), cat.f32Field("m_Ammo_Prob").value_or(0),
                    cat.f32Field("m_ShootingWeapon_Prob").value_or(0),
                    cat.f32Field("m_ThrowingWeapon_Prob").value_or(0), cat.f32Field("m_Trap_Prob").value_or(0)};
    static constexpr const char* kLists[5] = {"m_Medipack_Food_TypeProba", "m_Ammo_TypeProba",
                                              "m_Shooting_Weapon_TypeProba", "m_Throwing_Weapon_TypeProba",
                                              "m_Trap_TypeProba"};

    for (size_t c = 0; c < 5; c++)
        for (size_t i = 0, n = v.arraySize(kLists[c]); i < n; i++) {
            const reflx::View e = v.element(kLists[c], i);
            d.types[c].push_back({e.i32Field("m_ItemType").value_or(-1), e.f32Field("m_Weight").value_or(0),
                                  e.i32Field("m_Quantity").value_or(0)});
        }
    const reflx::View max = v.structField("m_NbMaxItemsBySpawn");
    d.maxBySpawn = {max.i32Field("m_Nb_Max_Medipack_Food").value_or(-1), max.i32Field("m_Nb_Max_Ammo").value_or(-1),
                    max.i32Field("m_Nb_Max_ShootingWeapon").value_or(-1),
                    max.i32Field("m_Nb_Max_ThrowingWeapon").value_or(-1), max.i32Field("m_Nb_Max_Trap").value_or(-1)};

    return d;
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
    if (AIManager* m = AIManager::instance()) m->itemsDropSet(nullptr);
}

ItemsDropManager* ItemsDropManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->itemsDrop() : nullptr;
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
    if (AIManager* m = AIManager::instance()) m->itemsDropSet(this);
    timer_ = 0;
    corpses_ = 0;
}

void ItemsDropManager::zombieRegister(OBJ* object) {
    // 0x102C9F40
    if (!object) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJRef* ref = ai.OBJ_ObjRefGet(object);
    const BunnyActor* b = instanceOf<BunnyActor>(object);  // 0x10049490

    if (!b || b->playerZombie() || !instanceOf<AI_InteractiveObjectCallback>(object)) return;  // 0x10093150
    (b->special() ? special_ : ordinary_).push_back(ref);  // 0x10054120
    dropLog(1, object, b->special(), 0);
    timer_ = 0;
    if (b->keepCadaver()) corpses_++;
}

void ItemsDropManager::update(f32 dt) {
    // 0x102CB0F0
    if (seenPending_) {
        // The types the drops may take, those the player has seen (0x102C4B30): the weapons 1..0x16,
        // the throwing ones 0x51..0x55, the ammunition 0x65..0x6E, the medicines and food
        // 0xC9..0xD6, 0x12D..0x130
        seenPending_ = false;
        static constexpr i32 kRanges[5][2] = {{1, 0x17}, {0x51, 0x56}, {0x65, 0x6F}, {0xC9, 0xD7}, {0x12D, 0x131}};
        for (const auto& r : kRanges)
            for (i32 t = r[0]; t < r[1]; t++)
                if (seenTest(t)) seen_.push_back(t);
    }

    timer_ += dt;
    if (timer_ < 5.0f) {
        simulationUpdate();
        return;
    }

    Player* gp = gamePlayer();
    PlayableActor* actor = gp ? gp->actor : nullptr;
    if (actor && actor->inventory()) {
        const i32 count = i32(special_.size() + ordinary_.size());
        if (count < 1) {
            simulationUpdate();
            return;
        }

        m_PlayerNeeds = decide();  // +0x40
        dropLog(2, nullptr, m_PlayerNeeds, count);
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
    Player* gp = gamePlayer();
    PlayableActor* actor = gp ? gp->actor : nullptr;
    if (!actor) return 2;
    Inventory* inv = actor->inventory();
    if (inv) {
        // The inventory's entries, as many as those of a type 0..0x21A (0x1024A3A0): a gun (1..0x55
        // but 4 and 6) listed with its entry, a medicine or food (0xCA..0xD6) counted
        const i32 n = inv->countInRange(0, 0x21A);
        for (i32 c = 0; c < n; c++) {
            const i32 t = inv->itemType(c);
            if (u32(t - 1) < 0x55) {
                if (t != 4 && t != 6) {
                    guns_.push_back(t);
                    gunEntries_.push_back(c);
                }
            } else if (u32(t - 0xCA) < 0xD) {
                medicines_++;
            }
        }

        // Each gun's rounds (its slots', 0x101F6DD0) and ammunition (0x101F6CD0)
        const DRCManager* drc = DRCManager::instance();
        const AppInventory* app = drc ? drc->inventory() : nullptr;  // 0x102AABF0(0xC)
        for (const i32 g : guns_) {
            const i32 rounds = app ? app->weaponRounds(g) : -1;
            const i32 ammo = app ? app->ammunition(Inventory::ammunitionTypeOf(g)) : -1;
            gunRounds_.push_back(rounds + ammo);
        }
    }

    // The health (0x10255200(0) over 0x10255240(0)) below its ratio without a medicine: the health
    if (actor->healthOf(false) / actor->maxHealth() < m_DecisionSettings && medicines_ == 0) return 0;

    // The ammunition when every gun's rounds are at most max(m_NbAmmoMin, its pickup's count ×
    // the ratio) (a gun whose pickup doesn't resolve isn't asked)
    bool need = !guns_.empty();
    for (size_t i = 0; i < guns_.size() && inv; i++) {
        OBJ* o = inv->itemObject(gunEntries_[i]);  // SCR_ObjRefResolve
        const PickableObject* p = o ? instanceOf<PickableObject>(o) : nullptr;  // 0x100D9000
        if (!p) continue;
        const i32 scaled = i32(f32(p->capacityCount()) * m_AmmonRatio_Min_Need_Ammo);
        const i32 threshold = std::max(m_NbAmmoMin, scaled);
        if (threshold < gunRounds_[i]) {
            need = false;
            break;
        }
    }

    return need ? 1 : 2;
}

void ItemsDropManager::countProbabilities(const NeedData& need, std::vector<f32>& out, i32 count) const {
    // 0x102CAB40 (appended to `out`; its count isn't tested: 0 makes one)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i32 n = i32(m_NbMaxItemsbyZombie) * count + 1;
    const f32 step = 1.0f / f32(n);
    f32 x = 0, sum = 0;

    for (i32 i = 0; i < n; i++) {
        const f32 a = ai.MTH_FloatCurve(need.curve, x);  // 0x10011490
        x = x + step;
        f32 b = ai.MTH_FloatCurve(need.curve, x);
        if (1.0f - b < 0.0f) b = 1.0f;
        const f32 v = (b + a) * 0.5f;
        out.push_back(v);
        sum = v + sum;
    }

    if (0.0f < sum) {
        for (f32& v : out) v = (1.0f / sum) * v;
        return;
    }

    out.clear();
}

void ItemsDropManager::normalise(std::vector<f32>& v, f32 sum) {
    // 0x102CA150. Its own sum as the SSE loop makes it: from 8 values, two lanes of four over each
    // block of 8 (a[i] the block's i-th, b[i] its 4 + i-th) added lane by lane, c = b + a, then
    // (c2 + c0) + (c3 + c1); the rest one by one
    if (sum == -1.0f) {
        const size_t n = v.size();
        if (n == 0) return;
        f32 s = 0;
        size_t i = 0;
        if (8 <= n) {
            f32 a[4] = {}, b[4] = {};
            for (; i < n - n % 8; i += 8)
                for (size_t l = 0; l < 4; l++) {
                    a[l] = a[l] + v[i + l];
                    b[l] = b[l] + v[i + 4 + l];
                }
            f32 c[4];
            for (size_t l = 0; l < 4; l++) c[l] = b[l] + a[l];
            s = (c[2] + c[0]) + (c[3] + c[1]);
        }

        for (; i < n; i++) s = s + v[i];
        sum = s;
    }

    if (0.0f < sum)
        for (f32& x : v) x = (1.0f / sum) * x;
}

void ItemsDropManager::weightsAdjust(std::vector<f32>& weights, const std::vector<WeightedItem>& list) const {
    // 0x102C9FD0: each held gun's ammunition: the first entry of that type not boosted yet × the
    // factor; then every entry of a type not seen (+0x270) 0
    std::vector<bool> boosted(list.size(), false);
    for (const i32 g : guns_) {
        const i32 ammo = Inventory::ammunitionTypeOf(g);  // 0x10053670
        for (size_t i = 0; i < list.size(); i++)
            if (list[i].type == ammo && !boosted[i]) {
                weights[i] = m_CurrentWeaponsFactor * weights[i];
                boosted[i] = true;
                break;
            }
    }

    for (size_t i = 0; i < list.size(); i++)
        if (std::find(seen_.begin(), seen_.end(), list[i].type) == seen_.end()) weights[i] = 0;
}

i32 ItemsDropManager::capacityMax(i32 type) const {
    // 0x102CB3E0: with the game player's actor's inventory, the type's template pickup's
    // m_Pickable_CapacityMax
    Player* gp = gamePlayer();
    const PlayableActor* actor = gp ? gp->actor : nullptr;
    const Inventory* inv = actor ? actor->inventory() : nullptr;

    if (!inv) return 0;
    i32 count = 0, max = 0;
    if (!inv->templatePickable(type, &count, &max, nullptr, nullptr)) return 0;
    return max;
}

void ItemsDropManager::deal(const NeedData& need, i32 count) {
    // 0x102CA290: the count with the kept bodies weighed by m_CorpseRatio
    count = (i32(f32(corpses_) * m_CorpseRatio) - corpses_) + count;
    std::vector<f32> probas;
    countProbabilities(need, probas, count);  // 0x102CAB40
    if (count < 1) return;

    // How many items: the first count whose cumulated probability passes the table's next value
    const u32 at = g_zd_RandomTable.cursor++ & 0x7FF;
    const f32 draw = g_zd_RandomTable.values[at];
    const i32 n = i32(m_NbMaxItemsbyZombie) * count + 1;
    i32 items = 0;
    f32 acc = 0;

    for (;;) {
        acc = acc + (size_t(items) < probas.size() ? probas[size_t(items)] : 0.0f);
        if (!(acc <= draw)) break;
        items++;
        if (n <= items) return;
    }

    if (items < 1) return;

    // The categories' draws: each a category by its probability; a category with a maximum that's
    // reached dropped out and the rest normalised again
    std::vector<f32> categories(need.categories.begin(), need.categories.end());
    f32 sum = 0;
    for (const f32 c : categories) sum = sum + c;
    std::vector<i32> maxima(need.maxBySpawn.begin(), need.maxBySpawn.end());
    std::vector<i32> counts(5, 0);
    if (!(0.0f < sum)) return;
    normalise(categories, sum);
    f32 left = 1.0f;

    for (i32 k = 0; k < items; k++) {
        const f32 r = g_zd_RandomTable.next();
        f32 cum = 0;
        for (size_t c = 0; c < 5; c++) {
            cum = cum + categories[c];
            if (r < cum) {
                counts[c]++;
                const i32 max = maxima[c];
                if (0 < max && max <= counts[c]) {
                    left = left - categories[c];
                    if (0.0f < left) {
                        categories[c] = 0;
                        normalise(categories, left);
                        left = 1.0f;
                    }
                }

                break;
            }
        }
    }

    // Each category's items: a type by the weights (the guns' ammunition favoured, the unseen
    // types out); an ammunition's quantity from m_AmmoQuantity_Curve at the next value (in percent
    // of the type's m_Pickable_CapacityMax, at least 1), another's its m_Quantity
    std::vector<std::pair<i32, i32>> drops;
    for (size_t c = 0; c < 5; c++) {
        const std::vector<WeightedItem>& list = need.types[c];
        std::vector<f32> weights;
        for (const WeightedItem& w : list) weights.push_back(w.weight);  // 0x102CA0E0
        weightsAdjust(weights, list);                                      // 0x102C9FD0
        normalise(weights, -1.0f);
        for (i32 k = counts[c]; 0 < k; k--) {
            const u32 first = g_zd_RandomTable.cursor;
            g_zd_RandomTable.cursor++;
            f32 r = g_zd_RandomTable.values[first & 0x7FF];
            for (size_t i = 0; i < weights.size(); i++) {
                r = r - weights[i];
                if (r <= 0.0f) {
                    const i32 type = list[i].type;
                    i32 quantity = list[i].quantity;
                    if (u32(type - 0x65) < 10 && m_AmmoQuantity_Curve) {
                        const u32 second = g_zd_RandomTable.cursor;
                        g_zd_RandomTable.cursor = first + 2;
                        const f32 v = g_AIFunctionTable->MTH_FloatCurve(m_AmmoQuantity_Curve,
                                                                        g_zd_RandomTable.values[second & 0x7FF]);
                        const i32 cap = capacityMax(type);  // 0x102CB3E0

                        quantity = i32(f32(u32(cap)) * v * 0.01f) & 0xFF;
                        if (quantity == 0) quantity = 1;
                    }

                    drops.push_back({type, quantity});
                    break;
                }
            }
        }
    }

    if (drops.empty()) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The special zombies first, one drop each in their order
    i32 given = 0;
    for (size_t z = 0; z < special_.size() && given < i32(drops.size()); z++) {
        OBJ* o = ai.SCR_ObjRefResolve(special_[z]);
        AI_InteractiveObjectCallback* loot = zombieLoot(o);
        if (!loot) continue;
        loot->add(drops[size_t(given)].first, drops[size_t(given)].second);  // vt+0x54
        dropLog(3, o, drops[size_t(given)].first, drops[size_t(given)].second);
        (void)loot->itemTotal();                                             // vt+0x5C
        given++;
    }

    // Then a list at random (both: the table's next value below 0.5 the special ones), an entry of it
    // by the generator: its loot takes the next drop and leaves the list at m_NbMaxItemsbyZombie items;
    // an entry that's gone leaves it (more than 20 such misses end the dealing)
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
        OBJ* o = ai.SCR_ObjRefResolve((*list)[size_t(pick)]);
        AI_InteractiveObjectCallback* loot = zombieLoot(o);
        bool remove = true, dealt = false;

        if (loot) {
            loot->add(drops[size_t(given)].first, drops[size_t(given)].second);  // vt+0x54
            dropLog(3, o, drops[size_t(given)].first, drops[size_t(given)].second);
            dealt = true;
            remove = m_NbMaxItemsbyZombie <= u32(loot->itemTotal());              // vt+0x5C
        }

        if (remove) {
            // The first entry equal to the picked one out
            const auto it = std::find(list->begin(), list->end(), (*list)[size_t(pick)]);
            list->erase(it);
        }

        if (dealt)
            given++;
        else
            misses++;
        if (0x14 < misses || i32(drops.size()) <= given) break;
    }
}

void ItemsDropManager::simulationUpdate() {
    // 0x102CB020
    for (NeedData& d : m_Need_HP_Data) {
        if (!d.simulate || !d.curve || d.nbZombies < 1) continue;
        d.simulate = false;
        d.probas.clear();
        countProbabilities(d, d.probas, d.nbZombies);
        d.nbZombies = 0;
    }
}

}  // namespace rabbids
