// sharedLib::TriggerTest's lockpick tests (docs/gpe/doors.md 11.6, docs/gameplay/flow/scripts.md 2): the
// lockpick application (DRC application 17, rabbids::AppDoorPicking) just opened, and the level and door it
// holds.

#include "Rabbids/UserInterface/GamePad/DoorPicking/app_door_picking.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Triggers/trigger_test.h"

namespace sharedLib {

using namespace rabbids;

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
