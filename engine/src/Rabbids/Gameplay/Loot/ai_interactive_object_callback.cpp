// rabbids::AI_InteractiveObjectCallback: its values, reset, init and update, and its items
// (docs/gameplay/loot.md 2, 3).
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"

#include <algorithm>

#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Gameplay/Loot/loot_trace.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Managers/ressources_manager.h"
#include "Rabbids/Library/random.h"
#include "Rabbids/Triggers/methods.h"

namespace rabbids {

namespace {
constexpr i32 kChest = 6;          // m_lootType 6: the Safe House's chest
constexpr i32 kNeverDrawn = 0x219;  // the reset's draw always removes it
std::vector<AI_InteractiveObjectCallback*>& all() {
    static std::vector<AI_InteractiveObjectCallback*> result;
    return result;
}
}  // namespace

const std::vector<AI_InteractiveObjectCallback*>& AI_InteractiveObjectCallback::allInstances() { return all(); }

AI_InteractiveObjectCallback::AI_InteractiveObjectCallback(const reflx::View& values)
    : RessourceSpawner(values),
      m_enterCallback(std::make_unique<InteractiveCallback>(values.structField("m_enterCallback"))),
      m_exitCallback(std::make_unique<InteractiveCallback>(values.structField("m_exitCallback"))),
      m_Text_Empty(values, "m_Text_Empty") {
    m_lootType = values.i32Field("m_lootType").value_or(0);
    m_lootPicto = values.i32Field("m_lootPicto").value_or(0);
    m_isRandomGenerated = values.boolField("m_isRandomGenerated").value_or(false);
    m_Save = values.boolField("m_Save").value_or(false);
    m_NoMoreDialogByMission = values.boolField("m_NoMoreDialogByMission").value_or(false);
    for (size_t i = 0, n = values.arraySize("m_itemsToLoot"); i < n; i++) {
        const reflx::View e = values.element("m_itemsToLoot", i);
        m_itemsToLoot.push_back({e.i32Field("m_type").value_or(-1), e.i32Field("m_nbItem").value_or(0),
                                 e.i32Field("m_randomPercent").value_or(0)});
    }

    for (size_t i = 0, n = values.arraySize("m_animatedParts"); i < n; i++) {
        const reflx::View e = values.element("m_animatedParts", i);
        Part p;
        p.key = e.keyField("m_obj").value_or(0);
        p.type = e.i32Field("m_animationType").value_or(0);
        p.value = e.f32Field("m_animationValue").value_or(0.0f);
        p.duration = e.f32Field("m_animationDuration").value_or(0.0f);
        p.progress = e.f32Field("m_animationProgress").value_or(0.0f);
        p.initSight = e.vec3Field("m_initSight").value_or(core::Vec3{});
        p.initX = e.vec3Field("m_initHorizon").value_or(core::Vec3{});
        p.initPosition = e.vec3Field("m_initPosition").value_or(core::Vec3{});
        m_animatedParts.push_back(p);
    }

    for (size_t i = 0, n = values.arraySize("m_DialogByMission"); i < n; i++) {
        const reflx::View e = values.element("m_DialogByMission", i);
        m_DialogByMission.push_back({e.structField("m_FromMission").i32Field("m_value").value_or(0),
                                     e.structField("m_FromObjective").i32Field("m_value").value_or(0),
                                     e.i32Field("m_TxdRank").value_or(-1)});
    }

    all().push_back(this);
}

AI_InteractiveObjectCallback::~AI_InteractiveObjectCallback() {
    auto& a = all();
    a.erase(std::remove(a.begin(), a.end(), this), a.end());
}

void AI_InteractiveObjectCallback::callbackApplyOff(ai::Model* instance) {
    // 0x10176830 -> 0x101779B0
    auto& c = *static_cast<AI_InteractiveObjectCallback*>(instance);
    c.m_enterCallback->enable(false);  // +0x109
    c.m_exitCallback->enable(false);   // +0x379
}

void AI_InteractiveObjectCallback::reset() {
    // 0x10178660
    RessourceSpawner::reset();  // 0x10238FB0
    flag54_ = 1;

    // InteractiveApplyOff_CB on the modifier's apply-off event 0x15FFFF (0x1000B280)
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);
    m_enterCallback->objectSet(object, modifier);  // +0x88 the modifier, 0x1015E270
    m_enterCallback->reset();                   // vt+0x10
    m_enterCallback->testSet([this](Player* p) { return enterTest(p); });          // +0x1D0: 0x101774D0
    m_enterCallback->lastTestSet([this](Player* p) { return enterLastTest(p); });  // +0x1E0: 0x101779D0
    m_enterCallback->beginCheckSet([this](Player* p) { return enterBegin(p); });   // +0x1F0: 0x10177B70
    m_enterCallback->activationSet([this] { enterActivate(); });                      // +0x200: 0x10177D70
    m_enterCallback->endSet([this](bool aborted) { enterEnd(aborted); });             // +0x210: 0x10178400
    m_enterCallback->enable(false);  // +0x109
    m_exitCallback->objectSet(object, modifier);  // +0x2F8
    m_exitCallback->reset();
    m_exitCallback->activationSet([this] { exitActivate(); });  // +0x470: 0x10177610
    m_exitCallback->enable(false);  // +0x379

