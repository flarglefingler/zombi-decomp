#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"

#include <cstdio>
#include <cmath>
#include <string>

#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudBagItem.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"

// APPQuestItems (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   APPQuestItems.cpp                (no class of its own)
//   APPQuestItems.cpp         (no class of its own)

namespace Rabbids {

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

void APPQuestItems::missionItemsLost(Gear::Vec3 position, bool keep) {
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
        const Gear::Vec3 up{0.0f, 0.0f, 1.0f};
        const Gear::Vec3 from{up.x + r.position.x, up.y + r.position.y, up.z + r.position.z};
        const Gear::Vec3 along{up.x * -0.75f, up.y * -0.75f, up.z * -0.75f};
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

// rabbids::APPQuestItems' screen ("MY GEAR") on FIRe's player 2 (HUD_COMMANDER): the backpack's line,
// the slots' items, the 15 quest items' grid with its selection and the selected item's information.
// docs/gameplay/quest_items.md.
namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

void event(const char* name, std::initializer_list<std::string> args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string number(i32 v) { return formatW(8, 7, "%d", v); }

AppInventory* inventoryApp() {
    DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<AppInventory*>(drc->application(DRCManager::kInventory)) : nullptr;  // 0x102AABF0(0xC)
}

}  // namespace

i32 APPQuestItems::icon(i32 type) const {
    // 0x10210B60
    if (type != 0x1FB) return HudBagItem::iconRank(type);  // 0x10125D40
    for (const Entry& e : entries_)
        if (e.type == 0x1FB) return e.count < 1 ? 0x49 : 0x48;

    return 0x49;
}

void APPQuestItems::itemEventSend(i32 first, i32 slot, i32 type, i32 count) const {
    // 0x10211890
    if (type == 0x208) {
        // The Prepper pad: the game player 0's pad level (0x102DBCF0(0), 0x1019A070) less one from
        // 2, at most 4
        const PlayerManager* pm = PlayerManager::instance();
        const Player* gp = pm ? pm->player(0) : nullptr;
        u32 level = gp ? u32(gp->drcLevel) : 0;

        if (level < 5) {
            if (1 < level) level--;
        } else {
            level = 4;
        }

        count = i32(level);
    }

    std::string counted;
    if (type == 0x1C3 || type == 0x1C4 || type == 0x1C7 || type == 0x1C8 || type == 0x208 || type == 0x200 ||
        type == 0x218)
        counted = number(count);
    event("setQuestItemEvent", {number(first), number(slot), number(icon(type)), counted});
}

void APPQuestItems::initEventSend() const {
    // 0x10211450: the inventory application's line (0x101F6F20: "%ls %i" of its object's text file 0
    // entry 0x16 and its m_NbSlot, into 0x20), an empty one, and the backpack's picture
    const AppInventory* inv = inventoryApp();
    std::string line;
    if (inv)
        line = formatW(0x20, 0x1F, "%s %i", StringStruct::textOf(inv->object, 0, 0x16, 0).c_str(), inv->slotCount());
    const i32 type = entries_[kBackpack].type;  // (+0x178)
    i32 picture = type == 0x215 ? 2 : type == 0x216 ? 3 : 1;
    if (player_ && player_->characterWoman()) picture += 3;  // (the game player's +0x3E8)
    event("initQuestItemEvent", {line, "", formatW(0x20, 0x1F, "%d", picture)});
}

void APPQuestItems::activeSet(bool on) {
    // 0x10211520
    DRCApplication::activeSet(on);  // 0x101CF350
    selection_ = 0;
    touchedZone_ = 0x80;
    PlayerManager* c = controller_;
    if (!on) {
        for (Slot& s : slots_)
            if (s.zone != 0x80) {
                if (c) c->zoneRemove(s.zone);  // 0x10196BE0
                s.zone = 0x80;
            }
        if (closeZone_ != 0x80) {
            if (c) c->zoneRemove(closeZone_);  // (the DLL frees it without the controller's test)
            closeZone_ = 0x80;
        }

        return;
    }

    if (manager_) manager_->elementsShow(this);  // 0x102AF880
    for (i32 i = 0; i < 18; i++) {
        HudElement& el = *slots_[size_t(i)].element;
        el.placeRead();  // 0x101258C0
        el.visibleSet(true);  // (inline)
        if (!c || 15 <= i) continue;

        // The quest items' zones: the element's rectangle, its place its centre (0x101254E0: its size)
        el.placeKnow();  // 0x101253C0
        const f32 w = el.width(), h = el.height();
        const f32 x0 = ((el.x() + 213.0f) - w * 0.5f) / 1280.0f;
        const f32 y0 = ((el.y() + 120.0f) - h * 0.5f) / 720.0f;
        const f32 x1 = ((el.width() + el.x() + 213.0f) - w * 0.5f) / 1280.0f;
        const f32 y1 = ((el.height() + el.y() + 120.0f) - h * 0.5f) / 720.0f;
        u32& zone = slots_[size_t(i)].zone;

        if (zone != 0x80) {
            c->zoneRemove(zone);
            zone = 0x80;
        }

        zone = c->zoneAdd(x0, y0, x1, y1);  // 0x10196AF0
    }
}

void APPQuestItems::infoSend(i32 type) const {
    // 0x10211C50's end: the type's m_OasisItemInfos (0x101F6FC0) texts of the inventory application's
    // object, file 1 (0x10010D10)
    const AppInventory* inv = inventoryApp();
    i32 title = -1, description = -1;
    if (inv) inv->oasisRanks(type, &title, &description);
    if (title == -1) {
        event("displayQuestItemInfoEvent",
              {number(1), number(0), "PLACEHOLDER TITLE", "PLACEHOLDER DESCRIPTION<br>PLACEHOLDER TEXT"});
        return;
    }

    event("displayQuestItemInfoEvent",
          {number(1), number(icon(entries_[size_t(selection_)].type)), StringStruct::textOf(inv->object, 1, title, 0),
           StringStruct::textOf(inv->object, 1, description, 0)});
}

void APPQuestItems::update(f32 dt) {
    // 0x10211C50
    iconsUpdate();  // vt+0x64 (the base's, 0x101CF600)
    if (!ready_) {
        ready_ = ready();  // vt+0x80
        if (!ready_) return;
    }

    if (!on_ && !(manager_ && manager_->askedIs(type_))) return;  // 0x102ABF60
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The stick's repeat clock toward 50, three times the frame's time (TIME_GetDT)
    repeat_ = ai.MTH_FloatBlend(repeat_, 50.0f, ai.TIME_GetDT() * 3.0f);
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire && manager_)  // dps_quest_items (the manager's +0x6A4) at the carousel's slide (0x102AAF80: 1)
        fire->movieElementSetPosXY(kPlayer, manager_->questItemsElement(), 0.0f, (1.0f - 1.0f) * 480.0f);
    PlayerManager* c = controller_;

    if (c && (!(c->touchFlags() & 8) || (manager_ && manager_->askedIs(type_)))) {
        // The menus' stick (action 0x110 in set 1), past 0.8 and the clock past 20: right, left, up,
        // down through the 5 × 3 grid, the notice 8
        Gear::Vec3 stick{};
        c->menuStick(&stick);
        if (0.8f < std::sqrt(stick.y * stick.y + stick.x * stick.x + stick.z * stick.z) && 20.0f < repeat_) {
            const i32 sel = selection_;
            i32 next = sel;
            if (0.7f < stick.x && sel % 5 <= 3)
                next = sel + 1;
            else if (stick.x < -0.7f && 1 <= sel % 5)
                next = sel - 1;
            else if (0.7f < stick.y && 5 <= sel)
                next = sel - 5;
            else if (stick.y < -0.7f && sel < 10)
                next = sel + 5;
            if (next != sel) {
                repeat_ = 0;
                selection_ = next;
                notice(8);  // 0x101CF150
            }
        }
    } else if (c) {
        // A press: a quest item's slot holding an item selects it
        for (const Slot& s : slots_)
            if (s.zone < 0x80 && c->zonePressed(s.zone) && entries_[size_t(s.index)].type != -1 &&
                s.index < 15) {  // 0x101CEFE0
                selectedType_ = entries_[size_t(s.index)].type;
                selection_ = s.index;
                touchedZone_ = s.zone;
            }
        if (closeZone_ < 0x80 && c->zonePressed(closeZone_)) {
            selectedType_ = -1;
            c->zoneRemove(closeZone_);  // 0x10196BE0
            closeZone_ = 0x80;
        }
    }

    selectedType_ = entries_[size_t(selection_)].type;

    // The 15 quest items' slots: the selected one at frame 2, the others 1 (0x10096440), updated
    for (i32 i = 0; i < 15; i++) {
        HudElement& el = *slots_[size_t(i)].element;
        el.framePlaySet(i == selection_ ? 2 : 1, false);
        el.update(dt);  // vt+0x10
    }

    infoSend(selectedType_);
    touchedZone_ = 0x80;
}

}  // namespace Rabbids
