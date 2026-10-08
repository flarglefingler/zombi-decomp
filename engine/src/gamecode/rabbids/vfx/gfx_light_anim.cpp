#include "rabbids/vfx/gfx_light_anim.h"

#include "rabbids/curves.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {
void beforeDestroy(ai::Model* model) {
    if (auto* light = dynamic_cast<GFX_LightAnim*>(model)) light->copiesDestroy();
}
}  // namespace

GFX_LightAnim::GFX_LightAnim(const reflx::View& values) {
    // 0x1013D520: reflected fields at +0x30, +0x38, +0x44, +0xD0..+0xF0.
    const Tuning t(values, kClassName);
    lightIsOnObject_ = t.b("m_LightIsOnObject");
    lightOffset_ = t.v("m_Light_Offset");
    loop_ = t.b("m_Activate_Loop");
    curves_[0] = curveGet(t.key("m_Activate_MulFactor"));
    curves_[1] = curveGet(t.key("m_Activate_LightColor"));
    curves_[2] = curveGet(t.key("m_Activate_NearLight"));
    curves_[3] = curveGet(t.key("m_Activate_FarLight"));
    // [I] The colour curve's MTH_ColorCurve / LIG_ColorSet and m_FXs' PAR path remain to be
    // mirrored; both shipped flash instances leave them empty (deviations.md T67).
    const size_t count = values.arraySize("m_Lights_Objects");
    for (size_t i = 0; i < count; i++)
        if (const auto key = values.keyElement("m_Lights_Objects", i); key && *key) lightTemplates_.push_back(*key);
}

void GFX_LightAnim::zd_Init() {
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
}

void GFX_LightAnim::copiesDestroy() {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (zd_OBJRef* ref : copies_)
        if (zd_OBJ* copy = ref ? ai.SCR_ObjRefResolve(ref) : nullptr) ai.OBJ_DestroyRequest(copy);
    copies_.clear();
    lights_.clear();
}

void GFX_LightAnim::zd_Start() {
    // 0x1013CCE0: external template lights (the exploding zombie) are copied first. Its own
    // modifier is appended too (the muzzle template's .lig is on its own object).
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!lightIsOnObject_) {
        for (u32 key : lightTemplates_) {
            zd_OBJ* tpl = g_ai_EngineInterface->zd_ObjectGet(key);
            if (!tpl) continue;
            const core::Vec3 base = object->zd_PosGet();
            const core::Vec3 pos{base.x - lightOffset_.x, base.y - lightOffset_.y, base.z - lightOffset_.z};
            zd_OBJ* copy = ai.OBJ_DuplicatePosSet(tpl, &pos);
            if (!copy) continue;
            copies_.push_back(ai.OBJ_ObjRefGet(copy));
            ai.OBJ_ControlRenderSet(copy, 1);
            ai.OBJ_ControlApplySet(copy, 1);
            if (zd_MDF* light = ai.OBJ_MDFGet(copy, 9, 0)) {
                ai.MDF_ControlRenderSet(light, 1);
                ai.MDF_ControlApplySet(light, 1);
                lights_.push_back(light);
            }
        }
    }
    if (zd_MDF* light = ai.OBJ_MDFGet(object, 9, 0)) lights_.push_back(light);
}

void GFX_LightAnim::zd_Update(f32 dt) {
    // 0x1013BDA0 -> 0x1013C960 / 0x1013CB50 / 0x1013C840. Each light shares the four
    // animation clocks; the original advances a clock by dt / light count while visiting it.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (lights_.empty()) return;
    for (zd_MDF* light : lights_) {
        for (int i : {0, 2, 3}) {
            zd_MTH_tt_Curve* curve = curves_[i];
            if (!curve) continue;
            const f32 max = ai.MTH_FloatCurveMaxXGet(curve);
            if (time_[i] > max) {
                if (loop_) time_[i] = 0.0f;
                else continue;
            }
            time_[i] += dt / f32(lights_.size());
            const f32 value = ai.MTH_FloatCurve(curve, time_[i]);
            if (i == 0) {
                ai.MDF_Setf(light, 1, 0, value);
            } else {
                // 0x1013CB50 / 0x1013C840, LIG_TypeGet (ABI 612).
                const i64 type = ai.LIG_TypeGet(light);
                if (type == 0 || type == 4) ai.MDF_Setf(light, (type == 0 ? 100 : 102) + (i == 3), 0, value);
            }
        }
    }
}

}  // namespace rabbids
