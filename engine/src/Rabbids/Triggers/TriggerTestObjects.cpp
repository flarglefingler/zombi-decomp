#include <array>
#include <cmath>
#include <algorithm>
#include <cstring>
#include <optional>
#include <vector>

#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Sequencer_LD.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Triggers/TriggerTest.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"

// The tests of sharedLib::TriggerTest (hash 0x71DDC7CA, registration 0x10036F60) that look at objects, players and
// the screen: two families, each one a function per test method (docs/gameplay/flow/scripts.md 2).
//   The first family: distance between two objects (isNearEnough 0x10030E50), deep water, the enemies' count
//   (0x100308F0), a player alive (0x10031080), a player's health ratio (0x100338F0), the flashlight (0x10030D40),
//   the shot (0x10030610), the held inputs (0x10030400), an object on screen (0x100324B0) and in the scanner's
//   range (0x100328E0).
//   The second family: always true or false, the timer (Test_Timer 0x10034540), the custom bits of one or
//   several objects (0x10032030, 0x100320F0), the apply and render flags of several objects (0x10031830,
//   0x10031C30), an activator in an area (0x10033C10), and an object's pivot in a zone (Test_PivotInBV
//   0x10033600, Test_ActorPivotInBV 0x1002FFC0).
// Was: trigger_test_actors.cpp (the first family), trigger_test_objects.cpp (the second family).

