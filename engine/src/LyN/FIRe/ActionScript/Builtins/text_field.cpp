// TextField (ASconstructor 104; its prototype's "6getTextFormat,6setTextFormat,6removeTextField,
// 6getNewTextFormat,6setNewTextFormat,6getDepth,7replaceText,..." and AsBroadcaster.initialize;
// the field's properties in its object, text_field_properties.h). Ruffle's text_field.rs (MIT) read
// for the properties' conversions.
#include <cstdlib>
#include <cmath>

#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Builtins/text_field_properties.h"
#include "FIRe/ActionScript/Builtins/text_format.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/Swf/EditText.h"
#include "FIRe/TextLines.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/DisplayList/TextField.h"
#include "FIRe/TextLayout.h"

namespace LyN::FIRe::ActionScript {

namespace {

std::string utf8(const std::u32string& s) {
    std::string out;
    for (char32_t c : s) {
        if (c < 0x80) {
            out.push_back(char(c));
        } else if (c < 0x800) {
            out.push_back(char(0xC0 | c >> 6));
            out.push_back(char(0x80 | (c & 0x3F)));
        } else if (c < 0x10000) {
            out.push_back(char(0xE0 | c >> 12));
            out.push_back(char(0x80 | (c >> 6 & 0x3F)));
            out.push_back(char(0x80 | (c & 0x3F)));
        } else {
            out.push_back(char(0xF0 | c >> 18));
            out.push_back(char(0x80 | (c >> 12 & 0x3F)));
            out.push_back(char(0x80 | (c >> 6 & 0x3F)));
            out.push_back(char(0x80 | (c & 0x3F)));
        }
    }

    return out;
}

// The field's text without its markup, paragraphs joined by '\r'
std::string plainTextOf(const TextField& f) {
    if (!f.html()) return f.text();
    std::string out;
    const std::vector<TextParagraph> ps = parseHtmlText(f.text(), TextFormat{});
    for (size_t i = 0; i < ps.size(); i++) {
        if (i) out += '\r';
        for (const TextRun& r : ps[i].runs) out += utf8(r.text);
    }

    return out;
}

TextField* fieldOf(const Value& thisVal) {
    Object* o = thisVal.object();
    return o && o->cls() == Object::Class::Stage ? static_cast<StageObject*>(o)->textField() : nullptr;
}

}  // namespace

bool isTextFieldProperty(const std::string& n) {
    static const char* kNames[] = {"text",         "htmlText",   "html",       "autoSize",   "wordWrap", "multiline",
                                   "textWidth",    "textHeight", "textColor",  "length",     "scroll",   "maxscroll",
                                   "bottomScroll", "hscroll",    "maxhscroll", "embedFonts", "type",     "styleSheet"};

    for (const char* k : kNames)
        if (n == k) return true;
    return false;
}

bool getTextFieldProperty(Runtime& rt, TextField& f, const std::string& n, Value& out) {
    if (n == "text") {
        out = Value(plainTextOf(f));
    } else if (n == "htmlText") {
        // [I] Flash returns its own HTML regenerated from the formats; this is the text as set
        out = Value(f.text());
    } else if (n == "html") {
        out = Value(f.html());
    } else if (n == "autoSize") {
        static const char* kModes[] = {"none", "left", "center", "right"};
        out = Value(kModes[f.autoSize()]);
    } else if (n == "wordWrap") {
        out = Value(f.wordWrap());
    } else if (n == "multiline") {
        out = Value(f.multiline());
    } else if (n == "textWidth" || n == "textHeight") {
        const TextLayout& l = rt.host().layout(f);
        out = Value(std::trunc(f64(n == "textWidth" ? l.textWidth : l.textHeight)));
    } else if (n == "styleSheet") {
        out = rt.objectFor(f)->get(rt, "__zd_stylesheet");
    } else if (n == "textColor") {
        Rgba c = f.def().color;
        if (f.newFormat().color) c = *f.newFormat().color;
        out = Value(f64(u32(c.r) << 16 | u32(c.g) << 8 | c.b));
    } else if (n == "length") {
        out = Value(f64(toUtf16(plainTextOf(f)).size()));
    } else if (n == "scroll" || n == "maxscroll" || n == "bottomScroll") {
        out = Value(1);  // [I] the HUD's fields don't scroll
    } else if (n == "hscroll" || n == "maxhscroll") {
        out = Value(0);
    } else if (n == "embedFonts") {
        out = Value(f.def().has(EditTextDef::kUseOutlines));
    } else if (n == "type") {
        out = Value(f.def().has(EditTextDef::kReadOnly) ? "dynamic" : "input");
    } else {
        return false;
    }

    return true;
}

bool setTextFieldProperty(Runtime& rt, TextField& f, const std::string& n, const Value& v) {
    if (n == "text") {
        f.setText(rt.toString(v));
    } else if (n == "htmlText") {
        f.setHtmlText(rt.toString(v));
    } else if (n == "html") {
        f.setHtml(rt.toBoolean(v));
    } else if (n == "autoSize") {
        TextField::AutoSize a = TextField::kNone;
        if (v.isBoolean()) {
            a = v.boolean() ? TextField::kLeft : TextField::kNone;
        } else {
            std::string s = rt.toString(v);
            for (char& c : s) c = char(std::tolower(u8(c)));
            a = s == "left"     ? TextField::kLeft
                : s == "center" ? TextField::kCenter
                : s == "right"  ? TextField::kRight
                                : TextField::kNone;
        }

        f.setAutoSize(a);
    } else if (n == "wordWrap") {
        f.setWordWrap(rt.toBoolean(v));
    } else if (n == "multiline") {
        f.setMultiline(rt.toBoolean(v));
    } else if (n == "styleSheet") {
        // 0xB278F0 cases 0x3B/0x3C -> 0xB1D380: retain the sheet and reparse the field.
        // [I, T33] Copy supported styles at assignment; later sheet mutation is not mirrored.
        rt.objectFor(f)->define("__zd_stylesheet", v, kDontEnum);
        std::unordered_map<std::string, TextField::Format> styles;
        if (Object* sheet = v.object()) {
            for (const auto& [name, property] : sheet->properties().entries()) {
                if (!name.starts_with("__zd_style_")) continue;
                Object* style = property.value.object();
                if (!style) continue;
                TextField::Format format;
                auto string = [&](const char* key) { return rt.toString(style->get(rt, key)); };
                if (style->has(rt, "fontFamily")) format.font = string("fontFamily");
                if (style->has(rt, "fontSize")) format.size = std::strtof(string("fontSize").c_str(), nullptr);
                if (style->has(rt, "color")) {
                    const std::string color = string("color");
                    const u32 rgb = u32(std::strtoul(color.c_str() + (color.starts_with("#") ? 1 : 0), nullptr, 16));
                    format.color = Rgba{u8(rgb >> 16), u8(rgb >> 8), u8(rgb), 255};
                }

                if (style->has(rt, "fontWeight")) format.bold = string("fontWeight") == "bold";
                if (style->has(rt, "fontStyle")) format.italic = string("fontStyle") == "italic";
                if (style->has(rt, "textDecoration")) format.underline = string("textDecoration") == "underline";
                if (style->has(rt, "textAlign")) {
                    const std::string align = string("textAlign");
                    format.align = align == "center" ? 2 : align == "right" ? 1 : align == "justify" ? 3 : 0;
                }

                styles.emplace(name.substr(11), std::move(format));
            }
        }

        f.setStyles(std::move(styles));
    } else if (n == "textColor") {
        const u32 rgb = toUint32(rt.toNumber(v));
        TextField::Format fmt;
        fmt.color = Rgba{u8(rgb >> 16), u8(rgb >> 8), u8(rgb), 255};
        f.setCurrentFormat(fmt);
        f.setNewFormat(fmt);
    } else if (isTextFieldProperty(n)) {
        // read-only, or nothing to change in FIRe's fields
    } else {
        return false;
    }

    return true;
}

void installTextFieldClass(Runtime& rt, Object* global) {
    Runtime::Classes& c = rt.classes();
    Object* proto = rt.makeObject();
    c.textFieldProto = proto;
    NativeFunction* ctor = rt.makeNative(nullptr, nullptr, proto);
    global->define("TextField", Value(static_cast<Object*>(ctor)), kDontEnum);

    // AsBroadcaster.initialize(TextField.prototype): its listeners are the prototype's
    const Value bArgs[1] = {Value(proto)};
    rt.global()->get(rt, "AsBroadcaster").object()->callMethod(rt, "initialize", bArgs);

    rt.defineMethod(proto, "getDepth", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        TextField* f = fieldOf(thisVal);
        return f ? Value(f->depth() - kScriptDepthOffset) : Value();
    });

