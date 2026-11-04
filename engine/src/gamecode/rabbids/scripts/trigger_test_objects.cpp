// sharedLib::TriggerTest's methods on objects (docs/gameplay/flow/scripts.md 2): always, the timer,
// custom bits, apply and render, an actor in a zone. Each body reads its parameters' struct from the
// trigger (the struct path, param[2] 0xA423B612, isn't taken: the view is always the trigger's);
// without parameters it returns 0.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "rabbids/bunny/bunny_puppet.h"
#include "rabbids/class_registration.h"
#include "rabbids/entity/actor.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_test.h"

namespace sharedLib {

using namespace rabbids;

namespace test {

i32 alwaysTrue(ai::Model*, const reflx::zd_MethodParams*) { return 1; }   // 0x101CB1F0 (m_Invert isn't read)
i32 alwaysFalse(ai::Model*, const reflx::zd_MethodParams*) { return 0; }  // 0x1005D250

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

i32 timer(ai::Model*, const reflx::zd_MethodParams* p) {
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
            if (s.loop == 1)
                s.loopCurrent = 0;
            if (s.loop == 1 || s.loop == 2) s.current = 0.0f;
        }
        // (m_debug: the time on screen, DAT_10397C88 vt+0x18, not mirrored)
        if (s.loopCurrent < s.loopMax) done = false;
    }
    if (done) result = true;
    if (s.invert) result = !result;
    return result ? 1 : 0;
}

i32 snfActivatorInArea(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1002EA30 -> 0x10033C10. Test the additional fields, then the primary one.
    std::vector<zd_OBJ*> fields;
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

    for (zd_OBJ* field : fields) {
        if (!field) continue;
        zd_MDF* m = g_AIFunctionTable->OBJ_MDFGet(field, 0x17, 0);
        if (!m) continue;
        i32 area = g_snf_Interface->zd_AreaCurrentGet(m, layer);
        if (area == -1) {
            i32 sides[2];
            if (g_snf_Interface->zd_BindCurrentGet(m, layer) == -1 ||
                !g_snf_Interface->zd_BindAreasGet(m, layer, sides)) continue;
            area = sides[g_snf_Interface->zd_ProgressionGet(m, layer) > 0.5f];
        }
        if (std::find(areas.begin(), areas.end(), area) != areas.end()) return 1;
    }
    return 0;
}

i32 objCustomBits(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10032030 {m_object, m_bitsSum, m_invert}: the object has every bit of m_bitsSum (OBJ_CustomBitsGet)
    // and not m_invert, or not and m_invert; false without the object. The SCR stock holds the object
    // at +0x28, m_bitsSum at +0 and m_invert at +4 (0x10032060..0x10032078)
    if (const auto stock = methodStock(p); !stock.empty()) {
        zd_OBJ* o = stockObject(stock, 0x28);
        if (!o) return 0;
        const u32 sum = stockWord(stock, 0);
        const bool invert = stockWord(stock, 4) != 0;
        const u32 bits = u32(g_AIFunctionTable->OBJ_CustomBitsGet(o));
        return ((bits & sum) == sum) ? !invert : invert;
    }
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    zd_OBJ* o = paramObject(*v, "m_object");
    if (!o) return 0;
    const u32 sum = u32(v->i32Field("m_bitsSum").value_or(0));
    const bool invert = v->i32Field("m_invert").value_or(0) != 0;
    const u32 bits = u32(g_AIFunctionTable->OBJ_CustomBitsGet(o));
    return ((bits & sum) == sum) ? !invert : invert;
}

