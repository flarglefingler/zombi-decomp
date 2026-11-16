// rabbids::EnemyInWave's spawn point and spawn (0x10170E00, 0x10171C00). docs/gameplay/zombies.md 3.4.
#include <bit>

#include "Abi/physics.h"
#include "Rabbids/Zombies/Spawning/ai_spawner_template.h"
#include "Rabbids/Zombies/Horde/enemy_in_wave.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Entity/entity.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

namespace {
constexpr u32 kPointBusy = 0x20000000;  // a spawn point's custom bit that passes it over
}

OBJ* EnemyInWave::pick() {
    // 0x10170E00
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const u32 n = u32(pointCount());
    switch (m_EnemyInWave_Spawn_TypePoint) {
        case 0:
            return m_EnemyInWave_Spawn_HordePoint;
        case 1:
            return m_EnemyInWave_Spawn_IndexPoint < n ? point(m_EnemyInWave_Spawn_IndexPoint)
                                                      : m_EnemyInWave_Spawn_HordePoint;
        case 2:
            break;
        default:
            return nullptr;
    }

    if (n == 0) return m_EnemyInWave_Spawn_HordePoint;

    // (with m_EnemyInWave_Spawn_DEBUG_DisplayPoint each point's custom bits read and its position
    // asked, for the debug display: none here)
    auto busy = [&](OBJ* o) { return (ai.OBJ_CustomBitsGet(o) & kPointBusy) != 0; };

    // The first point without the bit; none: null
    auto firstFree = [&]() -> OBJ* {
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

    switch (m_EnemyInWave_Filter_TypeForRandomSpawnPoint) {
        case 0: {
            const u32 index = u32(ai.MTH_IntRandSeed(0, i64(n)));
            OBJ* o = point(index);
            return busy(o) ? firstFree() : o;
        }
        case 1: {
            const u32 index = filter_.empty() ? u32(randomRange(0, i32(n))) : filtered();
            OBJ* o = point(index);
            return busy(o) ? firstFree() : o;
        }
        case 2:
            // The filter rebuilt first (0x10172780), then one of its indices drawn: none when it is empty
            filterRebuild();
            if (filter_.empty()) return nullptr;
            return point(filtered());
        default:
            return nullptr;
    }
}

bool EnemyInWave::spawn(OBJ* model, OBJ* point, f32 radius, i32 count) {
    // 0x10171C00
    if (!point || !model) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    const core::Vec3 up{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8
    core::Vec3 pos = point->posGet();    // vt+0x18

    for (; count != 0; count--) {
        if (0.0f < radius) {
            // Up to the radius along the point's sight (vt+0x2C), turned about its banking
            // (vt+0x34) by up to a full turn: two steps of the generator (DAT_1035C010), scaled by
            // 1 / 131071 (0x37000040) and 2π / 131071 (0x38491040)
            const f32 scale = radius * std::bit_cast<f32>(0x37000040u);
            const f32 dist = f32(i32(g_zd_Random.step())) * scale;
            const core::Vec3 sight = point->sightGet();
            core::Vec3 off{dist * sight.x, sight.y * dist, sight.z * dist};
            const u32 turn = g_zd_Random.step();
            const core::Vec3 banking = point->bankingGet();

            off = turnAbout(off, f32(i32(turn)) * std::bit_cast<f32>(0x38491040u), banking);  // 0x10301500
            pos = {off.x + pos.x, off.y + pos.y, off.z + pos.z};
        }

        // The ground under it: a ray from half a metre above to half a metre below, the hit 5 cm up
        physics::QueryParams* params = phys.queryParamsNew();  // vt+0xF4
        physics::Ray* ray = phys.rayNew();                     // vt+0xBC
        const core::Vec3 down{-up.x, -up.y, -up.z};
        const core::Vec3 from{up.x * 0.5f + pos.x, up.y * 0.5f + pos.y, up.z * 0.5f + pos.z};

        ray->set(&from, &down);                                   // ray vt+8
        physics::World* world = phys.worldGet(0);              // vt+0x1C
        ray->commit();                                            // ray vt+0x10
        params->commit();                                         // params vt+8
        physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);  // vt+0x84
        phys.queriesRun(0);                                       // vt+0xFC
        if (result && result->countGet() != 0) {
            const core::Vec3 h = result->hitGet(0)->position;    // +0x1C
            pos = {up.x * 0.05f + h.x, up.y * 0.05f + h.y, up.z * 0.05f + h.z};
        }

        if (instanceOf<Entity>(model)) {
            // An entity to spawn: a copy of it asked of the entity manager (0x102A70A0), its ready
            // callback 0x10171710 (the copy listed and counted, placed there, applied): [I] not
            // mirrored, every spawn of the data is a spawner's (docs/deviations.md T87)
        } else if (AI_Spawner_Template* t = instanceOf<AI_Spawner_Template>(model)) {  // 0x100931F0
            OBJ* made = t->spawn();  // 0x1023CF20
            t->hordeSpawnSet();         // +0x154 1, +0x140 0
            Entity* e = made ? instanceOf<Entity>(made) : nullptr;  // 0x1001AF10
            if (e) {
                made->posSet(&pos);       // vt+0x1C
                e->object->posSet(&pos);  // its entity's object's, the same
                m_EnemyInWave_ListSpawned.push_back(ai.OBJ_ObjRefGet(e->object));  // (0x10006150, 0x10024890)
                m_EnemyInWave_Spawn_CurrentCountSpawned++;
            }

            notes_.push_back({e != nullptr, pos});
        } else {
            OBJ* copy = ai.OBJ_DuplicatePosSet(model, &pos);
            ai.OBJ_ControlRenderSet(copy, 1);
            ai.OBJ_ControlApplySet(copy, 1);
        }

        if (result) phys.resultRelease(result);  // vt+0xB8
        phys.queryParamsRelease(params);         // vt+0xF8
        phys.rayRelease(ray);                    // vt+0xC0
    }

    return true;
}

}  // namespace rabbids
