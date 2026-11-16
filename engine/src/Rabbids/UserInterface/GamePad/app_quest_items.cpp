#include "Rabbids/UserInterface/GamePad/app_quest_items.h"

#include <cstdio>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Flow/Missions/mission_manager.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_bag_item.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Managers/shape_manager.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

i32 APPQuestItems::backpackSize(i32 type) {
    // 0x10210B00
    if (type == 0x214) return 0;
    if (type == 0x215) return 1;
    if (type == 0x216) return 2;

    return -1;
}

APPQuestItems::APPQuestItems(const reflx::View& values) : DRCApplication(values) {
    // 0x102105A0: the 0x13 entries {−1, 0} (+0xDC), the slots' elements dps_quest_slot_0..18 on
    // FIRe's player 2 (0x101252B0) with no zone (+0x194). (Nothing of its own is reflected: the
    // base's m_status and m_nameID)
    for (i32 i = 0; i < kEntries; i++) {
        char name[64];
        std::snprintf(name, sizeof name, "dps_quest_slot_%i", i);  // (0x102FDCD0 into 0x40)
        slots_.push_back(Slot{i, 0x80, std::make_unique<HudElement>(name, 2)});
    }
}

APPQuestItems::~APPQuestItems() = default;

void APPQuestItems::reset() {
    // 0x102122A0
    DRCApplication::reset();  // 0x101CF890
    ready_ = false;
    closeZone_ = 0x80;
    touchedZone_ = 0x80;
    for (Slot& s : slots_) s.zone = 0x80;  // (not freed)
}

bool APPQuestItems::ready() {
    // 0x10210C10
    if (!DRCApplication::ready()) return false;
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor || !actor->inventory()) return false;
    Hud* hud = gameHud();
    if (!hud) return false;

    // (0x102DB5C0: the first game player of state 1 with an actor, unused)
    hudDrc_ = hud->drcPart();
    if (!hudDrc_) return false;
    initEventSend();      // 0x10211450
    entriesClear(true);   // 0x102110E0(1)
    restore();            // 0x101BE550 -> 0x102111E0
    lostBagsSpawn();      // 0x102119D0
    flag17C_ = false;
    slotsApply();         // 0x10211BA0
    for (Slot& s : slots_) s.element->elementCreate();  // vt+0x14

    return true;
}

bool APPQuestItems::add(i32 type, i32 count) {
    // 0x10210870
    if (!ready_) return false;
    switch (type) {
        case 0x204: {
            // 0x101BCB10(count: the bag's maximum, its record's id)
            Universe* universe = Universe::instance();
            if (!universe || !universe->saves().lostItemsFound(u32(count))) return false;
            restore();  // 0x101BE550
            if (const DRCManager* drc = DRCManager::instance())
                if (auto* map = dynamic_cast<APPMacroMap*>(drc->applicationAt(24)))
                    map->lostItemsMark(false);  // 0x10215910
            if (MissionManager* m = MissionManager::instance()) m->genericObjectiveDone(1);  // 0x102E68E0

            return true;
        }
        case 0x209:
            return false;
        case 0x214:
        case 0x215:
        case 0x216:
            if (backpack() < backpackSize(type)) {
                entries_[kBackpack] = {type, 1};
                slotsApply();
                initEventSend();  // 0x10211450
                // (No save capture here: 0x10210870 returns after 0x10211450. The save's quest items
                // keep the old backpack until the next capture: docs/known-bugs.md 196)
            }

            return false;
        default:
            if (entryAdd(type, count)) {
                if (Universe* universe = Universe::instance()) universe->saves().questCapture();
                return true;
            }

            return false;
    }
}

bool APPQuestItems::entryAdd(i32 type, i32 count) {
    // 0x102109A0
    i32 i = 0;
    switch (type) {
        case 0x1F9:
        case 0x1FA:
        case 0x1FD:
        case 0x203:
        case 0x205:
        case 0x206:
        case 0x20A:
        case 0x20B:
        case 0x20C:
        case 0x20D:
        case 0x20E:
        case 0x20F:
        case 0x210:
        case 0x211:
        case 0x212:
        case 0x213:
        case 0x217:
            if (2 < u32(documents_)) return false;
            i = documents_ + 0xF;
            documents_++;
            break;
        default:
            for (i = 0; i < 0x12 && entries_[size_t(i)].type != type; i++) {}
            if (i == 0x12) i = taken_++;
            break;
    }

    // (No bound on +0x1A8 here: the add's caller asked the fit, 0x10210D10, first)
    entries_[size_t(i)].count += count;
    entries_[size_t(i)].type = type;
    itemEventSend(1, i, type, entries_[size_t(i)].count);  // 0x10211890

    return true;
}

