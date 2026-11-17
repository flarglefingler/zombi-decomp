// TextFormat (the bootstrap's, made on first use): font, size, color, bold, italic, underline,
// url, target, align, leftMargin, rightMargin, indent, leading from the constructor's arguments,
// the rest null. [I] Plain properties (Flash's are accessors that convert what's set: Ruffle's
// text_format.rs, MIT); formatOf converts them when a field takes the format.
#include "FIRe/ActionScript/Builtins/text_format.h"

#include <cmath>

#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/Swf/EditText.h"
#include "FIRe/Movie.h"

namespace LyN::FIRe::ActionScript {

namespace {
constexpr const char* kFields[] = {"font",    "size",        "color",  "bold",       "italic",        "underline",
                                   "url",     "target",      "align",  "leftMargin", "rightMargin",   "indent",
                                   "leading", "blockIndent", "bullet", "tabStops",   "letterSpacing", "kerning"};
constexpr size_t kCtorArgs = 13;

const char* alignName(u8 a) {
    switch (a) {
        case EditTextDef::kRight:
            return "right";
        case EditTextDef::kCenter:
            return "center";
        case EditTextDef::kJustify:
            return "justify";
        default:
            return "left";
    }
}
}  // namespace

Object* makeTextFormat(Runtime& rt, const TextField& field, bool current) {
    Object* o = rt.heap().make<Object>(Value(rt.classes().textFormatProto));
    for (const char* f : kFields) o->define(f, Value::null());
    const EditTextDef& d = field.def();
    TextField::Format fmt;
    if (const FontDef* font = field.movie().font(d.fontId)) fmt.font = font->name;
    fmt.size = d.height / 20.0f;
    fmt.color = d.color;
    fmt.align = d.align;
    fmt.leftMargin = d.leftMargin / 20.0f;
    fmt.rightMargin = d.rightMargin / 20.0f;
    fmt.indent = d.indent / 20.0f;
    fmt.leading = d.leading / 20.0f;
    fmt.bold = fmt.italic = fmt.underline = false;
    fmt.merge(field.newFormat());

    if (current) fmt.merge(field.currentFormat());
    o->define("font", Value(*fmt.font));
    o->define("size", Value(f64(*fmt.size)));
    o->define("color", Value(f64(u32(fmt.color->r) << 16 | u32(fmt.color->g) << 8 | fmt.color->b)));
    o->define("bold", Value(*fmt.bold));
    o->define("italic", Value(*fmt.italic));
    o->define("underline", Value(*fmt.underline));
    o->define("align", Value(alignName(*fmt.align)));
    o->define("leftMargin", Value(f64(*fmt.leftMargin)));
    o->define("rightMargin", Value(f64(*fmt.rightMargin)));
    o->define("indent", Value(f64(*fmt.indent)));
    o->define("leading", Value(f64(*fmt.leading)));

    return o;
}

TextField::Format formatOf(Runtime& rt, Object* t) {
    TextField::Format f;
    auto num = [&](const char* name, std::optional<f32>& out) {
        const Value v = t->get(rt, name);
        if (!v.isNullish()) out = f32(rt.toNumber(v));
    };

    const Value font = t->get(rt, "font");
    if (!font.isNullish()) f.font = rt.toString(font);
    num("size", f.size);
    const Value color = t->get(rt, "color");
    if (!color.isNullish()) {
        const u32 rgb = toUint32(rt.toNumber(color));
        f.color = Rgba{u8(rgb >> 16), u8(rgb >> 8), u8(rgb), 255};
    }

    for (auto [name, field] :
         {std::pair{"bold", &f.bold}, std::pair{"italic", &f.italic}, std::pair{"underline", &f.underline}}) {
        const Value v = t->get(rt, name);
        if (!v.isNullish()) *field = rt.toBoolean(v);
    }

    const Value align = t->get(rt, "align");
    if (!align.isNullish()) {
        const std::string a = rt.toString(align);
        f.align = a == "right"     ? EditTextDef::kRight
                  : a == "center"  ? EditTextDef::kCenter
                  : a == "justify" ? EditTextDef::kJustify
                                   : EditTextDef::kLeft;
    }

    num("leading", f.leading);
    num("letterSpacing", f.letterSpacing);
    num("leftMargin", f.leftMargin);
    num("rightMargin", f.rightMargin);
    num("indent", f.indent);

    return f;
}

void installTextFormatClass(Runtime& rt, Object* global) {
    Runtime::Classes& c = rt.classes();
    Object* proto = rt.makeObject();
    c.textFormatProto = proto;
    NativeFunction* ctor = rt.makeNative(
        nullptr,
        [](Runtime& rt, const Value& thisVal, Args args) -> Value {
            Object* o = thisVal.object();
            if (!o) return thisVal;
            for (size_t i = 0; i < sizeof(kFields) / sizeof(kFields[0]); i++)
                o->define(kFields[i],
                          i < kCtorArgs && i < args.size() && !args[i].isUndefined() ? args[i] : Value::null());

            return thisVal;
        },
        proto);
    c.textFormat = ctor;
    global->define("TextFormat", Value(static_cast<Object*>(ctor)), kDontEnum);
}

}  // namespace LyN::FIRe::ActionScript
