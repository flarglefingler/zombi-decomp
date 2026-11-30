#include "K3D/MaterialAnimation/MaterialAnimation.h"

#include <algorithm>
#include <set>
#include <string>
#include <tuple>

#include "K3D/Scene.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"

// MaterialAnimation (source): the material animation instances the gamecode drives with the MATANIM_* natives.
//   MatAnimLayer      the copy of a .mta layer an instance owns: SplashRabbids' parameters and clock (0x501310,
//                     0x500CA0, 0x503580), a SkyMat's four-float colours (0x4D61F0), a PostProcessMask's enable
//                     (0x4F3B90) and a Projector layer's projections.
//   MatAnimInstance   the layers of one .mat entry and of its libraries (0x4EB000), the sets and gets by level
//                     (0x499850, 0x4997B0, 0x499D00, 0x499C30), the draw copy; matAnimCustomBits walks the groups
//                     without making an instance (0x4D2610).
//   MatAnimCommands   the render command list: the sets are posted to it and run at the next render's start.
// Was: material_anim_layer.h / material_anim_layer.cpp (MatAnimLayer) +
// material_anim.h / material_anim.cpp (MatAnimInstance, matAnimCustomBits) +
// material_anim_commands.h / material_anim_commands.cpp (MatAnimCommands).
// Specified in docs/formats/material.md (Material animation instances) and docs/gameplay/gore.md 7.

