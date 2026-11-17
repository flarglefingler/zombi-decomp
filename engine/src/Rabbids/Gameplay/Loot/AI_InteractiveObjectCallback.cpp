#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

// AI_InteractiveObjectCallback (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ai_interactive_object_callback.cpp  (no class of its own)
//   ai_interactive_object_callback_parts.cpp  (no class of its own)
//   ai_interactive_object_callback_use.cpp  (no class of its own)
//   loot_trace.cpp                                       (no class of its own)

namespace Rabbids {

// rabbids::AI_InteractiveObjectCallback: its values, reset, init and update, and its items
// (docs/gameplay/loot.md 2, 3).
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
        p.initSight = e.vec3Field("m_initSight").value_or(Gear::Vec3{});
        p.initX = e.vec3Field("m_initHorizon").value_or(Gear::Vec3{});
        p.initPosition = e.vec3Field("m_initPosition").value_or(Gear::Vec3{});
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
        const Gear::Vec3 p = object->posGet(), s = object->sightGet();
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

void AI_InteractiveObjectCallback::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

// rabbids::AI_InteractiveObjectCallback: the animated parts, the doors and drawers its open and
// close move (docs/gameplay/loot.md 5).
namespace {
constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

// A part's object: its reference's (m_obj: +4 the object when +8 > 0), the world's object of it
OBJ* partObject(u32 key) { return key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr; }
}  // namespace

void AI_InteractiveObjectCallback::partsOpen() {
    // 0x10177E90
    if (partsState_ != 0) return;
    partsState_ = 1;
    for (Part& p : m_animatedParts) {
        p.progress = 0.0f;
        p.object = partObject(p.key);
        if (!p.object) continue;  // ([I] the DLL calls through a null object)
        p.initSight = p.object->sightGet();     // vt+0x2C
        p.initX = p.object->xAxisGet();         // vt+0x24
        p.initPosition = p.object->posGet();    // vt+0x18
    }
}

void AI_InteractiveObjectCallback::partsClose() {
    // 0x10177710's / 0x10177610's: the closing sound (item 1 on +0x5F8), the motion closing
    sounds_.play(partsSound_, 1, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);  // 0x10039F00
    partsState_ = 2;
    for (Part& p : m_animatedParts) p.progress = 0.0f;
}

void AI_InteractiveObjectCallback::partsUpdate(f32 dt) {
    // 0x10176DC0's end
    if (partsState_ == 0) return;
    bool moving = false;
    for (i32 i = 0; i < i32(m_animatedParts.size()); i++) {
        Part& p = m_animatedParts[size_t(i)];
        f32 ratio = p.progress / p.duration;
        if (1.0f <= ratio) {
            if (partsState_ == 2) partReset(i);  // 0x10177F70
        } else {
            if (partsState_ == 2) ratio = 1.0f - ratio;
            partSet(i, ratio);  // 0x10177250
            moving = true;
        }

        p.progress = dt + p.progress;
    }

    if (moving) return;
    const i32 state = partsState_;
    partsState_ = 0;
    open_ = state == 1;  // +0x5A8
}

void AI_InteractiveObjectCallback::partSet(i32 i, f32 ratio) {
    // 0x10177250: the value at the ratio (degrees turned into radians for the turns, 0.0055555557
    // being 1/180); the turns by 0x101792D0 (rabbids::rotateCW's computation)
    Part& p = m_animatedParts[size_t(i)];
    OBJ* o = p.object;
    if (!o) return;
    const f32 v = p.value * ratio;
    const f32 angle = v * 3.1415927f * 0.0055555557f;
    const Gear::Vec3 banking = o->bankingGet();  // vt+0x34

    switch (p.type) {
        case 0: {
            const Gear::Vec3 s = rotateCW(p.initSight, angle, p.initX);
            o->sightBankingSet(&s, &kUp);  // vt+0x30
            return;
        }
        case 1: {
            const Gear::Vec3 x = rotateCW(p.initX, angle, p.initSight);
            o->xAxisBankingSet(&x, &kUp);  // vt+0x28
            return;
        }
        case 2: {
            const Gear::Vec3 s = rotateCW(p.initSight, angle, banking);
            o->sightBankingSet(&s, &kUp);
            return;
        }
        case 3:
        case 4:
        case 5: {
            // Moved along the kept X axis, sight, or the current banking
            const Gear::Vec3 d = p.type == 3 ? p.initX : p.type == 4 ? p.initSight : banking;
            const Gear::Vec3 to{v * d.x + p.initPosition.x, v * d.y + p.initPosition.y, v * d.z + p.initPosition.z};
            o->posSet(&to);  // vt+0x1C

            return;
        }
        default:
            return;
    }
}

void AI_InteractiveObjectCallback::partReset(i32 i) {
    // 0x10177F70: types 0..2 their kept sight then X axis (vt+0x30, vt+0x28), the others their kept
    // position (vt+0x1C)
    Part& p = m_animatedParts[size_t(i)];
    OBJ* o = p.object;
    if (!o) return;
    if (u32(p.type) < 3) {
        o->sightBankingSet(&p.initSight, &kUp);
        o->xAxisBankingSet(&p.initX, &kUp);
        return;
    }

    o->posSet(&p.initPosition);
}

// rabbids::AI_InteractiveObjectCallback: the enter callback's delegates (the tests, the begin, the
// open), its end, the exit callback's close and the inventory's close (docs/gameplay/loot.md 4).
namespace {

constexpr i32 kBody = 2, kPlayerBody = 9;

bool body(i32 type) { return type == kBody || type == kPlayerBody; }

// A player's actor's first puppet (+0x44's +0xBC, vt+0x94(0)); null without
Puppet* playerPuppet(const Player* p) {
    if (!p || !p->actor || !p->actor->puppet()) return nullptr;
    return p->actor->puppet()->puppetOfKind(0);
}

// 0x1019A150: a player's actor's position. [I] Without an actor, zero (as door.cpp's)
Gear::Vec3 playerPosition(const Player* p) {
    return p && p->actor && p->actor->object ? p->actor->object->posGet() : Gear::Vec3{};
}

// The DRC manager's 0x102AC010: its backpack (+0x6D9) or the game flags' bit 6 (T18: 0)
bool backpack() {
    const DRCManager* drc = DRCManager::instance();
    return drc && drc->hasBackpack();
}

// 0x1001B0F0 then 0x101E0720: the object's scanner tag retired (+0xC3) and a zombie's marker out
void scannerMark(OBJ* object) {
    if (ScannerPickable* s = object ? instanceOf<ScannerPickable>(object) : nullptr) s->retireUnmark();
}

}  // namespace

bool AI_InteractiveObjectCallback::enterTest(Player* player) {
    // 0x101774D0: a body only, at the player's height (within 0.5 m) unless either is in water
    // deeper than 0.1
    if (!body(m_lootType)) return true;
    BunnyActor* bunny = instanceOf<BunnyActor>(object);  // 0x10049490
    if (!bunny) return true;
    Puppet* bp = bunny->puppet() ? bunny->puppet()->puppetOfKind(0) : nullptr;  // +0xBC vt+0x94(0)
    Puppet* pp = playerPuppet(player);
    if (!bp || !pp) return false;
    if (bp->waterDepthOver(0.1f)) return true;  // 0x10273F90
    if (pp->waterDepthOver(0.1f)) return true;
    const f32 z = playerPosition(player).z;

    return std::fabs(bunny->object->posGet().z - z) <= 0.5f;
}

bool AI_InteractiveObjectCallback::enterLastTest(Player* player) {
    // 0x101779D0: a body only: nothing (query mask 0x800) on the segment from 0.5 m above the body
    // to the player
    if (!body(m_lootType)) return true;
    BunnyActor* bunny = instanceOf<BunnyActor>(object);
    if (!bunny || !player) return true;
    const Gear::Vec3 p = playerPosition(player);
    const Gear::Vec3 b = bunny->object->posGet();
    const Gear::Vec3 origin{b.x, b.y, b.z + 0.5f};
    const Gear::Vec3 delta{p.x - b.x, p.y - b.y, p.z - b.z};
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = phys.rayNew();                     // vt+0xBC

    ray->set(&origin, &delta);
    params->queryMaskSet(0x800, 0);  // (+0x10 / +0x14)
    physics::World* world = phys.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);
    phys.queriesRun(0);
    const bool hit = result && result->hasHit();  // vt+0x10
    if (result) phys.resultRelease(result);  // 0x1003C1F0
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);

    return !hit;
}

