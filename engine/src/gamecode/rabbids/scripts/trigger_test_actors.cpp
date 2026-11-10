// sharedLib::TriggerTest's tests on the actors and the view: the enemies' count, a player alive, an
// object on screen (docs/gameplay/flow/scripts.md 2).
#include <cmath>

#include "rabbids/bunny/ai_spawner_template.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/enemy_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_test.h"

namespace sharedLib {

using namespace rabbids;

namespace test {

i32 zombiSpawnedDead(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1002EB50 -> 0x10034880 {m_objects, m_ratio, m_invert}: the spawners (the first AI instance of each
    // object, a rabbids::AI_Spawner_Template; the walk stops at the first object the world doesn't have)
    // counted, and those whose zombie is dead or gone (0x1023D790: the status 1 or 2, after 0x1023DBF0);
    // true when the dead are at least the count times m_ratio, which m_invert turns over
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    i32 total = 0, dead = 0;
    for (zd_OBJ* o : paramObjects(*v, "m_objects")) {
        if (!o) break;
        zd_MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, 0);
        auto* spawner = m ? dynamic_cast<AI_Spawner_Template*>(g_ai_EngineInterface->zd_ModelGet(m)) : nullptr;
        if (!spawner) continue;
        total++;
        if (spawner->statusIs(1)) dead++;
    }
    bool r = v->boolField("m_invert").value_or(v->i32Field("m_invert").value_or(0) != 0);
    if (f32(total) * v->f32Field("m_ratio").value_or(0.0f) <= f32(dead)) r = !r;
    return r ? 1 : 0;
}

i32 isNearEnough(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1002E460 -> 0x10030E50: compare squared object distance. Without object 2,
    // use the active player's first puppet.
    zd_OBJ* first = nullptr;
    zd_OBJ* second = nullptr;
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
        const zd_Player* gp = pm ? pm->player(0) : nullptr;
        if (gp && gp->actor && gp->actor->puppet()) second = gp->actor->puppet()->object;
    }
    bool near = false;
    if (first && second) {
        const core::Vec3 offset = first->zd_PosGet() - second->zd_PosGet();
        near = core::dot(offset, offset) < distance * distance;
    }
    return near != invert;
}

i32 enemiesNumber(ai::Model*, const reflx::zd_MethodParams* p) {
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
        case 0: return count == number ? 1 : 0;
        case 1: return number < count ? 1 : 0;
        case 2: return count < number ? 1 : 0;
        default: return 0;
    }
}

i32 isOnePlayerAlive(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x10031080: the players' actors (0x102DB610, at most 4) one with health (+0x1B4) above 0
    // (m_Invert isn't read)
    PlayerManager* pm = PlayerManager::instance();
    const zd_Player* gp = pm ? pm->slot(0) : nullptr;
    return gp && gp->actor && 0.0f < gp->actor->health() ? 1 : 0;
}

i32 objIsOnScreen(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x100324B0 {m_objToCheck, m_margeUpDown, m_margeRightLeft, m_debug}: the object's box in viewport
    // 0's view (OBJ_BVView3Dto2DRect) on screen, not within m_margeRightLeft of the left or right edge
    // with both its x (min and max), nor within m_margeUpDown of the top or bottom with both its y; with
    // m_debug the box's corners drawn (STR_Display_W: [I] not mirrored). The SCR stock (0xA423B612)
    // holds the object at +0x28, m_margeUpDown at +0x14, m_margeRightLeft at +0x18 and m_debug at +0
    // (0x100324D4..0x100324F9)
    zd_OBJ* o = nullptr;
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
    core::Vec3 lo, hi;
    if (g_AIFunctionTable->OBJ_BVView3Dto2DRect(o, 0, &lo, &hi) == 0) return 0;
    if ((lo.x <= rightLeft && hi.x <= rightLeft) || (1.0f - rightLeft <= lo.x && 1.0f - rightLeft <= hi.x)) return 0;
    if ((lo.y <= upDown && hi.y <= upDown) || (1.0f - upDown <= lo.y && 1.0f - upDown <= hi.y)) return 0;
    return 1;
}

i32 objectInBlueLightRange(ai::Model*, const reflx::zd_MethodParams* p) {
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
    zd_OBJ* o = stockObject(stock, 0x28);
    const f32 radius = stockFloat(stock, 0x14);
    const f32 distance = stockFloat(stock, 0x18);
    const DRCManager* drc = DRCManager::instance();
    if (!drc || !(drc->events() & 0x1000000u)) return 0;
    core::Vec3 pos;
    g_AIFunctionTable->OBJ_PosGet(o, &pos);
    core::Vec3 screen;
    g_AIFunctionTable->CAM_View3Dto2D(2, &pos, &screen);
    const f32 dx = screen.x - 0.5f, dy = screen.y - 0.5f;
    if (!(std::sqrt(dy * dy + dx * dx) < radius)) return 0;
    PlayerManager* pm = PlayerManager::instance();
    const zd_Player* first = pm ? pm->player(0) : nullptr;
    if (!first) return 0;
    const core::Vec3 at = first->actor && first->actor->object ? first->actor->object->zd_PosGet() : core::Vec3{};
    const f32 ax = pos.x - at.x, ay = pos.y - at.y, az = pos.z - at.z;
    return std::sqrt(ay * ay + ax * ax + az * az) < distance ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