// sharedLib::TriggerTest's tests on the actors and the view: the enemies' count, a player alive, an
// object on screen (docs/gameplay/flow/scripts.md 2).
namespace sharedLib {

using namespace Rabbids;

namespace {

constexpr i32 kShootBehaviour = 0x20;  // the behaviour 0x1025DA10 looks for in 0x10030610

// The PlayerManager's slots (+0x10C8 + 8i): the tests walk at most four active players
constexpr u32 kPlayerSlotCount = 4;

// A player's state that counts as active (+0x18: 1 is skipped by the selection)
constexpr i32 kPlayerStateActive = 0;

// A word of the SCR stock is four bytes; the stock's offsets of each test follow (the DLL's, [V])
constexpr size_t kStockWordSize = 4;

// isNearEnough (0x10030E50): the two objects, the distance and the inversion
constexpr size_t kStockNearFirstObject = 0x28;
constexpr size_t kStockNearSecondObject = 0x2C;
constexpr size_t kStockNearDistance = 0x14;
constexpr size_t kStockNearInvert = 0;

// playerHealthRatio (0x100338F0): m_PlayerId and m_HealthRatio
constexpr size_t kStockHealthPlayerId = 0;
constexpr size_t kStockHealthRatio = 4;

// The health as a percentage of the maximum (0x100338F0)
constexpr f32 kPercent = 100.0f;

// checkInputs (0x10030400): the stock holds its first five words as the actions to test
constexpr size_t kStockInputActionCount = 5;

// objIsOnScreen (0x100324B0): m_objToCheck, m_margeUpDown, m_margeRightLeft
constexpr size_t kStockScreenObject = 0x28;
constexpr size_t kStockScreenMargeUpDown = 0x14;
constexpr size_t kStockScreenMargeRightLeft = 0x18;

// objectInBlueLightRange (0x100328E0): the object, the screen radius and the distance
constexpr size_t kStockBlueLightObject = 0x28;
constexpr size_t kStockBlueLightRadius = 0x14;
constexpr size_t kStockBlueLightDistance = 0x18;

// The DRC manager's event bit that is set while the scanner shows (+0x6E3 bit 0, 0x100328E0)
constexpr u32 kDrcEventScannerShowing = 0x1000000u;

// The view the scanner's range is projected on (CAM_View3Dto2D(2, ...), 0x100328E0)
constexpr i64 kScannerView = 2;

// The middle of the screen in the view's 0..1 coordinates (0x100328E0)
constexpr f32 kScreenCentre = 0.5f;

}  // namespace

namespace test {

i32 isNearEnough(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002E460 -> 0x10030E50: compare squared object distance. Without object 2,
    // use the active player's first puppet.
    OBJ* first = nullptr;
    OBJ* second = nullptr;
    f32 distance = 0.0f;
    bool invert = false;

    if (const auto stock = methodStock(params); !stock.empty()) {
        first = stockObject(stock, kStockNearFirstObject);
        second = stockObject(stock, kStockNearSecondObject);
        distance = stockFloat(stock, kStockNearDistance);
        invert = stockWord(stock, kStockNearInvert) != 0;
    } else {
        const reflx::View* view = methodParams(params);
        if (!view) return 0;

        first = paramObject(*view, "m_obj1");
        second = paramObject(*view, "m_obj2");
        distance = view->f32Field("m_distance").value_or(0);
        invert = view->i32Field("m_invertTest").value_or(0) != 0;
    }

    if (!second) {
        const PlayerManager* playerManager = PlayerManager::instance();
        const Player* gamePlayer = playerManager ? playerManager->player(0) : nullptr;
        if (gamePlayer && gamePlayer->actor && gamePlayer->actor->puppet())
            second = gamePlayer->actor->puppet()->object;
    }

    bool near = false;
    if (first && second) {
        const Gear::Vec3 offset = first->posGet() - second->posGet();
        near = Gear::dot(offset, offset) < distance * distance;
    }

    return near != invert;
}

i32 playerIsInDeepWater(ai::Model*, const reflx::MethodParams*) {
    // 0x1002E970 -> 0x100339A0: the game player the stock names (an index; [I] its field isn't read:
    // the shipped kits' (SND_DeepWater) are single-player's, player 0): its actor's puppet (+0xBC,
    // vt+0x94(0)) in deep water (0x10273F60). A player without an actor or a puppet: false
    const PlayerManager* playerManager = PlayerManager::instance();
    const Player* gamePlayer = playerManager ? playerManager->player(0) : nullptr;
    const HumanPuppet* puppet = gamePlayer && gamePlayer->actor ? gamePlayer->actor->puppet() : nullptr;

    return puppet && puppet->inDeepWater() ? 1 : 0;
}

i32 enemiesNumber(ai::Model*, const reflx::MethodParams* params) {
    // 0x100308F0 {m_Comparison +0, m_Number +4, m_EnemyType +8} (0x6DF44BED): the enemy manager's count
    // of the type (+0x194 + type × 4, the AI manager's +0x54) against m_Number: 0 equal, 1 above, 2
    // below; another comparison false. [I] Without the manager the DLL reads through a null pointer:
    // false
    const reflx::View* view = methodParams(params);
    if (!view) return 0;

    const i32 comparison = view->i32Field("m_Comparison").value_or(0);
    const i32 number = view->i32Field("m_Number").value_or(0);
    const i32 type = view->i32Field("m_EnemyType").value_or(0);
    const EnemyManager* enemyManager = EnemyManager::instance();

    if (!enemyManager) return 0;

    const i32 count = enemyManager->typeCount(type);
    switch (comparison) {
        case 0:
            return count == number ? 1 : 0;
        case 1:
            return number < count ? 1 : 0;
        case 2:
            return count < number ? 1 : 0;
        default:
            return 0;
    }
}

i32 isOnePlayerAlive(ai::Model*, const reflx::MethodParams*) {
    // 0x10031080: the players' actors (0x102DB610, at most 4) one with health (+0x1B4) above 0
    // (m_Invert isn't read)
    PlayerManager* playerManager = PlayerManager::instance();
    const Player* gamePlayer = playerManager ? playerManager->slot(0) : nullptr;

    // Ours (co-op): the DLL loops the players; any alive one, a remote body too
    if (CoopLink::host() && playerManager) {
        for (u32 slot = 1; slot < PlayerManager::kSlotCount; slot++) {
            const Player* other = playerManager->slot(int(slot));
            if (other && other->remote && other->actor && 0.0f < other->actor->health()) return 1;
        }
    }

    return gamePlayer && gamePlayer->actor && 0.0f < gamePlayer->actor->health() ? 1 : 0;
}

i32 playerHealthRatio(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002E940 -> 0x100338F0 {m_PlayerId +0, m_HealthRatio +4}: the SCR stock's words 0 and 1, else the
    // trigger's struct (0x1002D9B0); 0 without parameters. The game player of slot m_PlayerId
    // (0x102DBCF0: below 4 and active, else the DLL reads +0x44 of a null pointer: [I] false here) with
    // an actor (+0x44): its health over its maximum (0x10255200(0), 0x10255240(0)) in percent, at most
    // m_HealthRatio (a float compare, <=). The Mission 10 and 17 death sequences test 0.
    u32 id = 0;
    i32 ratio = 0;
    if (const auto stock = methodStock(params); !stock.empty()) {
        id = stockWord(stock, kStockHealthPlayerId);
        ratio = i32(stockWord(stock, kStockHealthRatio));
    } else {
        const reflx::View* view = methodParams(params);
        if (!view) return 0;

        id = u32(view->i32Field("m_PlayerId").value_or(0));
        ratio = view->i32Field("m_HealthRatio").value_or(0);
    }

    PlayerManager* playerManager = PlayerManager::instance();
    const Player* player = playerManager ? playerManager->player(id) : nullptr;
    if (!player || !player->actor) return 0;

    const f32 percent = player->actor->healthOf(false) / player->actor->maxHealth() * kPercent;

    return percent <= f32(ratio) ? 1 : 0;
}

i32 isFlashLightDisplayed(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002E3D0 -> 0x10030D40 {m_invertTest} (class 0x6CE42085, the trigger's struct only: 0 without
    // parameters): the first active player's actor (0x102DB610) torch on (+0x950, m_displayFlashLight),
    // false without one; m_invertTest returns the opposite (so, without an actor, true).
    const reflx::View* view = methodParams(params);
    if (!view) return 0;

    const bool invert =
        view->i32Field("m_invertTest").value_or(view->boolField("m_invertTest").value_or(false) ? 1 : 0) != 0;
    bool displayed = false;
    PlayerManager* playerManager = PlayerManager::instance();

    for (u32 slot = 0; playerManager && slot < kPlayerSlotCount; ++slot) {
        const Player* player = playerManager->player(slot);
        if (player && player->state == kPlayerStateActive && player->actor) {
            displayed = player->actor->flashLightOn();
            break;
        }
    }

    return invert ? !displayed : displayed;
}

i32 checkIsShooting(ai::Model*, const reflx::MethodParams*) {
    // 0x1002E070 -> 0x10030610 (no parameters): one of the active players' actors (0x102DB610, at most
    // 4) has behaviour 0x20 (the shot) pending, running or suspended (0x1025DA10 on its behaviour
    // manager, actor +0x320)
    PlayerManager* playerManager = PlayerManager::instance();

    for (u32 slot = 0; playerManager && slot < kPlayerSlotCount; ++slot) {
        const Player* player = playerManager->player(slot);
        if (player && player->state == kPlayerStateActive && player->actor && player->actor->isRunning(kShootBehaviour))
            return 1;
    }

    return 0;
}

i32 checkInputs(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002E040 -> 0x10030400 {m_ToTests}: the SCR stock's first five words, else the trigger's list of
    // actions. True when every action is held on player 0's controller (+0x34 of its game player, the
    // pad's slot +4 not -1 [I: a created player always has one, T24], the game flow's inputs not locked,
    // 0x10288D60, the action enabled in the controller's current set, 0x1000A7B0, and its binding's held
    // test, vt+0x1C); the answer starts true, so no active player, no controller or an empty list is
    // true, and the first action not held ends the test.
    std::vector<u32> actions;
    if (const auto stock = methodStock(params); !stock.empty()) {
        for (size_t word = 0; word < kStockInputActionCount; ++word)
            actions.push_back(stockWord(stock, word * kStockWordSize));
    } else {
        const reflx::View* view = methodParams(params);
        if (!view) return 0;

        for (size_t i = 0, n = view->arraySize("m_ToTests"); i < n; ++i)
            actions.push_back(view->keyElement("m_ToTests", i).value_or(0));
    }

    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager || !playerManager->slotActive(0) || !playerManager->player(0)) return 1;

    for (const u32 id : actions) {
        const bool held = id < action::kCount ? playerManager->held(id) : playerManager->menuHeld(id);
        if (!held) return 0;
    }

    return 1;
}

i32 objIsOnScreen(ai::Model*, const reflx::MethodParams* params) {
    // 0x100324B0 {m_objToCheck, m_margeUpDown, m_margeRightLeft, m_debug}: the object's box in viewport
    // 0's view (OBJ_BVView3Dto2DRect) on screen, not within m_margeRightLeft of the left or right edge
    // with both its x (min and max), nor within m_margeUpDown of the top or bottom with both its y; with
    // m_debug the box's corners drawn (STR_Display_W: [I] not mirrored). The SCR stock (0xA423B612)
    // holds the object at +0x28, m_margeUpDown at +0x14, m_margeRightLeft at +0x18 and m_debug at +0
    // (0x100324D4..0x100324F9)
    OBJ* object = nullptr;
    f32 upDown = 0.0f;
    f32 rightLeft = 0.0f;

    if (const auto stock = methodStock(params); !stock.empty()) {
        object = stockObject(stock, kStockScreenObject);
        upDown = stockFloat(stock, kStockScreenMargeUpDown);
        rightLeft = stockFloat(stock, kStockScreenMargeRightLeft);
    } else {
        const reflx::View* view = methodParams(params);
        if (!view) return 0;

        object = paramObject(*view, "m_objToCheck");
        upDown = view->f32Field("m_margeUpDown").value_or(0.0f);
        rightLeft = view->f32Field("m_margeRightLeft").value_or(0.0f);
    }

    Gear::Vec3 rectMin;
    Gear::Vec3 rectMax;
    if (g_AIFunctionTable->OBJ_BVView3Dto2DRect(object, 0, &rectMin, &rectMax) == 0) return 0;

    if ((rectMin.x <= rightLeft && rectMax.x <= rightLeft) ||
        (1.0f - rightLeft <= rectMin.x && 1.0f - rightLeft <= rectMax.x))
        return 0;

    if ((rectMin.y <= upDown && rectMax.y <= upDown) || (1.0f - upDown <= rectMin.y && 1.0f - upDown <= rectMax.y))
        return 0;

    return 1;
}

i32 objectInBlueLightRange(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002E760 -> 0x100328E0. The SCR stock holds the object at +0x28, the screen radius at +0x14
    // and the distance at +0x18 (0x10032900..0x1003291C). True while the scanner shows (the DRC
    // manager's +0x6E0 0x1000000, its +0x6E3 bit 0) when the object's position (OBJ_PosGet) projects
    // on view 2 (CAM_View3Dto2D(2, 0)) within the radius of the screen's centre, (x − 0.5)² +
    // (y − 0.5)² under it squared, and the first player's slot is active (0x102DBCF0(0)) with its
    // game player (+0x10C8) whose position (0x1019A150: its actor's object's, else the origin) is
    // nearer than the distance (SQRTPS then COMISS, so a NaN fails). The call's CAM_ViewSightGet(2, 0) result isn't
    // read. [I] The Trigger path (0x1002D730) copies only the object; its radius and distance stay
    // whatever the stack held. The data's triggers never name this method, so it returns 0 here.
    const auto stock = methodStock(params);
    if (stock.empty()) return 0;

    OBJ* object = stockObject(stock, kStockBlueLightObject);
    const f32 radius = stockFloat(stock, kStockBlueLightRadius);
    const f32 distance = stockFloat(stock, kStockBlueLightDistance);
    const DRCManager* drcManager = DRCManager::instance();

    if (!drcManager || !(drcManager->events() & kDrcEventScannerShowing)) return 0;

    Gear::Vec3 position;
    g_AIFunctionTable->OBJ_PosGet(object, &position);

    Gear::Vec3 screen;
    g_AIFunctionTable->CAM_View3Dto2D(kScannerView, &position, &screen);

    const f32 screenDx = screen.x - kScreenCentre;
    const f32 screenDy = screen.y - kScreenCentre;
    if (!(std::sqrt(screenDy * screenDy + screenDx * screenDx) < radius)) return 0;

    PlayerManager* playerManager = PlayerManager::instance();
    const Player* firstPlayer = playerManager ? playerManager->player(0) : nullptr;
    if (!firstPlayer) return 0;

    const Gear::Vec3 playerPosition =
        firstPlayer->actor && firstPlayer->actor->object ? firstPlayer->actor->object->posGet() : Gear::Vec3{};
    const f32 distanceX = position.x - playerPosition.x;
    const f32 distanceY = position.y - playerPosition.y;
    const f32 distanceZ = position.z - playerPosition.z;

    return std::sqrt(distanceY * distanceY + distanceX * distanceX + distanceZ * distanceZ) < distance ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib

// sharedLib::TriggerTest's methods on objects (docs/gameplay/flow/scripts.md 2): always, the timer,
// custom bits, apply and render, an actor in a zone. Each body reads its parameters' struct from the
// trigger (the struct path, param[2] 0xA423B612, isn't taken: the view is always the trigger's);
// without parameters it returns 0.
namespace sharedLib {

using namespace Rabbids;

namespace {

// Test_Timer's m_loop modes (0x10034540): how many times the timer reaches its time
constexpr i32 kLoopOnce = 0;       // once
constexpr i32 kLoopTwiceAgain = 1;  // twice, the count back to 0 each time
constexpr i32 kLoopNumbers = 2;    // m_loopNumbers times

// objCustomBits (0x10032030): the stock holds the object, m_bitsSum and m_invert (0x10032060..0x10032078)
constexpr size_t kStockBitsObject = 0x28;
constexpr size_t kStockBitsSum = 0;
constexpr size_t kStockBitsInvert = 4;

// objMultipleCustomBits' m_operator (0x100320F0): 1 asks every object, any other asks one
constexpr i32 kOperatorEvery = 1;

// snfActivatorInArea (0x10033C10): the stock holds m_colID at +0, four (area, object) pairs of m_area and
// m_additionalSNF from +4 and +0x2C, then the primary object m_toSNF at +0x28
constexpr size_t kStockSnfLayer = 0;
constexpr size_t kStockSnfAreas = 4;
constexpr size_t kStockSnfAdditionalObjects = 0x2C;
constexpr size_t kStockSnfObject = 0x28;
constexpr size_t kSnfAdditionalFieldCount = 4;

// The SNF modifier's component class (OBJ_MDFGet, 0x10033C10)
constexpr i64 kSnfModifierClass = 0x17;

// The two areas a bound activator sits between (bindAreasGet fills them, the progression picks one) and the
// size of the array the DLL passes for them (0x10033C10); [I] the capacity's name
constexpr size_t kBindAreaCapacity = 4;

// The progression past which the activator counts as in the second area (0x10033C10)
constexpr f32 kProgressionHalfway = 0.5f;

// actorPivotInBV (0x1002FFC0): the stock holds the zone at +0x28 and the inversion at +0
constexpr size_t kStockZoneObject = 0x28;
constexpr size_t kStockZoneInvert = 0;

}  // namespace

namespace test {

i32 alwaysTrue(ai::Model*, const reflx::MethodParams*) { return 1; }   // 0x101CB1F0 (m_Invert isn't read)
i32 alwaysFalse(ai::Model*, const reflx::MethodParams*) { return 0; }  // 0x1005D250

namespace {
// Test_Timer's decoded struct, kept in the trigger (+0x78) with what the test writes back
struct TimerState {
    i32 loop = 0;
    i32 loopNumbers = 0;
    bool invert = false;
    f32 timer = 0;
    f32 randomMin = 0;
    f32 randomMax = 0;
    f32 current = 0;
    f32 toReach = 0;
    bool reinit = false;
    i32 loopCurrent = 0;
    i32 loopMax = 0;
};
}  // namespace

i32 timer(ai::Model*, const reflx::MethodParams* params) {
    // 0x10034540 {m_timer, m_randomMin, m_randomMax, m_timerCurrent, m_timerToReach, m_reinit, m_loop,
    // m_loopCurrent, m_loopMax, m_loopNumbers, m_invert, m_debug...}: decoded once, its state written
    // back into the trigger after each test (+0x78)
    const reflx::View* view = methodParams(params);
    const ai::Trigger* trigger = ai::Trigger::from(params);
    if (!view || !trigger) return 0;

    TimerState& timerState = trigger->state<TimerState>([view] {
        TimerState decoded;
        decoded.loop = view->i32Field("m_loop").value_or(0);
        decoded.loopNumbers = view->i32Field("m_loopNumbers").value_or(0);
        decoded.invert = view->boolField("m_invert").value_or(false);
        decoded.timer = view->f32Field("m_timer").value_or(0.0f);
        decoded.randomMin = view->f32Field("m_randomMin").value_or(0.0f);
        decoded.randomMax = view->f32Field("m_randomMax").value_or(0.0f);
        decoded.current = view->f32Field("m_timerCurrent").value_or(0.0f);
        decoded.toReach = view->f32Field("m_timerToReach").value_or(0.0f);
        decoded.reinit = view->boolField("m_reinit").value_or(false);
        decoded.loopCurrent = view->i32Field("m_loopCurrent").value_or(0);
        decoded.loopMax = view->i32Field("m_loopMax").value_or(0);

        return decoded;
    });

    bool result = false;

    // The loops' count: 0 once, 1 twice (and again: the count back to 0 each time), 2 m_loopNumbers
    if (timerState.loop == kLoopOnce)
        timerState.loopMax = 1;
    else if (timerState.loop == kLoopTwiceAgain)
        timerState.loopMax = 2;
    else if (timerState.loop == kLoopNumbers)
        timerState.loopMax = timerState.loopNumbers;

    if (timerState.reinit) {
        // The time to reach: m_timer, plus MTH_FloatRand(min, max) when either isn't 0 (swapped when reversed)
        if (timerState.randomMax < timerState.randomMin) std::swap(timerState.randomMin, timerState.randomMax);

        timerState.toReach = timerState.timer;
        if (1e-07f < std::fabs(timerState.randomMin) || 1e-07f < std::fabs(timerState.randomMax))
            timerState.toReach =
                g_AIFunctionTable->MTH_FloatRand(timerState.randomMin, timerState.randomMax) + timerState.toReach;

        timerState.current = 0.0f;
        timerState.reinit = false;
    }

    bool done = true;
    if (timerState.loopCurrent < timerState.loopMax) {
        timerState.current = g_AIFunctionTable->TIME_GetDT() + timerState.current;
        if (timerState.toReach <= timerState.current) {
            result = true;
            timerState.reinit = true;
            timerState.loopCurrent++;
            if (timerState.loop == kLoopTwiceAgain) timerState.loopCurrent = 0;
            if (timerState.loop == kLoopTwiceAgain || timerState.loop == kLoopNumbers) timerState.current = 0.0f;
        }

        // (m_debug: the time on screen, DAT_10397C88 vt+0x18, not mirrored)
        if (timerState.loopCurrent < timerState.loopMax) done = false;
    }

    if (done) result = true;
    if (timerState.invert) result = !result;

    return result ? 1 : 0;
}

i32 snfActivatorInArea(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002EA30 -> 0x10033C10. Test the additional fields, then the primary one.
    std::vector<OBJ*> fields;
    std::vector<i32> areas;
    u32 layer = 0;

    if (const auto stock = methodStock(params); !stock.empty()) {
        layer = stockWord(stock, kStockSnfLayer);
        for (size_t i = 0; i < kSnfAdditionalFieldCount; ++i) {
            fields.push_back(stockObject(stock, kStockSnfAdditionalObjects + i * kStockWordSize));
            areas.push_back(i32(stockWord(stock, kStockSnfAreas + i * kStockWordSize)));
        }

        fields.push_back(stockObject(stock, kStockSnfObject));
    } else {
        const reflx::View* view = methodParams(params);
        if (!view) return 0;

        layer = view->u32Field("m_colID").value_or(0);
        fields = paramObjects(*view, "m_additionalSNF");
        fields.push_back(paramObject(*view, "m_toSNF"));
        for (size_t i = 0; i < view->arraySize("m_area"); ++i) {
            if (const auto area = view->keyElement("m_area", i)) areas.push_back(i32(*area));
        }
    }

    for (OBJ* field : fields) {
        if (!field) continue;

        MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(field, kSnfModifierClass, 0);
        if (!modifier) continue;

        i32 area = g_snf_Interface->areaCurrentGet(modifier, layer);
        if (area == -1) {
            i32 sides[kBindAreaCapacity];
            if (g_snf_Interface->bindCurrentGet(modifier, layer) == -1 ||
                !g_snf_Interface->bindAreasGet(modifier, layer, sides))
                continue;

            area = sides[g_snf_Interface->progressionGet(modifier, layer) > kProgressionHalfway];
        }

        if (std::find(areas.begin(), areas.end(), area) != areas.end()) return 1;
    }

    return 0;
}

i32 objCustomBits(ai::Model*, const reflx::MethodParams* params) {
    // 0x10032030 {m_object, m_bitsSum, m_invert}: the object has every bit of m_bitsSum (OBJ_CustomBitsGet)
    // and not m_invert, or not and m_invert; false without the object. The SCR stock holds the object
    // at +0x28, m_bitsSum at +0 and m_invert at +4 (0x10032060..0x10032078)
    if (const auto stock = methodStock(params); !stock.empty()) {
        OBJ* object = stockObject(stock, kStockBitsObject);
        if (!object) return 0;

        const u32 sum = stockWord(stock, kStockBitsSum);
        const bool invert = stockWord(stock, kStockBitsInvert) != 0;
        const u32 bits = u32(g_AIFunctionTable->OBJ_CustomBitsGet(object));

        return ((bits & sum) == sum) ? !invert : invert;
    }

    const reflx::View* view = methodParams(params);
    if (!view) return 0;

    OBJ* object = paramObject(*view, "m_object");
    if (!object) return 0;

    const u32 sum = u32(view->i32Field("m_bitsSum").value_or(0));
    const bool invert = view->i32Field("m_invert").value_or(0) != 0;
    const u32 bits = u32(g_AIFunctionTable->OBJ_CustomBitsGet(object));

    return ((bits & sum) == sum) ? !invert : invert;
}

i32 objMultipleCustomBits(ai::Model*, const reflx::MethodParams* params) {
    // 0x100320F0 {m_objects, m_bitsSum, m_operator, m_invert}: m_operator 1 every object the world has,
    // else any (the result the last one tested left: false with none), with every bit of m_bitsSum;
    // m_invert inverts
    const reflx::View* view = methodParams(params);
    if (!view) return 0;

    const u32 sum = u32(view->i32Field("m_bitsSum").value_or(0));
    const i32 operation = view->i32Field("m_operator").value_or(0);
    bool result = false;

    for (OBJ* object : paramObjects(*view, "m_objects")) {
        if (!object) continue;

        const bool hasBits = (u32(g_AIFunctionTable->OBJ_CustomBitsGet(object)) & sum) == sum;
        if (operation == kOperatorEvery) {
            result = hasBits;
            if (!hasBits) break;
        } else {
            result = hasBits;
            if (hasBits) break;
        }
    }

    if (view->i32Field("m_invert").value_or(0) != 0) result = !result;

    return result ? 1 : 0;
}

namespace {
// 0x10031830 / 0x10031C30 {m_objects, m_type, m_invertResult}: m_type 0 every object (counted until one
// the world doesn't have or that doesn't apply: true when all of them were), else any (one the world
// has that applies); m_invertResult inverts
i32 multiGao(const reflx::MethodParams* params, i64 (*objectTest)(OBJ*)) {
    const reflx::View* view = methodParams(params);
    if (!view) return 0;

    const std::vector<OBJ*> objects = paramObjects(*view, "m_objects");
    bool result = false;

    // (m_type and m_invertResult are bools: the decoded struct's bytes, 0x10031AA2)
    if (!view->boolField("m_type").value_or(false)) {
        size_t passed = 0;
        while (passed < objects.size() && objects[passed] && objectTest(objects[passed]) != 0) passed++;

        result = passed == objects.size();
    } else {
        for (OBJ* object : objects) {
            if (object && objectTest(object) != 0) {
                result = true;
                break;
            }
        }
    }

    if (view->boolField("m_invertResult").value_or(false)) result = !result;

    return result ? 1 : 0;
}
}  // namespace

i32 multiGaoApply(ai::Model*, const reflx::MethodParams* params) {
    return multiGao(params, [](OBJ* object) { return g_AIFunctionTable->OBJ_IsApply(object); });  // 0x10031830
}

i32 multiGaoRender(ai::Model*, const reflx::MethodParams* params) {
    return multiGao(params, [](OBJ* object) { return g_AIFunctionTable->OBJ_IsRender(object); });  // 0x10031C30
}

namespace {

// The ZDE (zone) modifier's component class: OBJ_MDFGet(zone object, 0x13, rank) (0x10033AC0, 0x10031250)
constexpr i64 kZoneModifierClass = 0x13;

// How many of a zone object's ZDE modifiers inZone asks (0x10033AC0)
constexpr i64 kZoneModifierCount = 5;

// The most objects ZDE_OverlapSnPBvPosGetAllObj returns for a zone (0x10031250, 0x10031440)
constexpr i64 kZoneObjectCapacity = 30;

// The AI modifier's component class: OBJ_MDFGet(object, 0x45, rank), ai::EngineInterface vt+0x2C (0x10031250)
constexpr i64 kAiModifierClass = 0x45;

// Test_PivotInBV's m_LifeType (0x10031540): 0 any life, 1 only the dead (health at most 0), 2 only the living
constexpr i32 kLifeTypeAny = 0;
constexpr i32 kLifeTypeAlive = 2;

// Test_PivotInBV's m_Mode (0x1002FCC0): [I] the names. 0 takes the pivot from m_KeyObject or m_pivot, 1 from the
// puppet templates of m_KeyType (or m_pivot)
constexpr i32 kModeByObject = 0;
constexpr i32 kModeByType = 1;

// Test_PivotInBV's m_KeyType in mode 1 (0x1002FCC0, 0x10031250, 0x10031440): the zone is asked for a
// rabbids::HumanPuppetFPS (0x1002DD80), a rabbids::BunnyPuppet (0x1002DCE0), or an object of the pivot's own class
constexpr i32 kKeyTypeHumanPuppetFPS = 0;
constexpr i32 kKeyTypeBunnyPuppet = 1;
constexpr i32 kKeyTypeSameClass = 2;

// The object keys of the puppet templates mode 1 takes as the pivot: key type 0 (the human puppet FPS) and 1 (the
// bunny puppet) (0x1002FCC0, [I] which template each is)
constexpr u32 kHumanPuppetFPSTemplateKey = 0xA8D00496u;
constexpr u32 kBunnyPuppetTemplateKey = 0x8AD01CA0u;

// Test_PivotInBV's m_state: which flag the test returns (0x10033600)
constexpr i32 kStateEntered = 0;
constexpr i32 kStateLeft = 1;
constexpr i32 kStateInside = 2;
constexpr i32 kStateOutside = 3;

// Test_PivotInBV's decoded struct (PivotInBVParam), kept in the trigger (+0x78): its last state
struct PivotInBV {
    i32 mode = 0;
    i32 keyObject = 0;
    i32 keyType = 0;
    i32 lifeType = 0;
    i32 state = 0;
    u32 bv = 0;
    u32 pivot = 0;
    bool invert = false;
    bool oldValue = false;
    bool isExit = false;
    bool isEnter = false;
    bool isInside = false;
    bool isOutside = false;
    bool includeZombiePlayer = false;
    std::array<bool, PlayerManager::kSlotCount>
        coopInside{};  // ours (co-op): each player's last state (a mission step)
};

// 0x10033AC0: one of the zone object's first five ZDE modifiers (OBJ_MDFGet 0x13) applies (MDF_IsApply)
// and holds the point (ZDE_OverlapBvPos)
bool inZone(OBJ* zone, Gear::Vec3 point) {
    for (i64 rank = 0; rank < kZoneModifierCount; rank++) {
        MDF* zoneModifier = g_AIFunctionTable->OBJ_MDFGet(zone, kZoneModifierClass, rank);
        if (zoneModifier && g_AIFunctionTable->MDF_IsApply(zoneModifier) != 0 &&
            g_AIFunctionTable->ZDE_OverlapBvPos(zoneModifier, &point) != 0)
            return true;
    }

    return false;
}

// 0x10031540 on an AI instance: the life type 0, or the instance not a rabbids::Puppet (0x83535F61)
// with an actor (+0xBC, vt+0xAC), or its actor's health (+0x1B4) above 0 for 2, at most 0 for 1
bool instanceLifeOk(ai::Model* instance, i32 lifeType) {
    if (lifeType == kLifeTypeAny) return true;

    const auto* puppet = dynamic_cast<const Puppet*>(instance);
    const Entity* entity = puppet ? puppet->entity() : nullptr;
    const Actor* actor = entity ? dynamic_cast<const Actor*>(const_cast<Entity*>(entity)->actorGet()) : nullptr;

    if (!actor) return true;

    return (0.0f < actor->health()) == (lifeType == kLifeTypeAlive);
}

// The objects whose positions the zone object's first ZDE modifier (OBJ_MDFGet 0x13) holds, at most 30
// (ZDE_OverlapSnPBvPosGetAllObj); none without one
std::vector<OBJ*> zoneObjects(OBJ* zone) {
    MDF* zoneModifier = zone ? g_AIFunctionTable->OBJ_MDFGet(zone, kZoneModifierClass, 0) : nullptr;
    if (!zoneModifier) return {};

    OBJ* found[kZoneObjectCapacity] = {};
    const i64 count = g_AIFunctionTable->ZDE_OverlapSnPBvPosGetAllObj(zoneModifier, found, kZoneObjectCapacity);

    return std::vector<OBJ*>(found, found + (count < 0 ? 0 : count));
}

// An object's AI instances of rank 0 and 1 (OBJ_MDFGet 0x45, ai::EngineInterface vt+0x2C)
ai::Model* aiModelAt(OBJ* object, i64 rank) {
    MDF* modifier = object ? g_AIFunctionTable->OBJ_MDFGet(object, kAiModifierClass, rank) : nullptr;

    return modifier ? g_ai_EngineInterface->modelGet(modifier) : nullptr;
}

const char* modelClassName(ai::Model* model) {
    return model ? g_ai_EngineInterface->modelClassNameGet(model->modifier) : nullptr;
}

bool hasClassName(ai::Model* model, const char* name) {
    return model && name && modelClassName(model) && std::strcmp(modelClassName(model), name) == 0;
}

// 0x10031250 (mode 1, key type 2): an object in the zone whose rank-0 or rank-1 AI instance is of the
// class of the pivot's rank-0 or rank-1 instance (vt+0x20), with the life type
bool zoneHasPivotClass(OBJ* pivot, OBJ* zone, i32 lifeType) {
    const std::vector<OBJ*> found = zoneObjects(zone);
    const char* pivotClass0 = modelClassName(aiModelAt(pivot, 0));
    const char* pivotClass1 = modelClassName(aiModelAt(pivot, 1));
    bool matched = false;

    for (OBJ* object : found) {
        if (matched) return matched;

        if (ai::Model* model = aiModelAt(object, 0))
            matched = (hasClassName(model, pivotClass0) || hasClassName(model, pivotClass1)) &&
                      instanceLifeOk(model, lifeType);

        if (ai::Model* model = aiModelAt(object, 1))
            matched = matched | ((hasClassName(model, pivotClass0) || hasClassName(model, pivotClass1)) &&
                                 instanceLifeOk(model, lifeType));
    }

    return matched;
}

// 0x10031440 (mode 1, key types 0 and 1): an object in the zone with, for 0, a rabbids::HumanPuppetFPS
// (0x1002DD80) with the life type; for 1, a rabbids::BunnyPuppet (0x1002DCE0) with the life type, a
// player's zombie (its actor's +0xE7A, BunnyActor::playerZombie: a former survivor's) only with
// m_IncludeZombiePlayer
bool zoneHasPuppet(i32 keyType, OBJ* zone, i32 lifeType, bool includeZombiePlayer) {
    bool matched = false;

    for (OBJ* object : zoneObjects(zone)) {
        if (matched) return matched;
        if (!object) continue;

        if (keyType == kKeyTypeHumanPuppetFPS) {
            HumanPuppetFPS* humanPuppet = instanceOf<HumanPuppetFPS>(object);
            matched = humanPuppet && instanceLifeOk(humanPuppet, lifeType);
        } else if (keyType == kKeyTypeBunnyPuppet) {
            BunnyPuppet* bunnyPuppet = instanceOf<BunnyPuppet>(object);
            if (!bunnyPuppet) {
                matched = false;
                continue;
            }

            if (includeZombiePlayer) {
                matched = instanceLifeOk(bunnyPuppet, lifeType);
            } else {
                // (the actor's +0xE7A read unchecked)
                const BunnyActor* actor = dynamic_cast<const BunnyActor*>(bunnyPuppet->entity());
                if (!(actor && actor->playerZombie())) matched = instanceLifeOk(bunnyPuppet, lifeType);
            }
        }
    }

    return matched;
}
}  // namespace

i32 actorPivotInBV(ai::Model*, const reflx::MethodParams* params) {
    // Test_ActorPivotInBV (0x1002DEC0 -> 0x1002FFC0), not Test_PivotInBV's state machine
    // (0x10033600). The SCR stock holds the zone at +0x28 and the inversion at +0 (0x1002FFE2..
    // 0x1002FFF2). The active players' actors (0x102DB610: a slot's game player in state 0 with an
    // actor, at most 4), each one's puppet of kind 0 (+0xBC, vt+0x94(0)) and that puppet's object's
    // position in one of the zone's ZDE modifiers (0x10033AC0): the first found decides, inverted
    // with the flag; without one, false inverted. [I] The Trigger path (0x1002CE60: the zone and an
    // inversion byte) is never named by the data's triggers; its field names aren't traced, so it
    // returns 0 here.
    const auto stock = methodStock(params);
    if (stock.empty()) return 0;

    OBJ* zone = stockObject(stock, kStockZoneObject);
    const bool invert = stockWord(stock, kStockZoneInvert) != 0;
    bool inside = false;

    if (PlayerManager* players = PlayerManager::instance()) {
        for (u32 slot = 0; slot < kPlayerSlotCount && !inside; ++slot) {
            if (Player* player = players->player(slot);
                player && player->state == kPlayerStateActive && player->actor) {
                if (Puppet* puppet = player->actor->puppet() ? player->actor->puppet()->puppetOfKind(0) : nullptr;
                    puppet && puppet->object && zone) {
                    const Gear::Vec3 position = puppet->object->posGet();
                    inside = inZone(zone, position);
                }
            }
        }
    }

    return invert ? !inside : inside;
}

i32 pivotInBV(ai::Model* instance, const reflx::MethodParams* params) {
    // 0x10033600 {m_Mode, m_KeyObject, m_KeyType, m_pivot, m_bv, m_state, m_InvertResult, m_debug, m_oldValue,
    // m_IsExit, m_IsEnter, m_IsInside, m_IsOutside, m_LifeType, m_IncludeZombiePlayer}: the zone test
    // (0x1002FCC0) then m_state's flag (0 entered, 1 left, 2 inside, 3 outside), inverted with
    // m_InvertResult; the decoded struct (its last state, m_oldValue) kept in the trigger (+0x78)
    const reflx::View* view = methodParams(params);
    const ai::Trigger* trigger = ai::Trigger::from(params);
    if (!view || !trigger) return 0;

    PivotInBV& pivotState = trigger->state<PivotInBV>([view] {
        PivotInBV decoded;
        decoded.mode = view->i32Field("m_Mode").value_or(0);
        decoded.keyObject = view->i32Field("m_KeyObject").value_or(0);
        decoded.keyType = view->i32Field("m_KeyType").value_or(0);
        decoded.lifeType = view->i32Field("m_LifeType").value_or(0);
        decoded.state = view->i32Field("m_state").value_or(0);
        decoded.bv = view->keyField("m_bv").value_or(0);
        decoded.invert = view->boolField("m_InvertResult").value_or(false);
        decoded.oldValue = view->boolField("m_oldValue").value_or(false);
        decoded.isExit = view->boolField("m_IsExit").value_or(false);
        decoded.isEnter = view->boolField("m_IsEnter").value_or(false);
        decoded.isInside = view->boolField("m_IsInside").value_or(false);
        decoded.isOutside = view->boolField("m_IsOutside").value_or(false);
        decoded.pivot = view->keyField("m_pivot").value_or(0);
        decoded.includeZombiePlayer = view->boolField("m_IncludeZombiePlayer").value_or(false);

        return decoded;
    });

    // The zone: m_bv, else the instance's own object (+0x1C: a loading object's zone)
    OBJ* zone = pivotState.bv ? g_AIFunctionTable->OBJ_IsLoaded(pivotState.bv) : nullptr;
    if (!zone && instance) zone = instance->object;

    // 0x1002FCC0 selects the player puppet for keys 0 and 1 in mode 0,
    // or the puppet templates for key types 0 and 1 in mode 1.
    // Other keys keep the reflected pivot. With no pivot it leaves the
    // state bytes alone. 0x10033600 still tests and inverts those bytes.
    OBJ* pivot = nullptr;
    bool inside = false;
    std::optional<bool> coopResult;  // ours (co-op): a mission step's any-player result
    if (pivotState.mode == kModeByObject) {
        if (pivotState.keyObject == 0 || pivotState.keyObject == 1) {
            if (PlayerManager* playerManager = PlayerManager::instance()) {
                if (Player* gamePlayer = playerManager->player(pivotState.keyObject); gamePlayer && gamePlayer->actor) {
                    if (HumanPuppet* puppet = gamePlayer->actor->puppet()) pivot = puppet->object;
                }
            }
        } else if (pivotState.pivot) {
            pivot = g_AIFunctionTable->OBJ_IsLoaded(pivotState.pivot);
        }

        if (pivot)
            inside = zone && inZone(zone, pivot->posGet()) && instanceLifeOk(aiModelAt(pivot, 0), pivotState.lifeType);

        // Ours (co-op, docs/after-finishing/coop.md 12.6): the data's player 0 is any player of the session: the
        // host's other players' bodies count too (a streaming zone loads for whoever stands in it)
        if (pivotState.keyObject == 0 && CoopLink::host()) {
            // (and where the first player found in it stands, for an event that takes every player: CoopLink::eventStarted)
            bool noted = inside && pivot;
            std::array<bool, PlayerManager::kSlotCount> playerInside{}, present{};
            playerInside[0] = inside;
            present[0] = pivot != nullptr;
            Gear::Vec3 insideAt = noted ? pivot->posGet() : Gear::Vec3{};
            if (PlayerManager* playerManager = PlayerManager::instance()) {
                for (u32 slot = 1; slot < PlayerManager::kSlotCount; slot++) {
                    Player* other = playerManager->player(slot);
                    if (!other || !other->remote || !other->actor || !other->actor->object) continue;

                    OBJ* body = other->actor->object;
                    if (!pivot) pivot = body;
                    const bool bodyInside =
                        zone && inZone(zone, body->posGet()) && instanceLifeOk(aiModelAt(body, 0), pivotState.lifeType);
                    if (bodyInside && !noted) {
                        noted = true;
                        insideAt = body->posGet();
                    }
                    inside = inside || bodyInside;
                    playerInside[slot] = bodyInside;
                    present[slot] = true;
                }
            }
            if (noted) CoopLink::zoneEnteredAt(insideAt);

            // Ours (co-op, coop.md 12.71, [I]): a sequencer that takes every player (CoopLink::everyPlayerSequencer) is in when
            // every living player is
            if (Sequencer_LD::everyPlayerTesting()) {
                bool everyone = true;
                if (PlayerManager* playerManager = PlayerManager::instance())
                    for (u32 slot = 0; slot < PlayerManager::kSlotCount; slot++) {
                        Player* player = playerManager->player(slot);
                        if (present[slot] && player && player->actor && player->actor->health() > 0.0f)
                            everyone = everyone && playerInside[slot];
                    }
                static bool held = false;
                if (held != (inside && !everyone)) {
                    held = inside && !everyone;
                    Gear::trace(Gear::Channel::Coop, "coop every-player zone held=%d\n", held ? 1 : 0);
                }
                inside = everyone;
            }

            // Ours (co-op, coop.md 12.50, [I]): in a mission step (a sequence that starts or completes a mission
            // objective, Sequencer_LD::missionStepTesting) each player is tested alone and the test passes for any
            // of them, so a guest moves the mission on as the host does: with every body counted as one, "outside"
            // and "left" waited for the last player (a guest left by John Doe held M01's 'Return Saferoom', [14],
            // back for good). Elsewhere "outside" stays "no player inside" (the scripts' inside/outside toggles)
            if (Sequencer_LD::missionStepTesting()) {
                bool any = false;
                for (u32 slot = 0; slot < PlayerManager::kSlotCount; slot++) {
                    if (!present[slot]) continue;
                    const bool was = pivotState.coopInside[slot], now = playerInside[slot];
                    pivotState.coopInside[slot] = now;
                    switch (pivotState.state) {
                        case kStateEntered:
                            any = any || (now && !was);
                            break;
                        case kStateLeft:
                            any = any || (!now && was);
                            break;
                        case kStateInside:
                            any = any || now;
                            break;
                        case kStateOutside:
                            any = any || !now;
                            break;
                        default:
                            any = any || now;
                            break;
                    }
                }
                coopResult = any;
            }
        }
    } else if (pivotState.mode == kModeByType) {
        if (pivotState.keyType == kKeyTypeHumanPuppetFPS)
            pivot = g_ai_EngineInterface->objectGet(kHumanPuppetFPSTemplateKey);
        else if (pivotState.keyType == kKeyTypeBunnyPuppet)
            pivot = g_ai_EngineInterface->objectGet(kBunnyPuppetTemplateKey);
        else if (pivotState.pivot)
            pivot = g_AIFunctionTable->OBJ_IsLoaded(pivotState.pivot);

        if (pivot)
            inside = pivotState.keyType == kKeyTypeSameClass
                         ? zoneHasPivotClass(pivot, zone, pivotState.lifeType)
                         : zoneHasPuppet(pivotState.keyType, zone, pivotState.lifeType, pivotState.includeZombiePlayer);
    }

    if (pivot) {
        pivotState.isEnter = inside && !pivotState.oldValue;
        pivotState.isExit = !inside && pivotState.oldValue;
        pivotState.isOutside = !inside;
        pivotState.isInside = inside;
        pivotState.oldValue = inside;
    }

    bool result = false;
    switch (pivotState.state) {
        case kStateEntered:
            result = pivotState.isEnter;
            break;
        case kStateLeft:
            result = pivotState.isExit;
            break;
        case kStateInside:
            result = pivotState.isInside;
            break;
        case kStateOutside:
            result = pivotState.isOutside;
            break;
        default:
            result = inside;
            break;  // ([I] another state: the zone test's result, uVar4)
    }

    if (coopResult) result = *coopResult;
    if (pivotState.invert) result = !result;

    return result ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