bool AI_InteractiveObjectCallback::enterBegin(Player* player) {
    // 0x10177B70
    loot_trace::line("loot begin asked: object %08X (serial %u) type %d items %d backpack %d", object->saveKeyGet(),
                     object->debugSerialGet(), m_lootType, entryCount(), backpack() ? 1 : 0);
    if (!body(m_lootType)) return true;
    BunnyActor* bunny = instanceOf<BunnyActor>(object);

    // The refusals' end (LAB_10177D35): the callback's m_Angle 0 (+0x168), its use ended (vt+0xCC)
    // with `aborted`, the object's scanner tag marked
    auto refuse = [&](bool aborted) {
        loot_trace::line("loot begin REFUSED (aborted %d)", aborted ? 1 : 0);
        m_enterCallback->angleSet(0.0f);
        m_enterCallback->endUse(aborted);
        scannerMark(object);

        return false;
    };

    if (bunny) {
        if (backpack()) {
            // In water deeper than 0.1 (the body's or the player's): the water's search, 0x1000027,
            // and its end, 0x1000028; the camera's action set 0x2C0; no walk to the point
            Puppet* bp = bunny->puppet() ? bunny->puppet()->puppetOfKind(0) : nullptr;
            Puppet* pp = playerPuppet(player);
            if ((bp && bp->waterDepthOver(0.1f)) || (pp && pp->waterDepthOver(0.1f))) {
                m_enterCallback->genericActionSet(0x1000027);     // vt+0xF8
                m_exitCallback->savedActionSet(0x1000028);        // vt+0xFC
                m_enterCallback->cameraActionDefaultSet(0x2C0);   // +0xB4 (the template's +0x4C)
                m_enterCallback->reachPositionSet(false);         // +0x148
            }
        }

        if (entryCount() != 0 && bunny->fakePlayerZombie()) {
            // John Doe: everything handed over at once (0x10097C80), the prompt off and its user
            // forgotten (0x1015E130). [I] His items are still the record's, not this container's (T88)
            bunny->playerZombieLootTake();
            m_enterCallback->promptOff();

            return refuse(false);
        }

        if (bunny->jammer() && bunny->jammerNeedBooh() && !bunny->jammerFinished()) {
            bunny->jammerSearchedSet();  // +0xCC2
            loot_trace::line("loot begin REFUSED: a jammer that still needs her booh");
            return false;
        }
    }

    if (entryCount() != 0 && backpack()) {
        loot_trace::line("loot begin ACCEPTED");
        return true;
    }

    if (Puppet* pp = playerPuppet(player)) pp->playItem(0x37, 0);  // 0x10274F20(0x37, 0)
    if (emptyShown_) return false;
    emptyShown_ = true;
    m_enterCallback->userSet(player);  // +0x110
    m_enterCallback->timedTextShow(m_Text_Empty, 1.5f);  // 0x1015DF70
    m_enterCallback->userSet(nullptr);

    return refuse(true);
}