void APPQuestItems::restore() {
    // 0x102111E0
    entriesClear(false);  // 0x102110E0(0)
    Universe* universe = Universe::instance();
    if (!universe) return;
    const SaveManager::QuestState& saved = universe->saves().questState();
    for (const auto& q : saved.items) savedAdd(q.type, q.count);         // 0x10211230(items, 0xF)
    for (const auto& q : saved.missionItems) savedAdd(q.type, q.count);  // 0x10211230(missionItems, 3)
    if (saved.backpack.type != -1) entries_[kBackpack] = {saved.backpack.type, saved.backpack.count};
}

void APPQuestItems::savedAdd(i32 type, i32 count) {
    // 0x10211230's body
    if (type == -1) return;
    i32 i = 0;

    switch (type) {
        case 0x1F9:
        case 0x1FA:
        case 0x1FD:
        case 0x203:
        case 0x205:
        case 0x206:
        case 0x20A:
        case 0x20B:
        case 0x20C:
        case 0x20D:
        case 0x20E:
        case 0x20F:
        case 0x210:
        case 0x211:
        case 0x212:
        case 0x213:
        case 0x217:
            if (2 < u32(documents_)) return;
            i = documents_ + 0xF;
            documents_++;
            break;
        default:
            for (i = 0; i < 0x12 && entries_[size_t(i)].type != type; i++) {}
            if (i == 0x12) i = taken_++;
            break;
    }

    // ([I] the DLL has no bound on +0x1A8 here: a save holds at most the 15 it wrote)
    if (i < 0 || kEntries <= i) return;
    entries_[size_t(i)].count += count;
    entries_[size_t(i)].type = type;
    itemEventSend(1, i, type, entries_[size_t(i)].count);  // 0x10211890
}

void APPQuestItems::missionItemsLost(core::Vec3 position, bool keep) {
    // 0x10210D20
    Universe* universe = Universe::instance();
    if (!universe || !universe->saves().missionItemsLose(position, keep)) return;  // 0x101BD2C0
    entries_[15].type = -1;  // +0x174's three entries
    entries_[16].type = -1;
    entries_[17].type = -1;
    if (const DRCManager* drc = DRCManager::instance())
        if (auto* map = dynamic_cast<APPMacroMap*>(drc->applicationAt(24))) map->lostItemsMark(true);  // 0x10215910(1)
}

void APPQuestItems::lostBagsSpawn() {
    // 0x102119D0
    const GameFlow* flow = GameFlow::instance();
    if (flow && (flow->flags() & GameFlow::kFlagMultiplayer)) return;
    Universe* universe = Universe::instance();
    if (!universe) return;
    const i32 map = universe->gameFlow().mapId();  // (GF+0xA8's EnumRef, 0x102FE250 / 0x102FE270)
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    for (const SaveManager::QuestItemLost& r : universe->saves().lostItemsOfMap(map)) {  // 0x101BB610
        // DAT_1035C0E8: (0, 0, 1); the throw from 1 m above, along it times −0.75 (0x1033E27C)
        const core::Vec3 up{0.0f, 0.0f, 1.0f};
        const core::Vec3 from{up.x + r.position.x, up.y + r.position.y, up.z + r.position.z};
        const core::Vec3 along{up.x * -0.75f, up.y * -0.75f, up.z * -0.75f};
        OBJ* bag = actor ? actor->itemThrow(from, along, 0x204, 1, i32(r.id)) : nullptr;  // 0x100DECD0

        if (!bag) continue;
        AI_InteractiveObjectCallback* loot = instanceOf<AI_InteractiveObjectCallback>(bag);  // 0x10093150
        if (!loot) continue;
        for (const SaveManager::QuestItem& q : r.items) loot->add(q.type, 1);  // vt+0x54
    }
}

bool APPQuestItems::countSet(i32 type, i32 count) {
    // 0x10211820
    for (i32 i = 0; i < 0x12; i++) {
        Entry& e = entries_[size_t(i)];
        if (e.type != type) continue;
        if (count == 0) {
            e.count = 1;
            remove(type);
            return true;
        }

        e.count = 0;
        add(type, count);
        return true;
    }

    add(type, count);
    return true;
}