i32 objMultipleCustomBits(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x100320F0 {m_objects, m_bitsSum, m_operator, m_invert}: m_operator 1 every object the world has,
    // else any (the result the last one tested left: false with none), with every bit of m_bitsSum;
    // m_invert inverts
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const u32 sum = u32(v->i32Field("m_bitsSum").value_or(0));
    const i32 op = v->i32Field("m_operator").value_or(0);
    bool r = false;
    for (zd_OBJ* o : paramObjects(*v, "m_objects")) {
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
i32 multiGao(const reflx::zd_MethodParams* p, i64 (*test)(zd_OBJ*)) {
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const std::vector<zd_OBJ*> objects = paramObjects(*v, "m_objects");
    bool r = false;
    // (m_type and m_invertResult are bools: the decoded struct's bytes, 0x10031AA2)
    if (!v->boolField("m_type").value_or(false)) {
        size_t i = 0;
        while (i < objects.size() && objects[i] && test(objects[i]) != 0) i++;
        r = i == objects.size();
    } else {
        for (zd_OBJ* o : objects)
            if (o && test(o) != 0) {
                r = true;
                break;
            }
    }
    if (v->boolField("m_invertResult").value_or(false)) r = !r;
    return r ? 1 : 0;
}
}  // namespace

i32 multiGaoApply(ai::Model*, const reflx::zd_MethodParams* p) {
    return multiGao(p, [](zd_OBJ* o) { return g_AIFunctionTable->OBJ_IsApply(o); });  // 0x10031830
}

i32 multiGaoRender(ai::Model*, const reflx::zd_MethodParams* p) {
    return multiGao(p, [](zd_OBJ* o) { return g_AIFunctionTable->OBJ_IsRender(o); });  // 0x10031C30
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
bool inZone(zd_OBJ* bv, core::Vec3 at) {
    for (i64 i = 0; i < 5; i++) {
        zd_MDF* z = g_AIFunctionTable->OBJ_MDFGet(bv, 0x13, i);
        if (z && g_AIFunctionTable->MDF_IsApply(z) != 0 && g_AIFunctionTable->ZDE_OverlapBvPos(z, &at) != 0) return true;
    }
    return false;
}

// 0x10031540: the life type (0 any; else the object's AI being a rabbids::Puppet with an actor: 1 dead,
// 2 alive, its health +0x1B4). [I] The player's puppet stands for the pivot's AI, alive
bool lifeOk(i32 lifeType, f32 health) {
    if (lifeType == 0) return true;
    return (0.0f < health) == (lifeType == 2);
}

// 0x10031540 on an AI instance: the life type 0, or the instance not a rabbids::Puppet (0x83535F61)
// with an actor (+0xBC, vt+0xAC), or its actor's health (+0x1B4) above 0 for 2, at most 0 for 1
bool instanceLifeOk(ai::Model* instance, i32 lifeType) {
    if (lifeType == 0) return true;
    const auto* puppet = dynamic_cast<const Puppet*>(instance);
    const Entity* e = puppet ? puppet->entity() : nullptr;
    const Actor* a = e ? dynamic_cast<const Actor*>(const_cast<Entity*>(e)->zd_ActorGet()) : nullptr;
    if (!a) return true;
    return (0.0f < a->health()) == (lifeType == 2);
}

// The objects whose positions the zone object's first ZDE modifier (OBJ_MDFGet 0x13) holds, at most 30
// (ZDE_OverlapSnPBvPosGetAllObj); none without one
std::vector<zd_OBJ*> zoneObjects(zd_OBJ* bv) {
    zd_MDF* z = bv ? g_AIFunctionTable->OBJ_MDFGet(bv, 0x13, 0) : nullptr;
    if (!z) return {};
    zd_OBJ* found[30] = {};
    const i64 n = g_AIFunctionTable->ZDE_OverlapSnPBvPosGetAllObj(z, found, 30);
    return std::vector<zd_OBJ*>(found, found + (n < 0 ? 0 : n));
}

// An object's AI instances of rank 0 and 1 (OBJ_MDFGet 0x45, ai::EngineInterface vt+0x2C)
ai::Model* aiAt(zd_OBJ* o, i64 rank) {
    zd_MDF* m = o ? g_AIFunctionTable->OBJ_MDFGet(o, 0x45, rank) : nullptr;
    return m ? g_ai_EngineInterface->zd_ModelGet(m) : nullptr;
}
const char* classOf(ai::Model* m) { return m ? g_ai_EngineInterface->zd_ModelClassNameGet(m->modifier) : nullptr; }
bool sameClass(ai::Model* a, const char* name) { return a && name && classOf(a) && std::strcmp(classOf(a), name) == 0; }

// 0x10031250 (mode 1, key type 2): an object in the zone whose rank-0 or rank-1 AI instance is of the
// class of the pivot's rank-0 or rank-1 instance (vt+0x20), with the life type
bool zoneHasPivotClass(zd_OBJ* pivot, zd_OBJ* bv, i32 lifeType) {
    const std::vector<zd_OBJ*> found = zoneObjects(bv);
    const char* c0 = classOf(aiAt(pivot, 0));
    const char* c1 = classOf(aiAt(pivot, 1));
    bool r = false;
    for (zd_OBJ* o : found) {
        if (r) return r;
        if (ai::Model* m = aiAt(o, 0)) r = (sameClass(m, c0) || sameClass(m, c1)) && instanceLifeOk(m, lifeType);
        if (ai::Model* m = aiAt(o, 1)) r = r | ((sameClass(m, c0) || sameClass(m, c1)) && instanceLifeOk(m, lifeType));
    }
    return r;
}

// 0x10031440 (mode 1, key types 0 and 1): an object in the zone with, for 0, a rabbids::HumanPuppetFPS
// (0x1002DD80) with the life type; for 1, a rabbids::BunnyPuppet (0x1002DCE0) with the life type, a
// player's zombie (its actor's +0xE7A) only with m_IncludeZombiePlayer. [I] No zombie is a player's
// (death and rebirth's package): +0xE7A is 0
bool zoneHasPuppet(i32 keyType, zd_OBJ* bv, i32 lifeType, bool includeZombiePlayer) {
    (void)includeZombiePlayer;
    bool r = false;
    for (zd_OBJ* o : zoneObjects(bv)) {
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
            r = instanceLifeOk(p, lifeType);
        }
    }
    return r;
}
}  // namespace

