#include "fire/display_list/display_object.h"

#include <cmath>

#include "fire/as/stage_object.h"
#include "fire/dps_registry.h"

namespace fire {

DisplayObject::~DisplayObject() {
    if (scriptObject_) scriptObject_->detach();
    if (dpsRegistry_) dpsRegistry_->forget(*this);
    // [I] the node destructor's own unlinking of the mask pair isn't traced; a node that goes
    // frees its partner
    if (maskPartner_) unlinkMask();
}

// 0xB2E8F0 case 0xB: a link drops both nodes' old links first (the partner's +0xA4 cleared and its
// mask flag), then the mask gets the flag and the masked node doesn't, each pointing at the other
// with its clip depth cleared
bool DisplayObject::linkMask(DisplayObject& mask) {
    if (&mask == this) return false;
    if (mask.maskPartner_) {
        mask.maskPartner_->maskPartner_ = nullptr;
        mask.maskPartner_->isScriptMask_ = false;
    }
    if (maskPartner_) {
        maskPartner_->maskPartner_ = nullptr;
        maskPartner_->isScriptMask_ = false;
    }
    mask.isScriptMask_ = true;
    mask.maskPartner_ = this;
    mask.clipDepth_ = 0;
    isScriptMask_ = false;
    maskPartner_ = &mask;
    clipDepth_ = 0;
    return true;
}

void DisplayObject::unlinkMask() {
    if (maskPartner_) {
        maskPartner_->maskPartner_ = nullptr;
        maskPartner_->isScriptMask_ = false;
    }
    isScriptMask_ = false;
    maskPartner_ = nullptr;
}

// Ruffle's cache_scale_rotation (core/src/display_object.rs, MIT): the x axis' length and angle,
// the y axis' length, and the y axis' angle beyond the x axis' as the skew
const DisplayObject::ScaleRotation& DisplayObject::scaleRotation() {
    if (!scaleRotationCached_) {
        const f64 a = matrix_.a, b = matrix_.b, c = matrix_.c, d = matrix_.d;
        const f64 rx = std::atan2(b, a), ry = std::atan2(-c, d);
        scaleRotation_.rotation = rx * 180.0 / 3.14159265358979323846;
        scaleRotation_.xscale = std::sqrt(a * a + b * b) * 100.0;
        scaleRotation_.yscale = std::sqrt(c * c + d * d) * 100.0;
        scaleRotation_.skew = ry - rx;
        scaleRotationCached_ = true;
    }
    return scaleRotation_;
}

}  // namespace fire