    // (m_Locks: each lock on the object (0x1000B810) and reset (vt+0x10): none in the data)
    partsState_ = 0;
    open_ = false;
    basesFollow_ = true;
    dialogIndex_ = 0;
    m_NoMoreDialogByMission = false;
    if (hub()) {
        m_itemsToLoot.clear();  // the resources manager's to fill ([I] not mirrored, T93)
        return;
    }

    if (!m_isRandomGenerated) return;

    // The draw: one step of the generator per item, the item kept when (s >> 8 ^ s) % 100 is below
    // its m_randomPercent and it isn't 0x219
    for (auto it = m_itemsToLoot.begin(); it != m_itemsToLoot.end();) {
        const i32 r = i32(g_zd_Random.step() % 100u);
        if (r < it->randomPercent && it->type != kNeverDrawn)
            ++it;
        else
            it = m_itemsToLoot.erase(it);
    }
}

void AI_InteractiveObjectCallback::init() {
    // 0x10178540: the locks reset again (none); (the object's vt+0xC: [I] what it is isn't traced)
    if (m_Save) {
        savedRead();  // 0x101BE180
        if (m_itemsToLoot.empty() && (m_lootType == 4 || m_lootType == 1 || m_lootType == 5 || m_lootType == 8 ||
                                      m_lootType == 0xD || m_lootType == 7 || m_lootType == 3))
            partsOpen();  // 0x10177E90
    }

    emptyShown_ = false;  // +0x5AD
}

void AI_InteractiveObjectCallback::start() {
    // 0x101784E0: the sound helper on the object, +0x5F8 untracked (0x10039B10). (With a hub, the
    // AI manager's +0x9C and a type other than 0, 6, 9, 2: an empty call, 0x101FFEF0)
    sounds_.init(object);
    partsSound_ = SoundInstanceList{{-1}, -1};
}

void AI_InteractiveObjectCallback::update(f32 dt) {
    // 0x10176DC0
    const bool exitOn = partsState_ == 0 && open_ && (!m_itemsToLoot.empty() || m_lootType == kChest);
    const bool wasEnterOn = m_enterCallback->enabled(), wasExitOn = m_exitCallback->enabled();
    m_exitCallback->enable(exitOn);  // +0x379
    bool allowed = true;
    if (m_lootType != 2 && m_lootType != 9) {
        // 0x102AC010: the DRC manager's backpack (+0x6D9) or the game flags' bit 6 (T18: 0)
        const DRCManager* drc = DRCManager::instance();
        allowed = drc && drc->hasBackpack();
    }

    m_enterCallback->enable(partsState_ == 0 && !open_ && allowed);  // +0x109
    if (loot_trace::on() && (m_lootType == 2 || m_lootType == 9) &&
        (wasEnterOn != m_enterCallback->enabled() || wasExitOn != m_exitCallback->enabled()))
        loot_trace::line("loot callbacks of %08X (serial %u): enter %d -> %d, exit %d -> %d (parts state %d open %d "
                         "items %d)",
                         object->saveKeyGet(), object->debugSerialGet(), wasEnterOn ? 1 : 0,
                         m_enterCallback->enabled() ? 1 : 0, wasExitOn ? 1 : 0, m_exitCallback->enabled() ? 1 : 0,
                         partsState_, open_ ? 1 : 0, int(m_itemsToLoot.size()));
    m_enterCallback->callbackUpdate(dt);  // vt+0x48
    m_exitCallback->callbackUpdate(dt);
    if (basesFollow_ && object) {
        // +0x5AC: the callbacks' bases (+0x290 / +0x284, +0x500 / +0x4F4) the object's position and
        // sight (vt+0x18, vt+0x2C)
        const core::Vec3 p = object->posGet(), s = object->sightGet();
        m_enterCallback->baseSet(p, s);
        m_exitCallback->baseSet(p, s);
    }

    // (The locks' updates, vt+0x48: none)
    partsUpdate(dt);
    // vt+0x50 (0x10176D80): the locks' 0x1016E060 (none)
}

