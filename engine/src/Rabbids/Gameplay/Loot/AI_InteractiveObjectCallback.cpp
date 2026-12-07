#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

// The loot container `rabbids::AI_InteractiveObjectCallback` (hash 0x3788BB4A, registration 0x10178970; the
// lockers, boxes, suitcases, the Safe House's chest and the zombies' bodies), in four parts: its values, reset,
// init, update and items; its animated parts (the doors and drawers its open and close move); its use (the enter
// and exit callbacks' delegates, the begin check, the open and the close); and the ZD_LOOT_TRACE diagnostic (ours,
// not the game's, in its own namespace `Rabbids::loot_trace`, last).
// Was: ai_interactive_object_callback.cpp (values, reset, init, update, items),
// ai_interactive_object_callback_parts.cpp (the animated parts), ai_interactive_object_callback_use.cpp (the use),
// loot_trace.cpp (the diagnostic).
// Specified by docs/gameplay/loot.md (sections 2 to 5 and 9) and docs/engine.md (the debug variables).

namespace Rabbids {

// rabbids::AI_InteractiveObjectCallback: its values, reset, init and update, and its items
// (docs/gameplay/loot.md 2, 3).
namespace {

// The m_lootType values the code names
constexpr i32 kChest = 6;       // the Safe House's chest
constexpr i32 kBody = 2;        // Zombie_Actor_Loot: a zombie's body
constexpr i32 kPlayerBody = 9;  // the previous survivor's body

// 0x10178660's draw: the generator's step modulo this, kept when below the entry's m_randomPercent
constexpr u32 kPercentRange = 100u;
constexpr i32 kNeverDrawn = 0x219;  // the reset's draw always removes this item type

constexpr i32 kRandomPercentAlways = 100;  // the percent of an entry added at run time: it stays at the draw
constexpr i32 kDefaultCapacity = 100;      // 0x10177000: the type's capacity without an inventory application

// The chest's screen shows at least this many entries; it takes at most this many typed ones (0x10177100's
// `0x1D < typedCount()` refuses the 31st: the typed entries are counted from 0 to this index)
constexpr i32 kChestSlotCount = 30;
constexpr i32 kChestLastTypedIndex = 0x1D;

// 0x10177000 / 0x10177100: ammunition item types (100..110) top up the chest's stacks before a new entry
constexpr i32 kAmmunitionFirstType = 100;
constexpr u32 kAmmunitionTypeCount = 0xB;

constexpr i32 kBoltType = 0x68;  // 0x10178060: a body's bolt, out of its BunnyActor too (0x100985A0)

// 0x10178170: the item types its test calls weapons: 0..0x55, and two more ([I] untraced which items 0x12E and
// 0x12F are: the DLL's test names only the values)
constexpr i32 kWeaponTypeEnd = 0x56;
constexpr i32 kExtraWeaponTypeA = 0x12E;
constexpr i32 kExtraWeaponTypeB = 0x12F;

constexpr i32 kNoGamePlayer = 4;  // the `player` of load(): not a game player (no item filter)

std::vector<AI_InteractiveObjectCallback*>& allContainers() {
    static std::vector<AI_InteractiveObjectCallback*> result;
    return result;
}

}  // namespace

const std::vector<AI_InteractiveObjectCallback*>& AI_InteractiveObjectCallback::allInstances() {
    return allContainers();
}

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

    for (size_t i = 0, count = values.arraySize("m_itemsToLoot"); i < count; i++) {
        const reflx::View entry = values.element("m_itemsToLoot", i);
        m_itemsToLoot.push_back({entry.i32Field("m_type").value_or(-1), entry.i32Field("m_nbItem").value_or(0),
                                 entry.i32Field("m_randomPercent").value_or(0)});
    }

    for (size_t i = 0, count = values.arraySize("m_animatedParts"); i < count; i++) {
        const reflx::View entry = values.element("m_animatedParts", i);
        Part part;
        part.key = entry.keyField("m_obj").value_or(0);
        part.type = entry.i32Field("m_animationType").value_or(0);
        part.value = entry.f32Field("m_animationValue").value_or(0.0f);
        part.duration = entry.f32Field("m_animationDuration").value_or(0.0f);
        part.progress = entry.f32Field("m_animationProgress").value_or(0.0f);
        part.initSight = entry.vec3Field("m_initSight").value_or(Gear::Vec3{});
        part.initX = entry.vec3Field("m_initHorizon").value_or(Gear::Vec3{});
        part.initPosition = entry.vec3Field("m_initPosition").value_or(Gear::Vec3{});
        m_animatedParts.push_back(part);
    }

