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

// The GamePad's quest items application, rabbids::APPQuestItems (the DRC manager's application 20),
// and its screen "MY GEAR". The first half holds the entries: the 19 {type, count} (15 quest items,
// 3 documents, the backpack): add, remove, count set and taken, restore from the save (0x102111E0),
// the lost mission items' bags (0x102119D0) and the events that tell the movie about each change.
// The second half is the screen on FIRe's player 2: the slots' elements and touch zones (activeSet),
// the selection by the stick or the touch, and the selected item's information (update).
// Was: app_quest_items.cpp, app_quest_items_screen.cpp (and the header app_quest_items.h).
// Specified by docs/gameplay/quest_items.md and docs/gameplay/inventory.md 9.1.

namespace Rabbids {

namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER, FIRe's player of the GamePad's screens

// The quest items' types (the pickups' ids; docs/gameplay/inventory.md 9.1)
constexpr i32 kWeaponPerkFirst = 0x1C3;  // the weapon perks are 0x1C3..0x1C8 (inventory.md); these four are counted
constexpr i32 kWeaponPerkSecond = 0x1C4;  // counted
constexpr i32 kWeaponPerkFifth = 0x1C7;  // counted
constexpr i32 kWeaponPerkSixth = 0x1C8;  // counted
constexpr i32 kPadItem = 0x1FB;  // [I] the pad's item: its icon is 0x48 with a count, else 0x49 (0x10210B60)
constexpr i32 kCountedItem200 = 0x200;  // [I] counted (0x10211890); which item it is isn't traced
constexpr i32 kLostItemsBag = 0x204;  // the bag of lost mission items (0x10210870)
constexpr i32 kPrepperPad = 0x208;  // the Prepper pad: counted, its count the pad's level (0x10211890)
constexpr i32 kPrepperPadWorkbench = 0x209;  // the workbench's Prepper pad: the add ignores it (0x10210870)
constexpr i32 kBackpackLittle = 0x214;  // the backpacks, 0 little, 1 medium, 2 big (0x10210B00)
constexpr i32 kBackpackMedium = 0x215;
constexpr i32 kBackpackBig = 0x216;
constexpr i32 kLetterOfDee = 0x218;  // counted (0x10211890)

// The documents' types, which go to entries 15..17 (the switch of 0x102109A0, 0x10210F00, 0x10211230).
// [I] The names are the type ids: which document each is isn't traced.
constexpr i32 kDocument1F9 = 0x1F9;
constexpr i32 kDocument1FA = 0x1FA;
constexpr i32 kDocument1FD = 0x1FD;
constexpr i32 kDocument203 = 0x203;
constexpr i32 kDocument205 = 0x205;
constexpr i32 kDocument206 = 0x206;
constexpr i32 kDocument20A = 0x20A;
constexpr i32 kDocument20B = 0x20B;
constexpr i32 kDocument20C = 0x20C;
constexpr i32 kDocument20D = 0x20D;
constexpr i32 kDocument20E = 0x20E;
constexpr i32 kDocument20F = 0x20F;
constexpr i32 kDocument210 = 0x210;
constexpr i32 kDocument211 = 0x211;
constexpr i32 kDocument212 = 0x212;
constexpr i32 kDocument213 = 0x213;
constexpr i32 kDocument217 = 0x217;

constexpr i32 kPadIconWithCount = 0x48;  // the pad's icon with a count (0x10210B60)
constexpr i32 kPadIconWithoutCount = 0x49;  // and without

// The Prepper pad's count: the pad level (0x1019A070) less one from 2, at most 4 (0x10211890)
constexpr u32 kPadLevelLimit = 5;
constexpr u32 kPadLevelMax = 4;

// The backpack's picture in initQuestItemEvent (0x10211450): 1 none or little, 2 medium, 3 big, and the
// woman survivor's pictures 3 further
constexpr i32 kPictureLittle = 1;
constexpr i32 kPictureMedium = 2;
constexpr i32 kPictureBig = 3;
constexpr i32 kPictureWomanOffset = 3;

// The 15 quest items' grid: 5 columns of 3 rows (update, 0x10211C50)
constexpr i32 kGridColumns = 5;
constexpr i32 kNoticeMove = 8;  // the notice of a selection's move (0x101CF150)
constexpr u32 kTouchPressed = 8;  // the controller's touch flag of the frame: pressed (PlayerManager::touchFlags)
constexpr i32 kInventoryLineText = 0x16;  // the inventory application's text file 0 entry of its line (0x10211450)

// The stick's selection (0x10211C50): the stick's length past 0.8, one axis past 0.7, the repeat's clock
// past 20, blended toward 50 at three times the frame's time
constexpr f32 kStickLengthMin = 0.8f;
constexpr f32 kStickAxisMin = 0.7f;
constexpr f32 kRepeatClockMin = 20.0f;
constexpr f32 kRepeatClockTarget = 50.0f;
constexpr f32 kRepeatClockRate = 3.0f;

// FIRe's screen of the GamePad (1280 x 720) in the touch zones' unit: the application's screen is placed at
// (213, 120) of it (0x101254E0), and the carousel's slide is scaled by 480 (0x102AAF80)
constexpr f32 kScreenOffsetX = 213.0f;
constexpr f32 kScreenOffsetY = 120.0f;
constexpr f32 kScreenWidth = 1280.0f;
constexpr f32 kScreenHeight = 720.0f;
constexpr f32 kCarouselSlideScale = 480.0f;

// The buffers of the formatted texts: (size, count) as formatW takes them (0x102FDCD0)
constexpr size_t kNumberSize = 8;
constexpr size_t kNumberCount = 7;
constexpr size_t kLineSize = 0x20;
constexpr size_t kLineCount = 0x1F;
constexpr size_t kSlotNameSize = 64;

// Whether a type is one of the documents (they go to entries 15..17, the others to their own entry)
bool isDocument(i32 type) {
    switch (type) {
        case kDocument1F9:
        case kDocument1FA:
        case kDocument1FD:
        case kDocument203:
        case kDocument205:
        case kDocument206:
        case kDocument20A:
        case kDocument20B:
        case kDocument20C:
        case kDocument20D:
        case kDocument20E:
        case kDocument20F:
        case kDocument210:
        case kDocument211:
        case kDocument212:
        case kDocument213:
        case kDocument217:
            return true;
        default:
            return false;
    }
}

}  // namespace

