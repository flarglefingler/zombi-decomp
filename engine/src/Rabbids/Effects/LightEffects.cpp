#include "Rabbids/Effects/LightEffects.h"

#include <cmath>
#include <utility>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

// LightEffects (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   GFX_LightAnim.cpp                             (no class of its own)
//   SynchronizedBlink.cpp                         (no class of its own)

namespace Rabbids {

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

        m_FXs.push_back(std::move(fx));
    }

    const size_t count = values.arraySize("m_Lights_Objects");
    for (size_t i = 0; i < count; i++)
        if (const auto key = values.keyElement("m_Lights_Objects", i); key && *key) lightTemplates_.push_back(*key);
}

void GFX_LightAnim::init() {
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
}

void GFX_LightAnim::copiesDestroy() {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (OBJRef* ref : copies_)
        if (OBJ* copy = ref ? ai.SCR_ObjRefResolve(ref) : nullptr) ai.OBJ_DestroyRequest(copy);
    copies_.clear();
    lights_.clear();
}

void GFX_LightAnim::start() {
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
        const f32 offsetLength = std::sqrt(Gear::dot(lightOffset_, lightOffset_));
        for (u32 key : lightTemplates_) {
            OBJ* tpl = g_ai_EngineInterface->objectGet(key);
            if (!tpl) continue;
            const Gear::Vec3 base = object->posGet();
            const Gear::Vec3 pos = base - direction_ * offsetLength;  // 0x1013CCE0
            OBJ* copy = ai.OBJ_Duplicate(tpl);

            if (!copy) continue;
            copies_.push_back(ai.OBJ_ObjRefGet(copy));
            ai.OBJ_ControlRenderSet(copy, 1);
            ai.OBJ_ControlApplySet(copy, 1);
            if (MDF* light = ai.OBJ_MDFGet(copy, 9, 0)) {
                ai.MDF_ControlRenderSet(light, 1);
                ai.MDF_ControlApplySet(light, 1);
                lights_.push_back(light);
            }

            // 0x1013CCE0: duplicate and enable first, then object vt+0x1C sets position.
            copy->posSet(&pos);
        }
    }

    if (MDF* light = ai.OBJ_MDFGet(object, 9, 0)) lights_.push_back(light);

    fxUpdate(0.0f, true);
}