bool APPQuestItems::countTake(i32 type, i32 n) {
    // 0x10210A60
    if (n < 1) return false;
    for (i32 i = 0; i < 0x12; i++) {
        Entry& e = entries_[size_t(i)];
        if (e.type != type) continue;
        if (e.count < n) return false;
        e.count -= n;
        itemEventSend(1, i, e.type, e.count);  // 0x10211890

        return true;
    }

    return false;
}

void APPQuestItems::remove(i32 type) {
    // 0x10210F00
    i32* counter = &taken_;
    i32 base = 0;

    switch (type) {
        case 0x1F9:
        case 0x1FA:
        case 0x1FD:
        case 0x203:
        case 0x205:
        case 0x206:
        case 0x20A:
        case 0x20B:
        case 0x20C:
        case 0x20D:
        case 0x20E:
        case 0x20F:
        case 0x210:
        case 0x211:
        case 0x212:
        case 0x213:
        case 0x217:
            counter = &documents_;
            base = 0xF;  // (+0x174 → the entry 15)
            break;
        default:
            break;
    }

    const u32 n = u32(*counter);
    for (u32 i = 0; i < n; i++) {
        Entry& e = entries_[size_t(base) + i];
        if (e.type != type) continue;
        if (e.count < 2) {
            // The entries after it moved up, each sent (the pad's count 1)
            for (u32 j = i; j + 1 < n; j++) {
                Entry& to = entries_[size_t(base) + j];
                to = entries_[size_t(base) + j + 1];
                itemEventSend(1, base + i32(j), to.type, to.type == 0x208 ? 1 : to.count);  // 0x10211890
            }

            entries_[size_t(base) + n - 1] = Entry{};

            // The last one emptied: setQuestItemEvent("0", it, the empty icon (0x10125D40(−1)), "")
            const std::string slot = std::to_string(base + i32(n) - 1);
            const std::string empty = std::to_string(HudBagItem::iconRank(-1));
            const char* argv[4] = {"0", slot.c_str(), empty.c_str(), ""};

            if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) fire->eventCall(2, "setQuestItemEvent", 4, argv);
            (*counter)--;
        } else {
            e.count--;
            itemEventSend(1, base + i32(i), e.type, e.count);  // 0x10211890
        }

        break;
    }

    if (Universe* universe = Universe::instance()) universe->saves().questCapture();
}

void APPQuestItems::entriesClear(bool all) {
    // 0x102110E0(all)
    for (i32 i = 0; i < kEntries; i++) {
        Entry& e = entries_[size_t(i)];
        if (all || e.type != -1) {
            // setQuestItemEvent("0", i, the empty icon (0x10125D40(−1)), "")
            const std::string slot = std::to_string(i);
            const std::string empty = std::to_string(HudBagItem::iconRank(-1));
            const char* argv[4] = {"0", slot.c_str(), empty.c_str(), ""};

            if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) fire->eventCall(2, "setQuestItemEvent", 4, argv);
        }

        e = Entry{};
    }

    taken_ = 0;
    documents_ = 0;
}

bool APPQuestItems::has(i32 type) const {
    // 0x10210BE0
    for (const Entry& e : entries_)
        if (e.type == type) return true;
    return false;
}

i32 APPQuestItems::count(i32 type) const {
    // 0x10210B30
    for (const Entry& e : entries_)
        if (e.type == type) return e.count;
    return 0;
}

i32 APPQuestItems::backpack() const {
    // 0x10210AD0
    const Entry& b = entries_[kBackpack];
    return 0 < b.count ? backpackSize(b.type) : -1;
}

void APPQuestItems::slotsApply() {
    // 0x10211BA0: with the DRC manager and its inventory application, the slots in use for the
    // backpack held (0x101F9E80: unchanged without one)
    if (DRCManager* drc = DRCManager::instance())
        if (auto* inventory = dynamic_cast<AppInventory*>(drc->application(DRCManager::kInventory)))
            inventory->slotsInUseSet(entries_[kBackpack].type);

    // Outside multiplayer (the flow's bit 0x40), the cinematic survivor's backpack at the held one's
    // size (the backpack's entry with a count: 0x10210AD0's test, inline; 0x102DCDC0)
    PlayerManager* pm = PlayerManager::instance();
    const GameFlow* flow = GameFlow::instance();
    if (pm && (!flow || !(flow->flags() & GameFlow::kFlagMultiplayer))) pm->cineBackpackShow(backpack());

    // Player 0's actor's (0x102DB320(0) -> vt+0x12C, 0x100E35F0)
    if (PlayableActor* actor = pm ? pm->actor() : nullptr) actor->backpackShow();
}

}  // namespace rabbids