    for (size_t i = 0, count = values.arraySize("m_DialogByMission"); i < count; i++) {
        const reflx::View entry = values.element("m_DialogByMission", i);
        m_DialogByMission.push_back({entry.structField("m_FromMission").i32Field("m_value").value_or(0),
                                     entry.structField("m_FromObjective").i32Field("m_value").value_or(0),
                                     entry.i32Field("m_TxdRank").value_or(-1)});
    }

    allContainers().push_back(this);
}

AI_InteractiveObjectCallback::~AI_InteractiveObjectCallback() {
    auto& containers = allContainers();
    containers.erase(std::remove(containers.begin(), containers.end(), this), containers.end());
}

void AI_InteractiveObjectCallback::callbackApplyOff(ai::Model* instance) {
    // 0x10176830 -> 0x101779B0
    auto& container = *static_cast<AI_InteractiveObjectCallback*>(instance);
    container.m_enterCallback->enable(false);  // +0x109
    container.m_exitCallback->enable(false);   // +0x379
}

void AI_InteractiveObjectCallback::reset() {
    // 0x10178660
    RessourceSpawner::reset();  // 0x10238FB0
    flag54_ = 1;

    // InteractiveApplyOff_CB on the modifier's apply-off event 0x15FFFF (0x1000B280)
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);

    m_enterCallback->objectSet(object, modifier);  // +0x88 the modifier, 0x1015E270
    m_enterCallback->reset();                      // vt+0x10
    m_enterCallback->testSet([this](Player* player) { return enterTest(player); });          // +0x1D0: 0x101774D0
    m_enterCallback->lastTestSet([this](Player* player) { return enterLastTest(player); });  // +0x1E0: 0x101779D0
    m_enterCallback->beginCheckSet([this](Player* player) { return enterBegin(player); });   // +0x1F0: 0x10177B70
    m_enterCallback->activationSet([this] { enterActivate(); });                             // +0x200: 0x10177D70
    m_enterCallback->endSet([this](bool aborted) { enterEnd(aborted); });                    // +0x210: 0x10178400
    m_enterCallback->enable(false);                                                          // +0x109

    m_exitCallback->objectSet(object, modifier);  // +0x2F8
    m_exitCallback->reset();
    m_exitCallback->activationSet([this] { exitActivate(); });  // +0x470: 0x10177610
    m_exitCallback->enable(false);                              // +0x379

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
    for (auto entry = m_itemsToLoot.begin(); entry != m_itemsToLoot.end();) {
        const i32 roll = i32(g_zd_Random.step() % kPercentRange);

        if (roll < entry->randomPercent && entry->type != kNeverDrawn)
            ++entry;
        else
            entry = m_itemsToLoot.erase(entry);
    }
}

void AI_InteractiveObjectCallback::init() {
    // 0x10178540: the locks reset again (none); (the object's vt+0xC: [I] what it is isn't traced)
    if (m_Save) {
        savedRead();  // 0x101BE180

        // An empty container of these types is shown open (docs/gameplay/loot.md 4.1: 1, 3, 4, 5, 7, 8 and
        // 13, which the DLL spells 0xD)
        if (m_itemsToLoot.empty() && (m_lootType == 4 || m_lootType == 1 || m_lootType == 5 || m_lootType == 8 ||
                                      m_lootType == 13 || m_lootType == 7 || m_lootType == 3))
            partsOpen();  // 0x10177E90
    }

    emptyShown_ = false;  // +0x5AD
    CoopLink::containerReady(*this);  // ours (co-op, coop.md 12.54): the session's takes out of it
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
    const bool wasEnterOn = m_enterCallback->enabled();
    const bool wasExitOn = m_exitCallback->enabled();

    m_exitCallback->enable(exitOn);  // +0x379

    bool allowed = true;
    if (m_lootType != kBody && m_lootType != kPlayerBody) {
        // 0x102AC010: the DRC manager's backpack (+0x6D9) or the game flags' bit 6 (T18: 0)
        const DRCManager* drc = DRCManager::instance();
        allowed = drc && drc->hasBackpack();
    }

    m_enterCallback->enable(partsState_ == 0 && !open_ && allowed);  // +0x109

    if (loot_trace::on() && (m_lootType == kBody || m_lootType == kPlayerBody) &&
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
        const Gear::Vec3 position = object->posGet();
        const Gear::Vec3 sight = object->sightGet();
        m_enterCallback->baseSet(position, sight);
        m_exitCallback->baseSet(position, sight);
    }

    // (The locks' updates, vt+0x48: none)
    partsUpdate(dt);
    // vt+0x50 (0x10176D80): the locks' 0x1016E060 (none)
}

