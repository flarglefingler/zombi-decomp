#include "Rabbids/Effects/SynchronizedBlink.h"

#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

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