void GFX_LightAnim::update(f32 dt) {
    // 0x1013BDA0 -> 0x1013C960 / 0x1013CB50 / 0x1013C840. Each light shares the four
    // animation clocks; the original advances a clock by dt / light count while visiting it.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    decayUpdate(dt);
    if (stopping_) return;
    if (curvesFinished_) return;
    curvesFinished_ = curves_[1] == nullptr;  // [I] colour curves remain T67; none on the flare.
    for (MDF* light : lights_) {
        for (int i : {0, 2, 3}) {
            MathCurve* curve = curves_[i];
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
    for (FxEmitters& fx : m_FXs) {
        OBJ* target = nullptr;
        if (start) {
            if (fx.objectKey) target = g_ai_EngineInterface->levelObjectGet(fx.objectKey);
            fx.object = target ? ai.OBJ_ObjRefGet(target) : nullptr;
        } else if (fx.object) {
            target = ai.SCR_ObjRefResolve(fx.object);
        }

        if (!target) continue;
        MDF* par = ai.OBJ_MDFGet(target, 10, 0);
        if (!par) continue;
        for (EmitterParams& emitter : fx.emitters) {
            if (start) emitter.time = 0.0f;
            if (!emitterUpdate(par, emitter, dt)) finished = false;
        }
    }

    return finished;
}

bool GFX_LightAnim::emitterUpdate(MDF* par, EmitterParams& emitter, f32 dt) const {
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
    OBJ* source = lightIsOnObject_ ? object : copies_.empty() ? nullptr : ai.SCR_ObjRefResolve(copies_.front());
    if (source)
        if (MDF* light = ai.OBJ_MDFGet(source, 9, 0)) stopMultiplier_ = ai.MDF_Getf(light, 1, 0);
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
    auto apply = [&](OBJ* source) {
        if (!source) return;
        MDF* light = ai.OBJ_MDFGet(source, 9, 0);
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
            for (OBJRef* ref : copies_) apply(ai.SCR_ObjRefResolve(ref));
    }

    if (!stopping_) duration_ -= dt;
}

namespace {
// An object reference of the data: the object the level placed with that key, null once it's
// gone (the original tests the reference's object and count first; the engine resolved it when it
// applied the values, docs/deviations.md T9)
OBJ* referenced(u32 key) { return key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr; }
}  // namespace

SynchronizedBlink::SynchronizedBlink(const reflx::View& values) {
    // 0x1024C1B0: the reflected fields +0x30..+0x60
    const Tuning t(values, kClassName);
    m_Timer_Blink = t.f("m_Timer_Blink");
    m_Timer_Loop = t.b("m_Timer_Loop");
    m_Curve_Blink = curveGet(t.key("m_Curve_Blink"));
    for (size_t i = 0, n = values.arraySize("m_Struct_Light"); i < n; i++) {
        const reflx::View e = values.element("m_Struct_Light", i);
        lights_.push_back({e.keyField("m_Light_Object").value_or(0), e.f32Field("m_Light_InitValue").value_or(0)});
    }

    for (size_t i = 0, n = values.arraySize("m_Struct_Matanim"); i < n; i++) {
        const reflx::View e = values.element("m_Struct_Matanim", i);
        Matanim m{e.keyField("m_Matanim_Object").value_or(0), {}};
        for (size_t k = 0, layers = e.arraySize("m_Matanim_Layers"); k < layers; k++) {
            const reflx::View l = e.element("m_Matanim_Layers", k);
            m.layers.push_back({l.i32Field("m_Layer").value_or(0), l.f32Field("m_InitAlphaValue").value_or(0)});
        }

        matanims_.push_back(std::move(m));
    }

    for (size_t i = 0, n = values.arraySize("m_Lens_Object"); i < n; i++)
        m_Lens_Object.push_back(values.keyElement("m_Lens_Object", i).value_or(0));
}

void SynchronizedBlink::start() {
    // 0x1024BC70
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    time_ = 0;
    played_ = false;
    sounds_.init(object);
    sounds_.play(blink_, 0, object, 0, false, 0xFFFFFFFF, -1, -1, 0);
    for (Light& l : lights_)
        if (OBJ* o = referenced(l.object))
            if (MDF* light = ai.OBJ_MDFGet(o, 9, 0)) last_ = l.initValue = ai.MDF_Getf(light, 1, 0);
    for (Matanim& m : matanims_) {
        OBJ* o = referenced(m.object);
        MDF* visual = o ? ai.OBJ_MDFGet(o, 3, 0) : nullptr;
        if (!visual) continue;
        for (Layer& l : m.layers)
            if (const i64 inst = ai.MATANIM_CreateInstanceAnim(visual, l.layer))
                l.initAlpha = ai.MATANIM_GetFloat(inst, 0, 0x10006);
    }

    for (u32 key : m_Lens_Object)
        if (OBJ* o = referenced(key))
            if (MDF* lens = ai.OBJ_MDFGet(o, 0x53, 0)) ai.MDF_Setf(lens, 1, 0, 0.0f);
}

void SynchronizedBlink::blinkUpdate(f32 dt) {
    // 0x1024B810: the clock is tested before it runs, so a loop's last frame past the length only
    // rewinds it (the values stay as they were for that frame)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!m_Curve_Blink) return;
    if (m_Timer_Blink < time_) {
        if (m_Timer_Loop)
            time_ = 0;
        else
            ai.MDF_ControlApplySet(modifier, 0);

        return;
    }

    time_ += dt;
    f32 ratio = time_ / m_Timer_Blink;
    const f32 v = ai.MTH_FloatCurve(m_Curve_Blink, ratio);  // 0x10011490
    played_ = false;
    for (const Light& l : lights_) {
        OBJ* o = referenced(l.object);
        if (!o) continue;
        if (MDF* light = ai.OBJ_MDFGet(o, 9, 0)) ai.MDF_Setf(light, 1, 0, l.initValue * v);
        if (!played_) {
            sounds_.play(blink_, 0, object, 0, false, 0xFFFFFFFF, -1, -1, 0);
            played_ = true;
        }

        f32 r = ratio;  // (clamped to 0..1; it stays so for the next lights)
        if (ratio < 0.0f) r = 0.0f;
        if (1.0f - ratio < 0.0f) r = 1.0f;
        soundListParamSet(blink_, 0x6E, r);  // 0x10039E00
        played_ = true;
        ratio = r;

        // Item 1 when the value leaves or reaches (about) 0; the value is kept only then
        if ((std::fabs(last_) <= 0.01f && last_ != v) || (std::fabs(v) <= 0.01f && last_ != v)) {
            last_ = v;
            sounds_.playItem(1, false, nullptr, 0, false, 0xFFFFFFFF);  // 0x1003A180
            sounds_.listParamSet(false, 0x6E, r);                       // 0x10039E60: the tracked list
        }
    }

    for (const Matanim& m : matanims_) {
        OBJ* o = referenced(m.object);
        MDF* visual = o ? ai.OBJ_MDFGet(o, 3, 0) : nullptr;
        if (!visual) continue;
        for (const Layer& l : m.layers)
            if (const i64 inst = ai.MATANIM_CreateInstanceAnim(visual, l.layer))
                ai.MATANIM_SetFloat(inst, 0, 0x10006, l.initAlpha * v);
    }

    for (u32 key : m_Lens_Object)
        if (OBJ* o = referenced(key))
            if (MDF* lens = ai.OBJ_MDFGet(o, 0x53, 0)) ai.MDF_Setf(lens, 1, 0, v);
    if (!above_) {
        if (v >= 0.85f) {
            above_ = true;
            sounds_.playItem(2, false, nullptr, 0, false, 0xFFFFFFFF);  // 0x1003A180: the beep
        }
    } else if (v < 0.85f) {
        above_ = false;
    }
}

}  // namespace Rabbids