void AI_InteractiveObjectCallback::savedRead() {
    // 0x101BE180: both records by the object's key (vt+0x60), in the current map's world
    // (0x101BCC80, none made)
    Universe* universe = Universe::instance();
    if (!universe || !object) return;

    const SaveManager& saves = universe->saves();
    const u32 key = object->saveKeyGet();

    if (const auto* record = saves.lootRead(key)) {
        std::vector<Saved> items;
        for (const SaveManager::LootItem& lootItem : *record) items.push_back({lootItem.type, lootItem.count});
        load(items, kNoGamePlayer, false, false);  // 0x10178170(record, 4, 0, 0)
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
    i32 total = 0;
    for (const Item& item : m_itemsToLoot) total += item.count;
    return total;
}

i32 AI_InteractiveObjectCallback::slotCount() const {
    // 0x101778F0
    const i32 entries = entryCount();
    return m_lootType == kChest ? std::max(entries, kChestSlotCount) : entries;
}

i32 AI_InteractiveObjectCallback::typedCount() const {
    // 0x10177960
    i32 typed = 0;
    for (const Item& item : m_itemsToLoot) typed += item.type != -1 ? 1 : 0;
    return typed;
}

bool AI_InteractiveObjectCallback::add(i32 type, i32 count) {
    // 0x10177000
    if (count == 0) return false;

    auto entry = std::find_if(m_itemsToLoot.begin(), m_itemsToLoot.end(),
                              [type](const Item& item) { return item.type == type; });
    i32 rest = count;

    if (entry != m_itemsToLoot.end()) {
        entry->count += count;
        if (entry->count == 0) {
            remove(i32(entry - m_itemsToLoot.begin()));  // 0x10178060
            return true;
        }

        // The type's capacity from the inventory application's inventory (0x102AABF0(0xC) +0x90C,
        // 0x1024A450), 100 without
        i32 capacity = kDefaultCapacity;
        i32 unused = 0;
        if (const DRCManager* drc = DRCManager::instance())
            if (const AppInventory* app = drc->inventory(); app && app->inventory())
                app->inventory()->pickableCapacity(type, &unused, &capacity);

        if (entry->count <= capacity) return true;

        rest = entry->count - capacity;
        if (rest < 1) return true;

        entry->count = capacity;
    } else if (count < 1) {
        return true;
    }

    m_itemsToLoot.push_back({type, rest, kRandomPercentAlways});
    return true;
}

bool AI_InteractiveObjectCallback::remove(i32 index) {
    // 0x10178060. A bolt, 0x68, out of a body: 0x100985A0 on the object's BunnyActor.
    // With m_HUB's object loaded, the resources manager told
    // (0x10169670: the AI manager's +0x9C, 0x102C4D80(type, count)); the entry out (0x102C4290)
    if (index < 0 || entryCount() <= index) return false;

    if (m_itemsToLoot[size_t(index)].type == kBoltType)
        if (BunnyActor* body = instanceOf<BunnyActor>(object)) body->boltLootRemove(m_itemsToLoot[size_t(index)].count);

    if (m_HUB && g_ai_EngineInterface->levelObjectGet(m_HUB))
        if (RessourcesManager* resources = RessourcesManager::instance())
            resources->taken(m_itemsToLoot[size_t(index)].type, m_itemsToLoot[size_t(index)].count);

    m_itemsToLoot.erase(m_itemsToLoot.begin() + index);

    return true;
}

void AI_InteractiveObjectCallback::bodyDetached() {
    // 0x10096850 calls each callback's vt+0xFC, not the active animation setter.
    m_enterCallback->savedActionSet(kDetachedBodyEnterAction);
    m_exitCallback->savedActionSet(kDetachedBodyExitAction);
}

void AI_InteractiveObjectCallback::countTake(i32 index, i32 amount) {
    // 0x101F9550: +0x570's entry i (its count at +4)
    Item& entry = m_itemsToLoot[size_t(index)];
    entry.count = std::max(entry.count - amount, 0);
}

i32 AI_InteractiveObjectCallback::putIn(i32 type, i32 count, i32 countMax, bool* placed) {
    // 0x10177100
    *placed = false;
    if (m_lootType != kChest) return count;

    if (PlayerManager* players = PlayerManager::instance()) {
        const Player* player = players->slot(0);  // (0x102DBCF0(0), +0x10C8)

        if (player && player->actor && player->actor->inventory() &&
            u32(type - kAmmunitionFirstType) < kAmmunitionTypeCount) {
            // Ammunition: the chest's stacks of it below countMax topped up first (MTH_IntMin)
            i32 rest = count;
            for (Item& entry : m_itemsToLoot) {
                if (rest < 1) break;

                if (entry.type == type && entry.count < countMax) {
                    const i32 moved = std::min(countMax - entry.count, rest);
                    entry.count += moved;
                    rest -= moved;
                }
            }

            *placed = rest == 0;
            count = rest;
        }

        if (*placed) return count;
    }

    if (kChestLastTypedIndex < typedCount()) return count;  // vt+0x6C

    m_itemsToLoot.push_back({type, count, kRandomPercentAlways});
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
    const Player* seer =
        player != kNoGamePlayer && !noPlayer && players && player >= 0 ? players->player(u32(player)) : nullptr;

    for (const Saved& entry : saved) {
        i32 type = entry.type;

        if (weaponsCounted &&
            ((-1 < type && type < kWeaponTypeEnd) || type == kExtraWeaponTypeA || type == kExtraWeaponTypeB)) {
            // A weapon is replaced by its ammunition (0x10053670) and kept only with one and a count
            type = Inventory::ammunitionTypeOf(type);
            if (type == -1 || entry.count == 0) continue;
        }

        if (type == -1) continue;
        if (seer && !seer->itemIsSeen(type)) continue;

        m_itemsToLoot.push_back({type, entry.count, kRandomPercentAlways});
    }
}

bool AI_InteractiveObjectCallback::execAddItem(i32 item, i32 quantity) {
    // 0x10177800 (the parameters 0x10176710 decodes)
    if (quantity < 1) return false;

    add(item, quantity);  // vt+0x54
    return true;
}

namespace {

i32 addItem(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_AddItem (0x101767D0 -> 0x10177800) {m_item +0, m_quantity +4}
    // (rabbids::AI_InteractiveObjectCallback::ItemSpawnParam, 0x4C2CDCBA)
    auto* container = dynamic_cast<AI_InteractiveObjectCallback*>(instance);
    const reflx::View* values = methodParams(params);
    if (!container || !values) return 0;

    return container->execAddItem(values->i32Field("m_item").value_or(0), values->i32Field("m_quantity").value_or(0))
               ? 1
               : 0;
}

i32 noDialogByMission(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_NoDialogByMission (0x10176800 -> 0x10177850)
    auto* container = dynamic_cast<AI_InteractiveObjectCallback*>(instance);
    if (!container) return 0;

    container->execNoDialogByMission();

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

// A part's m_animationType (0x10177250): 0..2 turn the object, 3..5 move it
constexpr i32 kPartTurnSightAboutX = 0;        // its sight turned about its X axis
constexpr i32 kPartTurnXAboutSight = 1;        // its X axis about its sight
constexpr i32 kPartTurnSightAboutBanking = 2;  // its sight about its banking
constexpr i32 kPartMoveAlongX = 3;             // moved along its X axis
constexpr i32 kPartMoveAlongSight = 4;         // moved along its sight
constexpr i32 kPartMoveAlongBanking = 5;       // moved along its banking

// 0x10177250: degrees to radians, as the DLL spells them (0.0055555557 being 1/180)
constexpr f32 kPi = 3.1415927f;
constexpr f32 kOneOver180 = 0.0055555557f;

// The close's sound items on the parts' list (+0x5F8), and the play flags word the DLL passes
constexpr i32 kSoundItemClose = 1;                 // 0x10177710 / 0x10177610
constexpr i32 kSoundItemOpen = 2;                  // 0x10177D70
constexpr i64 kSoundFlags = i64(0xFFFFFFFFu);      // [I] untraced: the play flags word (all bits)

// A part's object: its reference's (m_obj: +4 the object when +8 > 0), the world's object of it
OBJ* partObject(u32 key) { return key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr; }

}  // namespace

void AI_InteractiveObjectCallback::partsOpen() {
    // 0x10177E90
    if (partsState_ != 0) return;

    partsState_ = 1;

    for (Part& part : m_animatedParts) {
        part.progress = 0.0f;
        part.object = partObject(part.key);
        if (!part.object) continue;  // ([I] the DLL calls through a null object)

        part.initSight = part.object->sightGet();   // vt+0x2C
        part.initX = part.object->xAxisGet();       // vt+0x24
        part.initPosition = part.object->posGet();  // vt+0x18
    }
}

void AI_InteractiveObjectCallback::partsClose() {
    // 0x10177710's / 0x10177610's: the closing sound (item 1 on +0x5F8), the motion closing
    sounds_.play(partsSound_, kSoundItemClose, object, 0, false, kSoundFlags, -1, -1, 0);  // 0x10039F00
    partsState_ = 2;
    for (Part& part : m_animatedParts) part.progress = 0.0f;
}

void AI_InteractiveObjectCallback::partsUpdate(f32 dt) {
    // 0x10176DC0's end
    if (partsState_ == 0) return;

    bool moving = false;
    for (i32 i = 0; i < i32(m_animatedParts.size()); i++) {
        Part& part = m_animatedParts[size_t(i)];
        f32 ratio = part.progress / part.duration;

        if (1.0f <= ratio) {
            if (partsState_ == 2) partReset(i);  // 0x10177F70
        } else {
            if (partsState_ == 2) ratio = 1.0f - ratio;
            partSet(i, ratio);  // 0x10177250
            moving = true;
        }

        part.progress = dt + part.progress;
    }

    if (moving) return;

    const i32 state = partsState_;
    partsState_ = 0;
    open_ = state == 1;  // +0x5A8
}

void AI_InteractiveObjectCallback::partSet(i32 index, f32 ratio) {
    // 0x10177250: the value at the ratio (degrees turned into radians for the turns, 0.0055555557
    // being 1/180); the turns by 0x101792D0 (rabbids::rotateCW's computation)
    Part& part = m_animatedParts[size_t(index)];
    OBJ* target = part.object;
    if (!target) return;

    const f32 amount = part.value * ratio;
    const f32 angle = amount * kPi * kOneOver180;
    const Gear::Vec3 banking = target->bankingGet();  // vt+0x34

    switch (part.type) {
        case kPartTurnSightAboutX: {
            const Gear::Vec3 sight = rotateCW(part.initSight, angle, part.initX);
            target->sightBankingSet(&sight, &kUp);  // vt+0x30
            return;
        }
        case kPartTurnXAboutSight: {
            const Gear::Vec3 xAxis = rotateCW(part.initX, angle, part.initSight);
            target->xAxisBankingSet(&xAxis, &kUp);  // vt+0x28
            return;
        }
        case kPartTurnSightAboutBanking: {
            const Gear::Vec3 sight = rotateCW(part.initSight, angle, banking);
            target->sightBankingSet(&sight, &kUp);
            return;
        }
        case kPartMoveAlongX:
        case kPartMoveAlongSight:
        case kPartMoveAlongBanking: {
            // Moved along the kept X axis, sight, or the current banking
            // (A nested ternary: the if chain compiles to other instructions, checked in wave 4.5b.)
            const Gear::Vec3 direction = part.type == kPartMoveAlongX       ? part.initX
                                         : part.type == kPartMoveAlongSight ? part.initSight
                                                                            : banking;
            const Gear::Vec3 destination{amount * direction.x + part.initPosition.x,
                                         amount * direction.y + part.initPosition.y,
                                         amount * direction.z + part.initPosition.z};

            target->posSet(&destination);  // vt+0x1C

            return;
        }
        default:
            return;
    }
}

void AI_InteractiveObjectCallback::partReset(i32 index) {
    // 0x10177F70: types 0..2 their kept sight then X axis (vt+0x30, vt+0x28), the others their kept
    // position (vt+0x1C)
    Part& part = m_animatedParts[size_t(index)];
    OBJ* target = part.object;
    if (!target) return;

    if (u32(part.type) < u32(kPartMoveAlongX)) {
        target->sightBankingSet(&part.initSight, &kUp);
        target->xAxisBankingSet(&part.initX, &kUp);
        return;
    }

    target->posSet(&part.initPosition);
}

// rabbids::AI_InteractiveObjectCallback: the enter callback's delegates (the tests, the begin, the
// open), its end, the exit callback's close and the inventory's close (docs/gameplay/loot.md 4).
namespace {

// The body's search sounds on the search list (+0x60C) (0x10177D70)
constexpr i32 kSoundItemSearchWater = 0x38;  // a search in water deeper than kWaterDepthLimit
constexpr i32 kSoundItemSearchObject = 0x34;  // a container's search (a body's own: the BunnyPuppet's, vt+0xA4)

constexpr f32 kWaterDepthLimit = 0.1f;  // 0x10273F90: water deeper than this (metres) changes the search

constexpr u32 kQueryMaskLootRay = 0x800;  // 0x101779D0's ray's query mask: [I] untraced what it selects

constexpr i32 kPuppetItemEmptySearch = 0x37;  // 0x10274F20(0x37, 0): the player's puppet item on an empty search
                                              // ([I] untraced what it plays)

constexpr i32 kCameraActionSearchInWater = 0x2C0;  // 0x10177B70: the camera's action set in the water's search

bool isBody(i32 type) { return type == kBody || type == kPlayerBody; }

// A player's actor's first puppet (+0x44's +0xBC, vt+0x94(0)); null without
Puppet* firstPuppetOf(const Player* player) {
    if (!player || !player->actor || !player->actor->puppet()) return nullptr;
    return player->actor->puppet()->puppetOfKind(0);
}

// 0x1019A150: a player's actor's position. [I] Without an actor, zero (as door.cpp's)
Gear::Vec3 playerPosition(const Player* player) {
    return player && player->actor && player->actor->object ? player->actor->object->posGet() : Gear::Vec3{};
}

// The DRC manager's 0x102AC010: its backpack (+0x6D9) or the game flags' bit 6 (T18: 0)
bool backpack() {
    const DRCManager* drc = DRCManager::instance();
    return drc && drc->hasBackpack();
}

// 0x1001B0F0 then 0x101E0720: the object's scanner tag retired (+0xC3) and a zombie's marker out
void scannerMark(OBJ* object) {
    if (ScannerPickable* pickable = object ? instanceOf<ScannerPickable>(object) : nullptr) pickable->retireUnmark();
}

}  // namespace

bool AI_InteractiveObjectCallback::enterTest(Player* player) {
    // Ours (co-op, docs/after-finishing/coop.md 12.54): not while another player loots it
    if (CoopLink::lootHeld(*this)) return false;

    // 0x101774D0: a body only, at the player's height (within 0.5 m) unless either is in water
    // deeper than 0.1
    if (!isBody(m_lootType)) return true;

    BunnyActor* bunny = instanceOf<BunnyActor>(object);  // 0x10049490
    if (!bunny) return true;

    Puppet* bodyPuppet = bunny->puppet() ? bunny->puppet()->puppetOfKind(0) : nullptr;  // +0xBC vt+0x94(0)
    Puppet* userPuppet = firstPuppetOf(player);
    if (!bodyPuppet || !userPuppet) return false;

    if (bodyPuppet->waterDepthOver(kWaterDepthLimit)) return true;  // 0x10273F90
    if (userPuppet->waterDepthOver(kWaterDepthLimit)) return true;

    const f32 playerHeight = playerPosition(player).z;

    return std::fabs(bunny->object->posGet().z - playerHeight) <= 0.5f;
}

bool AI_InteractiveObjectCallback::enterLastTest(Player* player) {
    // 0x101779D0: a body only: nothing (query mask 0x800) on the segment from 0.5 m above the body
    // to the player
    if (!isBody(m_lootType)) return true;

    BunnyActor* bunny = instanceOf<BunnyActor>(object);
    if (!bunny || !player) return true;

    const Gear::Vec3 playerPos = playerPosition(player);
    const Gear::Vec3 bodyPos = bunny->object->posGet();
    const Gear::Vec3 origin{bodyPos.x, bodyPos.y, bodyPos.z + 0.5f};
    const Gear::Vec3 delta{playerPos.x - bodyPos.x, playerPos.y - bodyPos.y, playerPos.z - bodyPos.z};

    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = phys.rayNew();                     // vt+0xBC

    ray->set(&origin, &delta);
    params->queryMaskSet(kQueryMaskLootRay, 0);  // (+0x10 / +0x14)

    physics::World* world = phys.worldGet(0);
    ray->commit();
    params->commit();

    physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);
    phys.queriesRun(0);

    const bool hit = result && result->hasHit();  // vt+0x10
    if (result) phys.resultRelease(result);       // 0x1003C1F0
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);

    return !hit;
}

