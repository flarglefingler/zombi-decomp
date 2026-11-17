#pragma once

#include <string>
#include <optional>
#include <unordered_map>

#include "FIRe/Matrix.h"
#include "FIRe/Swf/Records.h"

// DisplayObject (header): TextField.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   DisplayObject.h                    (no class of its own)
//   TextField.h                        TextField

namespace LyN::FIRe {

struct EditTextDef;

}  // namespace LyN::FIRe

namespace LyN::FIRe::ActionScript {
class StageObject;
}

// What a display list holds: an instance of a character placed at a depth, with the properties
// the timeline's PlaceObject tags, the scripts and the interface's movie elements set. The kinds
// are the characters a movie places: shapes, morph shapes, sprites (MovieClip, movie_clip.h) and
// text fields (TextField, text_field.h).
namespace LyN::FIRe {

class DpsRegistry;
class Movie;
struct Shape;
struct MorphShape;
class MovieClip;

// Depths: a timeline's are 1-16383; a script's depth d is kept as d + 16384 (Flash's, so that
// _root.attachMovie(..., 0) lands above the timeline and getDepth() of a timeline object is
// negative)
constexpr i32 kScriptDepthOffset = 16384;

class DisplayObject {
public:
    enum class Kind : u8 { Shape, MorphShape, MovieClip, TextField };

    DisplayObject(Kind kind, const Movie& movie, u16 characterId)
        : kind_(kind), movie_(movie), characterId_(characterId), serial_(++serials_) {}
    virtual ~DisplayObject();
    DisplayObject(const DisplayObject&) = delete;
    DisplayObject& operator=(const DisplayObject&) = delete;

    Kind kind() const { return kind_; }
    const Movie& movie() const { return movie_; }
    u16 characterId() const { return characterId_; }
    u64 serial() const { return serial_; }  // unique to this instance, in creation order

    MovieClip* parent() const { return parent_; }
    i32 depth() const { return depth_; }
    const std::string& name() const { return name_; }

    const Matrix& matrix() const { return matrix_; }
    const ColorTransform& colorTransform() const { return colorTransform_; }
    u16 ratio() const { return ratio_; }
    u16 clipDepth() const { return clipDepth_; }  // 0: not a mask
    u8 blendMode() const { return blendMode_; }
    bool visible() const { return visible_; }

    // The timeline's and the interface's set of the matrix (0xB0E5D0): when the four elements are the
    // same only the translation is taken, else all six and the script object's scale and rotation are
    // refreshed from them (0xAEA030)
    void setMatrix(const Matrix& m);

    // The matrix's words stored as they are (a script's property setter, 0xAED0A0, writes them without
    // the refresh)
    void setMatrixWords(const Matrix& m) { matrix_ = m; }

    // _x / _y: the translation alone (the scale and rotation kept as they are)
    void setTranslation(i32 tx, i32 ty) {
        matrix_.tx = tx;
        matrix_.ty = ty;
    }

    void setColorTransform(const ColorTransform& c) { colorTransform_ = c; }
    void setVisible(bool v) { visible_ = v; }

    // A transform property set by a script or the interface: the timeline's PlaceObject tags no
    // longer change the object (AVM1's rule)
    void markScripted() { scripted_ = true; }
    bool scripted() const { return scripted_; }

    // _alpha set by a script, a tween or the interface. The exe's setter (0xAFDAE0 case 6) sets the same
    // +0xDC bit 0 as the others, which makes 0xADE520 drop every later PlaceObject move of the node, its
    // matrix included; here [I] it locks the colour transform alone (docs/deviations.md 13), unless
    // ZD_FIRE_ALPHA_LOCKS_PLACEMENT is set (then it is markScripted, the exe's rule).
    void markAlphaScripted();
    bool alphaScripted() const { return alphaScripted_; }

    // Set by the parent
    void place(MovieClip* parent, i32 depth) {
        parent_ = parent;
        depth_ = depth;
    }

