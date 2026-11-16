#include "K3D/MaterialAnimation/material_anim_layer.h"

#include <algorithm>

#include "Gear/Logging/Log.h"

namespace LyN::K3D {

namespace {

// SplashRabbids' parameters (0x501310 / 0x500CA0)
constexpr u32 kSlot0Alpha = 0x10006;   // +0x7C
constexpr u32 kClock = 0x1C;           // +0x50
constexpr u32 kThreshold = 0x1D;       // +0xF8 (the read: the curve +0xF4 at the clock)
constexpr u32 kOpacity = 0x1E;         // +0x100 (+0xFC)
constexpr u32 kSpeedU = 0x1F;          // +0x108 (+0x104)
constexpr u32 kSpeedV = 0x20;          // +0x110 (+0x10C)
constexpr u32 kProjectionCount = 0xB0101;  // Projector's GetInt (0x4FD740): +0x90

// [I] The parameters SplashRabbids hands its UV mapper (0x4ECB50 / 0x4EC900 on +0x160: a modifier's
// scale, translation or rotation, made when missing, 0x4ED130) aren't mirrored; nothing in the gamecode
// that's implemented sets them. Logged once each.
void unmirrored(const char* what, u32 param) {
    static u32 logged[16] = {};
    for (u32& p : logged) {
        if (p == param + 1) return;
        if (p == 0) {
            p = param + 1;
            LOG_WARN("matanim: %s 0x%X isn't mirrored (the UV mapper's parameters)", what, param);
            return;
        }
    }
}

}  // namespace

MatAnimLayer::MatAnimLayer(std::shared_ptr<const Material> mta, u32 mtaKey, u16 index,
                           const std::shared_ptr<const Curve> curves[4])
    : mta_(std::move(mta)), mtaKey_(mtaKey), index_(index) {
    const MaterialLayer& l = source();
    flags = l.headerFlags;
    splash_ = l.isClass("SplashRabbids");
    if (splash_) {
        for (int k = 0; k < 4; k++) {
            values_[k] = l.splash.curves[k].value;
            curves_[k] = curves[k];
        }

        if (!l.slotParams.empty()) colorAlpha_ = l.slotParams[0].color[3];
    }

    if (l.isClass("PostProcessMask")) maskEnabled_ = l.postProcessMask.enabled != 0;
    if (l.isClass("Projector")) projector_ = std::make_unique<MatAnimProjector>();
    if (l.isClass("SkyMat")) sky_ = l.sky;  // vt+0x4C copies the source layer
}

bool MatAnimLayer::setFloat4(u32 param, const f32 value[4]) {
    // SkyMat vt+0x74 (0x4D61F0): top-level RGB slots are stored in reverse
    // order; the four layer colours at +0xD0/+0xF0/+0x110/+0x130 are in order.
    if (!sky_) return true;  // base layer handler 0x4ED7A0
    f32* top = nullptr;
    switch (param) {
        case 0x80001:
            top = sky_->sunColor;
            break;
        case 0x80008:
            top = sky_->colorUp;
            break;
        case 0x80009:
            top = sky_->colorDown;
            break;
        case 0x80010:
            top = sky_->colorBack;
            break;
        case 0x80012:
            top = sky_->haloColor;
            break;
        default:
            break;
    }

    if (top) {
        top[0] = value[2], top[1] = value[1], top[2] = value[0];
        return true;
    }

    if (param >= 0x80015 && param <= 0x80018) {
        std::copy_n(value, 4, sky_->layers[param - 0x80015].color);
        return true;
    }

    return true;  // the SkyMat handler delegates to the base class
}

f32 MatAnimLayer::curveAt(int k) const {
    // 0x500BA0 (threshold), 0x500BE0 (opacity): the curve at the clock, else the value; 0x500C20 (U),
    // 0x500C60 (V): the curve at the clock, else the speed x the clock (0xB61450 evaluates)
    if (curves_[k]) return curves_[k]->evaluate(clock_);
    return k < 2 ? values_[k] : values_[k] * clock_;
}

f32 MatAnimLayer::getFloat(u32 param) const {
    if (!splash_) return -1.0f;  // 0x4ED740 (BasicRabbids' own 0x4FF5E0 isn't mirrored: nothing reads it)

    // 0x500CA0
    switch (param) {
        case kSlot0Alpha:
            return colorAlpha_;
        case kClock:
            return clock_;
        case kThreshold:
            return curveAt(0);
        case kOpacity:
            return curveAt(1);
        case kSpeedU:
            return curveAt(2);
        case kSpeedV:
            return curveAt(3);
        default:
            break;
    }

    unmirrored("GetFloat", param);
    return -1.0f;  // 0x4EC900 found nothing: 0x4ED740
}

bool MatAnimLayer::setFloat(u32 param, f32 value) {
    if (!splash_) return true;  // 0x5F7880 (BasicRabbids' own 0x4FFA20 isn't mirrored)

    // 0x501310
    switch (param) {
        case kSlot0Alpha:
            colorAlpha_ = value;
            return true;
        case kClock:
            clock_ = value;
            return true;
        case kThreshold:
            values_[0] = value;
            return true;
        case kOpacity:
            values_[1] = value;
            return true;
        case kSpeedU:
            values_[2] = value;
            return true;
        case kSpeedV:
            values_[3] = value;
            return true;
        default:
            break;
    }

    unmirrored("SetFloat", param);
    return true;  // 0x4ECB50 took nothing: 0x5F7880
}

i32 MatAnimLayer::getInt(u32 param) const {
    if (projector_ && param == kProjectionCount) return i32(projector_->count());  // 0x4FD740
    return -1;  // 0x4ED770, SplashRabbids' too
}

bool MatAnimLayer::setInt(u32 param, i32 value) {
    // PostProcessMask's (0x4F3B90): 0x1000001 sets its enable (+0x180, value != 0), the rest the base class's
    if (source().isClass("PostProcessMask") && param == 0x1000001) {
        maskEnabled_ = value != 0;
        return true;  // 0x4F3B90 returns 1
    }

    return true;  // 0x5F7880, SplashRabbids' and Projector's (0x4FD970) too
}

i32 MatAnimLayer::addProjDesc(const TextureProjectorDesc& desc, i32 rank, bool attach,
                              const VisualModifier* renderInstance) {
    if (!projector_) return -1;  // 0x4ED7D0
    return projector_->addProjDesc(desc, rank, attach, renderInstance);
}

void MatAnimLayer::update(f32 dt, const VisualModifier* renderInstance) {
    if (projector_) {
        // 0x4FE8D0 (after 0x4EDA10, the draw set up again when it changed). FORCE_PROJECTION: the
        // loader clears it and nothing sets it
        projector_->update((source().projector.flags & ProjectorFlags::kForce) != 0, renderInstance);
        return;
    }

    // [I] the other classes' updates set up their draws (BasicRabbids 0x4EDA10): nothing kept here
    if (!splash_) return;

    // 0x503580
    namespace F = SplashFlags;
    const SplashParams& p = source().splash;
    if (p.flags & F::kParticleTime) {
        std::fill(curvesNow_, curvesNow_ + 4, 0.0f);
        return;
    }

    if (active()) {
        if (p.flags & F::kClockRuns) clock_ += dt;
        f32 c = clock_;
        if (!(p.flags & F::kClockPeriod)) {
            if (c > 256.0f) {
                do c -= 256.0f;
                while (c > 256.0f);
                clock_ = c;
            }
        } else if (p.period > 0.0f && c > p.period) {  // (a period of 0 would loop for ever: none is shipped)
            do c -= p.period;
            while (c > p.period);
            clock_ = c;
        }
    }

    for (int k = 0; k < 4; k++) curvesNow_[k] = curveAt(k);
}

}  // namespace LyN::K3D
