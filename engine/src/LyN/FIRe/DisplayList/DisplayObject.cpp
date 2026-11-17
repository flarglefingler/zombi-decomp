#include "FIRe/DisplayList/DisplayObject.h"

#include <cmath>
#include <cstdlib>

#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/Manager.h"
#include "Gear/Logging/DebugSwitches.h"
#include "FIRe/Swf/Records.h"

// The display list's base object and its text field (DisplayObject.h):
//   DisplayObject  the _alpha lock of a script (deviation 13), the destructor's unlinking, the script masks'
//                  link and unlink (0xB2E8F0 case 0xB) and the timeline's matrix set (0xB0E5D0)
//   TextField      the field made from its tag, the setters that bump the layout revision, the text escape
//                  of an HTML field and the merge of a TextFormat's set fields
// Was: DisplayObject.cpp / TextField.cpp.
// Specs: docs/formats/fire.md 3 and 8.5.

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
void DisplayObject::setMatrix(const Matrix& newMatrix) {
    if (matrix_.a == newMatrix.a && matrix_.b == newMatrix.b && matrix_.c == newMatrix.c && matrix_.d == newMatrix.d) {
        matrix_.tx = newMatrix.tx;
        matrix_.ty = newMatrix.ty;
        return;
    }

    matrix_ = newMatrix;
    scaleRotation_ = scaleRotationOf(matrix_);
}

TextField::TextField(const Movie& movie, u16 id, const EditTextDef& def)
    : DisplayObject(Kind::TextField, movie, id), def_(def), text_(def.initialText), html_(def.has(EditTextDef::kHtml)),
      autoSize_(def.has(EditTextDef::kAutoSize) ? kLeft : kNone), wordWrap_(def.has(EditTextDef::kWordWrap)),
      multiline_(def.has(EditTextDef::kMultiline)), bounds_(def.bounds) {}

void TextField::setBounds(const Rect& rect) {
    bounds_ = rect;
    revision_++;
}

void TextField::setHtml(bool isHtml) {
    html_ = isHtml;
    revision_++;
}

void TextField::setAutoSize(AutoSize newAutoSize) {
    autoSize_ = newAutoSize;
    revision_++;
}

void TextField::setWordWrap(bool wraps) {
    wordWrap_ = wraps;
    revision_++;
}

void TextField::setMultiline(bool isMultiline) {
    multiline_ = isMultiline;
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
        std::string escaped;
        for (char character : plain) {
            if (character == '<')
                escaped += "&lt;";
            else if (character == '>')
                escaped += "&gt;";
            else if (character == '&')
                escaped += "&amp;";
            else
                escaped += character;
        }

        text_ = escaped;
    }

    currentFormat_ = Format{};
    revision_++;
}

void TextField::Format::merge(const Format& other) {
    if (other.font) font = other.font;
    if (other.size) size = other.size;
    if (other.color) color = other.color;
    if (other.bold) bold = other.bold;
    if (other.italic) italic = other.italic;
    if (other.underline) underline = other.underline;
    if (other.align) align = other.align;
    if (other.leading) leading = other.leading;
    if (other.letterSpacing) letterSpacing = other.letterSpacing;
    if (other.leftMargin) leftMargin = other.leftMargin;
    if (other.rightMargin) rightMargin = other.rightMargin;
    if (other.indent) indent = other.indent;
}

void TextField::setCurrentFormat(const Format& format) {
    currentFormat_.merge(format);
    revision_++;
}

void TextField::setNewFormat(const Format& format) {
    newFormat_.merge(format);
    revision_++;
}

}  // namespace LyN::FIRe
