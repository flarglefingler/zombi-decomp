#include "rabbids/vfx/gfx_light_anim.h"

#include <cmath>
#include <utility>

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

    // [I] The colour curve's MTH_ColorCurve / LIG_ColorSet remain T67.
    for (size_t i = 0, n = values.arraySize("m_FXs"); i < n; ++i) {
        const reflx::View v = values.element("m_FXs", i);
        FxEmitters fx;
        fx.objectKey = v.keyField("m_FX_Object").value_or(0);
        for (size_t j = 0, count = v.arraySize("m_FX_EmitterParams"); j < count; ++j) {
            const reflx::View emitter = v.element("m_FX_EmitterParams", j);
            const i32 id = emitter.i32Field("m_EmitterId").value_or(0);
            fx.emitters.push_back({id, curveGet(emitter.keyField("m_FrequencyCurve").value_or(0)), 0.0f});
        }

        fx_.push_back(std::move(fx));
    }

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
    stopping_ = false;
    stopMultiplier_ = lastMultiplier_ = 0;
    soundStarted_ = false;
    curvesFinished_ = false;
    for (f32& t : time_) t = 0;
    copies_.clear();
    lights_.clear();
    sounds_.init(object);
    sounds_.play(sound_, 0, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
    if (!lightIsOnObject_) {
        if (std::fabs(direction_.x) <= 1e-7f && std::fabs(direction_.y) <= 1e-7f && std::fabs(direction_.z) <= 1e-7f)
            direction_ = {0, 0, 1};
        const f32 offsetLength = std::sqrt(core::dot(lightOffset_, lightOffset_));
        for (u32 key : lightTemplates_) {
            zd_OBJ* tpl = g_ai_EngineInterface->zd_ObjectGet(key);
            if (!tpl) continue;
            const core::Vec3 base = object->zd_PosGet();
            const core::Vec3 pos = base - direction_ * offsetLength;  // 0x1013CCE0
            zd_OBJ* copy = ai.OBJ_Duplicate(tpl);

            if (!copy) continue;
            copies_.push_back(ai.OBJ_ObjRefGet(copy));
            ai.OBJ_ControlRenderSet(copy, 1);
            ai.OBJ_ControlApplySet(copy, 1);
            if (zd_MDF* light = ai.OBJ_MDFGet(copy, 9, 0)) {
                ai.MDF_ControlRenderSet(light, 1);
                ai.MDF_ControlApplySet(light, 1);
                lights_.push_back(light);
            }

            // 0x1013CCE0: duplicate and enable first, then object vt+0x1C sets position.
            copy->zd_PosSet(&pos);
        }
    }

    if (zd_MDF* light = ai.OBJ_MDFGet(object, 9, 0)) lights_.push_back(light);

    fxUpdate(0.0f, true);
}