void AI_InteractiveObjectCallback::savedRead() {
    // 0x101BE180: both records by the object's key (vt+0x60), in the current map's world
    // (0x101BCC80, none made)
    Universe* u = Universe::instance();
    if (!u || !object) return;
    const SaveManager& saves = u->saves();
    const u32 key = object->saveKeyGet();
    if (const auto* record = saves.lootRead(key)) {
        std::vector<Saved> items;
        for (const SaveManager::LootItem& i : *record) items.push_back({i.type, i.count});
        load(items, 4, false, false);  // 0x10178170(record, 4, 0, 0)
    }

    if (const auto index = saves.dialogRead(key)) dialogIndex_ = i32(*index);  // 0x10178150
}

void AI_InteractiveObjectCallback::partObjectsGet(std::vector<OBJ*>& out) const {
    // 0x10177860: room made for them (0x100C6960), then each part's object (its reference m_obj
    // resolved, null when it's gone)
    out.reserve(out.size() + m_animatedParts.size());
    for (const Part& part : m_animatedParts)
        out.push_back(part.key ? g_ai_EngineInterface->levelObjectGet(part.key) : nullptr);
}

i32 AI_InteractiveObjectCallback::itemTotal() const {
    // 0x10177920
    i32 n = 0;
    for (const Item& i : m_itemsToLoot) n += i.count;
    return n;
}

i32 AI_InteractiveObjectCallback::slotCount() const {
    // 0x101778F0
    const i32 n = entryCount();
    return m_lootType == kChest ? std::max(n, 30) : n;
}

i32 AI_InteractiveObjectCallback::typedCount() const {
    // 0x10177960
    i32 n = 0;
    for (const Item& i : m_itemsToLoot) n += i.type != -1 ? 1 : 0;
    return n;
}

bool AI_InteractiveObjectCallback::add(i32 type, i32 count) {
    // 0x10177000
    if (count == 0) return false;
    auto it =
        std::find_if(m_itemsToLoot.begin(), m_itemsToLoot.end(), [type](const Item& i) { return i.type == type; });
    i32 rest = count;
    if (it != m_itemsToLoot.end()) {
        it->count += count;
        if (it->count == 0) {
            remove(i32(it - m_itemsToLoot.begin()));  // 0x10178060
            return true;
        }

        // The type's capacity from the inventory application's inventory (0x102AABF0(0xC) +0x90C,
        // 0x1024A450), 100 without
        i32 max = 100, unused = 0;
        if (const DRCManager* drc = DRCManager::instance())
            if (const AppInventory* app = drc->inventory(); app && app->inventory())
                app->inventory()->pickableCapacity(type, &unused, &max);
        if (it->count <= max) return true;
        rest = it->count - max;
        if (rest < 1) return true;
        it->count = max;
    } else if (count < 1) {
        return true;
    }

    m_itemsToLoot.push_back({type, rest, 100});
    return true;
}

bool AI_InteractiveObjectCallback::remove(i32 i) {
    // 0x10178060. A bolt, 0x68, out of a body: 0x100985A0 on the object's BunnyActor.
    // With m_HUB's object loaded, the resources manager told
    // (0x10169670: the AI manager's +0x9C, 0x102C4D80(type, count)); the entry out (0x102C4290)
    if (i < 0 || entryCount() <= i) return false;
    if (m_itemsToLoot[size_t(i)].type == 0x68)
        if (BunnyActor* body = instanceOf<BunnyActor>(object)) body->boltLootRemove(m_itemsToLoot[size_t(i)].count);
    if (m_HUB && g_ai_EngineInterface->levelObjectGet(m_HUB))
        if (RessourcesManager* m = RessourcesManager::instance())
            m->taken(m_itemsToLoot[size_t(i)].type, m_itemsToLoot[size_t(i)].count);
    m_itemsToLoot.erase(m_itemsToLoot.begin() + i);

    return true;
}

