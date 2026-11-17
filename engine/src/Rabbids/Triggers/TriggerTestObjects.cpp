#include <cmath>
#include <algorithm>
#include <cstring>
#include <vector>

#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Triggers/TriggerTest.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"

// TriggerTestObjects (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   trigger_test_actors.cpp           (no class of its own)
//   trigger_test_objects.cpp          (no class of its own)

// sharedLib::TriggerTest's tests on the actors and the view: the enemies' count, a player alive, an
// object on screen (docs/gameplay/flow/scripts.md 2).
namespace sharedLib {

using namespace Rabbids;

namespace {
constexpr i32 kShootBehaviour = 0x20;  // the behaviour 0x1025DA10 looks for in 0x10030610
}  // namespace

namespace test {

i32 isNearEnough(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E460 -> 0x10030E50: compare squared object distance. Without object 2,
    // use the active player's first puppet.
    OBJ* first = nullptr;
    OBJ* second = nullptr;
    f32 distance = 0.0f;
    bool invert = false;

    if (const auto stock = methodStock(p); !stock.empty()) {
        first = stockObject(stock, 0x28);
        second = stockObject(stock, 0x2C);
        distance = stockFloat(stock, 0x14);
        invert = stockWord(stock, 0) != 0;
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        first = paramObject(*v, "m_obj1");
        second = paramObject(*v, "m_obj2");
        distance = v->f32Field("m_distance").value_or(0);
        invert = v->i32Field("m_invertTest").value_or(0) != 0;
    }

    if (!second) {
        const PlayerManager* pm = PlayerManager::instance();
        const Player* gp = pm ? pm->player(0) : nullptr;
        if (gp && gp->actor && gp->actor->puppet()) second = gp->actor->puppet()->object;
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
    const PlayerManager* pm = PlayerManager::instance();
    const Player* gp = pm ? pm->player(0) : nullptr;
    const HumanPuppet* puppet = gp && gp->actor ? gp->actor->puppet() : nullptr;

    return puppet && puppet->inDeepWater() ? 1 : 0;
}

i32 enemiesNumber(ai::Model*, const reflx::MethodParams* p) {
    // 0x100308F0 {m_Comparison +0, m_Number +4, m_EnemyType +8} (0x6DF44BED): the enemy manager's count
    // of the type (+0x194 + type × 4, the AI manager's +0x54) against m_Number: 0 equal, 1 above, 2
    // below; another comparison false. [I] Without the manager the DLL reads through a null pointer:
    // false
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const i32 comparison = v->i32Field("m_Comparison").value_or(0);
    const i32 number = v->i32Field("m_Number").value_or(0);
    const i32 type = v->i32Field("m_EnemyType").value_or(0);
    const EnemyManager* em = EnemyManager::instance();

    if (!em) return 0;
    const i32 count = em->typeCount(type);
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
    PlayerManager* pm = PlayerManager::instance();
    const Player* gp = pm ? pm->slot(0) : nullptr;

    return gp && gp->actor && 0.0f < gp->actor->health() ? 1 : 0;
}

i32 playerHealthRatio(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E940 -> 0x100338F0 {m_PlayerId +0, m_HealthRatio +4}: the SCR stock's words 0 and 1, else the
    // trigger's struct (0x1002D9B0); 0 without parameters. The game player of slot m_PlayerId
    // (0x102DBCF0: below 4 and active, else the DLL reads +0x44 of a null pointer: [I] false here) with
    // an actor (+0x44): its health over its maximum (0x10255200(0), 0x10255240(0)) in percent, at most
    // m_HealthRatio (a float compare, <=). The Mission 10 and 17 death sequences test 0.
    u32 id = 0;
    i32 ratio = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        id = stockWord(stock, 0);
        ratio = i32(stockWord(stock, 4));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        id = u32(v->i32Field("m_PlayerId").value_or(0));
        ratio = v->i32Field("m_HealthRatio").value_or(0);
    }

    PlayerManager* pm = PlayerManager::instance();
    const Player* player = pm ? pm->player(id) : nullptr;
    if (!player || !player->actor) return 0;
    const f32 percent = player->actor->healthOf(false) / player->actor->maxHealth() * 100.0f;

    return percent <= f32(ratio) ? 1 : 0;
}

i32 isFlashLightDisplayed(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E3D0 -> 0x10030D40 {m_invertTest} (class 0x6CE42085, the trigger's struct only: 0 without
    // parameters): the first active player's actor (0x102DB610) torch on (+0x950, m_displayFlashLight),
    // false without one; m_invertTest returns the opposite (so, without an actor, true).
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const bool invert = v->i32Field("m_invertTest").value_or(v->boolField("m_invertTest").value_or(false) ? 1 : 0) != 0;
    bool displayed = false;
    PlayerManager* pm = PlayerManager::instance();

    for (u32 slot = 0; pm && slot < 4; ++slot) {
        const Player* player = pm->player(slot);
        if (player && player->state == 0 && player->actor) {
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
    PlayerManager* pm = PlayerManager::instance();
    for (u32 slot = 0; pm && slot < 4; ++slot) {
        const Player* player = pm->player(slot);
        if (player && player->state == 0 && player->actor && player->actor->isRunning(kShootBehaviour)) return 1;
    }

    return 0;
}

i32 checkInputs(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E040 -> 0x10030400 {m_ToTests}: the SCR stock's first five words, else the trigger's list of
    // actions. True when every action is held on player 0's controller (+0x34 of its game player, the
    // pad's slot +4 not -1 [I: a created player always has one, T24], the game flow's inputs not locked,
    // 0x10288D60, the action enabled in the controller's current set, 0x1000A7B0, and its binding's held
    // test, vt+0x1C); the answer starts true, so no active player, no controller or an empty list is
    // true, and the first action not held ends the test.
    std::vector<u32> actions;
    if (const auto stock = methodStock(p); !stock.empty()) {
        for (size_t word = 0; word < 5; ++word) actions.push_back(stockWord(stock, word * 4));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        for (size_t i = 0, n = v->arraySize("m_ToTests"); i < n; ++i)
            actions.push_back(v->keyElement("m_ToTests", i).value_or(0));
    }

    PlayerManager* pm = PlayerManager::instance();
    if (!pm || !pm->slotActive(0) || !pm->player(0)) return 1;
    for (const u32 id : actions) {
        const bool held = id < action::kCount ? pm->held(id) : pm->menuHeld(id);
        if (!held) return 0;
    }

    return 1;
}

i32 objIsOnScreen(ai::Model*, const reflx::MethodParams* p) {
    // 0x100324B0 {m_objToCheck, m_margeUpDown, m_margeRightLeft, m_debug}: the object's box in viewport
    // 0's view (OBJ_BVView3Dto2DRect) on screen, not within m_margeRightLeft of the left or right edge
    // with both its x (min and max), nor within m_margeUpDown of the top or bottom with both its y; with
    // m_debug the box's corners drawn (STR_Display_W: [I] not mirrored). The SCR stock (0xA423B612)
    // holds the object at +0x28, m_margeUpDown at +0x14, m_margeRightLeft at +0x18 and m_debug at +0
    // (0x100324D4..0x100324F9)
    OBJ* o = nullptr;
    f32 upDown = 0.0f, rightLeft = 0.0f;
    if (const auto stock = methodStock(p); !stock.empty()) {
        o = stockObject(stock, 0x28);
        upDown = stockFloat(stock, 0x14);
        rightLeft = stockFloat(stock, 0x18);
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        o = paramObject(*v, "m_objToCheck");
        upDown = v->f32Field("m_margeUpDown").value_or(0.0f);
        rightLeft = v->f32Field("m_margeRightLeft").value_or(0.0f);
    }

    Gear::Vec3 lo, hi;
    if (g_AIFunctionTable->OBJ_BVView3Dto2DRect(o, 0, &lo, &hi) == 0) return 0;
    if ((lo.x <= rightLeft && hi.x <= rightLeft) || (1.0f - rightLeft <= lo.x && 1.0f - rightLeft <= hi.x)) return 0;
    if ((lo.y <= upDown && hi.y <= upDown) || (1.0f - upDown <= lo.y && 1.0f - upDown <= hi.y)) return 0;

    return 1;
}

i32 objectInBlueLightRange(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E760 -> 0x100328E0. The SCR stock holds the object at +0x28, the screen radius at +0x14
    // and the distance at +0x18 (0x10032900..0x1003291C). True while the scanner shows (the DRC
    // manager's +0x6E0 0x1000000, its +0x6E3 bit 0) when the object's position (OBJ_PosGet) projects
    // on view 2 (CAM_View3Dto2D(2, 0)) within the radius of the screen's centre, (x − 0.5)² +
    // (y − 0.5)² under it squared, and the first player's slot is active (0x102DBCF0(0)) with its
    // game player (+0x10C8) whose position (0x1019A150: its actor's object's, else the origin) is
    // nearer than the distance (SQRTPS then COMISS, so a NaN fails). The call's CAM_ViewSightGet(2, 0) result isn't
    // read. [I] The Trigger path (0x1002D730) copies only the object; its radius and distance stay
    // whatever the stack held. The data's triggers never name this method, so it returns 0 here.
    const auto stock = methodStock(p);
    if (stock.empty()) return 0;
    OBJ* o = stockObject(stock, 0x28);
    const f32 radius = stockFloat(stock, 0x14);
    const f32 distance = stockFloat(stock, 0x18);
    const DRCManager* drc = DRCManager::instance();

    if (!drc || !(drc->events() & 0x1000000u)) return 0;
    Gear::Vec3 pos;
    g_AIFunctionTable->OBJ_PosGet(o, &pos);
    Gear::Vec3 screen;
    g_AIFunctionTable->CAM_View3Dto2D(2, &pos, &screen);
    const f32 dx = screen.x - 0.5f, dy = screen.y - 0.5f;
    if (!(std::sqrt(dy * dy + dx * dx) < radius)) return 0;
    PlayerManager* pm = PlayerManager::instance();
    const Player* first = pm ? pm->player(0) : nullptr;
    if (!first) return 0;
    const Gear::Vec3 at = first->actor && first->actor->object ? first->actor->object->posGet() : Gear::Vec3{};
    const f32 ax = pos.x - at.x, ay = pos.y - at.y, az = pos.z - at.z;

    return std::sqrt(ay * ay + ax * ax + az * az) < distance ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib

// sharedLib::TriggerTest's methods on objects (docs/gameplay/flow/scripts.md 2): always, the timer,
// custom bits, apply and render, an actor in a zone. Each body reads its parameters' struct from the
// trigger (the struct path, param[2] 0xA423B612, isn't taken: the view is always the trigger's);
// without parameters it returns 0.
namespace sharedLib {

using namespace Rabbids;

namespace test {

i32 alwaysTrue(ai::Model*, const reflx::MethodParams*) { return 1; }   // 0x101CB1F0 (m_Invert isn't read)
i32 alwaysFalse(ai::Model*, const reflx::MethodParams*) { return 0; }  // 0x1005D250

namespace {
// Test_Timer's decoded struct, kept in the trigger (+0x78) with what the test writes back
struct TimerState {
    i32 loop = 0, loopNumbers = 0;
    bool invert = false;
    f32 timer = 0, randomMin = 0, randomMax = 0, current = 0, toReach = 0;
    bool reinit = false;
    i32 loopCurrent = 0, loopMax = 0;
};
}  // namespace

i32 timer(ai::Model*, const reflx::MethodParams* p) {
    // 0x10034540 {m_timer, m_randomMin, m_randomMax, m_timerCurrent, m_timerToReach, m_reinit, m_loop,
    // m_loopCurrent, m_loopMax, m_loopNumbers, m_invert, m_debug...}: decoded once, its state written
    // back into the trigger after each test (+0x78)
    const reflx::View* v = methodParams(p);
    const ai::Trigger* t = ai::Trigger::from(p);
    if (!v || !t) return 0;
    TimerState& s = t->state<TimerState>([v] {
        TimerState s;
        s.loop = v->i32Field("m_loop").value_or(0);
        s.loopNumbers = v->i32Field("m_loopNumbers").value_or(0);
        s.invert = v->boolField("m_invert").value_or(false);
        s.timer = v->f32Field("m_timer").value_or(0.0f);
        s.randomMin = v->f32Field("m_randomMin").value_or(0.0f);
        s.randomMax = v->f32Field("m_randomMax").value_or(0.0f);
        s.current = v->f32Field("m_timerCurrent").value_or(0.0f);
        s.toReach = v->f32Field("m_timerToReach").value_or(0.0f);
        s.reinit = v->boolField("m_reinit").value_or(false);
        s.loopCurrent = v->i32Field("m_loopCurrent").value_or(0);
        s.loopMax = v->i32Field("m_loopMax").value_or(0);

        return s;
    });

    bool result = false;

    // The loops' count: 0 once, 1 twice (and again: the count back to 0 each time), 2 m_loopNumbers
    if (s.loop == 0)
        s.loopMax = 1;
    else if (s.loop == 1)
        s.loopMax = 2;
    else if (s.loop == 2)
        s.loopMax = s.loopNumbers;
    if (s.reinit) {
        // The time to reach: m_timer, plus MTH_FloatRand(min, max) when either isn't 0 (swapped when reversed)
        if (s.randomMax < s.randomMin) std::swap(s.randomMin, s.randomMax);
        s.toReach = s.timer;
        if (1e-07f < std::fabs(s.randomMin) || 1e-07f < std::fabs(s.randomMax))
            s.toReach = g_AIFunctionTable->MTH_FloatRand(s.randomMin, s.randomMax) + s.toReach;
        s.current = 0.0f;
        s.reinit = false;
    }

    bool done = true;
    if (s.loopCurrent < s.loopMax) {
        s.current = g_AIFunctionTable->TIME_GetDT() + s.current;
        if (s.toReach <= s.current) {
            result = true;
            s.reinit = true;
            s.loopCurrent++;
            if (s.loop == 1) s.loopCurrent = 0;
            if (s.loop == 1 || s.loop == 2) s.current = 0.0f;
        }

        // (m_debug: the time on screen, DAT_10397C88 vt+0x18, not mirrored)
        if (s.loopCurrent < s.loopMax) done = false;
    }

    if (done) result = true;
    if (s.invert) result = !result;
    return result ? 1 : 0;
}

i32 snfActivatorInArea(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002EA30 -> 0x10033C10. Test the additional fields, then the primary one.
    std::vector<OBJ*> fields;
    std::vector<i32> areas;
    u32 layer = 0;

    if (const auto stock = methodStock(p); !stock.empty()) {
        layer = stockWord(stock, 0);
        for (size_t i = 0; i < 4; ++i) {
            fields.push_back(stockObject(stock, 0x2C + i * 4));
            areas.push_back(i32(stockWord(stock, 4 + i * 4)));
        }

        fields.push_back(stockObject(stock, 0x28));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        layer = v->u32Field("m_colID").value_or(0);
        fields = paramObjects(*v, "m_additionalSNF");
        fields.push_back(paramObject(*v, "m_toSNF"));
        for (size_t i = 0; i < v->arraySize("m_area"); ++i) {
            if (const auto area = v->keyElement("m_area", i)) areas.push_back(i32(*area));
        }
    }

    for (OBJ* field : fields) {
        if (!field) continue;
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(field, 0x17, 0);
        if (!m) continue;
        i32 area = g_snf_Interface->areaCurrentGet(m, layer);
        if (area == -1) {
            i32 sides[4];
            if (g_snf_Interface->bindCurrentGet(m, layer) == -1 || !g_snf_Interface->bindAreasGet(m, layer, sides))
                continue;
            area = sides[g_snf_Interface->progressionGet(m, layer) > 0.5f];
        }

        if (std::find(areas.begin(), areas.end(), area) != areas.end()) return 1;
    }

    return 0;
}

i32 objCustomBits(ai::Model*, const reflx::MethodParams* p) {
    // 0x10032030 {m_object, m_bitsSum, m_invert}: the object has every bit of m_bitsSum (OBJ_CustomBitsGet)
    // and not m_invert, or not and m_invert; false without the object. The SCR stock holds the object
    // at +0x28, m_bitsSum at +0 and m_invert at +4 (0x10032060..0x10032078)
    if (const auto stock = methodStock(p); !stock.empty()) {
        OBJ* o = stockObject(stock, 0x28);
        if (!o) return 0;
        const u32 sum = stockWord(stock, 0);
        const bool invert = stockWord(stock, 4) != 0;
        const u32 bits = u32(g_AIFunctionTable->OBJ_CustomBitsGet(o));

        return ((bits & sum) == sum) ? !invert : invert;
    }

    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    OBJ* o = paramObject(*v, "m_object");
    if (!o) return 0;
    const u32 sum = u32(v->i32Field("m_bitsSum").value_or(0));
    const bool invert = v->i32Field("m_invert").value_or(0) != 0;
    const u32 bits = u32(g_AIFunctionTable->OBJ_CustomBitsGet(o));

    return ((bits & sum) == sum) ? !invert : invert;
}

i32 objMultipleCustomBits(ai::Model*, const reflx::MethodParams* p) {
    // 0x100320F0 {m_objects, m_bitsSum, m_operator, m_invert}: m_operator 1 every object the world has,
    // else any (the result the last one tested left: false with none), with every bit of m_bitsSum;
    // m_invert inverts
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const u32 sum = u32(v->i32Field("m_bitsSum").value_or(0));
    const i32 op = v->i32Field("m_operator").value_or(0);
    bool r = false;

    for (OBJ* o : paramObjects(*v, "m_objects")) {
        if (!o) continue;
        const bool has = (u32(g_AIFunctionTable->OBJ_CustomBitsGet(o)) & sum) == sum;
        if (op == 1) {
            r = has;
            if (!has) break;
        } else {
            r = has;
            if (has) break;
        }
    }

    if (v->i32Field("m_invert").value_or(0) != 0) r = !r;
    return r ? 1 : 0;
}

namespace {
// 0x10031830 / 0x10031C30 {m_objects, m_type, m_invertResult}: m_type 0 every object (counted until one
// the world doesn't have or that doesn't apply: true when all of them were), else any (one the world
// has that applies); m_invertResult inverts
i32 multiGao(const reflx::MethodParams* p, i64 (*test)(OBJ*)) {
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const std::vector<OBJ*> objects = paramObjects(*v, "m_objects");
    bool r = false;

    // (m_type and m_invertResult are bools: the decoded struct's bytes, 0x10031AA2)
    if (!v->boolField("m_type").value_or(false)) {
        size_t i = 0;
        while (i < objects.size() && objects[i] && test(objects[i]) != 0) i++;
        r = i == objects.size();
    } else {
        for (OBJ* o : objects)
            if (o && test(o) != 0) {
                r = true;
                break;
            }
    }

    if (v->boolField("m_invertResult").value_or(false)) r = !r;
    return r ? 1 : 0;
}
}  // namespace

i32 multiGaoApply(ai::Model*, const reflx::MethodParams* p) {
    return multiGao(p, [](OBJ* o) { return g_AIFunctionTable->OBJ_IsApply(o); });  // 0x10031830
}

i32 multiGaoRender(ai::Model*, const reflx::MethodParams* p) {
    return multiGao(p, [](OBJ* o) { return g_AIFunctionTable->OBJ_IsRender(o); });  // 0x10031C30
}

namespace {
// Test_PivotInBV's decoded struct (PivotInBVParam), kept in the trigger (+0x78): its last state
struct PivotInBV {
    i32 mode = 0, keyObject = 0, keyType = 0, lifeType = 0, state = 0;
    u32 bv = 0, pivot = 0;
    bool invert = false, oldValue = false, isExit = false, isEnter = false, isInside = false, isOutside = false;
    bool includeZombiePlayer = false;
};

// 0x10033AC0: one of the zone object's first five ZDE modifiers (OBJ_MDFGet 0x13) applies (MDF_IsApply)
// and holds the point (ZDE_OverlapBvPos)
bool inZone(OBJ* bv, Gear::Vec3 at) {
    for (i64 i = 0; i < 5; i++) {
        MDF* z = g_AIFunctionTable->OBJ_MDFGet(bv, 0x13, i);
        if (z && g_AIFunctionTable->MDF_IsApply(z) != 0 && g_AIFunctionTable->ZDE_OverlapBvPos(z, &at) != 0)
            return true;
    }

    return false;
}

// 0x10031540 on an AI instance: the life type 0, or the instance not a rabbids::Puppet (0x83535F61)
// with an actor (+0xBC, vt+0xAC), or its actor's health (+0x1B4) above 0 for 2, at most 0 for 1
bool instanceLifeOk(ai::Model* instance, i32 lifeType) {
    if (lifeType == 0) return true;
    const auto* puppet = dynamic_cast<const Puppet*>(instance);
    const Entity* e = puppet ? puppet->entity() : nullptr;
    const Actor* a = e ? dynamic_cast<const Actor*>(const_cast<Entity*>(e)->actorGet()) : nullptr;

    if (!a) return true;
    return (0.0f < a->health()) == (lifeType == 2);
}

// The objects whose positions the zone object's first ZDE modifier (OBJ_MDFGet 0x13) holds, at most 30
// (ZDE_OverlapSnPBvPosGetAllObj); none without one
std::vector<OBJ*> zoneObjects(OBJ* bv) {
    MDF* z = bv ? g_AIFunctionTable->OBJ_MDFGet(bv, 0x13, 0) : nullptr;
    if (!z) return {};
    OBJ* found[30] = {};
    const i64 n = g_AIFunctionTable->ZDE_OverlapSnPBvPosGetAllObj(z, found, 30);

    return std::vector<OBJ*>(found, found + (n < 0 ? 0 : n));
}

// An object's AI instances of rank 0 and 1 (OBJ_MDFGet 0x45, ai::EngineInterface vt+0x2C)
ai::Model* aiAt(OBJ* o, i64 rank) {
    MDF* m = o ? g_AIFunctionTable->OBJ_MDFGet(o, 0x45, rank) : nullptr;
    return m ? g_ai_EngineInterface->modelGet(m) : nullptr;
}

const char* classOf(ai::Model* m) { return m ? g_ai_EngineInterface->modelClassNameGet(m->modifier) : nullptr; }
bool sameClass(ai::Model* a, const char* name) { return a && name && classOf(a) && std::strcmp(classOf(a), name) == 0; }

// 0x10031250 (mode 1, key type 2): an object in the zone whose rank-0 or rank-1 AI instance is of the
// class of the pivot's rank-0 or rank-1 instance (vt+0x20), with the life type
bool zoneHasPivotClass(OBJ* pivot, OBJ* bv, i32 lifeType) {
    const std::vector<OBJ*> found = zoneObjects(bv);
    const char* c0 = classOf(aiAt(pivot, 0));
    const char* c1 = classOf(aiAt(pivot, 1));
    bool r = false;

    for (OBJ* o : found) {
        if (r) return r;
        if (ai::Model* m = aiAt(o, 0)) r = (sameClass(m, c0) || sameClass(m, c1)) && instanceLifeOk(m, lifeType);
        if (ai::Model* m = aiAt(o, 1)) r = r | ((sameClass(m, c0) || sameClass(m, c1)) && instanceLifeOk(m, lifeType));
    }

    return r;
}

// 0x10031440 (mode 1, key types 0 and 1): an object in the zone with, for 0, a rabbids::HumanPuppetFPS
// (0x1002DD80) with the life type; for 1, a rabbids::BunnyPuppet (0x1002DCE0) with the life type, a
// player's zombie (its actor's +0xE7A, BunnyActor::playerZombie: a former survivor's) only with
// m_IncludeZombiePlayer
bool zoneHasPuppet(i32 keyType, OBJ* bv, i32 lifeType, bool includeZombiePlayer) {
    bool r = false;
    for (OBJ* o : zoneObjects(bv)) {
        if (r) return r;
        if (!o) continue;
        if (keyType == 0) {
            HumanPuppetFPS* p = instanceOf<HumanPuppetFPS>(o);
            r = p && instanceLifeOk(p, lifeType);
        } else if (keyType == 1) {
            BunnyPuppet* p = instanceOf<BunnyPuppet>(o);
            if (!p) {
                r = false;
                continue;
            }

            if (includeZombiePlayer) {
                r = instanceLifeOk(p, lifeType);
            } else {
                // (the actor's +0xE7A read unchecked)
                const BunnyActor* actor = dynamic_cast<const BunnyActor*>(p->entity());
                if (!(actor && actor->playerZombie())) r = instanceLifeOk(p, lifeType);
            }
        }
    }

    return r;
}
}  // namespace

i32 actorPivotInBV(ai::Model*, const reflx::MethodParams* p) {
    // Test_ActorPivotInBV (0x1002DEC0 -> 0x1002FFC0), not Test_PivotInBV's state machine
    // (0x10033600). The SCR stock holds the zone at +0x28 and the inversion at +0 (0x1002FFE2..
    // 0x1002FFF2). The active players' actors (0x102DB610: a slot's game player in state 0 with an
    // actor, at most 4), each one's puppet of kind 0 (+0xBC, vt+0x94(0)) and that puppet's object's
    // position in one of the zone's ZDE modifiers (0x10033AC0): the first found decides, inverted
    // with the flag; without one, false inverted. [I] The Trigger path (0x1002CE60: the zone and an
    // inversion byte) is never named by the data's triggers; its field names aren't traced, so it
    // returns 0 here.
    const auto stock = methodStock(p);
    if (stock.empty()) return 0;
    OBJ* zone = stockObject(stock, 0x28);
    const bool invert = stockWord(stock, 0) != 0;
    bool inside = false;

    if (PlayerManager* players = PlayerManager::instance())
        for (u32 slot = 0; slot < 4 && !inside; ++slot)
            if (Player* player = players->player(slot); player && player->state == 0 && player->actor)
                if (Puppet* puppet = player->actor->puppet() ? player->actor->puppet()->puppetOfKind(0) : nullptr;
                    puppet && puppet->object && zone) {
                    const Gear::Vec3 pos = puppet->object->posGet();
                    inside = inZone(zone, pos);
                }

    return invert ? !inside : inside;
}

i32 pivotInBV(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x10033600 {m_Mode, m_KeyObject, m_KeyType, m_pivot, m_bv, m_state, m_InvertResult, m_debug, m_oldValue,
    // m_IsExit, m_IsEnter, m_IsInside, m_IsOutside, m_LifeType, m_IncludeZombiePlayer}: the zone test
    // (0x1002FCC0) then m_state's flag (0 entered, 1 left, 2 inside, 3 outside), inverted with
    // m_InvertResult; the decoded struct (its last state, m_oldValue) kept in the trigger (+0x78)
    const reflx::View* v = methodParams(p);
    const ai::Trigger* t = ai::Trigger::from(p);
    if (!v || !t) return 0;
    PivotInBV& s = t->state<PivotInBV>([v] {
        PivotInBV s;
        s.mode = v->i32Field("m_Mode").value_or(0);
        s.keyObject = v->i32Field("m_KeyObject").value_or(0);
        s.keyType = v->i32Field("m_KeyType").value_or(0);
        s.lifeType = v->i32Field("m_LifeType").value_or(0);
        s.state = v->i32Field("m_state").value_or(0);
        s.bv = v->keyField("m_bv").value_or(0);
        s.invert = v->boolField("m_InvertResult").value_or(false);
        s.oldValue = v->boolField("m_oldValue").value_or(false);
        s.isExit = v->boolField("m_IsExit").value_or(false);
        s.isEnter = v->boolField("m_IsEnter").value_or(false);
        s.isInside = v->boolField("m_IsInside").value_or(false);
        s.isOutside = v->boolField("m_IsOutside").value_or(false);
        s.pivot = v->keyField("m_pivot").value_or(0);
        s.includeZombiePlayer = v->boolField("m_IncludeZombiePlayer").value_or(false);

        return s;
    });

    // The zone: m_bv, else the instance's own object (+0x1C: a loading object's zone)
    OBJ* bv = s.bv ? g_AIFunctionTable->OBJ_IsLoaded(s.bv) : nullptr;
    if (!bv && instance) bv = instance->object;

    // 0x1002FCC0 selects the player puppet for keys 0 and 1 in mode 0,
    // or the puppet templates for key types 0 and 1 in mode 1.
    // Other keys keep the reflected pivot. With no pivot it leaves the
    // state bytes alone. 0x10033600 still tests and inverts those bytes.
    OBJ* pivot = nullptr;
    bool inside = false;
    if (s.mode == 0) {
        if (s.keyObject == 0 || s.keyObject == 1) {
            if (PlayerManager* pm = PlayerManager::instance())
                if (Player* pl = pm->player(s.keyObject); pl && pl->actor)
                    if (HumanPuppet* puppet = pl->actor->puppet()) pivot = puppet->object;
        } else if (s.pivot) {
            pivot = g_AIFunctionTable->OBJ_IsLoaded(s.pivot);
        }

        if (pivot) inside = bv && inZone(bv, pivot->posGet()) && instanceLifeOk(aiAt(pivot, 0), s.lifeType);
    } else if (s.mode == 1) {
        if (s.keyType == 0)
            pivot = g_ai_EngineInterface->objectGet(0xA8D00496u);
        else if (s.keyType == 1)
            pivot = g_ai_EngineInterface->objectGet(0x8AD01CA0u);
        else if (s.pivot)
            pivot = g_AIFunctionTable->OBJ_IsLoaded(s.pivot);
        if (pivot)
            inside = s.keyType == 2 ? zoneHasPivotClass(pivot, bv, s.lifeType)
                                    : zoneHasPuppet(s.keyType, bv, s.lifeType, s.includeZombiePlayer);
    }

    if (pivot) {
        s.isEnter = inside && !s.oldValue;
        s.isExit = !inside && s.oldValue;
        s.isOutside = !inside;
        s.isInside = inside;
        s.oldValue = inside;
    }

    bool r = false;
    switch (s.state) {
        case 0:
            r = s.isEnter;
            break;
        case 1:
            r = s.isExit;
            break;
        case 2:
            r = s.isInside;
            break;
        case 3:
            r = s.isOutside;
            break;
        default:
            r = inside;
            break;  // ([I] another state: the zone test's result, uVar4)
    }

    if (s.invert) r = !r;
    return r ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