    rt.defineMethod(proto, "removeTextField", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        TextField* f = fieldOf(thisVal);
        if (f && f->parent() && f->depth() >= kScriptDepthOffset) f->parent()->removeChild(f->depth());
        return Value();
    });

    rt.defineMethod(proto, "getTextFormat", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        TextField* f = fieldOf(thisVal);
        return f ? Value(makeTextFormat(rt, *f, true)) : Value();
    });

    rt.defineMethod(proto, "getNewTextFormat", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        TextField* f = fieldOf(thisVal);
        return f ? Value(makeTextFormat(rt, *f, false)) : Value();
    });

    // setTextFormat(format) / (index, format) / (begin, end, format): [I] over the whole text
    rt.defineMethod(proto, "setTextFormat", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        TextField* f = fieldOf(thisVal);
        if (!f || args.empty()) return Value();
        Object* fmt = args.back().object();
        if (!fmt) return Value();
        f->setCurrentFormat(formatOf(rt, fmt));

        return Value();
    });

    rt.defineMethod(proto, "setNewTextFormat", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        TextField* f = fieldOf(thisVal);
        Object* fmt = arg(args, 0).object();
        if (f && fmt) f->setNewFormat(formatOf(rt, fmt));
        return Value();
    });

    for (const char* name :
         {"replaceText", "getLineMetrics", "getCharIndex", "getCharPos", "deleteText", "insertText", "getCharLine"}) {
        const std::string n = name;
        rt.defineMethod(proto, name, [n](Runtime& rt, const Value&, Args) -> Value {
            rt.error("TextField.%s isn't implemented", n.c_str());
            return Value();
        });
    }

    // TextField.StyleSheet: the credits supply their CSS through setStyle; 0xB1B230 consumes it.
    Object* sheetProto = rt.makeObject();
    NativeFunction* sheet =
        rt.makeNative(nullptr, [](Runtime& rt, const Value& thisVal, Args) -> Value { return thisVal; }, sheetProto);

    ctor->define("StyleSheet", Value(static_cast<Object*>(sheet)), kDontEnum);
    rt.defineMethod(sheetProto, "setStyle", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        if (Object* o = thisVal.object()) o->set(rt, "__zd_style_" + rt.toString(arg(args, 0)), arg(args, 1));
        return Value();
    });

    rt.defineMethod(sheetProto, "getStyle", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = thisVal.object();
        return o ? o->get(rt, "__zd_style_" + rt.toString(arg(args, 0))) : Value();
    });
}

}  // namespace LyN::FIRe::ActionScript
