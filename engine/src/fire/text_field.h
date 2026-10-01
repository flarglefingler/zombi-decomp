#pragma once

#include <string>

#include "fire/display_object.h"

// A text field (DefineEditText) on a display list: its definition and its current text, which
// starts as the tag's (HTML in 288 of the 323 fields) and which the scripts, the interface's
// movieElementSetText and the debug path replace. Its layout is text_layout.h's.
namespace fire {

struct EditTextDef;

class TextField : public DisplayObject {
public:
    TextField(const Movie& movie, u16 id, const EditTextDef& def);

    const EditTextDef& def() const { return def_; }
    bool html() const;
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

private:
    const EditTextDef& def_;
    std::string text_;
    u32 revision_ = 0;
    AutoSize autoSize_ = kNone;
    bool wordWrap_ = false, multiline_ = false;
};

}  // namespace fire