namespace LyN::K3D {

namespace {

// The levels of the sets and gets
constexpr u32 kEveryLayer = 0xFFFFFFFFu;   // a set's level -1: every layer of the instance
constexpr u32 kLevelBits = 0xFFFF;        // a level is its low 16 bits (0x499850, 0x4997B0, 0x499D00, 0x499C30)
constexpr u32 kLevelEnable = 0x10000001;  // SetInt / GetInt: the layer's activity (+0x08 bit 0, inverted)
constexpr u32 kLevelCount = 0x10000002;   // GetInt: the instance's layer count

// SplashRabbids' parameters (0x501310 / 0x500CA0)
constexpr u32 kSlot0Alpha = 0x10006;       // +0x7C (BasicRabbids' +0x78: its diffuse colour's alpha)
constexpr u32 kClock = 0x1C;               // +0x50
constexpr u32 kThreshold = 0x1D;           // +0xF8 (the read: the curve +0xF4 at the clock)
constexpr u32 kOpacity = 0x1E;             // +0x100 (+0xFC)
constexpr u32 kSpeedU = 0x1F;              // +0x108 (+0x104)
constexpr u32 kSpeedV = 0x20;              // +0x110 (+0x10C)
constexpr u32 kProjectionCount = 0xB0101;  // Projector's GetInt (0x4FD740): +0x90

// VertexLitTransparency's colour alpha (+0x1C0): ids 2, 0x10006 and 0x10024 (0x4F6120 / 0x4F64E0)
constexpr bool isVertexLitAlpha(u32 param) { return param == 2 || param == 0x10006 || param == 0x10024; }

// The curve slots of a SplashRabbids layer: f4_Curves and the values behind them (+0xF8 .. +0x110)
constexpr int kThresholdIndex = 0;
constexpr int kOpacityIndex = 1;
constexpr int kSpeedUIndex = 2;
constexpr int kSpeedVIndex = 3;

// The clock's wrap without a period of its own (SplashFlags::kClockPeriod), in seconds (0x503580)
constexpr f32 kDefaultClockWrap = 256.0f;

// SkyMat's four-float parameters (vt+0x74, 0x4D61F0): the top-level colours, then the four layer colours in order
constexpr u32 kSkySunColor = 0x80001;
constexpr u32 kSkyColorUp = 0x80008;
constexpr u32 kSkyColorDown = 0x80009;
constexpr u32 kSkyColorBack = 0x80010;
constexpr u32 kSkyHaloColor = 0x80012;
constexpr u32 kSkyLayerColorFirst = 0x80015;
constexpr u32 kSkyLayerColorLast = 0x80018;

constexpr int kFloat4Size = 4;  // the components of a four-float parameter

// PostProcessMask's SetInt (0x4F3B90): the enable at +0x180
constexpr u32 kPostProcessMaskEnable = 0x1000001;

// The copies of the layers of an .mta (each layer's vt+0x4C)
void copyLayers(std::vector<MatAnimLayer>& out, const std::shared_ptr<const Material>& mta, u32 mtaKey,
                Assets& assets) {
    for (size_t i = 0; i < mta->layers.size(); i++) {
        const MaterialLayer& layer = mta->layers[i];
        std::shared_ptr<const Curve> curves[MatAnimLayer::kCurveCount];

        if (layer.isClass("SplashRabbids"))
            for (int k = 0; k < MatAnimLayer::kCurveCount; k++)
                if (layer.splash.curves[k].key) curves[k] = assets.curve(layer.splash.curves[k].key);

        out.emplace_back(mta, mtaKey, u16(i), curves);
    }
}

// The level `level` of an instance as 0x499850 / 0x4997B0 / 0x499D00 / 0x499C30 take it: its low 16
// bits, clamped to the last layer
u16 clampLevel(u32 level, size_t count) {
    const u32 lowBits = level & kLevelBits;
    return u16(lowBits >= count ? count - 1 : lowBits);
}

}  // namespace

std::shared_ptr<MatAnimInstance> MatAnimInstance::create(const std::vector<u32>& mat, u32 sub, Assets& assets,
                                                         MatAnimCommands* commands, u32 specifiedMaterial) {
    // 0x4EA700: the entry exists, is loaded and has layers
    if (sub >= mat.size() || !mat[sub]) return nullptr;

    const u32 materialKey = specifiedMaterial ? specifiedMaterial : mat[sub];
    auto mta = assets.material(materialKey);
    if (!mta || mta->layers.empty()) return nullptr;

    auto instance = std::make_shared<MatAnimInstance>();
    instance->commands_ = commands;
    instance->mtaKey_ = materialKey;

    // 0x499DF0 -> 0x499B30: the .mta's header and its layers' copies. [I] A layer after one of a
    // class the engine can't read to its end is missing (docs/formats/material.md: none of the zombies',
    // survivors' or weapons' materials or libraries has one)
    copyLayers(instance->layers_, mta, materialKey, assets);

    // 0x4EB000: each of the .mta's layers that names a sub-material appends every layer of every .mta
    // of it (0x4EA9F0(inst, -1): the library's entries in order, empty ones skipped)
    for (const MaterialLayer& layer : mta->layers) {
        if (!layer.subMaterialKey) continue;

        auto library = assets.materialList(layer.subMaterialKey);
        if (!library) continue;

        for (u32 key : *library) {
            if (!key) continue;
            if (auto libraryMaterial = assets.material(key))
                copyLayers(instance->layers_, libraryMaterial, key, assets);
        }
    }

    // (0x499E70: the instance's pass mask from its layers, +0x14; nothing here needs it)
    return instance;
}

void MatAnimInstance::setInt(u32 level, u32 param, i32 value) {
    // 0x499850
    auto setLayer = [&](MatAnimLayer& layer) {
        if (param == kLevelEnable) {
            layer.flags =
                value == 0 ? (layer.flags | MatAnimLayer::kInactiveFlag) : (layer.flags & ~MatAnimLayer::kInactiveFlag);
        } else {
            layer.setInt(param, value);
        }
        // (then vt+0x44; on an activity change the pass mask +0x14 again, 0x499AA0, the render
        // instance's vt+0x10 and its container's mask bit, 0x4EABD0: nothing here needs them)
    };

    if (level == kEveryLayer) {
        for (MatAnimLayer& layer : layers_) setLayer(layer);
    } else if (!layers_.empty()) {
        setLayer(layers_[clampLevel(level, layers_.size())]);
    }
}

void MatAnimInstance::setFloat(u32 level, u32 param, f32 value) {
    // 0x4997B0
    if (level == kEveryLayer) {
        for (MatAnimLayer& layer : layers_) layer.setFloat(param, value);
    } else if (!layers_.empty()) {
        layers_[clampLevel(level, layers_.size())].setFloat(param, value);
    }
}

void MatAnimInstance::setFloat4(u32 level, u32 param, const f32 value[4]) {
    // Render-list command 6 (0x4EAEC0 -> 0x4996D0): -1 broadcasts,
    // otherwise the low 16 bits select a layer and clamp to the last.
    if (level == kEveryLayer) {
        for (MatAnimLayer& layer : layers_) layer.setFloat4(param, value);
    } else if (!layers_.empty()) {
        layers_[clampLevel(level, layers_.size())].setFloat4(param, value);
    }
}

i32 MatAnimInstance::getInt(u32 level, u32 param) const {
    // 0x499D00
    if (layers_.empty()) return -1;

    const MatAnimLayer& layer = layers_[clampLevel(level, layers_.size())];
    if (param == kLevelEnable) return layer.active() ? 1 : 0;
    if (param == kLevelCount) return i32(layers_.size());

    return layer.getInt(param);
}

f32 MatAnimInstance::getFloat(u32 level, u32 param) const {
    // 0x499C30
    if (layers_.empty()) return -1.0f;
    return layers_[clampLevel(level, layers_.size())].getFloat(param);
}

i32 MatAnimInstance::customBitsGet(i64 level) const {
    // 0x4D2710: the level's low 32 bits, signed and unsigned against the count
    const i32 layerIndex = i32(level);
    if (layerIndex < 0 || size_t(layerIndex) >= layers_.size()) return 0;
    return i32(layers_[size_t(layerIndex)].group());
}

void MatAnimInstance::addProjDesc(i32 level, const TextureProjectorDesc& desc, i32 rank, bool attach) {
    // 0x4EAF80: the level from 0 to the last; 0x499A30 then takes its low 16 bits (clamped to the last)
    if (level < 0 || u32(level) >= layers_.size()) return;
    layers_[clampLevel(u32(level), layers_.size())].addProjDesc(desc, rank, attach, renderInstance_);
}

void MatAnimInstance::update(f32 dt) {
    for (MatAnimLayer& layer : layers_) layer.update(dt, renderInstance_);  // 0x499E80
}

MatAnimDraw MatAnimInstance::draw(u32 sub) const {
    MatAnimDraw result;
    drawInto(sub, result);
    return result;
}

void MatAnimInstance::drawInto(u32 sub, MatAnimDraw& out) const {
    out.sub = sub;
    out.layers.clear();
    out.layers.reserve(layers_.size());

    for (const MatAnimLayer& layer : layers_) {
        MatAnimDraw::Layer drawLayer;
        drawLayer.mtaKey = layer.mtaKey();
        drawLayer.index = layer.index();
        drawLayer.active = layer.active();
        drawLayer.splash = layer.splash();
        drawLayer.maskEnabled = layer.maskEnabled();
        std::copy(layer.curves(), layer.curves() + MatAnimLayer::kCurveCount, drawLayer.curves);
        drawLayer.colorAlpha = layer.colorAlpha();
        drawLayer.sky = layer.sky();

        if (const MatAnimProjector* projector = layer.projector(); projector && projector->draw().count)
            drawLayer.projector = std::make_shared<MatAnimProjectorDraw>(projector->draw());

        out.layers.push_back(drawLayer);
    }
}

i32 matAnimCustomBits(const std::vector<u32>& mat, u32 sub, i64 level, Assets& assets) {
    // 0x4D2610
    if (sub >= mat.size() || !mat[sub]) return 0;

    auto mta = assets.material(mat[sub]);
    if (!mta) return 0;

    i32 remaining = i32(level);
    const i32 ownCount = i32(mta->layers.size());

    // (unsigned: a negative level is past the last)
    if (remaining < ownCount) return remaining >= 0 ? i32(mta->layers[size_t(remaining)].groupId) : 0;
    remaining -= ownCount;

    for (const MaterialLayer& namingLayer : mta->layers) {
        if (!namingLayer.subMaterialKey) continue;

        auto library = assets.materialList(namingLayer.subMaterialKey);
        if (!library) continue;

        for (u32 key : *library) {
            auto libraryMaterial = key ? assets.material(key) : nullptr;
            if (!libraryMaterial) continue;

            const i32 libraryCount = i32(libraryMaterial->layers.size());
            if (remaining < libraryCount) return i32(libraryMaterial->layers[size_t(remaining)].groupId);
            remaining -= libraryCount;
        }
    }

    return 0;
}

void MatAnimCommands::postSetFloat(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, f32 value) {
    Message message;
    message.target = instance.get();
    message.kind = Message::Kind::SetFloat;
    message.instance = std::move(instance);
    message.level = level;
    message.param = param;
    message.floats[0] = value;
    pending_.push_back(std::move(message));
}

void MatAnimCommands::postSetFloat4(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param,
                                    const f32 value[4]) {
    Message message;
    message.target = instance.get();
    message.kind = Message::Kind::SetFloat4;
    message.instance = std::move(instance);
    message.level = level;
    message.param = param;
    std::copy(value, value + kFloat4Size, message.floats);
    pending_.push_back(std::move(message));
}

void MatAnimCommands::postSetInt(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, i32 value) {
    Message message;
    message.target = instance.get();
    message.kind = Message::Kind::SetInt;
    message.instance = std::move(instance);
    message.level = level;
    message.param = param;
    message.integer = value;
    pending_.push_back(std::move(message));
}

void MatAnimCommands::postWords(const void* target, WordsFunction function, void* context, u32 firstWord,
                                u32 secondWord, u32 thirdWord) {
    Message message;
    message.target = target;
    message.kind = Message::Kind::Words;
    message.function = function;
    message.context = context;
    message.level = firstWord;
    message.param = secondWord;
    message.integer = i32(thirdWord);
    pending_.push_back(std::move(message));
}

void MatAnimCommands::run() {
    // 0xB60CF0 runs the list up to its end as it was when it started (each message's target's
    // vt+8), so a message posted meanwhile waits for the next render. The list that ran is kept, emptied, for the
    // next one (a run reached from inside a message finds it taken and makes its own).
    std::vector<Message> messages = std::move(spare_);
    messages.clear();
    messages.swap(pending_);

    for (Message& message : messages) {
        switch (message.kind) {
            case Message::Kind::Call:
                message.command();
                break;
            case Message::Kind::SetFloat:
                message.instance->setFloat(message.level, message.param, message.floats[0]);
                break;
            case Message::Kind::SetFloat4:
                message.instance->setFloat4(message.level, message.param, message.floats);
                break;
            case Message::Kind::SetInt:
                message.instance->setInt(message.level, message.param, message.integer);
                break;
            case Message::Kind::Words:
                message.function(message.context, message.level, message.param, u32(message.integer));
                break;
        }
    }

    messages.clear();
    spare_ = std::move(messages);
}

void MatAnimCommands::forget(const void* target) {
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                  [&](const Message& message) { return message.target == target; }),
                   pending_.end());
}

