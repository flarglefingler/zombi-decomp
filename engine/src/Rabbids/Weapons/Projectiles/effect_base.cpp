#include "Rabbids/Weapons/Projectiles/effect_base.h"

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Zombies/interest_manager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Weapons/Projectiles/projectile_ray.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

Effect_Base::Effect_Base(const reflx::View& values, const char* className) {
    // The fields 0x1003BED0 registers.
    (void)className;
    Tuning t(values, kClassName);
    m_EffectBase_SFX_Template = t.key("m_EffectBase_SFX_Template");
    m_Effect_OrientationPositionFromProjectile = t.b("m_Effect_OrientationPositionFromProjectile");
    m_EffectType_WithBase = t.i("m_EffectType_WithBase");
    for (size_t i = 0; i < values.arraySize("m_EffectsType"); ++i) {
        Tuning e(values.element("m_EffectsType", i), "rabbids::Effect_Type");
        m_EffectsType.push_back({u32(e.i("m_EffectType_Type")), e.key("m_EffectType_SFX"), e.f("m_EffectType_Damage")});
    }

    for (size_t i = 0, n = values.arraySize("m_ListStimulus_Effect"); i < n; i++) {
        Tuning s(values.element("m_ListStimulus_Effect", i), "rabbids::InterestPoint_Stimuli");
        Stimulus st;
        st.type = s.i("m_Stimili_Type");
        st.timer = s.f("m_Stimuli_Timer");
        st.radius = s.f("m_Stimuli_Radius");
        st.priority = s.i("m_Stimuli_Prio");
        st.pathfindRadius = s.f("m_Stimuli_PathfindRadius");
        m_ListStimulus_Effect.push_back(st);
    }
}

Effect_Base::~Effect_Base() {
    // 0x1003B810
    if (!autoDelete_) return;
    OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(projectile_);
    if (!o) return;
    if (Projectile_Ray* p = instanceOf<Projectile_Ray>(o)) p->end();  // class 0xC0A42534, vt+0x84
}

void Effect_Base::apply(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner,
                        i32 weaponType, OBJ* projectile, i32 a9, bool a10) {
    applyBase(offset, record, autoDelete, owner, weaponType, projectile, a9, a10);
}

void Effect_Base::applyBase(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner,
                            i32 weaponType, OBJ* projectile, i32 a9, bool a10) {
    // 0x1003BA50
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    offset_ = offset;
    if (projectile) {
        const Projectile_Base* p = instanceOf<Projectile_Base>(projectile);  // 0x1003B4F0
        if (p && p->desactivateAtSpawnEffect()) {
            ai.OBJ_ControlApplySet(projectile, 0);
            ai.OBJ_ControlRenderSet(projectile, 0);
        }

        if (m_Effect_OrientationPositionFromProjectile) {
            Gear::Mat4 m;
            projectile->matrixGetM44(&m);  // vt+0x3C
            object->matrixSetM44(&m);      // vt+0x40
            const Gear::Vec3 p0 = object->posGet();
            object->posSet(&p0);           // (vt+0x18, vt+0x1C)
        }
    }

    owner_ = owner;
    autoDelete_ = autoDelete && a10;
    a80_ = a9;
    weaponType_ = weaponType;
    if (projectile) projectile_ = ai.OBJ_ObjRefGet(projectile);
    ai.OBJ_ControlApplySet(object, 1);
    ai.OBJ_ControlRenderSet(object, 1);

    // m_ListStimulus_Effect: each emitted at its position (0x10295490: not following, no emitter)
    if (InterestManager* im = InterestManager::instance())
        for (const Stimulus& s : m_ListStimulus_Effect)
            im->emit(object->posGet(), s.timer, s.radius, s.pathfindRadius, s.priority, false, nullptr, u32(s.type),
                     nullptr);
    record_ = record;  // 0x1003BDE0
    effectsMake();     // vt+0x54
}

void Effect_Base::effectsApply(u32* type, f32* damage) const {
    // 0x1003B9E0: the zero check happens once, before iterating the entries.
    if (*damage == 0.0f) return;
    if (m_EffectType_WithBase == 0) {
        for (const auto& effect : m_EffectsType) {
            *type |= effect.type;
            *damage += effect.damage;
        }
    } else if (m_EffectType_WithBase == 2)
        *damage = 0.0f;
}

void Effect_Base::effectsMake() {
    // 0x1003BBE0: type 0 copies the base; type 2 copies each other effect model.
    const auto& ai = *g_AIFunctionTable;
    OBJ* base = m_EffectBase_SFX_Template ? g_ai_EngineInterface->objectGet(m_EffectBase_SFX_Template) : nullptr;
    auto copy = [&](OBJ* model) -> OBJ* {
        if (!model) return nullptr;
        OBJ* result = ai.OBJ_Duplicate(model);
        if (!result) return nullptr;
        Gear::Mat4 matrix;
        object->matrixGetM44(&matrix);
        result->matrixSetM44(&matrix);
        ai.OBJ_ControlApplySet(result, 1);
        ai.OBJ_ControlRenderSet(result, 1);
        return result;
    };
    if (m_EffectType_WithBase == 0 && base)
        sfxCopy_ = copy(base);
    else if (m_EffectType_WithBase == 2) {
        for (const auto& effect : m_EffectsType) {
            OBJ* model = effect.sfx ? g_ai_EngineInterface->objectGet(effect.sfx) : nullptr;
            if (model && model != base) copy(model);
        }
    }
}

}  // namespace Rabbids
