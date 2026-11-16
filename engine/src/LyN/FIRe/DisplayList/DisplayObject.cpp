#include "FIRe/DisplayList/DisplayObject.h"

#include <cmath>
#include <cstdlib>

#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/DPSRegistry.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::FIRe {

// Deviation 13 (docs/deviations.md): the exe's _alpha setter (0xAFDAE0 case 6) sets the node's +0xDC bit 0, and
// 0xADE520 then drops every later PlaceObject move of it, so a clip whose timeline moves a child per frame and
// whose script sets that child's _alpha each update (the lockpick's rings: mc_complete, hud.applications.lockpick.
// LockRing.update) shows the child where the first goto left it. [I] The script's _alpha locks the colour
// transform only; ZD_FIRE_ALPHA_LOCKS_PLACEMENT=1 gives the exe's rule back.
void DisplayObject::markAlphaScripted() {
    static const bool exeRule = Gear::switchGet("ZD_FIRE_ALPHA_LOCKS_PLACEMENT") != nullptr;
    if (exeRule)
        scripted_ = true;
    else
        alphaScripted_ = true;
}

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

// 0xB0E5D0: the node's matrix from the timeline or the interface. With the same four elements only the
// translation is taken; else all six, and the script side's scale and rotation are refreshed (0xAEA030)
void DisplayObject::setMatrix(const Matrix& m) {
    if (matrix_.a == m.a && matrix_.b == m.b && matrix_.c == m.c && matrix_.d == m.d) {
        matrix_.tx = m.tx;
        matrix_.ty = m.ty;
        return;
    }

    matrix_ = m;
    scaleRotation_ = scaleRotationOf(matrix_);
}

}  // namespace LyN::FIRe
