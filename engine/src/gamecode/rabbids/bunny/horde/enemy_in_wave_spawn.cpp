// rabbids::EnemyInWave's spawn point and spawn (0x10170E00, 0x10171C00). docs/gameplay/zombies.md 3.4.
#include <bit>

#include "abi/physics.h"
#include "rabbids/bunny/ai_spawner_template.h"
#include "rabbids/bunny/horde/enemy_in_wave.h"
#include "rabbids/class_registration.h"
#include "rabbids/entity/entity.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/random.h"

namespace rabbids {

namespace {
constexpr u32 kPointBusy = 0x20000000;  // a spawn point's custom bit that passes it over
}

zd_OBJ* EnemyInWave::pick() {
    // 0x10170E00
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const u32 n = u32(points_.size());
    switch (typePoint_) {
        case 0: return hordePoint_;
        case 1: return indexPoint_ < n ? point(indexPoint_) : hordePoint_;
        case 2: break;
        default: return nullptr;
    }
    if (n == 0) return hordePoint_;
    // (with m_EnemyInWave_Spawn_DEBUG_DisplayPoint each point's custom bits read and its position
    // asked, for the debug display: none here)
    auto busy = [&](zd_OBJ* o) { return (ai.OBJ_CustomBitsGet(o) & kPointBusy) != 0; };
    // The first point without the bit; none: null
    auto firstFree = [&]() -> zd_OBJ* {
        for (u32 i = 0; i < n; i++)
            if (!busy(point(i))) return point(i);
        return nullptr;
    };
    // A filter's index drawn by the seeded generator; [I] the DLL turns an index past the count
    // into −1 but keeps one equal to it, and reads either outside the list (known-bugs #111): null
    auto filtered = [&]() -> u32 {
        const u32 r = u32(ai.MTH_IntRandSeed(0, i64(filter_.size())));
        u32 index = filter_[r];
        if (n < index) index = 0xFFFFFFFFu;
        return index;
    };
    switch (filterType_) {
        case 0: {
            const u32 index = u32(ai.MTH_IntRandSeed(0, i64(n)));
            zd_OBJ* o = point(index);
            return busy(o) ? firstFree() : o;
        }
        case 1: {
            const u32 index = filter_.empty() ? u32(zd_RandomRange(0, i32(n))) : filtered();
            zd_OBJ* o = point(index);
            return busy(o) ? firstFree() : o;
        }
        case 2:
            // (0x10172780: the filter rebuilt from the points between the radii in the player's
            // view, by its camera and two rays a point: [I] not mirrored, no horde of the opening
            // has a filter 2, docs/deviations.md T87; the filter stays empty: none)
            if (filter_.empty()) return nullptr;
            return point(filtered());
        default: return nullptr;
    }
}

bool EnemyInWave::spawn(zd_OBJ* model, zd_OBJ* point, f32 radius, i32 count) {
    // 0x10171C00
    if (!point || !model) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    const core::Vec3 up{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8
    core::Vec3 pos = point->zd_PosGet();    // vt+0x18
    for (; count != 0; count--) {
        if (0.0f < radius) {
            // Up to the radius along the point's sight (vt+0x2C), turned about its banking
            // (vt+0x34) by up to a full turn: two steps of the generator (DAT_1035C010), scaled by
            // 1 / 131071 (0x37000040) and 2π / 131071 (0x38491040)
            const f32 scale = radius * std::bit_cast<f32>(0x37000040u);
            const f32 dist = f32(i32(g_zd_Random.step())) * scale;
            const core::Vec3 sight = point->zd_SightGet();
            core::Vec3 off{dist * sight.x, sight.y * dist, sight.z * dist};
            const u32 turn = g_zd_Random.step();
            const core::Vec3 banking = point->zd_BankingGet();
            off = turnAbout(off, f32(i32(turn)) * std::bit_cast<f32>(0x38491040u), banking);  // 0x10301500
            pos = {off.x + pos.x, off.y + pos.y, off.z + pos.z};
        }
        // The ground under it: a ray from half a metre above to half a metre below, the hit 5 cm up
        physics::zd_QueryParams* params = phys.zd_QueryParamsNew();  // vt+0xF4
        physics::zd_Ray* ray = phys.zd_RayNew();                     // vt+0xBC
        const core::Vec3 down{-up.x, -up.y, -up.z};
        const core::Vec3 from{up.x * 0.5f + pos.x, up.y * 0.5f + pos.y, up.z * 0.5f + pos.z};
        ray->zd_Set(&from, &down);                                   // ray vt+8
        physics::zd_World* world = phys.zd_WorldGet(0);              // vt+0x1C
        ray->zd_Commit();                                            // ray vt+0x10
        params->zd_Commit();                                         // params vt+8
        physics::zd_Result* result = phys.zd_CastRayWorld(0, world, ray, 1, params);  // vt+0x84
        phys.zd_QueriesRun(0);                                       // vt+0xFC
        if (result && result->zd_CountGet() != 0) {
            const core::Vec3 h = result->zd_HitGet(0)->position;    // +0x1C
            pos = {up.x * 0.05f + h.x, up.y * 0.05f + h.y, up.z * 0.05f + h.z};
        }
        if (instanceOf<Entity>(model)) {
            // An entity to spawn: a copy of it asked of the entity manager (0x102A70A0), its ready
            // callback 0x10171710 (the copy listed and counted, placed there, applied): [I] not
            // mirrored, every spawn of the data is a spawner's (docs/deviations.md T87)
        } else if (AI_Spawner_Template* t = instanceOf<AI_Spawner_Template>(model)) {  // 0x100931F0
            zd_OBJ* made = t->spawn();  // 0x1023CF20
            t->hordeSpawnSet();         // +0x154 1, +0x140 0
            Entity* e = made ? instanceOf<Entity>(made) : nullptr;  // 0x1001AF10
            if (e) {
                made->zd_PosSet(&pos);       // vt+0x1C
                e->object->zd_PosSet(&pos);  // its entity's object's, the same
                list_.push_back(ai.OBJ_ObjRefGet(e->object));  // (0x10006150, 0x10024890)
                spawned_++;
            }
            zd_notes_.push_back({e != nullptr, pos});
        } else {
            zd_OBJ* copy = ai.OBJ_DuplicatePosSet(model, &pos);
            ai.OBJ_ControlRenderSet(copy, 1);
            ai.OBJ_ControlApplySet(copy, 1);
        }
        if (result) phys.zd_ResultRelease(result);  // vt+0xB8
        phys.zd_QueryParamsRelease(params);         // vt+0xF8
        phys.zd_RayRelease(ray);                    // vt+0xC0
    }
    return true;
}

}  // namespace rabbids
