#include "K3D/MaterialAnimation/MaterialAnimation.h"

#include <algorithm>

#include "K3D/Scene.h"
#include "Gear/Logging/Log.h"

// MaterialAnimation (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   material_anim.cpp                  (no class of its own)
//   material_anim_commands.cpp         (no class of its own)
//   material_anim_layer.cpp            (no class of its own)

namespace LyN::K3D {

namespace {

constexpr u32 kLevelEnable = 0x10000001;  // SetInt / GetInt: the layer's activity (+0x08 bit 0, inverted)
constexpr u32 kLevelCount = 0x10000002;   // GetInt: the instance's layer count

// The copies of the layers of an .mta (each layer's vt+0x4C)
void copyLayers(std::vector<MatAnimLayer>& out, const std::shared_ptr<const Material>& mta, u32 mtaKey,
                Assets& assets) {
    for (size_t i = 0; i < mta->layers.size(); i++) {
        const MaterialLayer& l = mta->layers[i];
        std::shared_ptr<const Curve> curves[4];
        if (l.isClass("SplashRabbids"))
            for (int k = 0; k < 4; k++)
                if (l.splash.curves[k].key) curves[k] = assets.curve(l.splash.curves[k].key);
        out.emplace_back(mta, mtaKey, u16(i), curves);
    }
}

// The level `level` of an instance as 0x499850 / 0x4997B0 / 0x499D00 / 0x499C30 take it: its low 16
// bits, clamped to the last layer
u16 clampLevel(u32 level, size_t count) {
    const u32 l = level & 0xFFFF;
    return u16(l >= count ? count - 1 : l);
}

}  // namespace

std::shared_ptr<MatAnimInstance> MatAnimInstance::create(const std::vector<u32>& mat, u32 sub, Assets& assets,
                                                         MatAnimCommands* commands, u32 specifiedMaterial) {
    // 0x4EA700: the entry exists, is loaded and has layers
    if (sub >= mat.size() || !mat[sub]) return nullptr;
    const u32 materialKey = specifiedMaterial ? specifiedMaterial : mat[sub];
    auto mta = assets.material(materialKey);
    if (!mta || mta->layers.empty()) return nullptr;
    auto inst = std::make_shared<MatAnimInstance>();
    inst->commands_ = commands;
    inst->mtaKey_ = materialKey;

    // 0x499DF0 -> 0x499B30: the .mta's header and its layers' copies. [I] A layer after one of a
    // class the engine can't read to its end is missing (docs/formats/material.md: none of the zombies',
    // survivors' or weapons' materials or libraries has one)
    copyLayers(inst->layers_, mta, materialKey, assets);

    // 0x4EB000: each of the .mta's layers that names a sub-material appends every layer of every .mta
    // of it (0x4EA9F0(inst, -1): the library's entries in order, empty ones skipped)
    for (const MaterialLayer& l : mta->layers) {
        if (!l.subMaterialKey) continue;
        auto library = assets.materialList(l.subMaterialKey);
        if (!library) continue;
        for (u32 key : *library) {
            if (!key) continue;
            if (auto lib = assets.material(key)) copyLayers(inst->layers_, lib, key, assets);
        }
    }

    // (0x499E70: the instance's pass mask from its layers, +0x14; nothing here needs it)
    return inst;
}

void MatAnimInstance::setInt(u32 level, u32 param, i32 value) {
    // 0x499850
    auto set = [&](MatAnimLayer& l) {
        if (param == kLevelEnable) {
            l.flags = value == 0 ? (l.flags | 1) : (l.flags & ~1u);
        } else {
            l.setInt(param, value);
        }
        // (then vt+0x44; on an activity change the pass mask +0x14 again, 0x499AA0, the render
        // instance's vt+0x10 and its container's mask bit, 0x4EABD0: nothing here needs them)
    };

    if (level == 0xFFFFFFFFu) {
        for (MatAnimLayer& l : layers_) set(l);
    } else if (!layers_.empty()) {
        set(layers_[clampLevel(level, layers_.size())]);
    }
}

void MatAnimInstance::setFloat(u32 level, u32 param, f32 value) {
    // 0x4997B0
    if (level == 0xFFFFFFFFu) {
        for (MatAnimLayer& l : layers_) l.setFloat(param, value);
    } else if (!layers_.empty()) {
        layers_[clampLevel(level, layers_.size())].setFloat(param, value);
    }
}

void MatAnimInstance::setFloat4(u32 level, u32 param, const f32 value[4]) {
    // Render-list command 6 (0x4EAEC0 -> 0x4996D0): -1 broadcasts,
    // otherwise the low 16 bits select a layer and clamp to the last.
    if (level == 0xFFFFFFFFu) {
        for (MatAnimLayer& l : layers_) l.setFloat4(param, value);
    } else if (!layers_.empty()) {
        layers_[clampLevel(level, layers_.size())].setFloat4(param, value);
    }
}

i32 MatAnimInstance::getInt(u32 level, u32 param) const {
    // 0x499D00
    if (layers_.empty()) return -1;
    const MatAnimLayer& l = layers_[clampLevel(level, layers_.size())];
    if (param == kLevelEnable) return l.active() ? 1 : 0;
    if (param == kLevelCount) return i32(layers_.size());

    return l.getInt(param);
}

f32 MatAnimInstance::getFloat(u32 level, u32 param) const {
    // 0x499C30
    if (layers_.empty()) return -1.0f;
    return layers_[clampLevel(level, layers_.size())].getFloat(param);
}

i32 MatAnimInstance::customBitsGet(i64 level) const {
    // 0x4D2710: the level's low 32 bits, signed and unsigned against the count
    const i32 l = i32(level);
    if (l < 0 || size_t(l) >= layers_.size()) return 0;
    return i32(layers_[size_t(l)].group());
}

void MatAnimInstance::addProjDesc(i32 level, const TextureProjectorDesc& desc, i32 rank, bool attach) {
    // 0x4EAF80: the level from 0 to the last; 0x499A30 then takes its low 16 bits (clamped to the last)
    if (level < 0 || u32(level) >= layers_.size()) return;
    layers_[clampLevel(u32(level), layers_.size())].addProjDesc(desc, rank, attach, renderInstance_);
}

void MatAnimInstance::update(f32 dt) {
    for (MatAnimLayer& l : layers_) l.update(dt, renderInstance_);  // 0x499E80
}

MatAnimDraw MatAnimInstance::draw(u32 sub) const {
    MatAnimDraw d;
    drawInto(sub, d);
    return d;
}

void MatAnimInstance::drawInto(u32 sub, MatAnimDraw& d) const {
    d.sub = sub;
    d.layers.clear();
    d.layers.reserve(layers_.size());
    for (const MatAnimLayer& l : layers_) {
        MatAnimDraw::Layer dl;
        dl.mtaKey = l.mtaKey();
        dl.index = l.index();
        dl.active = l.active();
        dl.splash = l.splash();
        dl.maskEnabled = l.maskEnabled();
        std::copy(l.curves(), l.curves() + 4, dl.curves);
        dl.colorAlpha = l.colorAlpha();
        dl.sky = l.sky();
        if (const MatAnimProjector* p = l.projector(); p && p->draw().count)
            dl.projector = std::make_shared<MatAnimProjectorDraw>(p->draw());
        d.layers.push_back(dl);
    }
}

i32 matAnimCustomBits(const std::vector<u32>& mat, u32 sub, i64 level, Assets& assets) {
    // 0x4D2610
    if (sub >= mat.size() || !mat[sub]) return 0;
    auto mta = assets.material(mat[sub]);
    if (!mta) return 0;
    i32 l = i32(level);
    const i32 own = i32(mta->layers.size());

    // (unsigned: a negative level is past the last)
    if (l < own) return l >= 0 ? i32(mta->layers[size_t(l)].groupId) : 0;
    l -= own;
    for (const MaterialLayer& base : mta->layers) {
        if (!base.subMaterialKey) continue;
        auto library = assets.materialList(base.subMaterialKey);
        if (!library) continue;
        for (u32 key : *library) {
            auto lib = key ? assets.material(key) : nullptr;
            if (!lib) continue;
            const i32 n = i32(lib->layers.size());
            if (l < n) return i32(lib->layers[size_t(l)].groupId);
            l -= n;
        }
    }

    return 0;
}

void MatAnimCommands::postSetFloat(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, f32 value) {
    Message m;
    m.target = instance.get();
    m.kind = Message::Kind::SetFloat;
    m.instance = std::move(instance);
    m.level = level;
    m.param = param;
    m.floats[0] = value;
    pending_.push_back(std::move(m));
}

void MatAnimCommands::postSetFloat4(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param,
                                    const f32 value[4]) {
    Message m;
    m.target = instance.get();
    m.kind = Message::Kind::SetFloat4;
    m.instance = std::move(instance);
    m.level = level;
    m.param = param;
    std::copy(value, value + 4, m.floats);
    pending_.push_back(std::move(m));
}

void MatAnimCommands::postSetInt(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, i32 value) {
    Message m;
    m.target = instance.get();
    m.kind = Message::Kind::SetInt;
    m.instance = std::move(instance);
    m.level = level;
    m.param = param;
    m.integer = value;
    pending_.push_back(std::move(m));
}

void MatAnimCommands::postWords(const void* target, WordsFunction function, void* context, u32 a, u32 b, u32 c) {
    Message m;
    m.target = target;
    m.kind = Message::Kind::Words;
    m.function = function;
    m.context = context;
    m.level = a;
    m.param = b;
    m.integer = i32(c);
    pending_.push_back(std::move(m));
}

void MatAnimCommands::run() {
    // 0xB60CF0 runs the list up to its end as it was when it started (each message's target's
    // vt+8), so a message posted meanwhile waits for the next render. The list that ran is kept, emptied, for the
    // next one (a run reached from inside a message finds it taken and makes its own).
    std::vector<Message> messages = std::move(spare_);
    messages.clear();
    messages.swap(pending_);

    for (Message& m : messages) {
        switch (m.kind) {
            case Message::Kind::Call:
                m.command();
                break;
            case Message::Kind::SetFloat:
                m.instance->setFloat(m.level, m.param, m.floats[0]);
                break;
            case Message::Kind::SetFloat4:
                m.instance->setFloat4(m.level, m.param, m.floats);
                break;
            case Message::Kind::SetInt:
                m.instance->setInt(m.level, m.param, m.integer);
                break;
            case Message::Kind::Words:
                m.function(m.context, m.level, m.param, u32(m.integer));
                break;
        }
    }

    messages.clear();
    spare_ = std::move(messages);
}

void MatAnimCommands::forget(const void* target) {
    pending_.erase(
        std::remove_if(pending_.begin(), pending_.end(), [&](const Message& m) { return m.target == target; }),
        pending_.end());
}

namespace {

// SplashRabbids' parameters (0x501310 / 0x500CA0)
constexpr u32 kSlot0Alpha = 0x10006;   // +0x7C
constexpr u32 kClock = 0x1C;           // +0x50
constexpr u32 kThreshold = 0x1D;       // +0xF8 (the read: the curve +0xF4 at the clock)
constexpr u32 kOpacity = 0x1E;         // +0x100 (+0xFC)
constexpr u32 kSpeedU = 0x1F;          // +0x108 (+0x104)
constexpr u32 kSpeedV = 0x20;          // +0x110 (+0x10C)
constexpr u32 kProjectionCount = 0xB0101;  // Projector's GetInt (0x4FD740): +0x90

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

    // [I] The parameters SplashRabbids hands its UV mapper (0x4ECB50 / 0x4EC900 on +0x160: a modifier's scale,
    // translation or rotation, made when missing, 0x4ED130) aren't mirrored; nothing in the gamecode that's
    // implemented sets them (OT-0087, T44 (3))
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

    // [I] The UV mapper's parameters aren't mirrored (see GetFloat above; OT-0087)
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