void AI_InteractiveObjectCallback::enterActivate() {
    // 0x10177D70
    loot_trace::line("loot activation: object %08X (serial %u) parts state %d open %d -> %s", object->saveKeyGet(),
                     object->debugSerialGet(), partsState_, open_ ? 1 : 0,
                     partsState_ == 0 ? "the container opens and the screen is asked"
                                      : "NO open and NO screen: the parts aren't still");
    if (partsState_ == 0) {
        sounds_.play(partsSound_, 2, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);  // item 2 on +0x5F8
        BunnyActor* bunny = instanceOf<BunnyActor>(object);
        bool water = false;
        if (Player* user = m_enterCallback->user()) {
            Puppet* pp = playerPuppet(user);
            water = pp && pp->waterDepthOver(0.1f);
        }

        if (water) {
            sounds_.play(searchSound_, 0x38, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
        } else if (!bunny) {
            sounds_.play(searchSound_, 0x34, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
        } else if (BunnyPuppet* bp = dynamic_cast<BunnyPuppet*>(bunny->body())) {
            bp->lootSoundStart();  // vt+0xA4, 0x1008D8E0
        }

        partsOpen();  // 0x10177E90
        DRCManager* drc = DRCManager::instance();
        if (!drc) {
            loot_trace::line("loot activation: NO DRC manager, no screen");
            return;
        }

        drc->lootOpen(this);  // 0x102AC8C0
    }

    if (BunnyActor* bunny = instanceOf<BunnyActor>(object)) bunny->playerCorpseSearched();  // 0x10177E6D
    if (!m_NoMoreDialogByMission) {
        dialogPlay();  // 0x10178420
        m_NoMoreDialogByMission = true;
    }
}

i32 AI_InteractiveObjectCallback::dialogPick() const {
    // 0x101B1B70 (its third argument 0: an active flag counts as well as a validated one)
    MissionManager* missions = MissionManager::instance();  // DAT_1039602C
    if (!missions) return -1;
    i32 pick = -1;
    for (size_t i = 0; i < m_DialogByMission.size(); i++) {
        const DialogByMission& d = m_DialogByMission[i];
        if (i == 0 && d.fromMission == 0) {
            pick = i32(i);
            continue;
        }

        s_mission* m = missions->mission(d.fromMission);  // 0x102E6B40
        if (!m || !(m->active || m->validated)) continue;  // +0x24, +0x25
        if (d.fromObjective != 0) {
            const s_objective* o = m->objective(d.fromObjective);  // 0x102E6DC0
            if (!o || !(o->active || o->validated)) continue;      // +0x38, +0x39
        }

        pick = i32(i);
    }

    return pick;
}

void AI_InteractiveObjectCallback::dialogPlay() {
    // 0x10178420
    if (dialogIndex_ >= i32(m_DialogByMission.size())) return;
    const i32 pick = dialogPick();
    if (pick == -1 || pick < dialogIndex_) return;

    // The index's entry, not the pick's
    if (DialogManager* dm = DialogManager::instance())
        dm->ownerPlay(object, 0, false, m_DialogByMission[size_t(dialogIndex_)].txdRank, -1, 0);  // 0x10298830
    dialogIndex_++;
    if (Universe* u = Universe::instance(); u && object)
        u->saves().dialogWrite(object->saveKeyGet(), u32(dialogIndex_));  // 0x101BFAF0
}

void AI_InteractiveObjectCallback::enterEnd(bool aborted) {
    // 0x10178400: the close when it isn't closing
    loot_trace::line("loot enter callback's end: aborted %d parts state %d", aborted ? 1 : 0, partsState_);
    if (partsState_ != 2) exitActivate();
}

void AI_InteractiveObjectCallback::exitActivate() {
    // 0x10177610
    loot_trace::line("loot exit callback's activation (the close): parts state %d items %d", partsState_,
                     int(m_itemsToLoot.size()));
    BunnyActor* bunny = instanceOf<BunnyActor>(object);
    if (partsState_ != 2) {
        if (!m_itemsToLoot.empty() || m_lootType == kChest) partsClose();
        if (!bunny)
            soundListStop(searchSound_);  // 0x1003A440 (+0x60C)
        else if (BunnyPuppet* bp = dynamic_cast<BunnyPuppet*>(bunny->body()))
            bp->lootSoundStop();  // 0x1008DA10
        DRCManager* drc = DRCManager::instance();
        if (!drc) return;
        drc->lootClose(this, true);  // 0x102ACC70
    }

    if (m_Save) {
        // 0x101BFBD0: the items into the save's lootInventories record (0x10178310)
        if (Universe* u = Universe::instance(); u && object) {
            std::vector<SaveManager::LootItem> saved;
            for (const Item& i : m_itemsToLoot) saved.push_back({i.type, i.count});
            u->saves().lootWrite(object->saveKeyGet(), saved);
        }
    }

    if (bunny) bunny->playerCorpseSearched();  // 0x101776FD, after the optional loot snapshot
}

void AI_InteractiveObjectCallback::closeByApp(Player* player) {
    // 0x10177710
    loot_trace::line("loot closed by the app: parts state %d exit callback in use %d -> %s", partsState_,
                     m_exitCallback->inUse() ? 1 : 0,
                     !m_exitCallback->inUse() && player ? "the exit callback's use starts" : "NO exit use is started");
    if (partsState_ != 2) {
        if (m_itemsToLoot.empty() && m_lootType != kChest)
            scannerMark(object);
        else
            partsClose();
        BunnyActor* bunny = instanceOf<BunnyActor>(object);
        if (!bunny)
            soundListStop(searchSound_);
        else if (BunnyPuppet* bp = dynamic_cast<BunnyPuppet*>(bunny->body()))
            bp->lootSoundStop();
    }

    if (!m_exitCallback->inUse() && player) m_exitCallback->startUse(player);  // 0x10161CB0, 0x10161CC0 (vt+0xC4)
}

}  // namespace Rabbids

// ZD_LOOT_TRACE's output (AI_InteractiveObjectCallback.h).
namespace Rabbids::loot_trace {

namespace {

u32 g_frame = 0;

f64 wallSeconds() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<f64>(std::chrono::steady_clock::now() - start).count();
}

}  // namespace

bool on() {
    static const bool enabled = [] {
        const char* v = Gear::switchGet("ZD_LOOT_TRACE");
        return v && *v && std::strcmp(v, "0") != 0;
    }();

    return enabled;
}

void tick() {
    if (on()) ++g_frame;
}

void line(const char* format, ...) {
    if (!on()) return;
    char text[640];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::trace(Gear::Channel::Loot, "loot-trace f=%u t=%.3f dt=%.1fms wall=%.3f %s\n", g_frame, f64(ai.TIME_Get()),
                f64(ai.TIME_GetDT()) * 1000.0, wallSeconds(), text);
    std::fflush(stdout);
}

}  // namespace Rabbids::loot_trace