void AI_InteractiveObjectCallback::bodyDetached() {
    // 0x10096850 calls each callback's vt+0xFC, not the active animation setter.
    m_enterCallback->savedActionSet(0x1000008);
    m_exitCallback->savedActionSet(0x1000009);
}

void AI_InteractiveObjectCallback::countTake(i32 i, i32 n) {
    // 0x101F9550: +0x570's entry i (its count at +4)
    Item& e = m_itemsToLoot[size_t(i)];
    e.count = std::max(e.count - n, 0);
}

i32 AI_InteractiveObjectCallback::putIn(i32 type, i32 count, i32 countMax, bool* placed) {
    // 0x10177100
    *placed = false;
    if (m_lootType != kChest) return count;
    if (PlayerManager* pm = PlayerManager::instance()) {
        const Player* p = pm->slot(0);  // (0x102DBCF0(0), +0x10C8)
        if (p && p->actor && p->actor->inventory() && u32(type - 100) < 0xB) {
            // Ammunition: the chest's stacks of it below countMax topped up first (MTH_IntMin)
            i32 rest = count;
            for (Item& e : m_itemsToLoot) {
                if (rest < 1) break;
                if (e.type == type && e.count < countMax) {
                    const i32 n = std::min(countMax - e.count, rest);
                    e.count += n;
                    rest -= n;
                }
            }

            *placed = rest == 0;
            count = rest;
        }

        if (*placed) return count;
    }

    if (0x1D < typedCount()) return count;  // vt+0x6C
    m_itemsToLoot.push_back({type, count, 100});
    *placed = true;
    return 0;
}

void AI_InteractiveObjectCallback::load(const std::vector<Saved>& saved, i32 player, bool noPlayer,
                                        bool weaponsCounted) {
    // 0x10178170
    m_isRandomGenerated = false;
    m_itemsToLoot.clear();

    // A player (not 4) given and not refused: the game player of that slot (0x102DBCF0) keeps only the
    // types its item table has seen (0x1019A210: +0x54 + 8 × the type's slot, 0x1019A2E0)
    const PlayerManager* players = PlayerManager::instance();
    const Player* seer = player != 4 && !noPlayer && players && player >= 0 ? players->player(u32(player)) : nullptr;
    for (const Saved& s : saved) {
        i32 type = s.type;
        if (weaponsCounted && ((-1 < type && type < 0x56) || type == 0x12E || type == 0x12F)) {
            // A weapon is replaced by its ammunition (0x10053670) and kept only with one and a count
            type = Inventory::ammunitionTypeOf(type);
            if (type == -1 || s.count == 0) continue;
        }

        if (type == -1) continue;
        if (seer && !seer->itemIsSeen(type)) continue;
        m_itemsToLoot.push_back({type, s.count, 100});
    }
}

bool AI_InteractiveObjectCallback::execAddItem(i32 item, i32 quantity) {
    // 0x10177800 (the parameters 0x10176710 decodes)
    if (quantity < 1) return false;
    add(item, quantity);  // vt+0x54
    return true;
}

namespace {

i32 addItem(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_AddItem (0x101767D0 -> 0x10177800) {m_item +0, m_quantity +4}
    // (rabbids::AI_InteractiveObjectCallback::ItemSpawnParam, 0x4C2CDCBA)
    auto* c = dynamic_cast<AI_InteractiveObjectCallback*>(instance);
    const reflx::View* v = methodParams(p);
    if (!c || !v) return 0;

    return c->execAddItem(v->i32Field("m_item").value_or(0), v->i32Field("m_quantity").value_or(0)) ? 1 : 0;
}

i32 noDialogByMission(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_NoDialogByMission (0x10176800 -> 0x10177850)
    auto* c = dynamic_cast<AI_InteractiveObjectCallback*>(instance);
    if (!c) return 0;
    c->execNoDialogByMission();

    return 1;
}

// (InteractiveApplyOff_CB, 0x10176830, is hooked by the reset; BeforeDestroy_InteractiveTemplate_CB,
// 0x101767A0, registered by name too: nothing hooks it)
reflx::Method g_methods[] = {
    {"Exec_AddItem", 0, 0, &addItem},
    {"Exec_NoDialogByMission", 0, 0, &noDialogByMission},
};

}  // namespace

void AI_InteractiveObjectCallback::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