MatAnimLayer::MatAnimLayer(std::shared_ptr<const Material> mta, u32 mtaKey, u16 index,
                           const std::shared_ptr<const Curve> curves[kCurveCount])
    : mta_(std::move(mta)), mtaKey_(mtaKey), index_(index) {
    const MaterialLayer& layer = source();
    flags = layer.headerFlags;
    splash_ = layer.isClass("SplashRabbids");
    if (splash_) {
        for (int k = 0; k < kCurveCount; k++) {
            values_[k] = layer.splash.curves[k].value;
            curves_[k] = curves[k];
        }

        if (!layer.slotParams.empty()) colorAlpha_ = layer.slotParams[0].color[3];
    }

    // BasicRabbids' own parameter 0x10006 is the diffuse colour's alpha (+0x78: 0x4FFA20 stores it, the shader key
    // builder 0x4FFDC0 multiplies it into the diffuse multiplier's alpha; 0x4FF940 sets it with the colour), and
    // VertexLitTransparency's the colour's alpha too (+0x1C0: 0x4F64E0 for ids 2, 0x10006 and 0x10024)
    basic_ = layer.isClass("BasicRabbids");
    vertexLit_ = layer.isClass("VertexLitTransparency");
    if (basic_ && !layer.slotParams.empty()) colorAlpha_ = layer.slotParams[0].color[3];
    if (vertexLit_) colorAlpha_ = layer.vertexTransparency.color[3];

    if (layer.isClass("PostProcessMask")) maskEnabled_ = layer.postProcessMask.enabled != 0;
    if (layer.isClass("Projector")) projector_ = std::make_unique<MatAnimProjector>();
    if (layer.isClass("SkyMat")) sky_ = layer.sky;  // vt+0x4C copies the source layer
}

