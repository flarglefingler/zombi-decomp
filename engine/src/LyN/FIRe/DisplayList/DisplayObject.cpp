#include "FIRe/DisplayList/DisplayObject.h"

#include <cmath>
#include <cstdlib>

#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/Manager.h"
#include "Gear/Logging/DebugSwitches.h"
#include "FIRe/Swf/Records.h"

// DisplayObject (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   DisplayObject.cpp                  (no class of its own)
//   TextField.cpp                      (no class of its own)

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

TextField::TextField(const Movie& movie, u16 id, const EditTextDef& def)
    : DisplayObject(Kind::TextField, movie, id), def_(def), text_(def.initialText), html_(def.has(EditTextDef::kHtml)),
      autoSize_(def.has(EditTextDef::kAutoSize) ? kLeft : kNone), wordWrap_(def.has(EditTextDef::kWordWrap)),
      multiline_(def.has(EditTextDef::kMultiline)), bounds_(def.bounds) {}

void TextField::setBounds(const Rect& r) {
    bounds_ = r;
    revision_++;
}

void TextField::setHtml(bool h) {
    html_ = h;
    revision_++;
}

void TextField::setAutoSize(AutoSize a) {
    autoSize_ = a;
    revision_++;
}

void TextField::setWordWrap(bool w) {
    wordWrap_ = w;
    revision_++;
}

void TextField::setMultiline(bool m) {
    multiline_ = m;
    revision_++;
}

void TextField::setHtmlText(const std::string& html) {
    text_ = html;
    currentFormat_ = Format{};
    revision_++;
}

void TextField::setText(const std::string& plain) {
    if (!html()) {
        text_ = plain;
    } else {
        // the plain text as HTML: its markup characters escaped, in the field's default format
        std::string s;
        for (char c : plain) {
            if (c == '<')
                s += "&lt;";
            else if (c == '>')
                s += "&gt;";
            else if (c == '&')
                s += "&amp;";
            else
                s += c;
        }

        text_ = s;
    }

    currentFormat_ = Format{};
    revision_++;
}

void TextField::Format::merge(const Format& o) {
    if (o.font) font = o.font;
    if (o.size) size = o.size;
    if (o.color) color = o.color;
    if (o.bold) bold = o.bold;
    if (o.italic) italic = o.italic;
    if (o.underline) underline = o.underline;
    if (o.align) align = o.align;
    if (o.leading) leading = o.leading;
    if (o.letterSpacing) letterSpacing = o.letterSpacing;
    if (o.leftMargin) leftMargin = o.leftMargin;
    if (o.rightMargin) rightMargin = o.rightMargin;
    if (o.indent) indent = o.indent;
}

void TextField::setCurrentFormat(const Format& f) {
    currentFormat_.merge(f);
    revision_++;
}

void TextField::setNewFormat(const Format& f) {
    newFormat_.merge(f);
    revision_++;
}

}  // namespace LyN::FIRe
