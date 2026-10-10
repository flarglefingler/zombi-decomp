#include "rabbids/managers/weather_manager.h"

#include <algorithm>
#include <cmath>

#include "rabbids/curves.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {
namespace {

zd_OBJ* live(zd_OBJRef* ref) {
    return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr;
}

void forModifiers(zd_OBJ* object, auto&& fn) {
    if (!object) return;
    const auto& ai = *g_AIFunctionTable;
    const i64 n = ai.OBJ_MdfCountGet(object);
    for (i64 i = 0; i < n; ++i)
        if (zd_MDF* m = ai.OBJ_MdfByRankGet(object, i)) fn(m, ai.MDF_GetType(m));
}

i32 stop(ai::Model* m, const reflx::zd_MethodParams*) {
    if (auto* w = dynamic_cast<WeatherManager*>(m)) w->stateSet(0);  // 0x102B7F50 -> 0x102B8510
    return 0;
}
i32 light(ai::Model* m, const reflx::zd_MethodParams*) {
    if (auto* w = dynamic_cast<WeatherManager*>(m)) w->stateSet(1);  // 0x102B7F20 -> 0x102B84C0
    return 0;
}
i32 heavy(ai::Model* m, const reflx::zd_MethodParams*) {
    if (auto* w = dynamic_cast<WeatherManager*>(m)) w->stateSet(2);  // 0x102B7EF0 -> 0x102B8470
    return 0;
}
i32 isRaining(ai::Model* m, const reflx::zd_MethodParams*) {
    const auto* w = dynamic_cast<WeatherManager*>(m);
    return w && w->state() > 0 ? 1 : 0;  // 0x102B9210
}

reflx::zd_Method g_methods[] = {
    {"Exec_StopWeather", 0, 0, &stop},
    {"Exec_LightWeather", 0, 0, &light},
    {"Exec_HeavyWeather", 0, 0, &heavy},
    {"Test_IsRaining", 0, 0, &isRaining},
};

}  // namespace

WeatherManager::WeatherManager(const reflx::View& values) {
    const Tuning t(values, kClassName);  // 0x102B80E0; instance over class defaults
    lightTime_ = t.f("m_Weather_Time_LightWeather");
    heavyTime_ = t.f("m_Weather_Time_HeavyWeather");
    objectAlpha_ = {curveGet(t.key("m_Weather_Objects_LightAlphaCoeff")),
                    curveGet(t.key("m_Weather_Objects_HeavyAlphaCoeff"))};
    coneAlpha_ = {curveGet(t.key("m_Weather_Cone_LightAlphaCoeff")),
                  curveGet(t.key("m_Weather_Cone_HeavyAlphaCoeff"))};
    insideAlpha_ = {curveGet(t.key("m_Weather_Inside_LightAlphaCoeff")),
                    curveGet(t.key("m_Weather_Inside_HeavyAlphaCoeff"))};
    splashCoeff_ = {curveGet(t.key("m_Weather_SSG_LightCoeff")),
                    curveGet(t.key("m_Weather_SSG_HeavyCoeff"))};
    coneBlendIn_ = t.f("m_Weather_Cone_BlendIn");
    coneBlendOut_ = t.f("m_Weather_Cone_BlendOut");
    insideBlendIn_ = t.f("m_Weather_Inside_BlendIn");
    insideBlendOut_ = t.f("m_Weather_Inside_BlendOut");
    cameraRainKey_ = t.key("m_VFX_Camera_Rain");
    cameraRainDrcKey_ = t.key("m_VFX_Camera_Rain_DRC");
    onLensKey_ = t.key("m_VFX_Camera_Rain_OnLens");
    cameraAngle_ = curveGet(t.key("m_VFX_Camera_Angle"));
    onLensAngle_ = t.f("m_OnLens_Angle");
    onLensDelay_ = t.f("m_OnLens_Delay");
    onLensDelayCurrent_ = t.f("m_OnLens_DelayCurrent");
}

