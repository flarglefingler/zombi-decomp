// sharedLib::TriggerTest's test on a group of spawners: how many of their zombies are dead
// (docs/gameplay/flow/scripts.md 2). The revisit sequencers of Missions 8 and 13 and the beach and
// labyrinth clears of Mission 10 wait on it.

#include <vector>

#include "Rabbids/Zombies/Spawning/ai_spawner_template.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Triggers/trigger_test.h"

namespace sharedLib {

using namespace rabbids;

namespace test {

namespace {
// The SCR stock's object slots (0x1003040F.. the four words at +0x28, +0x2C, +0x30, +0x34)
constexpr size_t kStockObjects[4] = {0x28, 0x2C, 0x30, 0x34};
constexpr size_t kStockRatio = 0x14;

// OBJ_MDFGet(object, 0x45, 0) and ai::EngineInterface vt+0x2C: the object's first AI instance, a spawner
// or none ([I] the DLL's class test, vt+0x20(0x1AB0B55D) and the registrator's vt+0x2C, is C++'s here)
AI_Spawner_Template* spawnerOf(OBJ* object) {
    MDF* m = g_AIFunctionTable->OBJ_MDFGet(object, 0x45, 0);
    return m ? dynamic_cast<AI_Spawner_Template*>(g_ai_EngineInterface->modelGet(m)) : nullptr;
}
}  // namespace

i32 zombiSpawnedDead(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002EB50 -> 0x10034880 {m_objects, m_ratio, m_invert}: the SCR stock's four object words, ratio
    // float (+0x14) and invert word (+0); else the trigger's struct (0x1002DC10). Each listed object in
    // order, ending the walk at the first one that is null or not loaded (the references' test); its
    // first AI instance, when it is a spawner, counts as spawned, and as dead when the spawner's status
    // (0x1023D790: 0x1023DBF0 first, then status 1 or 2) says its zombie is dead or gone. True when
    // spawned × m_ratio <= dead (so none at all is true), the opposite with m_invert.
    std::vector<OBJ*> objects;
    f32 ratio = 0.0f;
    bool invert = false;

    if (const auto stock = methodStock(p); !stock.empty()) {
        for (const size_t at : kStockObjects) objects.push_back(stockObject(stock, at));
        ratio = stockFloat(stock, kStockRatio);
        invert = stockWord(stock, 0) != 0;
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        objects = paramObjects(*v, "m_objects");
        ratio = v->f32Field("m_ratio").value_or(0.0f);
        invert = v->boolField("m_invert").value_or(false);
    }

    i32 spawned = 0;
    i32 dead = 0;
    for (OBJ* object : objects) {
        if (!object) break;
        AI_Spawner_Template* spawner = spawnerOf(object);
        if (!spawner) continue;
        spawned++;
        if (spawner->statusIs(1)) dead++;
    }

    bool result = invert;
    if (f32(spawned) * ratio <= f32(dead)) result = !invert;
    return result ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
