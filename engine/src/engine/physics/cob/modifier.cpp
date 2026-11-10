#include "cob/modifier.h"

#include "cob/cob.h"
#include "obj/game_object.h"

namespace cob {

std::unique_ptr<obj::Modifier> Modifier::copy() const {
    auto m = std::make_unique<Modifier>(fileKey(), objectKey());
    m->setId(id());
    return m;
}

void Modifier::link(Instance* instance) {
    instance_ = instance;
    if (instance_) {
        instance_->zd_followsObject = true;
        instance_->zd_modifier = handle();
        obj::Modifier::appliedSet((instance_->cob.mdfFlags & 2) != 0);
        activeUpdate();
    }
}

void Modifier::appliedSet(bool on) {
    obj::Modifier::appliedSet(on);
    if (instance_) instance_->cob.mdfFlags = on ? (instance_->cob.mdfFlags | 2) : (instance_->cob.mdfFlags & ~2u);
    activeUpdate();
}

void Modifier::init() {
    // COB vt+0x1C, 0x6B9D60 -> 0x63EBC0. A reinit restores the
    // file's apply bit too; the loading lift's barrier starts disabled.
    if (instance_) appliedSet((instance_->cob.mdfFlags & 1) != 0);
}

void Modifier::zd_ApplyChanged(bool applies, bool flag) {
    // 0x6B9830
    (void)applies;
    (void)flag;
    activeUpdate();
}

void Modifier::activeUpdate() {
    // 0x602FE0's flags, the object's run-time ones: the applied bit 0x400, not 0x20000000
    if (!instance_ || !owner()) return;
    const u32 control = owner()->control;
    instance_->active = (control & obj::GameObject::kControlApplied) && !(control & 0x20000000);
}

void Modifier::stateChange(u32 flags) {
    if (!(flags & 2) || !instance_ || !owner()) return;
    Instance& i = *instance_;
    i.matrix = mth::TrMatrix::fromMat4(owner()->matrix);
    i.oldMatrix = i.matrix;  // 0x633B20 without control flag 0x100: the current transform
    if (i.geometry) transformBox(i.matrix, i.geometry->boundsMin, i.geometry->boundsMax, i.boxMin, i.boxMax);
}

}  // namespace cob
