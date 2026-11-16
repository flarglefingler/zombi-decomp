#include "FIRe/DisplayList/TextField.h"

#include "FIRe/Swf/EditText.h"

namespace LyN::FIRe {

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