i32 APPQuestItems::backpackSize(i32 type) {
    // 0x10210B00
    if (type == kBackpackLittle) return 0;
    if (type == kBackpackMedium) return 1;
    if (type == kBackpackBig) return 2;

    return -1;
}

APPQuestItems::APPQuestItems(const reflx::View& values) : DRCApplication(values) {
    // 0x102105A0: the 0x13 entries {−1, 0} (+0xDC), the slots' elements dps_quest_slot_0..18 on
    // FIRe's player 2 (0x101252B0) with no zone (+0x194). (Nothing of its own is reflected: the
    // base's m_status and m_nameID)
    for (i32 i = 0; i < kEntries; i++) {
        char name[kSlotNameSize];
        std::snprintf(name, sizeof name, "dps_quest_slot_%i", i);  // (0x102FDCD0 into 0x40)
        slots_.push_back(Slot{i, kNoZone, std::make_unique<HudElement>(name, i32(kPlayer))});
    }
}

APPQuestItems::~APPQuestItems() = default;

void APPQuestItems::reset() {
    // 0x102122A0
    DRCApplication::reset();  // 0x101CF890
    ready_ = false;
    closeZone_ = kNoZone;
    touchedZone_ = kNoZone;
    for (Slot& slot : slots_) slot.zone = kNoZone;  // (not freed)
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

    initEventSend();  // 0x10211450
    entriesClear(true);  // 0x102110E0(1)
    restore();  // 0x101BE550 -> 0x102111E0
    lostBagsSpawn();  // 0x102119D0
    flag17C_ = false;
    slotsApply();  // 0x10211BA0

    for (Slot& slot : slots_) slot.element->elementCreate();  // vt+0x14

    return true;
}