void GFX_LightAnim::zd_Update(f32 dt) {
    // 0x1013BDA0 -> 0x1013C960 / 0x1013CB50 / 0x1013C840. Each light shares the four
    // animation clocks; the original advances a clock by dt / light count while visiting it.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    decayUpdate(dt);
    if (stopping_) return;
    if (curvesFinished_) return;
    curvesFinished_ = curves_[1] == nullptr;  // [I] colour curves remain T67; none on the flare.
    for (zd_MDF* light : lights_) {
        for (int i : {0, 2, 3}) {
            zd_MTH_tt_Curve* curve = curves_[i];
            if (!curve) continue;
            const f32 max = ai.MTH_FloatCurveMaxXGet(curve);
            f32 value = 0;
            const bool sample = time_[i] <= max;

            if (sample || loop_) curvesFinished_ = false;
            if (sample) {
                time_[i] += dt / f32(lights_.size());
                value = ai.MTH_FloatCurve(curve, time_[i]);
            } else if (loop_) {
                time_[i] = 0;  // 0x1013C960 / 0x1013CB50 / 0x1013C840: no sample on the reset frame
            }

            if (i == 0) {
                if (sample) ai.MDF_Setf(light, 1, 0, value);

                // 0x1013C960: the light's kit tracks the multiplier as parameter 0x6E.
                if (!soundStarted_) {
                    sounds_.play(sound_, 0, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
                    soundStarted_ = true;
                }

                soundListParamSet(sound_, 0x6E, value);
                if (std::fabs(lastMultiplier_) <= 0.01f && lastMultiplier_ != value) {
                    lastMultiplier_ = value;
                    sounds_.playItem(1, false, nullptr, 0, false, i64(0xFFFFFFFFu));

                    // 0x1013C960 calls 0x10039E60 with its final argument 0:
                    // the helper's tracked (+0x20) list, not its own (+0xC) list.
                    sounds_.listParamSet(false, 0x6E, value);
                }

                if (std::fabs(value) <= 0.01f && lastMultiplier_ != value) lastMultiplier_ = value;
            } else if (sample) {
                // 0x1013CB50 / 0x1013C840, LIG_TypeGet (ABI 612).
                const i64 type = ai.LIG_TypeGet(light);
                if (type == 0 || type == 4) ai.MDF_Setf(light, (type == 0 ? 100 : 102) + (i == 3), 0, value);
            }
        }
    }

    if (!fxUpdate(dt, false)) curvesFinished_ = false;
}

bool GFX_LightAnim::fxUpdate(f32 dt, bool start) {
    // 0x1013CCE0 binds each FX object's first PAR and samples with dt=0.
    // 0x1013BDA0 visits the same live references after the light curves.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    bool finished = true;
    for (FxEmitters& fx : fx_) {
        zd_OBJ* target = nullptr;
        if (start) {
            if (fx.objectKey) target = g_ai_EngineInterface->zd_LevelObjectGet(fx.objectKey);
            fx.object = target ? ai.OBJ_ObjRefGet(target) : nullptr;
        } else if (fx.object) {
            target = ai.SCR_ObjRefResolve(fx.object);
        }

        if (!target) continue;
        zd_MDF* par = ai.OBJ_MDFGet(target, 10, 0);
        if (!par) continue;
        for (EmitterParams& emitter : fx.emitters) {
            if (start) emitter.time = 0.0f;
            if (!emitterUpdate(par, emitter, dt)) finished = false;
        }
    }

    return finished;
}

bool GFX_LightAnim::emitterUpdate(zd_MDF* par, EmitterParams& emitter, f32 dt) const {
    // 0x1013C760 uses the curve's own clock and looks up the emitter
    // by subsystem ID (the authored ID plus one), rather than by slot.
    if (!emitter.frequency) return true;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (emitter.time <= ai.MTH_FloatCurveMaxXGet(emitter.frequency)) {
        emitter.time += dt;
        const f32 frequency = ai.MTH_FloatCurve(emitter.frequency, emitter.time);
        const i64 sub = ai.MDF_Geti(par, 0x34, i64(emitter.id) + 1);
        ai.PAR_SubFX_Setf(sub, 0x1E, 0x1E, frequency);

        return false;
    }

    if (!loop_) return true;
    emitter.time = 0.0f;
    return false;
}

void GFX_LightAnim::stop() {
    // 0x1013C600: all copies fade from the first copy's current multiplier.
    stopping_ = true;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* source = lightIsOnObject_ ? object : copies_.empty() ? nullptr : ai.SCR_ObjRefResolve(copies_.front());
    if (source)
        if (zd_MDF* light = ai.OBJ_MDFGet(source, 9, 0)) stopMultiplier_ = ai.MDF_Getf(light, 1, 0);
}

void GFX_LightAnim::decayUpdate(f32 dt) {
#pragma clang fp contract(off)
    // 0x1013C390 uses a per-update 25% decay, not dt. The duration branch in
    // 0x1013BDA0 also runs before curve sampling, which can overwrite its multiplier.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (stopping_)
        stopMultiplier_ = -stopMultiplier_ * 0.25f + stopMultiplier_;
    else if (duration_ <= -1.0f)
        return;
    auto apply = [&](zd_OBJ* source) {
        if (!source) return;
        zd_MDF* light = ai.OBJ_MDFGet(source, 9, 0);
        if (!light) return;
        f32 v = stopping_ ? stopMultiplier_ : ai.MDF_Getf(light, 1, 0) + duration_ * 100.0f;
        const bool nonnegative = v >= 0;
        if (!nonnegative) v = 0;
        ai.MDF_Setf(light, 1, 0, v);
        ai.MDF_Setf(light, 100, 0, v);
        if (!stopping_ && nonnegative) ai.MDF_Setf(light, 101, 0, v);
        ai.MDF_Setf(light, 102, 0, v);
        ai.MDF_Setf(light, 103, 0, v);
    };

    if (stopping_ || duration_ <= 0) {
        if (lightIsOnObject_)
            apply(object);
        else
            for (zd_OBJRef* ref : copies_) apply(ai.SCR_ObjRefResolve(ref));
    }

    if (!stopping_) duration_ -= dt;
}

}  // namespace rabbids
