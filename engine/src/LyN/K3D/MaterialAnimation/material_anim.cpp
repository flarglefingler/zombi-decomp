#include "K3D/MaterialAnimation/material_anim.h"

#include "K3D/Scene.h"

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

}  // namespace LyN::K3D
