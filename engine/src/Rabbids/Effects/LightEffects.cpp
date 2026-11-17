#include "Rabbids/Effects/LightEffects.h"

#include <cmath>
#include <utility>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

// The gamecode's two light animators.
// GFX_LightAnim drives the light modifier of a muzzle flash or of a duplicated explosion light (multiplier and radius
// curves, the particle emitters' frequency curves, the light's sound) and fades it out when it is stopped.
// SynchronizedBlink makes a light, its materials' layers and its lens flares blink on a curve, with a beep each time
// the value rises past 0.85 (the doors' warning lights).
//
// Was: GFX_LightAnim.cpp, SynchronizedBlink.cpp.
// Specified by: docs/gameplay/scanner.md 5 (SynchronizedBlink), docs/deviations.md T9 and T67; the addresses below.

namespace Rabbids {

namespace {

// The classes of modifier the animators look up on an object (OBJ_MDFGet's second argument)
constexpr i64 kVisualClass = 3;        // the visual (its .mat entries' material layers)
constexpr i64 kLightClass = 9;         // the light modifier
constexpr i64 kParticleClass = 10;     // the particle (PAR) modifier
constexpr i64 kLensFlareClass = 0x53;  // [I] the lens flare modifier of the blink's m_Lens_Object (named by use)

// The parameters of the light modifier (MDF_Setf / MDF_Getf) and the lens flare's
constexpr i64 kLightMultiplier = 1;  // the light's multiplier (a lens flare's value too)
constexpr i64 kLightOmniNear = 100;  // an omni light's near radius
constexpr i64 kLightOmniFar = 101;   // an omni light's far radius
constexpr i64 kLightSpotNear = 102;  // a spot light's near radius
constexpr i64 kLightSpotFar = 103;   // a spot light's far radius
constexpr i64 kLightTypeOmni = 0;    // LIG_TypeGet: omni
constexpr i64 kLightTypeSpot = 4;    // LIG_TypeGet: spot

// The curves of GFX_LightAnim (curves_[...], time_[...])
constexpr int kMultiplierCurve = 0;
constexpr int kColorCurve = 1;
constexpr int kNearCurve = 2;
constexpr int kFarCurve = 3;

// The particle emitters (0x1013C760): MDF_Geti's parameter that finds a sub-system by its ID, the sub-system's
// frequency parameter
constexpr i64 kParticleSubSystemById = 0x34;
constexpr i64 kSubFxFrequencyParam = 0x1E;

// The light's sound kit: the parameter that follows the multiplier (0x1013C960, 0x1024B810: the light's kit and the
// blink's), and the items played
constexpr u32 kSoundLevelParameter = 0x6E;
constexpr i32 kLightStartSoundItem = 0;         // played at the start and once before the first multiplier
constexpr i32 kLightZeroSoundItem = 1;          // [I] played when the multiplier leaves or reaches (about) 0
constexpr i32 kBlinkSoundItem = 0;              // the blink's own item, played each frame
constexpr i32 kBlinkZeroSoundItem = 1;          // played when the value leaves or reaches (about) 0
constexpr i32 kBlinkBeepSoundItem = 2;          // the beep, when the value rises to 0.85
constexpr i64 kSoundPlayAllFlags = 0xFFFFFFFF;  // the helper's plays: every flag bit (SND_Play's)

// The material layer's parameter the blink drives (MATANIM_GetFloat / SetFloat): slot 0's colour alpha
constexpr i64 kMatAnimColorAlpha = 0x10006;

// The thresholds and factors of the animations
constexpr f32 kNearZero = 0.01f;       // "about 0": the multiplier or the blink's value near 0
constexpr f32 kBeepThreshold = 0.85f;  // the blink's value that makes the beep
constexpr f32 kNoDuration = -1.0f;     // duration_ at or below this: no duration is running
constexpr f32 kDecayFraction = 0.25f;  // the stopped light's multiplier falls by this part each update
constexpr f32 kDurationRate = 100.0f;  // [I] the duration's multiplier step per second (named by use)

void beforeDestroy(ai::Model* model) {
    if (auto* light = dynamic_cast<GFX_LightAnim*>(model)) light->copiesDestroy();
}

// An object reference of the data: the object the level placed with that key, null once it's
// gone (the original tests the reference's object and count first; the engine resolved it when it
// applied the values, docs/deviations.md T9)
OBJ* referenced(u32 key) { return key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr; }

}  // namespace

GFX_LightAnim::GFX_LightAnim(const reflx::View& values) {
    // 0x1013D520: reflected fields at +0x30, +0x38, +0x44, +0xD0..+0xF0.
    const Tuning tuning(values, kClassName);
    lightIsOnObject_ = tuning.readBool("m_LightIsOnObject");
    lightOffset_ = tuning.readVec3("m_Light_Offset");
    loop_ = tuning.readBool("m_Activate_Loop");
    curves_[kMultiplierCurve] = curveGet(tuning.readKey("m_Activate_MulFactor"));
    curves_[kColorCurve] = curveGet(tuning.readKey("m_Activate_LightColor"));
    curves_[kNearCurve] = curveGet(tuning.readKey("m_Activate_NearLight"));
    curves_[kFarCurve] = curveGet(tuning.readKey("m_Activate_FarLight"));

    // [I] The colour curve's MTH_ColorCurve / LIG_ColorSet remain T67.
    for (size_t i = 0, n = values.arraySize("m_FXs"); i < n; ++i) {
        const reflx::View fxValues = values.element("m_FXs", i);
        FxEmitters fx;
        fx.objectKey = fxValues.keyField("m_FX_Object").value_or(0);
        for (size_t j = 0, count = fxValues.arraySize("m_FX_EmitterParams"); j < count; ++j) {
            const reflx::View emitter = fxValues.element("m_FX_EmitterParams", j);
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
    for (f32& clock : time_) clock = 0;
    copies_.clear();
    lights_.clear();
    sounds_.init(object);
    sounds_.play(sound_, kLightStartSoundItem, object, 0, false, kSoundPlayAllFlags, -1, -1, 0);
    if (!lightIsOnObject_) {
        if (std::fabs(direction_.x) <= 1e-7f && std::fabs(direction_.y) <= 1e-7f && std::fabs(direction_.z) <= 1e-7f)
            direction_ = {0, 0, 1};

        const f32 offsetLength = std::sqrt(Gear::dot(lightOffset_, lightOffset_));
        for (u32 key : lightTemplates_) {
            OBJ* lightTemplate = g_ai_EngineInterface->objectGet(key);
            if (!lightTemplate) continue;
            const Gear::Vec3 objectPosition = object->posGet();
            const Gear::Vec3 copyPosition = objectPosition - direction_ * offsetLength;  // 0x1013CCE0
            OBJ* copy = ai.OBJ_Duplicate(lightTemplate);

            if (!copy) continue;
            copies_.push_back(ai.OBJ_ObjRefGet(copy));
            ai.OBJ_ControlRenderSet(copy, 1);
            ai.OBJ_ControlApplySet(copy, 1);
            if (MDF* light = ai.OBJ_MDFGet(copy, kLightClass, 0)) {
                ai.MDF_ControlRenderSet(light, 1);
                ai.MDF_ControlApplySet(light, 1);
                lights_.push_back(light);
            }

            // 0x1013CCE0: duplicate and enable first, then object vt+0x1C sets position.
            copy->posSet(&copyPosition);
        }
    }

    if (MDF* light = ai.OBJ_MDFGet(object, kLightClass, 0)) lights_.push_back(light);

    fxUpdate(0.0f, true);
}

void GFX_LightAnim::update(f32 dt) {
    // 0x1013BDA0 -> 0x1013C960 / 0x1013CB50 / 0x1013C840. Each light shares the four
    // animation clocks; the original advances a clock by dt / light count while visiting it.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    decayUpdate(dt);
    if (stopping_) return;
    if (curvesFinished_) return;
    curvesFinished_ = curves_[kColorCurve] == nullptr;  // [I] colour curves remain T67; none on the flare.
    for (MDF* light : lights_) {
        for (int curveIndex : {kMultiplierCurve, kNearCurve, kFarCurve}) {
            MathCurve* curve = curves_[curveIndex];
            if (!curve) continue;
            const f32 max = ai.MTH_FloatCurveMaxXGet(curve);
            f32 value = 0;
            const bool sample = time_[curveIndex] <= max;

            if (sample || loop_) curvesFinished_ = false;
            if (sample) {
                time_[curveIndex] += dt / f32(lights_.size());
                value = ai.MTH_FloatCurve(curve, time_[curveIndex]);
            } else if (loop_) {
                time_[curveIndex] = 0;  // 0x1013C960 / 0x1013CB50 / 0x1013C840: no sample on the reset frame
            }

            if (curveIndex == kMultiplierCurve) {
                if (sample) ai.MDF_Setf(light, kLightMultiplier, 0, value);

                // 0x1013C960: the light's kit tracks the multiplier as parameter 0x6E.
                if (!soundStarted_) {
                    sounds_.play(sound_, kLightStartSoundItem, object, 0, false, kSoundPlayAllFlags, -1, -1, 0);
                    soundStarted_ = true;
                }

                soundListParamSet(sound_, kSoundLevelParameter, value);
                if (std::fabs(lastMultiplier_) <= kNearZero && lastMultiplier_ != value) {
                    lastMultiplier_ = value;
                    sounds_.playItem(kLightZeroSoundItem, false, nullptr, 0, false, kSoundPlayAllFlags);

                    // 0x1013C960 calls 0x10039E60 with its final argument 0:
                    // the helper's tracked (+0x20) list, not its own (+0xC) list.
                    sounds_.listParamSet(false, kSoundLevelParameter, value);
                }

                if (std::fabs(value) <= kNearZero && lastMultiplier_ != value) lastMultiplier_ = value;
            } else if (sample) {
                // 0x1013CB50 / 0x1013C840, LIG_TypeGet (ABI 612).
                const i64 type = ai.LIG_TypeGet(light);
                if (type == kLightTypeOmni || type == kLightTypeSpot)
                    ai.MDF_Setf(light,
                                (type == kLightTypeOmni ? kLightOmniNear : kLightSpotNear) + (curveIndex == kFarCurve),
                                0, value);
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
        MDF* particles = ai.OBJ_MDFGet(target, kParticleClass, 0);
        if (!particles) continue;
        for (EmitterParams& emitter : fx.emitters) {
            if (start) emitter.time = 0.0f;
            if (!emitterUpdate(particles, emitter, dt)) finished = false;
        }
    }

    return finished;
}

bool GFX_LightAnim::emitterUpdate(MDF* particles, EmitterParams& emitter, f32 dt) const {
    // 0x1013C760 uses the curve's own clock and looks up the emitter
    // by subsystem ID (the authored ID plus one), rather than by slot.
    if (!emitter.frequency) return true;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (emitter.time <= ai.MTH_FloatCurveMaxXGet(emitter.frequency)) {
        emitter.time += dt;
        const f32 frequency = ai.MTH_FloatCurve(emitter.frequency, emitter.time);
        const i64 subSystem = ai.MDF_Geti(particles, kParticleSubSystemById, i64(emitter.id) + 1);
        ai.PAR_SubFX_Setf(subSystem, kSubFxFrequencyParam, kSubFxFrequencyParam, frequency);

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
    OBJ* source = nullptr;
    if (lightIsOnObject_)
        source = object;
    else if (!copies_.empty())
        source = ai.SCR_ObjRefResolve(copies_.front());

    if (source)
        if (MDF* light = ai.OBJ_MDFGet(source, kLightClass, 0))
            stopMultiplier_ = ai.MDF_Getf(light, kLightMultiplier, 0);
}

void GFX_LightAnim::decayUpdate(f32 dt) {
#pragma clang fp contract(off)
    // 0x1013C390 uses a per-update 25% decay, not dt. The duration branch in
    // 0x1013BDA0 also runs before curve sampling, which can overwrite its multiplier.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (stopping_)
        stopMultiplier_ = -stopMultiplier_ * kDecayFraction + stopMultiplier_;
    else if (duration_ <= kNoDuration)
        return;

    auto apply = [&](OBJ* source) {
        if (!source) return;
        MDF* light = ai.OBJ_MDFGet(source, kLightClass, 0);
        if (!light) return;
        f32 multiplier =
            stopping_ ? stopMultiplier_ : ai.MDF_Getf(light, kLightMultiplier, 0) + duration_ * kDurationRate;
        const bool nonnegative = multiplier >= 0;
        if (!nonnegative) multiplier = 0;
        ai.MDF_Setf(light, kLightMultiplier, 0, multiplier);
        ai.MDF_Setf(light, kLightOmniNear, 0, multiplier);
        if (!stopping_ && nonnegative) ai.MDF_Setf(light, kLightOmniFar, 0, multiplier);
        ai.MDF_Setf(light, kLightSpotNear, 0, multiplier);
        ai.MDF_Setf(light, kLightSpotFar, 0, multiplier);
    };

    if (stopping_ || duration_ <= 0) {
        if (lightIsOnObject_)
            apply(object);
        else
            for (OBJRef* ref : copies_) apply(ai.SCR_ObjRefResolve(ref));
    }

    if (!stopping_) duration_ -= dt;
}

SynchronizedBlink::SynchronizedBlink(const reflx::View& values) {
    // 0x1024C1B0: the reflected fields +0x30..+0x60
    const Tuning tuning(values, kClassName);
    m_Timer_Blink = tuning.readFloat("m_Timer_Blink");
    m_Timer_Loop = tuning.readBool("m_Timer_Loop");
    m_Curve_Blink = curveGet(tuning.readKey("m_Curve_Blink"));

    for (size_t i = 0, n = values.arraySize("m_Struct_Light"); i < n; i++) {
        const reflx::View entry = values.element("m_Struct_Light", i);
        lights_.push_back(
            {entry.keyField("m_Light_Object").value_or(0), entry.f32Field("m_Light_InitValue").value_or(0)});
    }

    for (size_t i = 0, n = values.arraySize("m_Struct_Matanim"); i < n; i++) {
        const reflx::View entry = values.element("m_Struct_Matanim", i);
        Matanim matanim{entry.keyField("m_Matanim_Object").value_or(0), {}};
        for (size_t k = 0, layers = entry.arraySize("m_Matanim_Layers"); k < layers; k++) {
            const reflx::View layer = entry.element("m_Matanim_Layers", k);
            matanim.layers.push_back(
                {layer.i32Field("m_Layer").value_or(0), layer.f32Field("m_InitAlphaValue").value_or(0)});
        }

        matanims_.push_back(std::move(matanim));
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
    sounds_.play(blink_, kBlinkSoundItem, object, 0, false, kSoundPlayAllFlags, -1, -1, 0);
    for (Light& entry : lights_)
        if (OBJ* lightObject = referenced(entry.object))
            if (MDF* light = ai.OBJ_MDFGet(lightObject, kLightClass, 0))
                last_ = entry.initValue = ai.MDF_Getf(light, kLightMultiplier, 0);

    for (Matanim& matanim : matanims_) {
        OBJ* matanimObject = referenced(matanim.object);
        MDF* visual = matanimObject ? ai.OBJ_MDFGet(matanimObject, kVisualClass, 0) : nullptr;
        if (!visual) continue;
        for (Layer& layer : matanim.layers)
            if (const i64 instance = ai.MATANIM_CreateInstanceAnim(visual, layer.layer))
                layer.initAlpha = ai.MATANIM_GetFloat(instance, 0, kMatAnimColorAlpha);
    }

    for (u32 key : m_Lens_Object)
        if (OBJ* lensObject = referenced(key))
            if (MDF* lens = ai.OBJ_MDFGet(lensObject, kLensFlareClass, 0)) ai.MDF_Setf(lens, kLightMultiplier, 0, 0.0f);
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
    const f32 value = ai.MTH_FloatCurve(m_Curve_Blink, ratio);  // 0x10011490
    played_ = false;
    for (const Light& entry : lights_) {
        OBJ* lightObject = referenced(entry.object);
        if (!lightObject) continue;
        if (MDF* light = ai.OBJ_MDFGet(lightObject, kLightClass, 0))
            ai.MDF_Setf(light, kLightMultiplier, 0, entry.initValue * value);

        if (!played_) {
            sounds_.play(blink_, kBlinkSoundItem, object, 0, false, kSoundPlayAllFlags, -1, -1, 0);
            played_ = true;
        }

        f32 clampedRatio = ratio;  // (clamped to 0..1; it stays so for the next lights)
        if (ratio < 0.0f) clampedRatio = 0.0f;
        if (1.0f - ratio < 0.0f) clampedRatio = 1.0f;
        soundListParamSet(blink_, kSoundLevelParameter, clampedRatio);  // 0x10039E00
        played_ = true;
        ratio = clampedRatio;

        // Item 1 when the value leaves or reaches (about) 0; the value is kept only then
        if ((std::fabs(last_) <= kNearZero && last_ != value) || (std::fabs(value) <= kNearZero && last_ != value)) {
            last_ = value;
            sounds_.playItem(kBlinkZeroSoundItem, false, nullptr, 0, false, kSoundPlayAllFlags);  // 0x1003A180
            sounds_.listParamSet(false, kSoundLevelParameter, clampedRatio);  // 0x10039E60: the tracked list
        }
    }

    for (const Matanim& matanim : matanims_) {
        OBJ* matanimObject = referenced(matanim.object);
        MDF* visual = matanimObject ? ai.OBJ_MDFGet(matanimObject, kVisualClass, 0) : nullptr;
        if (!visual) continue;
        for (const Layer& layer : matanim.layers)
            if (const i64 instance = ai.MATANIM_CreateInstanceAnim(visual, layer.layer))
                ai.MATANIM_SetFloat(instance, 0, kMatAnimColorAlpha, layer.initAlpha * value);
    }

    for (u32 key : m_Lens_Object)
        if (OBJ* lensObject = referenced(key))
            if (MDF* lens = ai.OBJ_MDFGet(lensObject, kLensFlareClass, 0))
                ai.MDF_Setf(lens, kLightMultiplier, 0, value);

    if (!above_) {
        if (value >= kBeepThreshold) {
            above_ = true;

            // 0x1003A180: the beep
            sounds_.playItem(kBlinkBeepSoundItem, false, nullptr, 0, false, kSoundPlayAllFlags);
        }
    } else if (value < kBeepThreshold) {
        above_ = false;
    }
}

}  // namespace Rabbids