bool AI_InteractiveObjectCallback::enterBegin(Player* player) {
    // 0x10177B70
    loot_trace::line("loot begin asked: object %08X (serial %u) type %d items %d backpack %d", object->saveKeyGet(),
                     object->debugSerialGet(), m_lootType, entryCount(), backpack() ? 1 : 0);
    if (!isBody(m_lootType)) return true;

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
            Puppet* bodyPuppet = bunny->puppet() ? bunny->puppet()->puppetOfKind(0) : nullptr;
            Puppet* userPuppet = firstPuppetOf(player);

            if ((bodyPuppet && bodyPuppet->waterDepthOver(kWaterDepthLimit)) ||
                (userPuppet && userPuppet->waterDepthOver(kWaterDepthLimit))) {
                m_enterCallback->genericActionSet(kWaterSearchEnterAction);          // vt+0xF8
                m_exitCallback->savedActionSet(kWaterSearchExitAction);              // vt+0xFC
                m_enterCallback->cameraActionDefaultSet(kCameraActionSearchInWater);  // +0xB4 (the template's +0x4C)
                m_enterCallback->reachPositionSet(false);                            // +0x148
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

    if (Puppet* userPuppet = firstPuppetOf(player)) userPuppet->playItem(kPuppetItemEmptySearch, 0);  // 0x10274F20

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
        CoopLink::lootOpened(*this, true);  // ours (co-op, coop.md 12.54): the others may not loot it meanwhile
        sounds_.play(partsSound_, kSoundItemOpen, object, 0, false, kSoundFlags, -1, -1, 0);  // item 2 on +0x5F8

        BunnyActor* bunny = instanceOf<BunnyActor>(object);
        bool water = false;
        if (Player* user = m_enterCallback->user()) {
            Puppet* userPuppet = firstPuppetOf(user);
            water = userPuppet && userPuppet->waterDepthOver(kWaterDepthLimit);
        }

        if (water) {
            sounds_.play(searchSound_, kSoundItemSearchWater, object, 0, false, kSoundFlags, -1, -1, 0);
        } else if (!bunny) {
            sounds_.play(searchSound_, kSoundItemSearchObject, object, 0, false, kSoundFlags, -1, -1, 0);
        } else if (BunnyPuppet* bunnyPuppet = dynamic_cast<BunnyPuppet*>(bunny->body())) {
            bunnyPuppet->lootSoundStart();  // vt+0xA4, 0x1008D8E0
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
        const DialogByMission& dialog = m_DialogByMission[i];

        if (i == 0 && dialog.fromMission == 0) {
            pick = i32(i);
            continue;
        }

        s_mission* mission = missions->mission(dialog.fromMission);  // 0x102E6B40
        if (!mission || !(mission->active || mission->validated)) continue;  // +0x24, +0x25

        if (dialog.fromObjective != 0) {
            const s_objective* objective = mission->objective(dialog.fromObjective);  // 0x102E6DC0
            if (!objective || !(objective->active || objective->validated)) continue;  // +0x38, +0x39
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
    if (DialogManager* dialogManager = DialogManager::instance())
        dialogManager->ownerPlay(object, 0, false, m_DialogByMission[size_t(dialogIndex_)].txdRank, -1,
                                 0);  // 0x10298830

    dialogIndex_++;

    if (Universe* universe = Universe::instance(); universe && object)
        universe->saves().dialogWrite(object->saveKeyGet(), u32(dialogIndex_));  // 0x101BFAF0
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
    CoopLink::lootOpened(*this, false);  // ours (co-op, coop.md 12.54): free for the others again

    if (partsState_ != 2) {
        if (!m_itemsToLoot.empty() || m_lootType == kChest) partsClose();

        if (!bunny)
            soundListStop(searchSound_);  // 0x1003A440 (+0x60C)
        else if (BunnyPuppet* bunnyPuppet = dynamic_cast<BunnyPuppet*>(bunny->body()))
            bunnyPuppet->lootSoundStop();  // 0x1008DA10

        DRCManager* drc = DRCManager::instance();
        if (!drc) return;

        drc->lootClose(this, true);  // 0x102ACC70
    }

    recordWrite();  // 0x101BFBD0

    if (bunny) bunny->playerCorpseSearched();  // 0x101776FD, after the optional loot snapshot
}

void AI_InteractiveObjectCallback::coopLootShow(bool open) {
    BunnyActor* bunny = instanceOf<BunnyActor>(object);
    BunnyPuppet* bunnyPuppet = bunny ? dynamic_cast<BunnyPuppet*>(bunny->body()) : nullptr;
    if (open) {
        sounds_.play(partsSound_, kSoundItemOpen, object, 0, false, kSoundFlags, -1, -1, 0);
        if (!bunny)
            sounds_.play(searchSound_, kSoundItemSearchObject, object, 0, false, kSoundFlags, -1, -1, 0);
        else if (bunnyPuppet)
            bunnyPuppet->lootSoundStart();
        // (its lid, door or drawer opened as its looter's, enterActivate's 0x10177E90; ours, coop.md 12.67)
        if (!bunny) partsOpen();
        return;
    }

    if (!bunny)
        soundListStop(searchSound_);
    else if (bunnyPuppet)
        bunnyPuppet->lootSoundStop();
    if (!m_itemsToLoot.empty() || m_lootType == kChest) {
        // (closed again as its looter's, exitActivate's partsClose with its sound; ours, coop.md 12.67)
        if (!bunny && partsState_ != 2 && (open_ || partsState_ == 1))
            partsClose();
        else
            sounds_.play(partsSound_, kSoundItemClose, object, 0, false, kSoundFlags, -1, -1, 0);
    }
}

void AI_InteractiveObjectCallback::coopItemsSet(const std::vector<Item>& items) {
    m_itemsToLoot = items;
    recordWrite();
}

void AI_InteractiveObjectCallback::recordWrite() {
    if (!m_Save) return;

    // 0x101BFBD0: the items into the save's lootInventories record (0x10178310)
    if (Universe* universe = Universe::instance(); universe && object) {
        std::vector<SaveManager::LootItem> saved;
        for (const Item& item : m_itemsToLoot) saved.push_back({item.type, item.count});
        universe->saves().lootWrite(object->saveKeyGet(), saved);
    }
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
        else if (BunnyPuppet* bunnyPuppet = dynamic_cast<BunnyPuppet*>(bunny->body()))
            bunnyPuppet->lootSoundStop();
    }

    if (!m_exitCallback->inUse() && player) m_exitCallback->startUse(player);  // 0x10161CB0, 0x10161CC0 (vt+0xC4)
}

}  // namespace Rabbids

// ZD_LOOT_TRACE's output (AI_InteractiveObjectCallback.h).
namespace Rabbids::loot_trace {

namespace {

constexpr size_t kLineCapacity = 640;  // the text of one line, formatted before its prefix is added

u32 frameCounter = 0;

f64 wallSeconds() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<f64>(std::chrono::steady_clock::now() - start).count();
}

}  // namespace

bool on() {
    static const bool enabled = [] {
        const char* value = Gear::switchGet("ZD_LOOT_TRACE");
        return value && *value && std::strcmp(value, "0") != 0;
    }();

    return enabled;
}

void tick() {
    if (on()) ++frameCounter;
}

void line(const char* format, ...) {
    if (!on()) return;

    char text[kLineCapacity];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::trace(Gear::Channel::Loot, "loot-trace f=%u t=%.3f dt=%.1fms wall=%.3f %s\n", frameCounter,
                f64(ai.TIME_Get()), f64(ai.TIME_GetDT()) * 1000.0, wallSeconds(), text);
    std::fflush(stdout);
}

}  // namespace Rabbids::loot_trace
