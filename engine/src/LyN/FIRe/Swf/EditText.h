#pragma once

#include <span>
#include <string>

#include "FIRe/Swf/Records.h"

// Text fields: the DefineEditText tag (37), as the SWF specification lays it out. Every field in
// the shipped movies is read-only with a font, a colour and a layout, and all use outlines (the
// font's .ffd atlas, docs/formats/fire.md 2.2, 4); 288 of 323 are HTML (`tools/zombi/feu.py`).
namespace LyN::FIRe {

struct EditTextDef {
    enum Flag : u16 {
        kHasText = 0x8000,
        kWordWrap = 0x4000,
        kMultiline = 0x2000,
        kPassword = 0x1000,
        kReadOnly = 0x0800,
        kHasTextColor = 0x0400,
        kHasMaxLength = 0x0200,
        kHasFont = 0x0100,
        kHasFontClass = 0x0080,
        kAutoSize = 0x0040,
        kHasLayout = 0x0020,
        kNoSelect = 0x0010,
        kBorder = 0x0008,
        kWasStatic = 0x0004,
        kHtml = 0x0002,
        kUseOutlines = 0x0001,
    };

    enum Align : u8 { kLeft = 0, kRight = 1, kCenter = 2, kJustify = 3 };

    u16 id = 0;
    Rect bounds;  // twips
    u16 flags = 0;
    u16 fontId = 0;
    std::string fontClass;
    u16 height = 0;  // twips
    Rgba color{0, 0, 0, 255};
    u16 maxLength = 0;
    u8 align = kLeft;
    u16 leftMargin = 0, rightMargin = 0, indent = 0;  // twips
    i16 leading = 0;                                  // twips
    std::string variableName;
    std::string initialText;  // HTML when kHtml

    bool has(Flag f) const { return (flags & f) != 0; }
};

// Throws core::LoadError.
EditTextDef parseEditText(std::span<const u8> payload);

}  // namespace LyN::FIRe
