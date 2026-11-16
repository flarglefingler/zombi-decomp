#pragma once

#include <optional>
#include <unordered_map>
#include <string>

#include "FIRe/DisplayList/DisplayObject.h"

// A text field (DefineEditText) on a display list: its definition and its current text, which
// starts as the tag's (HTML in 288 of the 323 fields) and which the scripts, the interface's
// movieElementSetText and the debug path replace. Its layout is text_layout.h's.
namespace LyN::FIRe {

struct EditTextDef;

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
