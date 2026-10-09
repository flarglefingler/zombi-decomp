// sharedLib::TriggerTest's tests on the actors and the view: the enemies' count, a player alive, an
// object on screen (docs/gameplay/flow/scripts.md 2).
#include "rabbids/managers/enemy_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_test.h"

namespace sharedLib {

using namespace rabbids;

namespace test {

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
    // m_debug the box's corners drawn (STR_Display_W: [I] not mirrored)
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    zd_OBJ* o = paramObject(*v, "m_objToCheck");
    const f32 upDown = v->f32Field("m_margeUpDown").value_or(0.0f);
    const f32 rightLeft = v->f32Field("m_margeRightLeft").value_or(0.0f);
    core::Vec3 lo, hi;
    if (g_AIFunctionTable->OBJ_BVView3Dto2DRect(o, 0, &lo, &hi) == 0) return 0;
    if ((lo.x <= rightLeft && hi.x <= rightLeft) || (1.0f - rightLeft <= lo.x && 1.0f - rightLeft <= hi.x)) return 0;
    if ((lo.y <= upDown && hi.y <= upDown) || (1.0f - upDown <= lo.y && 1.0f - upDown <= hi.y)) return 0;
    return 1;
}

}  // namespace test

}  // namespace sharedLib