WeatherManager::~WeatherManager() {
    if (AIManager* m = AIManager::instance(); m && m->weather() == this) m->weatherSet(nullptr);
}

WeatherManager* WeatherManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->weather() : nullptr;
}

void WeatherManager::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void WeatherManager::zd_Reset() {
    // 0x102B85C0: the weather returns dry at world reinit. The next MapOverwriter init may
    // choose light or heavy for its world.
    target_ = previous_ = 0;
    value_ = lightAlpha_ = heavyAlpha_ = 0.0f;
    changed_ = active_ = covered_ = false;
    forceUpdate_ = true;  // +0xE3 = 1 in 0x102B85C0; first dry material pass
    listsRebuild();
    deactivate();
    soundParamsUpdate();
}

void WeatherManager::zd_Init() {
    if (AIManager* m = AIManager::instance()) m->weatherSet(this);  // 0x102BB1C0
}

void WeatherManager::listsRebuild() {
    // 0x102B8750: two LST lists, capped to their byte count before iteration.
    const auto& ai = *g_AIFunctionTable;
    for (i64 list = 5; list <= 6; ++list) {
        auto& refs = lists_[size_t(list - 5)];
        refs.clear();
        const i64 n = ai.LST_ObjectNbGet(list, 0) & 0xFF;
        for (i64 i = 0; i < n; ++i)
            if (zd_OBJ* o = ai.LST_ObjectGet(list, 0, i, 0)) refs.push_back(ai.OBJ_ObjRefGet(o));
    }
}

void WeatherManager::activate() {
    // 0x102B8BB0: the list-5 and list-6 visuals apply/render while rain is active.
    for (size_t list = 0; list < lists_.size(); ++list)
        for (zd_OBJRef* r : lists_[list]) {
            zd_OBJ* o = live(r);
            if (!o) continue;
            const bool splash = list == 0 && g_AIFunctionTable->OBJ_MDFGet(o, 0x56, 0) != nullptr;
            forModifiers(o, [&](zd_MDF* m, i64 type) {
                if (type == 3) {
                    if (!splash) {
                        g_AIFunctionTable->MDF_ControlApplySet(m, 1);
                        g_AIFunctionTable->MDF_ControlRenderSet(m, 1);
                    }
                }
            });
        }
    active_ = true;
}

void WeatherManager::deactivate() {
    // 0x102B8F00: ordinary visual cards stop; custom bit 0x20 keeps a list-5
    // visual on (the surface spawner). The list-6 visuals always stop.
    for (size_t list = 0; list < lists_.size(); ++list)
        for (zd_OBJRef* r : lists_[list]) {
            zd_OBJ* o = live(r);
            if (!o) continue;
            const bool splash = list == 0 && g_AIFunctionTable->OBJ_MDFGet(o, 0x56, 0) != nullptr;
            forModifiers(o, [&](zd_MDF* m, i64 type) {
                if (type == 3 && !splash && (list == 1 || !(g_AIFunctionTable->OBJ_CustomBitsGet(o) & 0x20))) {
                    g_AIFunctionTable->MDF_ControlApplySet(m, 0);
                    g_AIFunctionTable->MDF_ControlRenderSet(m, 0);
                }
                if (type == 10) {
                    const i64 n = g_AIFunctionTable->MDF_Geti(m, 0x32, 0);
                    for (i64 i = 0; i < n; ++i)
                        g_AIFunctionTable->MDF_Seti(m, 0x3A, i, 0);
                }
            });
        }
    active_ = false;
}

void WeatherManager::particlesSet() {
    // 0x102BACF0: sub-FX 1 belongs to light and 2 to heavy rain. 0x84A030
    // key 0x3F returns the emitter's ID from +8.
    for (zd_OBJRef* r : lists_[0])
        forModifiers(live(r), [&](zd_MDF* m, i64 type) {
            if (type != 10) return;
            const i64 n = g_AIFunctionTable->MDF_Geti(m, 0x32, 0);
            for (i64 i = 0; i < n; ++i) {
                const i64 sub = g_AIFunctionTable->MDF_Geti(m, 0x33, i);
                if (!sub) continue;
                const i64 id = g_AIFunctionTable->PAR_SubFX_Geti(sub, 0x3F, 0);
                g_AIFunctionTable->PAR_SubFX_Seti(sub, 0x3A, 0, (target_ == id) ? 1 : 0);
            }
        });
}

