#include "fire/text_field.h"

#include "fire/edit_text.h"

namespace fire {

TextField::TextField(const Movie& movie, u16 id, const EditTextDef& def)
    : DisplayObject(Kind::TextField, movie, id),
      def_(def),
      text_(def.initialText),
      autoSize_(def.has(EditTextDef::kAutoSize) ? kLeft : kNone),
      wordWrap_(def.has(EditTextDef::kWordWrap)),
      multiline_(def.has(EditTextDef::kMultiline)) {}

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

bool TextField::html() const { return def_.has(EditTextDef::kHtml); }

void TextField::setHtmlText(const std::string& html) {
    text_ = html;
    revision_++;
}

void TextField::setText(const std::string& plain) {
    if (!html()) {
        text_ = plain;
    } else {
        // the plain text as HTML: its markup characters escaped, in the field's default format
        std::string s;
        for (char c : plain) {
            if (c == '<') s += "&lt;";
            else if (c == '>') s += "&gt;";
            else if (c == '&') s += "&amp;";
            else s += c;
        }
        text_ = s;
    }
    revision_++;
}

}  // namespace fire