    void setName(const std::string& name) { name_ = name; }
    void setRatio(u16 r) { ratio_ = r; }
    void setClipDepth(u16 d) { clipDepth_ = d; }
    void setBlendMode(u8 b) { blendMode_ = b; }
    bool placedByScript() const { return placedByScript_; }
    void setPlacedByScript(bool s) { placedByScript_ = s; }
    u32 placeFrame() const { return placeFrame_; }  // the parent's frame it was placed on
    void setPlaceFrame(u32 f) { placeFrame_ = f; }

    // Flash's _xscale, _yscale and _rotation are kept beside the matrix, in the script object (+0x28,
    // +0x30, +0x38, with the two angles +0x8C and +0x90 in 16.16 degrees): percent, percent, degrees.
    // The timeline's matrix refreshes them (0xAEA030, the lengths of the matrix's columns by 0xB04130
    // and their angles by 0xB44050); a script's set stores its number as it is
    using ScaleRotation = LyN::FIRe::ScaleRotation;
    const ScaleRotation& scaleRotation() const { return scaleRotation_; }
    void setScaleRotation(const ScaleRotation& s) { scaleRotation_ = s; }

    // The script object (as::StageObject) when the player runs scripts
    ActionScript::StageObject* scriptObject() const { return scriptObject_; }
    void setScriptObject(ActionScript::StageObject* o) { scriptObject_ = o; }

    // FIRe's _fireDPSId (property 0x18, 0xAFDFB0): the name the player registers the object under
    // (0xC3A150, FIRe/Manager.h), whose entry the interface's movie elements reach it through
    const std::string& fireDPSId() const { return fireDPSId_; }
    void setFireDPSId(const std::string& id) { fireDPSId_ = id; }

    // The registry holding it (set and cleared by DpsRegistry; the object leaves it when destroyed)
    void dpsLink(DpsRegistry* r) { dpsRegistry_ = r; }
    void dpsUnlink() { dpsRegistry_ = nullptr; }

    // Script masks (MovieClip.setMask, 0xB2E8F0 case 0xB): the masked node and its mask point at
    // each other (node +0xA4); the mask carries the flag +0xDC & 0x40 and isn't drawn itself
    // (0xB0B440), the masked node's subtree is drawn through the mask's shape (0xB0BE10 ->
    // 0xB08D40). A node has at most one partner; both lose their clip depth (+0xD6 = 0).
    DisplayObject* maskPartner() const { return maskPartner_; }
    bool isScriptMask() const { return isScriptMask_; }

    // this.setMask(mask): each side first drops its old partner's link; true when linked
    bool linkMask(DisplayObject& mask);

    // this.setMask(null): drops the link of this node and its partner
    void unlinkMask();

    // The display list's own time step (a clip's timeline; nothing for the others)
    virtual void advance() {}

private:
    Kind kind_;
    const Movie& movie_;
    u16 characterId_;
    u64 serial_;
    static inline u64 serials_ = 0;
    MovieClip* parent_ = nullptr;
    i32 depth_ = 0;
    std::string name_;
    Matrix matrix_;
    ColorTransform colorTransform_;
    u16 ratio_ = 0;
    u16 clipDepth_ = 0;
    u8 blendMode_ = 0;
    bool visible_ = true;
    bool scripted_ = false;
    bool alphaScripted_ = false;
    bool placedByScript_ = false;
    u32 placeFrame_ = 0;

    ScaleRotation scaleRotation_;
    ActionScript::StageObject* scriptObject_ = nullptr;
    std::string fireDPSId_;
    DpsRegistry* dpsRegistry_ = nullptr;
    DisplayObject* maskPartner_ = nullptr;
    bool isScriptMask_ = false;
};

// A shape (DefineShape 1-4) on a display list.
class ShapeObject : public DisplayObject {
public:
    ShapeObject(const Movie& movie, u16 id, const Shape& shape)
        : DisplayObject(Kind::Shape, movie, id), shape_(shape) {}
    const Shape& shape() const { return shape_; }

private:
    const Shape& shape_;
};

// A placed morph shape: drawn as its shape at the object's ratio (FIRe/Swf/Shape.h)
class MorphShapeObject : public DisplayObject {
public:
    MorphShapeObject(const Movie& movie, u16 id, const MorphShape& morph)
        : DisplayObject(Kind::MorphShape, movie, id), morph_(morph) {}
    const MorphShape& morph() const { return morph_; }

private:
    const MorphShape& morph_;
};

}  // namespace LyN::FIRe