bool MatAnimLayer::setFloat4(u32 param, const f32 value[4]) {
    // SkyMat vt+0x74 (0x4D61F0): top-level RGB slots are stored in reverse
    // order; the four layer colours at +0xD0/+0xF0/+0x110/+0x130 are in order.
    if (!sky_) return true;  // base layer handler 0x4ED7A0

    f32* topColor = nullptr;
    switch (param) {
        case kSkySunColor:
            topColor = sky_->sunColor;
            break;
        case kSkyColorUp:
            topColor = sky_->colorUp;
            break;
        case kSkyColorDown:
            topColor = sky_->colorDown;
            break;
        case kSkyColorBack:
            topColor = sky_->colorBack;
            break;
        case kSkyHaloColor:
            topColor = sky_->haloColor;
            break;
        default:
            break;
    }

    if (topColor) {
        topColor[0] = value[2];
        topColor[1] = value[1];
        topColor[2] = value[0];
        return true;
    }

    if (param >= kSkyLayerColorFirst && param <= kSkyLayerColorLast) {
        std::copy_n(value, kFloat4Size, sky_->layers[param - kSkyLayerColorFirst].color);
        return true;
    }

    return true;  // the SkyMat handler delegates to the base class
}

// ZD_LOG_MATANIM_PARAMS: a parameter a layer's class does not mirror (BasicRabbids' own 0x4FF5E0 / 0x4FFA20, SplashRabbids'
// UV mapper 0x4ECB50 / 0x4EC900, every other class's base answers), once for each class, call and id: the census that says
// which of them a shipped run reaches (docs/open-traces/a-rendering.md OT-0087)
static void logUnmirrored(u32 mtaKey, const MaterialLayer& layer, const char* call, u32 param) {
    if (!Gear::traceOn(Gear::Channel::MatAnimParams)) return;

    static std::set<std::tuple<std::string, std::string, u32>> seen;
    if (!seen.insert({layer.className, call, param}).second) return;

    Gear::traceWrite(Gear::Channel::MatAnimParams,
                     "matanim: %s %s 0x%X reaches a layer the engine does not mirror (%08X)\n", layer.className.c_str(),
                     call, param, mtaKey);
}

