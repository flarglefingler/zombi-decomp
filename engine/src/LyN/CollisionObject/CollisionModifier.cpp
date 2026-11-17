#include "CollisionObject/CollisionModifier.h"

#include "CollisionObject/COB.h"
#include "Objects/GameObject.h"

// CollisionModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   CollisionModifier.cpp              (no class of its own)
//   Gmat.cpp                           (no class of its own)

namespace LyN::CollisionObject {

std::unique_ptr<LyN::Objects::Modifier> Modifier::copy() const {
    auto m = std::make_unique<Modifier>(fileKey(), objectKey());
    m->setId(id());
    return m;
}

void Modifier::link(Instance* instance) {
    instance_ = instance;
    if (instance_) {
        instance_->followsObject = true;
        instance_->modifier = handle();
        LyN::Objects::Modifier::appliedSet((instance_->cob.mdfFlags & 2) != 0);
        activeUpdate();
    }
}

void Modifier::appliedSet(bool on) {
    LyN::Objects::Modifier::appliedSet(on);
    if (instance_) instance_->cob.mdfFlags = on ? (instance_->cob.mdfFlags | 2) : (instance_->cob.mdfFlags & ~2u);
    activeUpdate();
}

void Modifier::init() {
    // COB vt+0x1C, 0x6B9D60 -> 0x63EBC0. A reinit restores the
    // file's apply bit too; the loading lift's barrier starts disabled.
    if (instance_) appliedSet((instance_->cob.mdfFlags & 1) != 0);
}

void Modifier::applyChanged(bool applies, bool flag) {
    // vt+0x9C, 0x6B9830 (this = the modifier, `applies`, `flag`): it acts only when the change is
    // the apply bit's (flag clear) of an object whose sector isn't asleep (its +0x18 & 0x10000), or
    // the sector's (flag set) of an object that applies (its +0x14 & 0x400); then the sweep-and-prune
    // reference (+0x2C) is freed for applies == 0 and made for applies != 0. [I] The reference
    // itself isn't modelled (deviations.md #5): the linked instance's activity stands in for it
    if (!owner()) return;
    if (!flag && (owner()->flags & 0x10000)) return;
    if (flag && !(owner()->control & LyN::Objects::GameObject::kControlApplied)) return;
    (void)applies;
    activeUpdate();
}

void Modifier::release() {
    // The modifier's destructor, vt+0x10 (0x6B9A50): the reference freed (0xBB66D0, then the pointer
    // cleared) and the buffers (0x6B9BC0); the object's deletion (0x6311A0) runs it, so the linked
    // instance leaves the DYN's pairs from then on
    released_ = true;
    if (instance_) instance_->active = false;
}

void Modifier::activeUpdate() {
    // 0x602FE0's flags, the object's run-time ones: the applied bit 0x400, not 0x20000000
    if (!instance_ || !owner() || released_) return;
    const u32 control = owner()->control;
    instance_->active = (control & LyN::Objects::GameObject::kControlApplied) && !(control & 0x20000000);
}

void Modifier::stateChange(u32 flags) {
    if (!(flags & 2) || !instance_ || !owner()) return;
    Instance& i = *instance_;
    i.matrix = LyN::Math::TrMatrix::fromMat4(owner()->matrix);
    i.oldMatrix = i.matrix;  // 0x633B20 without control flag 0x100: the current transform
    if (i.geometry) transformBox(i.matrix, i.geometry->boundsMin, i.geometry->boundsMax, i.boxMin, i.boxMax);
}

const GameMaterial& defaultMaterial() {
    static const GameMaterial m;  // DAT_00D33B78: ffffffff, then zeros, slide 1.0 at +0x24, bounce 0
    return m;
}

GameMaterialList parseGameMaterialList(const LyN::Resource::Resource& resource) {
    if (resource.tag() != "GML_" && resource.tag() != "GMS_") {
        throw Gear::LoadError(Gear::format("expected a game material list, got %s", resource.tag().c_str()));
    }

    const u32 v = resource.version();
    LyN::Resource::Reader r(resource.data());
    GameMaterialList list;

    list.materials.resize(r.readU32());  // m_gameMaterialsCount
    if (v < 2) r.skip(4);
    for (GameMaterial& m : list.materials) {
        m.id = r.readU32();
        m.slide = r.readF32();
        m.bounce = r.readF32();
        if (v < 2) r.skip(8);
        m.soundId = r.readU32();
        m.param1 = r.readU32();
        m.param2 = r.readU32();
        m.crossable = r.readU32();
        if (v < 2) {
            r.skip(8);
            m.friction = r.readF32();
            m.restitution = r.readF32();
            r.skip(4 + 4 + 12);
            m.queriesFlags = r.readU32();
            r.skip(8);
        } else {
            m.friction = r.readF32();
            m.restitution = r.readF32();
            m.queriesFlags = r.readU32();
        }

        m.name = r.readFixedString(0x40);
        r.skip(4 + 4);  // m_editorFlags, m_color
        if (v == 0) {
            m.slide = 1.0f;
            m.bounce = 0;
        }
    }

    return list;
}

const GameMaterial& findMaterial(const GameMaterialList* list, u32 id) {
    if (!list || list->materials.empty() || id == 0xFFFFFFFF) return defaultMaterial();
    const std::vector<GameMaterial>& m = list->materials;
    ptrdiff_t lo = 0, hi = ptrdiff_t(m.size()) - 1;  // entry indices (the exe walks pointers)
    size_t n = m.size();

    for (int guard = 0; guard < 64; guard++) {
        for (;;) {
            if (hi < lo) return defaultMaterial();
            size_t half = n >> 1;
            if (half == 0) break;
            const ptrdiff_t mid = lo + ptrdiff_t((n & 1) ? half : half - 1);
            if (m[size_t(mid)].id == id) return m[size_t(mid)];
            if (id < m[size_t(mid)].id) {
                hi = mid - 1;
                if (!(n & 1)) half--;
                n = half;
            } else {
                lo = mid + 1;
                n = half;
            }
        }

        if (n != 0) break;
    }

    if (lo < 0 || lo >= ptrdiff_t(m.size())) return defaultMaterial();
    return m[size_t(lo)].id == id ? m[size_t(lo)] : defaultMaterial();
}

}  // namespace LyN::CollisionObject
