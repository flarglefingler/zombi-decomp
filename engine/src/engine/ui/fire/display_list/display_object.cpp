#include "fire/display_list/display_object.h"

#include <cmath>

#include "fire/as/stage_object.h"
#include "fire/dps_registry.h"

namespace fire {

DisplayObject::~DisplayObject() {
    if (scriptObject_) scriptObject_->detach();
    if (dpsRegistry_) dpsRegistry_->forget(*this);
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
