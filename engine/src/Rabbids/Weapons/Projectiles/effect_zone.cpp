#include "Rabbids/Weapons/Projectiles/effect_zone.h"

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

Effect_Zone::Effect_Zone(const reflx::View& values, const char* className)
    : Effect_Base(values.base("rabbids::Effect_Base"), className) {
    // The fields 0x1003DAF0 registers
    Tuning t(values, kClassName);
    m_Zone_DamageByDistance = curveGet(t.key("m_Zone_DamageByDistance"));
    m_Zone_DamageByDistancePC = curveGet(t.key("m_Zone_DamageByDistancePC"));
    m_Zone_DamageByDistanceTurret = curveGet(t.key("m_Zone_DamageByDistanceTurret"));

    // vt+0xC (0x1003D6E0 -> 0x1003D6F0): the machine. [I] Where the engine calls vt+0xC isn't
    // traced: here, at the instance's creation (as Projectile_Base's). The thunks reach the
    // states' vtable slots
    machine_.stateAdd(5, -1);
    machine_.stateAdd(6, 5, {}, {}, [this](f32 dt) { state6Update(dt); });
    machine_.stateAdd(7, 5, [this](f32) { state7Enter(); }, {}, [this](f32 dt) { state7Update(dt); });
    machine_.stateAdd(8, 5, [this](f32) { state8Enter(); }, {}, [this](f32 dt) { state8Update(dt); });
    machine_.stateAdd(9, 5, [this](f32) { state9Enter(); }, {}, [this](f32 dt) { state9Update(dt); });
    machine_.transitionAdd(5, 7, 6);  // 0x10013F90(6, 7)
    machine_.transitionAdd(5, 8, 7);  // (7, 8)
    machine_.transitionAdd(5, 9, 8);  // (8, 9)
}

void Effect_Zone::reset() {
    // 0x1003D9D0
    machine_.start();
    zoneGet();  // vt+0x5C
}

void Effect_Zone::tick(f32 dt) {
    // 0x1003D630: (the machine's definition +0xFC: its +0x10's +0x24, set once started)
    machine_.tick(dt);
}

void Effect_Zone::zoneGet() {
    // 0x1003D690
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zone_ = ai.OBJ_MDFGet(object, 0x13, 0);
    if (zone_) zoneSize_ = ai.ZDE_SizeGet(zone_);
}

void Effect_Zone::destroy() {
    // 0x1003D670
    g_AIFunctionTable->OBJ_DestroyRequest(object);
}

}  // namespace Rabbids