namespace LyN::FIRe {

// A text field (DefineEditText) on a display list: its definition and its current text, which
// starts as the tag's (HTML in 288 of the 323 fields) and which the scripts, the interface's
// movieElementSetText and the debug path replace. Its layout is text_layout.h's.
class TextField : public DisplayObject {
public:
    TextField(const Movie& movie, u16 id, const EditTextDef& def);

    const EditTextDef& def() const { return def_; }
    bool html() const { return html_; }
    void setHtml(bool h);

    // The text as the field holds it: HTML for an HTML field, else plain
    const std::string& text() const { return text_; }

    // Flash's TextField.htmlText (taken as plain text by a field without HTML) and .text (escaped
    // into the field's default format for an HTML field) [I: FIRe's setters aren't traced]
    void setHtmlText(const std::string& html);
    void setText(const std::string& plain);
    u32 revision() const { return revision_; }  // changes with the text or its layout properties

    // TextField.autoSize, .wordWrap and .multiline, which start as the tag's (no shipped field
    // sizes itself; the scripts set them: hud.common.TextW's alignment, autoSize "center")
    enum AutoSize : u8 { kNone, kLeft, kCenter, kRight };
    AutoSize autoSize() const { return autoSize_; }
    bool wordWrap() const { return wordWrap_; }
    bool multiline() const { return multiline_; }
    void setAutoSize(AutoSize a);
    void setWordWrap(bool w);
    void setMultiline(bool m);

    // Formats the scripts give (TextFormat's fields that are set): setTextFormat over the text
    // there is (gone with the next text), setNewTextFormat and textColor for the text to come
    // [I: Flash keeps formats per character; the movies set them over whole fields]
    struct Format {
        std::optional<std::string> font;
        std::optional<f32> size;
        std::optional<Rgba> color;
        std::optional<bool> bold, italic, underline;
        std::optional<u8> align;
        std::optional<f32> leading, letterSpacing, leftMargin, rightMargin, indent;
        void merge(const Format& o);
    };

    const Format& currentFormat() const { return currentFormat_; }
    const Format& newFormat() const { return newFormat_; }
    void setCurrentFormat(const Format& f);  // merged over the current text
    void setNewFormat(const Format& f);      // merged into the default

    // CSS selectors applied by the HTML parser (0xB1B230).
    const std::unordered_map<std::string, Format>& styles() const { return styles_; }
    void setStyles(std::unordered_map<std::string, Format> styles) {
        styles_ = std::move(styles);
        ++revision_;
    }

    // The field's rectangle (twips), the tag's until a script sets _width or _height (Flash
    // resizes a text field's rectangle rather than scaling its text)
    const Rect& bounds() const { return bounds_; }
    void setBounds(const Rect& r);

    // The rectangle after the auto-size has been applied to it (0xB17840 changes the field's own
    // rectangle, +0x198, and _width, _height, _x and _y read and set that one): the layout hands it
    // back, which changes nothing the layout depends on, so the text isn't laid out again
    void adoptBounds(const Rect& r) const { bounds_ = r; }

private:
    const EditTextDef& def_;
    std::string text_;
    u32 revision_ = 0;
    bool html_ = false;
    AutoSize autoSize_ = kNone;
    bool wordWrap_ = false, multiline_ = false;
    Format currentFormat_, newFormat_;
    std::unordered_map<std::string, Format> styles_;
    mutable Rect bounds_;
};

}  // namespace LyN::FIRe