i32 actorPivotInBV(ai::Model*, const reflx::zd_MethodParams* p) {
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
    zd_OBJ* zone = stockObject(stock, 0x28);
    const bool invert = stockWord(stock, 0) != 0;
    bool inside = false;
    if (PlayerManager* players = PlayerManager::instance())
        for (u32 slot = 0; slot < 4 && !inside; ++slot)
            if (zd_Player* player = players->player(slot); player && player->state == 0 && player->actor)
                if (Puppet* puppet = player->actor->puppet() ? player->actor->puppet()->puppetOfKind(0) : nullptr;
                    puppet && puppet->object && zone) {
                    const core::Vec3 pos = puppet->object->zd_PosGet();
                    inside = inZone(zone, pos);
                }
    return invert ? !inside : inside;
}

i32 pivotInBV(ai::Model* instance, const reflx::zd_MethodParams* p) {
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
    zd_OBJ* bv = s.bv ? g_AIFunctionTable->OBJ_IsLoaded(s.bv) : nullptr;
    if (!bv && instance) bv = instance->object;
    // 0x1002FCC0. Mode 0: the pivot is player m_KeyObject's (0, or 1 the commander's: none in single
    // player) puppet's object (its actor's +0xBC, vt+0x94(0): the puppet itself, +0x1C); without one, false
    bool inside = false;
    if (s.mode == 0) {
        zd_OBJ* pivot = nullptr;
        f32 health = 0.0f;
        if (s.keyObject == 0)
            if (PlayerManager* pm = PlayerManager::instance())
                if (zd_Player* pl = pm->slot(0); pl && pl->actor)
                    if (HumanPuppet* puppet = pl->actor->puppet()) {
                        pivot = puppet->object;
                        health = pl->actor->health();
                    }
        if (!pivot) return 0;
        inside = bv && inZone(bv, pivot->zd_PosGet()) && lifeOk(s.lifeType, health);
    } else if (s.mode == 1) {
        // Mode 1: the key type's pivot, the player's first-person puppet's object (0xA8D00496,
        // Puppet_HM_First.obj) for 0, the zombies' (0x8AD01CA0, Zombie_puppet.obj) for 1, m_pivot for 2
        // (ai::EngineInterface vt+0x18, kept in a static); without one, false. Then the zone's objects:
        // the pivot's classes (2), else the puppets of the key type
        zd_OBJ* pivot = nullptr;
        if (s.keyType == 0)
            pivot = g_ai_EngineInterface->zd_ObjectGet(0xA8D00496u);
        else if (s.keyType == 1)
            pivot = g_ai_EngineInterface->zd_ObjectGet(0x8AD01CA0u);
        else if (s.pivot)
            pivot = g_AIFunctionTable->OBJ_IsLoaded(s.pivot);
        if (!pivot) return 0;
        inside = s.keyType == 2 ? zoneHasPivotClass(pivot, bv, s.lifeType)
                                : zoneHasPuppet(s.keyType, bv, s.lifeType, s.includeZombiePlayer);
    } else {
        return 0;
    }
    s.isEnter = inside && !s.oldValue;
    s.isExit = !inside && s.oldValue;
    s.isOutside = !inside;
    s.isInside = inside;
    s.oldValue = inside;
    bool r = false;
    switch (s.state) {
        case 0: r = s.isEnter; break;
        case 1: r = s.isExit; break;
        case 2: r = s.isInside; break;
        case 3: r = s.isOutside; break;
        default: r = inside; break;  // ([I] another state: the zone test's result, uVar4)
    }
    if (s.invert) r = !r;
    return r ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
