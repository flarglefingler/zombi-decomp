#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Triggers/TriggerTest.h"
#include "Rabbids/UserInterface/GamePad/AppDoorPicking.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Abi/Input.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"

// TriggerTestGamePad (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   trigger_test_dialog.cpp           (no class of its own)
//   trigger_test_door_picking.cpp     (no class of its own)
//   trigger_test_drc.cpp              (no class of its own)
//   trigger_test_scanner.cpp          (no class of its own)

// sharedLib::TriggerTest's dialogue test (docs/gameplay/flow/dialogues.md 5).
namespace sharedLib {

i32 test::isDialogFinished(ai::Model*, const reflx::MethodParams*) {
    // 0x1002E3A0 -> 0x10030CC0 (its parameters, m_Invert, aren't read): false while a held mission is
    // active and the flow holds the dialogues; else whether the dialogue manager's voice is over
    // (0x10298800). [I] Without the manager true (the DLL calls through its null global)
    using Rabbids::DialogManager;
    if (DialogManager::heldMissionsActive() && DialogManager::flowHoldsDialogues()) return 0;
    const DialogManager* m = DialogManager::instance();

    return m && m->voicePlaying() ? 0 : 1;
}

}  // namespace sharedLib

// sharedLib::TriggerTest's lockpick tests (docs/gpe/doors.md 11.6, docs/gameplay/flow/scripts.md 2): the
// lockpick application (DRC application 17, rabbids::AppDoorPicking) just opened, and the level and door it
// holds.
namespace sharedLib {

using namespace Rabbids;

namespace test {

namespace {
// The DRC manager's application table entry of the lockpick (FUN_102AAB80(0x11))
constexpr i32 kDoorPickingApplication = 17;

// The SCR stock's words: the level at 0 (Test_LockPickUnlockLevel), the door's object at +0x28 (both tests)
constexpr size_t kStockLevel = 0;
constexpr size_t kStockDoor = 0x28;

const AppDoorPicking* doorPicking() {
    const DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<const AppDoorPicking*>(drc->applicationAt(kDoorPickingApplication)) : nullptr;
}
}  // namespace

i32 enterDoorPicking(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E1C0 -> 0x10030A00: the DRC manager's (the AI manager's +0x5C) +0x6E0 bit 19 (0x80000: the lockpick
    // opened the frame before). A trigger's m_door isn't read (the door reference starts empty and only the
    // stock fills it: the data's SEQSAV_M15 names the bunker vault's door and any lockpick passes); an SCR
    // call's stock names a door, whose object must then be the one the application holds (+0x298, never set: a stock call with a valid
    // door is false whenever the application exists)
    const DRCManager* drc = DRCManager::instance();
    bool entered = drc && (drc->events() & DRCManager::kDoorPickingEntered);
    const auto stock = methodStock(p);

    if (stock.empty()) return entered ? 1 : 0;
    OBJ* door = stockObject(stock, kStockDoor);
    const AppDoorPicking* app = doorPicking();
    if (door && app && app->lockTarget() != door) entered = false;

    return entered ? 1 : 0;
}

i32 lockPickUnlockLevel(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E580 -> 0x100315C0 {m_levelID, m_door}: the lockpick application's level (+0x234) equals m_levelID,
    // and, when m_door names an object the world has (a reference with a positive count and an object), the
    // door it holds (+0x298) is that object. False without the application. The SCR stock gives the level at
    // word 0 and the door's object at +0x28. Both fields are fixed (-1 / none) in the shipped game, so only a
    // level of -1 without a door, or a door the world lacks, can pass
    i32 level = 0;
    bool doorNamed = false;
    OBJ* door = nullptr;

    if (const auto stock = methodStock(p); !stock.empty()) {
        level = i32(stockWord(stock, kStockLevel));
        door = stockObject(stock, kStockDoor);
        doorNamed = door != nullptr;
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        level = v->i32Field("m_levelID").value_or(0);
        doorNamed = v->keyField("m_door").value_or(0) != 0;
        door = paramObject(*v, "m_door");
    }

    const AppDoorPicking* app = doorPicking();
    if (!app) return 0;
    const bool sameLevel = app->unlockLevel() == level;
    if (!doorNamed || !door || !sameLevel) return sameLevel ? 1 : 0;

    return app->lockTarget() == door ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib

// sharedLib::TriggerTest's tests on the GamePad (DRC) manager: which application is current, and the touch
// screen's press (docs/gameplay/pad_upgrades.md 2.1, docs/gameplay/inventory.md 2.3). No shipped object names
// either; they are registered as the DLL registers them (0x10036F60) and pinned by tools/check_pad_methods.py.
namespace sharedLib {

using namespace Rabbids;

namespace test {

namespace {
// 0x1002E0D0's parameter struct (0x991977BB, sharedLib::TriggerTest::DRCAppli..., 8 bytes): i_playerID +0 (never read),
// i_applicationType +4. The SCR stock's first two words are the same two (0x10030770)
constexpr size_t kStockPlayer = 0, kStockApplicationType = 4;
}  // namespace

i32 drcApplicationActive(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E0D0 -> 0x10030770 {i_playerID, i_applicationType}: the DRC manager's current application
    // (+0x658, 0x102ABD10) is the type. No other field is read: the player's id has no effect. A trigger whose
    // struct is missing is false (the stock path returns 0 with no pointer)
    i32 type = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        type = i32(stockWord(stock, kStockApplicationType));
    } else if (const reflx::View* v = methodParams(p)) {
        type = v->i32Field("i_applicationType").value_or(0);
    } else {
        return 0;
    }

    const DRCManager* drc = DRCManager::instance();
    return drc && drc->current() == type ? 1 : 0;
}

i32 drcIsPressedByPlayer(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E100 -> 0x100307D0 {m_PlayerId} (0xF3B9D73D): the game player of that slot (0x102DBCF0's test: the slot
    // below 4 and in use, then its record +0x34, the controller) and the io interface's vt+0xA8 (0xBB48C0, the
    // just-released test) asked of the Xbox pad's index (vt+0x20, 0xBA09D0: 0 when pad 0 exists, else -1) with the
    // mask 1: the DLL calls vt+0x20 with one argument it doesn't take (its `ret` leaves the 1 on the stack), so the
    // mask the next call reads from the stack is that 1. [I] The engine has the Xbox pad only; the Wii U's touch
    // screen is the DRC pad index (vt+0x18, always -1 on PC), which this test never asks
    u32 player = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        player = stockWord(stock, kStockPlayer);
    } else if (const reflx::View* v = methodParams(p)) {
        player = u32(v->i32Field("m_PlayerId").value_or(0));
    } else {
        return 0;
    }

    PlayerManager* pm = PlayerManager::instance();
    if (player >= 4 || !pm || !pm->slotActive(player)) return 0;
    const Player* gp = pm->player(player);
    if (!gp || !gp->controller) return 0;
    io::Interface* io = g_io_Interface;
    if (!io) return 0;

    return io->padJustReleased(io->xboxPadIndex(), 1) ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib

// sharedLib::TriggerTest's tests on the scanner: its enter and exit, an object's scan state and its
// analysis (docs/gameplay/flow/scripts.md 2; docs/gameplay/scanner.md 7).
namespace sharedLib {

using namespace Rabbids;

namespace test {

i32 enterScanner(ai::Model*, const reflx::MethodParams*) {
    // 0x10030AD0: the DRC manager's (the AI manager's +0x5C, no null check) +0x6E0 bit 7 (0x80: the
    // scanner opened the frame before); m_Invert isn't read
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & DRCManager::kScannerEntered) ? 1 : 0;
}

i32 exitScanner(ai::Model*, const reflx::MethodParams*) {
    // 0x10030BE0: bit 8 (0x100: the scanner closed the frame before)
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & DRCManager::kScannerExited) ? 1 : 0;
}

i32 scanObject(ai::Model*, const reflx::MethodParams* p) {
    // 0x10034140 {m_ScanType +0, m_ObjectToScan +0x28} (0xA423B612): the object's ScannerPickable's
    // state (+0xC8, 0 without one) is m_ScanType
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const i32 type = v->i32Field("m_ScanType").value_or(0);
    OBJ* o = paramObject(*v, "m_ObjectToScan");
    i32 state = 0;

    if (const ScannerPickable* s = o ? instanceOf<ScannerPickable>(o) : nullptr) state = s->state();  // 0x1001B0F0
    return state == type ? 1 : 0;
}

i32 objectIsScannerAnalyzed(ai::Model*, const reflx::MethodParams* p) {
    // 0x10032A90 {m_ObjectToScan}: the object's ScannerPickable analysed (0x101E0570: 4 or 5); false
    // without one
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    OBJ* o = paramObject(*v, "m_ObjectToScan");
    const ScannerPickable* s = o ? instanceOf<ScannerPickable>(o) : nullptr;

    return s && s->analysed() ? 1 : 0;
}

i32 blueLightMsgLDIsAnalyzed(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002DFE0 -> 0x10030310: the message object uses the same analyzed states
    // as other scanner pickables, but the parameter is m_Object.
    const auto stock = methodStock(p);
    const reflx::View* v = methodParams(p);
    OBJ* o = !stock.empty() ? stockObject(stock, 0x28) : v ? paramObject(*v, "m_Object") : nullptr;
    const ScannerPickable* pickable = o ? instanceOf<ScannerPickable>(o) : nullptr;

    return pickable && pickable->analysed();
}

i32 objectIsScannerFocused(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E7C0 -> 0x10032B30 {m_ObjectToScan} (the SCR stock: the object at +0x28): the object's
    // ScannerPickable's focused flag (+0xC2, the scanner's current target, 0x101DB380); false without one
    OBJ* o = nullptr;
    if (const auto stock = methodStock(p); !stock.empty()) {
        o = stockObject(stock, 0x28);
    } else if (const reflx::View* v = methodParams(p)) {
        o = paramObject(*v, "m_ObjectToScan");
    }

    const ScannerPickable* s = o ? instanceOf<ScannerPickable>(o) : nullptr;
    return s && s->focused() ? 1 : 0;
}

i32 blueLightEnter(ai::Model*, const reflx::MethodParams*) {
    // 0x1002DF80 -> 0x100302D0: the DRC manager's (the AI manager's +0x5C, no null check) +0x6E0 bit 22
    // (0x400000: the scanner's look turned on in the frame before, 0x101D88C0..); m_Invert isn't read
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & 0x400000u) ? 1 : 0;
}

i32 blueLightExit(ai::Model*, const reflx::MethodParams*) {
    // 0x1002DFB0 -> 0x100302F0: bit 23 (0x800000: the look turned off)
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & 0x800000u) ? 1 : 0;
}

i32 objectIsScannerMarked(ai::Model*, const reflx::MethodParams* p) {
    // 0x10032BD0 {m_ObjectToScan}: the object's ScannerPickable detected or analysed for good
    // (0x101E05B0: 2 or 5); false without one
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    OBJ* o = paramObject(*v, "m_ObjectToScan");
    const ScannerPickable* s = o ? instanceOf<ScannerPickable>(o) : nullptr;

    return s && s->scanDone() ? 1 : 0;
}

i32 isAutoInjectorIsFull(ai::Model*, const reflx::MethodParams*) {
    // 0x10030C50: the DRC manager's inventory (12) and quest items (20) applications (0x102AABF0): the
    // quest items hold the auto-injector (0x10210BE0(0x1FB)) and its count is 1 (0x101F6E30); its
    // m_Invert isn't read
    const DRCManager* drc = DRCManager::instance();
    const APPQuestItems* quest = drc ? drc->questItems() : nullptr;
    const AppInventory* inventory = drc ? drc->inventory() : nullptr;

    return quest && quest->has(0x1FB) && inventory && inventory->countOf(0x1FB) == 1 ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
