#include "CollisionObject/CollisionModifier.h"

#include "CollisionObject/COB.h"
#include "Objects/GameObject.h"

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

}  // namespace LyN::CollisionObject
