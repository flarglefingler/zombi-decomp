#include "FIRe/Swf/EditText.h"

namespace LyN::FIRe {

EditTextDef parseEditText(std::span<const u8> payload) {
    EditTextDef e;
    TagReader r(payload);
    e.id = r.u16_();
    {
        BitReader bits(payload, r.pos());
        e.bounds = readRect(bits);
        r.seek(bits.bytePos());
    }

    // the two flag bytes, the first's high bit HasText
    const u8 hi = r.u8_(), lo = r.u8_();
    e.flags = u16(hi << 8 | lo);
    if (e.has(EditTextDef::kHasFont)) e.fontId = r.u16_();
    if (e.has(EditTextDef::kHasFontClass)) e.fontClass = r.cstr();
    if (e.has(EditTextDef::kHasFont) || e.has(EditTextDef::kHasFontClass)) e.height = r.u16_();
    if (e.has(EditTextDef::kHasTextColor)) e.color = r.rgba();
    if (e.has(EditTextDef::kHasMaxLength)) e.maxLength = r.u16_();
    if (e.has(EditTextDef::kHasLayout)) {
        e.align = r.u8_();
        e.leftMargin = r.u16_();
        e.rightMargin = r.u16_();
        e.indent = r.u16_();
        e.leading = r.i16_();
    }

    e.variableName = r.cstr();
    if (e.has(EditTextDef::kHasText)) e.initialText = r.cstr();
    return e;
}

}  // namespace LyN::FIRe