f32 MatAnimLayer::curveAt(int curveIndex) const {
    // 0x500BA0 (threshold), 0x500BE0 (opacity): the curve at the clock, else the value; 0x500C20 (U),
    // 0x500C60 (V): the curve at the clock, else the speed x the clock (0xB61450 evaluates)
    if (curves_[curveIndex]) return curves_[curveIndex]->evaluate(clock_);
    return curveIndex < kSpeedUIndex ? values_[curveIndex] : values_[curveIndex] * clock_;
}

f32 MatAnimLayer::getFloat(u32 param) const {
    if (!splash_) {  // 0x4ED740 for the classes that answer as the base does
        if (basic_ && param == kSlot0Alpha) return colorAlpha_;  // 0x4FF5E0: +0x78
        if (vertexLit_ && isVertexLitAlpha(param)) return colorAlpha_;  // 0x4F6120: +0x1C0
        if (!projector_) logUnmirrored(mtaKey_, source(), "GetFloat", param);
        return -1.0f;
    }

    // 0x500CA0
    switch (param) {
        case kSlot0Alpha:
            return colorAlpha_;
        case kClock:
            return clock_;
        case kThreshold:
            return curveAt(kThresholdIndex);
        case kOpacity:
            return curveAt(kOpacityIndex);
        case kSpeedU:
            return curveAt(kSpeedUIndex);
        case kSpeedV:
            return curveAt(kSpeedVIndex);
        default:
            break;
    }

    // [I] The parameters SplashRabbids hands its UV mapper (0x4ECB50 / 0x4EC900 on +0x160: a modifier's scale,
    // translation or rotation, made when missing, 0x4ED130) aren't mirrored; nothing in the gamecode that's
    // implemented sets them (OT-0087, T44 (3))
    logUnmirrored(mtaKey_, source(), "GetFloat", param);
    return -1.0f;  // 0x4EC900 found nothing: 0x4ED740
}

