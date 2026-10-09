// sharedLib::TriggerTest's methods on objects (docs/gameplay/flow/scripts.md 2): always, the timer,
// custom bits, apply and render, an actor in a zone. Each body reads its parameters' struct from the
// trigger (the struct path, param[2] 0xA423B612, isn't taken: the view is always the trigger's);
// without parameters it returns 0.

#include <cmath>

#include "rabbids/class_registration.h"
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

i32 objCustomBits(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10032030 {m_object, m_bitsSum, m_invert}: the object has every bit of m_bitsSum (OBJ_CustomBitsGet)
    // and not m_invert, or not and m_invert; false without the object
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
    u32 bv = 0;
    bool invert = false, oldValue = false, isExit = false, isEnter = false, isInside = false, isOutside = false;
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
}  // namespace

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
                    if (HumanPuppetFPS* puppet = pl->actor->puppet()) {
                        pivot = puppet->object;
                        health = pl->actor->health();
                    }
        if (!pivot) return 0;
        inside = bv && inZone(bv, pivot->zd_PosGet()) && lifeOk(s.lifeType, health);
    } else {
        // [I] Mode 1, the actors of a class in the zone (0x10031250, 0x10031440: the zombies, alive or
        // dead), isn't mirrored: never inside (docs/deviations.md)
        inside = false;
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