bool APPQuestItems::add(i32 type, i32 count) {
    // 0x10210870
    if (!ready_) return false;

    switch (type) {
        case kLostItemsBag: {
            // 0x101BCB10(count: the bag's maximum, its record's id)
            Universe* universe = Universe::instance();
            if (!universe || !universe->saves().lostItemsFound(u32(count))) return false;

            restore();  // 0x101BE550

            if (const DRCManager* drc = DRCManager::instance())
                if (auto* macroMap = dynamic_cast<APPMacroMap*>(drc->applicationAt(DRCManager::kMacroMap)))
                    macroMap->lostItemsMark(false);  // 0x10215910

            if (MissionManager* missionManager = MissionManager::instance())
                missionManager->genericObjectiveDone(1);  // 0x102E68E0

            return true;
        }
        case kPrepperPadWorkbench:
            return false;
        case kBackpackLittle:
        case kBackpackMedium:
        case kBackpackBig:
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
    i32 entryIndex = 0;

    if (isDocument(type)) {
        if (kDocumentEntries - 1 < u32(documents_)) return false;

        entryIndex = documents_ + kFirstDocumentEntry;
        documents_++;
    } else {
        for (entryIndex = 0; entryIndex < kListEntries && entries_[size_t(entryIndex)].type != type; entryIndex++) {}
        if (entryIndex == kListEntries) entryIndex = taken_++;
    }

    // (No bound on +0x1A8 here: the add's caller asked the fit, 0x10210D10, first)
    entries_[size_t(entryIndex)].count += count;
    entries_[size_t(entryIndex)].type = type;
    itemEventSend(1, entryIndex, type, entries_[size_t(entryIndex)].count);  // 0x10211890

    return true;
}

void APPQuestItems::restore() {
    // 0x102111E0
    entriesClear(false);  // 0x102110E0(0)

    Universe* universe = Universe::instance();
    if (!universe) return;

    const SaveManager::QuestState& saved = universe->saves().questState();
    for (const auto& item : saved.items) savedAdd(item.type, item.count);  // 0x10211230(items, 0xF)
    for (const auto& item : saved.missionItems) savedAdd(item.type, item.count);  // 0x10211230(missionItems, 3)
    if (saved.backpack.type != -1) entries_[kBackpack] = {saved.backpack.type, saved.backpack.count};
}

void APPQuestItems::savedAdd(i32 type, i32 count) {
    // 0x10211230's body
    if (type == -1) return;

    i32 entryIndex = 0;

    if (isDocument(type)) {
        if (kDocumentEntries - 1 < u32(documents_)) return;

        entryIndex = documents_ + kFirstDocumentEntry;
        documents_++;
    } else {
        for (entryIndex = 0; entryIndex < kListEntries && entries_[size_t(entryIndex)].type != type; entryIndex++) {}
        if (entryIndex == kListEntries) entryIndex = taken_++;
    }

    // ([I] the DLL has no bound on +0x1A8 here: a save holds at most the 15 it wrote)
    if (entryIndex < 0 || kEntries <= entryIndex) return;

    entries_[size_t(entryIndex)].count += count;
    entries_[size_t(entryIndex)].type = type;
    itemEventSend(1, entryIndex, type, entries_[size_t(entryIndex)].count);  // 0x10211890
}

void APPQuestItems::missionItemsLost(Gear::Vec3 position, bool keep) {
    // 0x10210D20
    Universe* universe = Universe::instance();
    if (!universe || !universe->saves().missionItemsLose(position, keep)) return;  // 0x101BD2C0

    // +0x174's three entries
    entries_[kFirstDocumentEntry].type = -1;
    entries_[kFirstDocumentEntry + 1].type = -1;
    entries_[kFirstDocumentEntry + 2].type = -1;

    if (const DRCManager* drc = DRCManager::instance())
        if (auto* macroMap = dynamic_cast<APPMacroMap*>(drc->applicationAt(DRCManager::kMacroMap)))
            macroMap->lostItemsMark(true);  // 0x10215910(1)
}

void APPQuestItems::lostBagsSpawn() {
    // 0x102119D0
    const GameFlow* flow = GameFlow::instance();
    if (flow && (flow->flags() & GameFlow::kFlagMultiplayer)) return;

    Universe* universe = Universe::instance();
    if (!universe) return;

    const i32 map = universe->gameFlow().mapId();  // (GF+0xA8's EnumRef, 0x102FE250 / 0x102FE270)
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    for (const SaveManager::QuestItemLost& record : universe->saves().lostItemsOfMap(map)) {  // 0x101BB610
        // DAT_1035C0E8: (0, 0, 1); the throw from 1 m above, along it times −0.75 (0x1033E27C)
        const Gear::Vec3 up{0.0f, 0.0f, 1.0f};
        const Gear::Vec3 from{up.x + record.position.x, up.y + record.position.y, up.z + record.position.z};
        const Gear::Vec3 along{up.x * -0.75f, up.y * -0.75f, up.z * -0.75f};
        OBJ* bag = actor ? actor->itemThrow(from, along, kLostItemsBag, 1, i32(record.id)) : nullptr;  // 0x100DECD0

        if (!bag) continue;

        AI_InteractiveObjectCallback* loot = instanceOf<AI_InteractiveObjectCallback>(bag);  // 0x10093150
        if (!loot) continue;

        for (const SaveManager::QuestItem& item : record.items) loot->add(item.type, 1);  // vt+0x54
    }
}

bool APPQuestItems::countSet(i32 type, i32 count) {
    // 0x10211820
    for (i32 i = 0; i < kListEntries; i++) {
        Entry& entry = entries_[size_t(i)];
        if (entry.type != type) continue;

        if (count == 0) {
            entry.count = 1;
            remove(type);
            return true;
        }

        entry.count = 0;
        add(type, count);
        return true;
    }

    add(type, count);
    return true;
}

bool APPQuestItems::countTake(i32 type, i32 n) {
    // 0x10210A60
    if (n < 1) return false;

    for (i32 i = 0; i < kListEntries; i++) {
        Entry& entry = entries_[size_t(i)];
        if (entry.type != type) continue;
        if (entry.count < n) return false;

        entry.count -= n;
        itemEventSend(1, i, entry.type, entry.count);  // 0x10211890

        return true;
    }

    return false;
}

void APPQuestItems::remove(i32 type) {
    // 0x10210F00
    i32* counter = &taken_;
    i32 base = 0;

    // (a switch over the documents' types, not isDocument: that one compiles to other instructions here)
    switch (type) {
        case kDocument1F9:
        case kDocument1FA:
        case kDocument1FD:
        case kDocument203:
        case kDocument205:
        case kDocument206:
        case kDocument20A:
        case kDocument20B:
        case kDocument20C:
        case kDocument20D:
        case kDocument20E:
        case kDocument20F:
        case kDocument210:
        case kDocument211:
        case kDocument212:
        case kDocument213:
        case kDocument217:
            counter = &documents_;
            base = kFirstDocumentEntry;  // (+0x174 → the entry 15)
            break;
        default:
            break;
    }

    const u32 listCount = u32(*counter);
    for (u32 i = 0; i < listCount; i++) {
        Entry& entry = entries_[size_t(base) + i];
        if (entry.type != type) continue;

        if (entry.count < 2) {
            // The entries after it moved up, each sent (the pad's count 1)
            for (u32 next = i; next + 1 < listCount; next++) {
                Entry& moved = entries_[size_t(base) + next];
                moved = entries_[size_t(base) + next + 1];

                // 0x10211890
                itemEventSend(1, base + i32(next), moved.type, moved.type == kPrepperPad ? 1 : moved.count);
            }

            entries_[size_t(base) + listCount - 1] = Entry{};

            // The last one emptied: setQuestItemEvent("0", it, the empty icon (0x10125D40(−1)), "")
            const std::string slot = std::to_string(base + i32(listCount) - 1);
            const std::string empty = std::to_string(HudBagItem::iconRank(-1));
            const char* argv[4] = {"0", slot.c_str(), empty.c_str(), ""};

            if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
                fire->eventCall(kPlayer, "setQuestItemEvent", 4, argv);
            (*counter)--;
        } else {
            entry.count--;
            itemEventSend(1, base + i32(i), entry.type, entry.count);  // 0x10211890
        }

        break;
    }

    if (Universe* universe = Universe::instance()) universe->saves().questCapture();
}

void APPQuestItems::entriesClear(bool all) {
    // 0x102110E0(all)
    for (i32 i = 0; i < kEntries; i++) {
        Entry& entry = entries_[size_t(i)];
        if (all || entry.type != -1) {
            // setQuestItemEvent("0", i, the empty icon (0x10125D40(−1)), "")
            const std::string slot = std::to_string(i);
            const std::string empty = std::to_string(HudBagItem::iconRank(-1));
            const char* argv[4] = {"0", slot.c_str(), empty.c_str(), ""};

            if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
                fire->eventCall(kPlayer, "setQuestItemEvent", 4, argv);
        }

        entry = Entry{};
    }

    taken_ = 0;
    documents_ = 0;
}

bool APPQuestItems::has(i32 type) const {
    // 0x10210BE0
    for (const Entry& entry : entries_)
        if (entry.type == type) return true;

    return false;
}

i32 APPQuestItems::count(i32 type) const {
    // 0x10210B30
    for (const Entry& entry : entries_)
        if (entry.type == type) return entry.count;

    return 0;
}

i32 APPQuestItems::backpack() const {
    // 0x10210AD0
    const Entry& held = entries_[kBackpack];

    return 0 < held.count ? backpackSize(held.type) : -1;
}

void APPQuestItems::slotsApply() {
    // 0x10211BA0: with the DRC manager and its inventory application, the slots in use for the
    // backpack held (0x101F9E80: unchanged without one)
    if (DRCManager* drc = DRCManager::instance())
        if (auto* inventory = dynamic_cast<AppInventory*>(drc->application(DRCManager::kInventory)))
            inventory->slotsInUseSet(entries_[kBackpack].type);

    // Outside multiplayer (the flow's bit 0x40), the cinematic survivor's backpack at the held one's
    // size (the backpack's entry with a count: 0x10210AD0's test, inline; 0x102DCDC0)
    PlayerManager* players = PlayerManager::instance();
    const GameFlow* flow = GameFlow::instance();
    if (players && (!flow || !(flow->flags() & GameFlow::kFlagMultiplayer))) players->cineBackpackShow(backpack());

    // Player 0's actor's (0x102DB320(0) -> vt+0x12C, 0x100E35F0)
    if (PlayableActor* actor = players ? players->actor() : nullptr) actor->backpackShow();
}

// rabbids::APPQuestItems' screen ("MY GEAR") on FIRe's player 2 (HUD_COMMANDER): the backpack's line,
// the slots' items, the 15 quest items' grid with its selection and the selected item's information.
// docs/gameplay/quest_items.md.
namespace {

void event(const char* name, std::initializer_list<std::string> args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;

    std::vector<const char*> argv;
    for (const std::string& arg : args) argv.push_back(arg.c_str());

    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string number(i32 value) { return formatW(kNumberSize, kNumberCount, "%d", value); }

AppInventory* inventoryApp() {
    DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<AppInventory*>(drc->application(DRCManager::kInventory)) : nullptr;  // 0x102AABF0(0xC)
}

}  // namespace

i32 APPQuestItems::icon(i32 type) const {
    // 0x10210B60
    if (type != kPadItem) return HudBagItem::iconRank(type);  // 0x10125D40

    for (const Entry& entry : entries_)
        if (entry.type == kPadItem) return entry.count < 1 ? kPadIconWithoutCount : kPadIconWithCount;

    return kPadIconWithoutCount;
}

void APPQuestItems::itemEventSend(i32 first, i32 slot, i32 type, i32 count) const {
    // 0x10211890
    if (type == kPrepperPad) {
        // The Prepper pad: the game player 0's pad level (0x102DBCF0(0), 0x1019A070) less one from
        // 2, at most 4
        const PlayerManager* players = PlayerManager::instance();
        const Player* gamePlayer = players ? players->player(0) : nullptr;
        u32 level = gamePlayer ? u32(gamePlayer->drcLevel) : 0;

        if (level < kPadLevelLimit) {
            if (1 < level) level--;
        } else {
            level = kPadLevelMax;
        }

        count = i32(level);
    }

    std::string counted;
    if (type == kWeaponPerkFirst || type == kWeaponPerkSecond || type == kWeaponPerkFifth || type == kWeaponPerkSixth ||
        type == kPrepperPad || type == kCountedItem200 || type == kLetterOfDee)
        counted = number(count);

    event("setQuestItemEvent", {number(first), number(slot), number(icon(type)), counted});
}

void APPQuestItems::initEventSend() const {
    // 0x10211450: the inventory application's line (0x101F6F20: "%ls %i" of its object's text file 0
    // entry 0x16 and its m_NbSlot, into 0x20), an empty one, and the backpack's picture
    const AppInventory* inventory = inventoryApp();
    std::string line;
    if (inventory)
        line =
            formatW(kLineSize, kLineCount, "%s %i",
                    StringStruct::textOf(inventory->object, 0, kInventoryLineText, 0).c_str(), inventory->slotCount());

    const i32 type = entries_[kBackpack].type;  // (+0x178)
    i32 picture = kPictureLittle;
    if (type == kBackpackMedium)
        picture = kPictureMedium;
    else if (type == kBackpackBig)
        picture = kPictureBig;

    if (player_ && player_->characterWoman()) picture += kPictureWomanOffset;  // (the game player's +0x3E8)

    event("initQuestItemEvent", {line, "", formatW(kLineSize, kLineCount, "%d", picture)});
}

void APPQuestItems::activeSet(bool on) {
    // 0x10211520
    DRCApplication::activeSet(on);  // 0x101CF350
    selection_ = 0;
    touchedZone_ = kNoZone;
    PlayerManager* controller = controller_;

    if (!on) {
        for (Slot& slot : slots_)
            if (slot.zone != kNoZone) {
                if (controller) controller->zoneRemove(slot.zone);  // 0x10196BE0
                slot.zone = kNoZone;
            }

        if (closeZone_ != kNoZone) {
            if (controller) controller->zoneRemove(closeZone_);  // (the DLL frees it without the controller's test)
            closeZone_ = kNoZone;
        }

        return;
    }

    if (manager_) manager_->elementsShow(this);  // 0x102AF880

    for (i32 i = 0; i < kListEntries; i++) {
        HudElement& element = *slots_[size_t(i)].element;
        element.placeRead();  // 0x101258C0
        element.visibleSet(true);  // (inline)
        if (!controller || kQuestItemEntries <= i) continue;

        // The quest items' zones: the element's rectangle, its place its centre (0x101254E0: its size)
        element.placeKnow();  // 0x101253C0
        const f32 width = element.width(), height = element.height();
        const f32 x0 = ((element.x() + kScreenOffsetX) - width * 0.5f) / kScreenWidth;
        const f32 y0 = ((element.y() + kScreenOffsetY) - height * 0.5f) / kScreenHeight;
        const f32 x1 = ((element.width() + element.x() + kScreenOffsetX) - width * 0.5f) / kScreenWidth;
        const f32 y1 = ((element.height() + element.y() + kScreenOffsetY) - height * 0.5f) / kScreenHeight;
        u32& zone = slots_[size_t(i)].zone;

        if (zone != kNoZone) {
            controller->zoneRemove(zone);
            zone = kNoZone;
        }

        zone = controller->zoneAdd(x0, y0, x1, y1);  // 0x10196AF0
    }
}

void APPQuestItems::infoSend(i32 type) const {
    // 0x10211C50's end: the type's m_OasisItemInfos (0x101F6FC0) texts of the inventory application's
    // object, file 1 (0x10010D10)
    const AppInventory* inventory = inventoryApp();
    i32 title = -1, description = -1;
    if (inventory) inventory->oasisRanks(type, &title, &description);

    if (title == -1) {
        event("displayQuestItemInfoEvent",
              {number(1), number(0), "PLACEHOLDER TITLE", "PLACEHOLDER DESCRIPTION<br>PLACEHOLDER TEXT"});
        return;
    }

    event("displayQuestItemInfoEvent", {number(1), number(icon(entries_[size_t(selection_)].type)),
                                        StringStruct::textOf(inventory->object, 1, title, 0),
                                        StringStruct::textOf(inventory->object, 1, description, 0)});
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
    repeat_ = ai.MTH_FloatBlend(repeat_, kRepeatClockTarget, ai.TIME_GetDT() * kRepeatClockRate);

    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire && manager_)  // dps_quest_items (the manager's +0x6A4) at the carousel's slide (0x102AAF80: 1)
        fire->movieElementSetPosXY(kPlayer, manager_->questItemsElement(), 0.0f, (1.0f - 1.0f) * kCarouselSlideScale);

    PlayerManager* controller = controller_;

    if (controller && (!(controller->touchFlags() & kTouchPressed) || (manager_ && manager_->askedIs(type_)))) {
        // The menus' stick (action 0x110 in set 1), past 0.8 and the clock past 20: right, left, up,
        // down through the 5 × 3 grid, the notice 8
        Gear::Vec3 stick{};
        controller->menuStick(&stick);
        if (kStickLengthMin < std::sqrt(stick.y * stick.y + stick.x * stick.x + stick.z * stick.z) &&
            kRepeatClockMin < repeat_) {
            const i32 current = selection_;
            i32 next = current;
            if (kStickAxisMin < stick.x && current % kGridColumns <= kGridColumns - 2)
                next = current + 1;
            else if (stick.x < -kStickAxisMin && 1 <= current % kGridColumns)
                next = current - 1;
            else if (kStickAxisMin < stick.y && kGridColumns <= current)
                next = current - kGridColumns;
            else if (stick.y < -kStickAxisMin && current < kQuestItemEntries - kGridColumns)
                next = current + kGridColumns;

            if (next != current) {
                repeat_ = 0;
                selection_ = next;
                notice(kNoticeMove);  // 0x101CF150
            }
        }
    } else if (controller) {
        // A press: a quest item's slot holding an item selects it
        for (const Slot& slot : slots_)
            if (slot.zone < kNoZone && controller->zonePressed(slot.zone) && entries_[size_t(slot.index)].type != -1 &&
                slot.index < kQuestItemEntries) {  // 0x101CEFE0
                selectedType_ = entries_[size_t(slot.index)].type;
                selection_ = slot.index;
                touchedZone_ = slot.zone;
            }

        if (closeZone_ < kNoZone && controller->zonePressed(closeZone_)) {
            selectedType_ = -1;
            controller->zoneRemove(closeZone_);  // 0x10196BE0
            closeZone_ = kNoZone;
        }
    }

    selectedType_ = entries_[size_t(selection_)].type;

    // The 15 quest items' slots: the selected one at frame 2, the others 1 (0x10096440), updated
    for (i32 i = 0; i < kQuestItemEntries; i++) {
        HudElement& element = *slots_[size_t(i)].element;
        element.framePlaySet(i == selection_ ? 2 : 1, false);
        element.update(dt);  // vt+0x10
    }

    infoSend(selectedType_);
    touchedZone_ = kNoZone;
}

}  // namespace Rabbids