void WeatherManager::stateSet(i32 target) {
    target = std::clamp(target, 0, 2);
    previous_ = target_;
    target_ = target;
    changed_ = true;
    if (target_ && !active_) activate();
    if (!target_) deactivate();
    particlesSet();
}

void WeatherManager::materialSet(zd_OBJ* object, f32 light, f32 heavy) {
    // 0x102BA240: the instance's group bit 1/2 selects the rain layer; Refraction
    // has no opacity write. The level's .mta values come from the shipped curves.
    const auto& ai = *g_AIFunctionTable;
    forModifiers(object, [&](zd_MDF* m, i64 type) {
        if (type != 3) return;
        zd_MAT* material = ai.VIS_MaterialGet(m);
        if (!material) return;
        const i64 subs = ai.MAT_SubCountGet(material);
        for (i64 sub = 0; sub < subs; ++sub) {
            const i64 inst = ai.MATANIM_CreateInstanceAnim(m, sub);
            if (!inst) continue;
            const i64 levels = ai.MATANIM_GetInt(inst, 0, 0x10000002);
            for (i64 level = 0; level < levels; ++level) {
                const i64 group = ai.MATANIM_CustomBitsGet(m, sub, level);
                if (group & 1) {
                    if (std::fabs(light) < 1e-7f || target_ < 2)
                        ai.MATANIM_SetInt(inst, i32(level), 0x10000001, std::fabs(light) >= 1e-7f ? 1 : 0);
                    if (!ai.MATANIM_TestType(inst, level, "K3D_material_Refraction"))
                        ai.MATANIM_SetFloat(inst, level, 0x10006, light);
                }
                if (group & 2) {
                    if (std::fabs(heavy) < 1e-7f || target_ > 1)
                        ai.MATANIM_SetInt(inst, i32(level), 0x10000001, std::fabs(heavy) >= 1e-7f ? 1 : 0);
                    if (!ai.MATANIM_TestType(inst, level, "K3D_material_Refraction"))
                        ai.MATANIM_SetFloat(inst, level, 0x10006, heavy);
                }
            }
        }
    });
}

void WeatherManager::materialsUpdate() {
    for (zd_OBJRef* r : lists_[0]) materialSet(live(r), lightAlpha_, heavyAlpha_);
}

void WeatherManager::soundParamsUpdate() {
    // 0x102BB140: global SLib user-insert sources 0x9B and 0x9C.
    g_AIFunctionTable->SND_InstanceParamSet(-1, 0x9B, value_ - 1.0f);
    g_AIFunctionTable->SND_InstanceParamSet(-1, 0x9C, covered_ ? 1.0f : 0.0f);
}

void WeatherManager::update(f32 dt) {
    // 0x102B9220: transition in the interval where the current value lies,
    // snap within 0.1, then evaluate the kit's own light/heavy curves.
    const f32 goal = f32(target_);
    if (value_ != goal) {
        const f32 time = value_ > 1.0f ? heavyTime_ : lightTime_;
        const f32 step = time > 0.0f ? dt / time : std::fabs(goal - value_);
        value_ += value_ < goal ? step : -step;
        value_ = std::clamp(value_, 0.0f, 2.0f);
        if (std::fabs(value_ - goal) <= 0.1f) value_ = goal;
    }
    lightAlpha_ = evalCurve(objectAlpha_[0], value_, 0.0f);
    heavyAlpha_ = evalCurve(objectAlpha_[1], value_, 0.0f);
    if (changed_ || forceUpdate_) materialsUpdate();
    if (value_ == goal) changed_ = false;
    soundParamsUpdate();
    forceUpdate_ = false;  // end of 0x102B9220
}

}  // namespace rabbids