bool MatAnimLayer::setFloat(u32 param, f32 value) {
    if (!splash_) {  // 0x5F7880 for the classes that answer as the base does
        if ((basic_ && param == kSlot0Alpha) || (vertexLit_ && isVertexLitAlpha(param))) {
            colorAlpha_ = value;  // 0x4FFA20: +0x78, 0x4F64E0: +0x1C0
            return true;
        }

        if (!projector_) logUnmirrored(mtaKey_, source(), "SetFloat", param);
        return true;
    }

    // 0x501310
    switch (param) {
        case kSlot0Alpha:
            colorAlpha_ = value;
            return true;
        case kClock:
            clock_ = value;
            return true;
        case kThreshold:
            values_[kThresholdIndex] = value;
            return true;
        case kOpacity:
            values_[kOpacityIndex] = value;
            return true;
        case kSpeedU:
            values_[kSpeedUIndex] = value;
            return true;
        case kSpeedV:
            values_[kSpeedVIndex] = value;
            return true;
        default:
            break;
    }

    // [I] The UV mapper's parameters aren't mirrored (see GetFloat above; OT-0087)
    logUnmirrored(mtaKey_, source(), "SetFloat", param);
    return true;  // 0x4ECB50 took nothing: 0x5F7880
}

i32 MatAnimLayer::getInt(u32 param) const {
    if (projector_ && param == kProjectionCount) return i32(projector_->count());  // 0x4FD740
    logUnmirrored(mtaKey_, source(), "GetInt", param);
    return -1;  // 0x4ED770, SplashRabbids' too
}

bool MatAnimLayer::setInt(u32 param, i32 value) {
    // PostProcessMask's (0x4F3B90): 0x1000001 sets its enable (+0x180, value != 0), the rest the base class's
    if (source().isClass("PostProcessMask") && param == kPostProcessMaskEnable) {
        maskEnabled_ = value != 0;
        return true;  // 0x4F3B90 returns 1
    }

    logUnmirrored(mtaKey_, source(), "SetInt", param);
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
    namespace Flags = SplashFlags;
    const SplashParams& params = source().splash;
    if (params.flags & Flags::kParticleTime) {
        std::fill(curvesNow_, curvesNow_ + kCurveCount, 0.0f);
        return;
    }

    if (active()) {
        if (params.flags & Flags::kClockRuns) clock_ += dt;

        f32 clockNow = clock_;
        if (!(params.flags & Flags::kClockPeriod)) {
            if (clockNow > kDefaultClockWrap) {
                do {
                    clockNow -= kDefaultClockWrap;
                } while (clockNow > kDefaultClockWrap);
                clock_ = clockNow;
            }
        } else if (params.period > 0.0f &&
                   clockNow > params.period) {  // (a period of 0 would loop for ever: none is shipped)
            do {
                clockNow -= params.period;
            } while (clockNow > params.period);
            clock_ = clockNow;
        }
    }

    for (int k = 0; k < kCurveCount; k++) curvesNow_[k] = curveAt(k);
}

}  // namespace LyN::K3D
