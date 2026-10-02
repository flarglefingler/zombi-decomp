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
        obj::Modifier::appliedSet((instance_->cob.mdfFlags & 2) != 0);
    }
}

void Modifier::appliedSet(bool on) {
    obj::Modifier::appliedSet(on);
    if (instance_) instance_->cob.mdfFlags = on ? (instance_->cob.mdfFlags | 2) : (instance_->cob.mdfFlags & ~2u);
}

void Modifier::stateChange(u32 flags) {
    if (!(flags & 2) || !instance_ || !owner()) return;
    Instance& i = *instance_;
    i.matrix = mth::TrMatrix::fromMat4(owner()->matrix);
    i.oldMatrix = i.matrix;  // 0x633B20 without control flag 0x100: the current transform
    if (i.geometry) transformBox(i.matrix, i.geometry->boundsMin, i.geometry->boundsMax, i.boxMin, i.boxMax);
}

}  // namespace cob
