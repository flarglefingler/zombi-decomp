#include "FIRe/ActionScript/Builtins/MovieClipBuiltins.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <optional>

#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/ActionQueue.h"
#include "FIRe/Movie.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/DisplayList/DisplayObject.h"
#include "FIRe/Swf/Records.h"
#include "FIRe/TextLines.h"
#include "FIRe/TextLayout.h"

// MovieClipBuiltins (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   movie_clip.cpp                   (no class of its own)
//   text_field.cpp                   (no class of its own)
//   text_format.cpp                  (no class of its own)

namespace LyN::FIRe::ActionScript {

// MovieClip (the bootstrap's MovieClip.prototype: ASnative 900's "attachMovie,swapDepths,
// localToGlobal,globalToLocal,hitTest,getBounds,getBytesTotal,getBytesLoaded,6attachAudio,
// 6attachVideo,6getDepth,6setMask,play,stop,nextFrame,prevFrame,gotoAndPlay,gotoAndStop,
// duplicateMovieClip,removeMovieClip,startDrag,stopDrag,7getNextHighestDepth,7getInstanceAtDepth,
// getSWFVersion,8attachBitmap", 901's createEmptyMovieClip and the drawing API, useHandCursor and
// enabled true; getURL, loadMovie, unloadMovie, loadVariables in script). After Ruffle's
// globals/movie_clip.rs (MIT) for the depths and gotos.
namespace {

// 2^31 - 16777220: the deepest a script can place (Ruffle's AVM_MAX_DEPTH)
constexpr i32 kMaxDepth = 2130706428;

// What removeMovieClip can remove below (Ruffle's AVM_MAX_REMOVE_DEPTH)
constexpr i32 kMaxRemoveDepth = 2130706416;

const SpriteDef& emptySprite() {
    static const SpriteDef def = [] {
        SpriteDef d;
        d.frameCount = 1;
        d.frames.resize(1);
        return d;
    }();

    return def;
}

MovieClip* clipOf(const Value& thisVal) {
    Object* o = thisVal.object();
    return o && o->cls() == Object::Class::Stage ? static_cast<StageObject*>(o)->clip() : nullptr;
}

DisplayObject* displayOf(const Value& v) {
    Object* o = v.object();
    return o && o->cls() == Object::Class::Stage ? static_cast<StageObject*>(o)->display() : nullptr;
}

// A clip a script made: named, at its depth, then its first frame, the init object and its
// class's constructor at once
MovieClip* attach(Runtime& rt, MovieClip& parent, std::unique_ptr<DisplayObject> obj, const std::string& name,
                  i32 depth, Object* init) {
    obj->setName(name);
    obj->setPlacedByScript(true);
    DisplayObject* d = parent.addChild(std::move(obj), depth);
    if (ScriptHost* host = parent.host()) host->created(*d);
    if (d->kind() != DisplayObject::Kind::MovieClip) return nullptr;
    MovieClip* clip = static_cast<MovieClip*>(d);
    if (auto* scripts = dynamic_cast<TimelineScripts*>(parent.host()))
        scripts->constructByScript(*clip, init);
    else
        clip->firstFrame();

    return clip;
}

// FIRe's number scan (0xAF3340, lenient): spaces, a sign, then a digit (or '.' and a digit)
bool startsWithNumber(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) i++;
    if (i < s.size() && std::isdigit(u8(s[i]))) return true;

    return i + 1 < s.size() && s[i] == '.' && std::isdigit(u8(s[i + 1]));
}

// FIRe's strict integer parse (0xAF3480, base 10): spaces, a sign, then only digits, wrapping
std::optional<i32> strictInteger(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
    bool negative = false;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) negative = s[i++] == '-';
    if (i >= s.size()) return std::nullopt;
    u32 v = 0;
    for (; i < s.size(); i++) {
        if (!std::isdigit(u8(s[i]))) return std::nullopt;
        v = v * 10 + u32(s[i] - '0');
    }

    return i32(negative ? 0u - v : v);
}

using ClipFn = Value (*)(Runtime& rt, MovieClip& clip, Args args);

// A MovieClip method: `this` a clip, else undefined
void clipMethod(Runtime& rt, Object* proto, const char* name, ClipFn fn) {
    rt.defineMethod(proto, name, [fn](Runtime& rt, const Value& thisVal, Args args) -> Value {
        MovieClip* clip = clipOf(thisVal);
        return clip ? fn(rt, *clip, args) : Value();
    });
}

}  // namespace

void gotoFrameNumber(Runtime& rt, MovieClip& clip, i32 frame1) {
    if (frame1 <= 0) return;
    clip.gotoFrame(u32(frame1 - 1));
}

void gotoLabel(Runtime& rt, MovieClip& clip, const std::string& label) {
    if (!clip.gotoLabel(label) && rt.traceLevel() >= 2) rt.error("goto: no frame labelled '%s'", label.c_str());
}

void gotoFrameValue(Runtime& rt, MovieClip& clip, const Value& frame, bool play, u16 sceneBias) {
    const std::string s = rt.toString(frame);
    if (!startsWithNumber(s) && s.find_first_of(":/.") != std::string::npos) {
        rt.error("goto: frame paths ('%s') aren't supported", s.c_str());
        return;
    }

    i32 frame0;
    if (const auto n = strictInteger(s))
        frame0 = i32(u32(*n) - 1);
    else if (const auto f = clip.labelFrame(s))
        frame0 = i32(*f);
    else
        return;
    if (frame0 < 0) return;
    clip.stop();
    clip.gotoFrame(u32(frame0) + sceneBias);
    if (play) clip.play();
}

void nextFrame(Runtime& rt, MovieClip& clip) {
    clip.stop();
    if (clip.currentFrame() + 1 < clip.frameCount()) clip.gotoFrame(clip.currentFrame() + 1);
}

void prevFrame(Runtime& rt, MovieClip& clip) {
    clip.stop();
    if (clip.currentFrame() > 0) clip.gotoFrame(clip.currentFrame() - 1);
}

// Ruffle's clone_sprite: the same character (an empty clip for a script-made one), its transform,
// colour transform and clip depth, at the depth in the same parent
MovieClip* duplicateClip(Runtime& rt, DisplayObject& source, const std::string& name, i32 asDepth) {
    MovieClip* parent = source.parent();
    if (!parent) return nullptr;
    const i32 depth = asDepth + kScriptDepthOffset;
    if (depth < 0 || depth > kMaxDepth) return nullptr;
    std::unique_ptr<DisplayObject> obj;
    if (source.characterId() != 0)
        obj = parent->instantiate(source.characterId());
    else if (source.kind() == DisplayObject::Kind::MovieClip)
        obj = std::make_unique<MovieClip>(source.movie(), 0, emptySprite(), parent->host());
    if (!obj) return nullptr;
    obj->setMatrix(source.matrix());
    obj->setColorTransform(source.colorTransform());
    obj->setClipDepth(source.clipDepth());
    obj->setVisible(source.visible());

    return attach(rt, *parent, std::move(obj), name, depth, nullptr);
}

void removeClip(Runtime& rt, DisplayObject& d) {
    MovieClip* parent = d.parent();
    if (!parent) return;
    if (d.depth() < kScriptDepthOffset || d.depth() >= kMaxRemoveDepth) return;
    parent->removeChild(d.depth());
}

void installMovieClipClass(Runtime& rt, Object* global) {
    Runtime::Classes& c = rt.classes();
    Object* proto = rt.makeObject();
    c.movieClipProto = proto;

    // `MovieClip` is an empty function in the bootstrap (a clip isn't made with new)
    NativeFunction* ctor = rt.makeNative(nullptr, nullptr, proto);
    global->define("MovieClip", Value(static_cast<Object*>(ctor)), kDontEnum);
    proto->define("useHandCursor", Value(true));
    proto->define("enabled", Value(true));

    clipMethod(rt, proto, "play", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        clip.play();
        return Value();
    });

    clipMethod(rt, proto, "stop", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        clip.stop();
        return Value();
    });

    clipMethod(rt, proto, "nextFrame", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        nextFrame(rt, clip);
        return Value();
    });

    clipMethod(rt, proto, "prevFrame", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        prevFrame(rt, clip);
        return Value();
    });

    clipMethod(rt, proto, "gotoAndStop", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        gotoFrameValue(rt, clip, arg(args, 0), false, 0);
        return Value();
    });

    clipMethod(rt, proto, "gotoAndPlay", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        gotoFrameValue(rt, clip, arg(args, 0), true, 0);
        return Value();
    });

    clipMethod(rt, proto, "getDepth", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        return Value(clip.depth() - kScriptDepthOffset);
    });

    clipMethod(rt, proto, "getNextHighestDepth", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        return Value(std::max(clip.highestDepth() - (kScriptDepthOffset - 1), 0));
    });

    clipMethod(rt, proto, "getInstanceAtDepth", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        if (args.empty()) return Value();
        DisplayObject* child = clip.childAt(rt.toInt32(args[0]) + kScriptDepthOffset);
        if (!child) return Value();
        if (child->kind() != DisplayObject::Kind::MovieClip && child->kind() != DisplayObject::Kind::TextField)
            return Value(static_cast<Object*>(rt.objectFor(clip)));

        return Value(static_cast<Object*>(rt.objectFor(*child)));
    });

    clipMethod(rt, proto, "getSWFVersion",
               [](Runtime& rt, MovieClip& clip, Args args) -> Value { return Value(i32(clip.movie().version())); });

    // [I] the movie's size for both: a FIRe movie is in memory whole
    clipMethod(rt, proto, "getBytesLoaded",
               [](Runtime& rt, MovieClip& clip, Args args) -> Value { return Value(f64(clip.movie().byteSize())); });
    clipMethod(rt, proto, "getBytesTotal",
               [](Runtime& rt, MovieClip& clip, Args args) -> Value { return Value(f64(clip.movie().byteSize())); });
    clipMethod(rt, proto, "attachMovie", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        if (args.size() < 3) return Value();
        const std::string symbol = rt.toString(args[0]), name = rt.toString(args[1]);
        const i32 depth = rt.toInt32(args[2]) + kScriptDepthOffset;
        if (depth < 0 || depth > kMaxDepth) return Value();
        auto id = clip.movie().exported(symbol);
        if (!id) {
            rt.error("attachMovie: no symbol '%s'", symbol.c_str());
            return Value();
        }

        std::unique_ptr<DisplayObject> obj = clip.instantiate(*id);
        if (!obj) return Value();
        MovieClip* made = attach(rt, clip, std::move(obj), name, depth, arg(args, 3).object());
        return made ? Value(static_cast<Object*>(rt.objectFor(*made))) : Value();
    });

    clipMethod(rt, proto, "createEmptyMovieClip", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        if (args.size() < 2) return Value();
        const std::string name = rt.toString(args[0]);
        const i32 depth = rt.toInt32(args[1]) + kScriptDepthOffset;
        auto obj = std::make_unique<MovieClip>(clip.movie(), 0, emptySprite(), clip.host());
        MovieClip* made = attach(rt, clip, std::move(obj), name, depth, nullptr);

        return made ? Value(static_cast<Object*>(rt.objectFor(*made))) : Value();
    });

    clipMethod(rt, proto, "duplicateMovieClip", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        if (args.size() < 2) return Value();
        MovieClip* made = duplicateClip(rt, clip, rt.toString(args[0]), rt.toInt32(args[1]));
        if (made && arg(args, 2).object()) {
            Object* init = args[2].object();
            StageObject* o = rt.objectFor(*made);
            std::vector<std::string> keys = init->keys(rt);

            for (size_t i = keys.size(); i-- > 0;) o->set(rt, keys[i], init->get(rt, keys[i]));
        }

        return made ? Value(static_cast<Object*>(rt.objectFor(*made))) : Value();
    });

    rt.defineMethod(proto, "removeMovieClip", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        if (DisplayObject* d = displayOf(thisVal)) removeClip(rt, *d);
        return Value();
    });

    // swapDepths(depth or clip): moves the clip, taking the other's place
    clipMethod(rt, proto, "swapDepths", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        MovieClip* parent = clip.parent();
        if (!parent || args.empty()) return Value();
        i32 depth;
        if (args[0].isNumber()) {
            depth = ActionScript::toInt32(args[0].number()) + kScriptDepthOffset;
        } else {
            DisplayObject* other = displayOf(args[0]);
            if (!other) {
                const std::string path = rt.toString(args[0]);
                other = parent->childByName(path);
            }

            if (!other || other->parent() != parent) return Value();
            depth = other->depth();
        }

        if (depth < 0 || depth > kMaxDepth || depth == clip.depth()) return Value();
        parent->moveChild(clip.depth(), depth);
        clip.setPlacedByScript(true);
        return Value();
    });

    // setMask(mask) [V 0xB2E8F0 case 0xB]: with no argument nothing (undefined); undefined or null
    // unlinks this node and its partner and answers true; otherwise the argument is turned to a
    // path string (0xAFF990: a clip's own path) and found from the root (0xAF70A0), and when that
    // is another node the two are linked (DisplayObject::linkMask) and the answer is true, else
    // false. The masked node is drawn through the mask's shape, the mask not at all (draw.cpp).
    clipMethod(rt, proto, "setMask", [](Runtime& rt, MovieClip& clip, Args args) -> Value {
        if (args.empty()) return Value();
        if (args[0].isUndefined() || args[0].isNull()) {
            clip.unlinkMask();
            return Value(true);
        }

        DisplayObject* mask = displayOf(args[0]);
        if (!mask) {
            MovieClip* root = &clip;
            while (root->parent()) root = root->parent();
            mask = root->find(rt.toString(args[0]));
        }

        return Value(mask && clip.linkMask(*mask));
    });

    for (const char* name : {"startDrag", "stopDrag", "attachAudio", "attachVideo"})
        rt.defineMethod(proto, name, [](Runtime&, const Value&, Args) -> Value { return Value(); });

    // what no movie calls
    for (const char* name : {"localToGlobal", "globalToLocal", "hitTest", "getBounds", "attachBitmap", "beginFill",
                             "beginGradientFill", "moveTo", "lineTo", "curveTo", "lineStyle", "endFill", "clear",
                             "createTextField", "getURL", "loadMovie", "unloadMovie", "loadVariables"}) {
        const std::string n = name;
        rt.defineMethod(proto, name, [n](Runtime& rt, const Value&, Args) -> Value {
            rt.error("MovieClip.%s isn't implemented", n.c_str());
            return Value();
        });
    }
}

// TextField (ASconstructor 104; its prototype's "6getTextFormat,6setTextFormat,6removeTextField,
// 6getNewTextFormat,6setNewTextFormat,6getDepth,7replaceText,..." and AsBroadcaster.initialize;
// the field's properties in its object, MovieClipBuiltins.h). Ruffle's text_field.rs (MIT) read
// for the properties' conversions.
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

// TextFormat (the bootstrap's, made on first use): font, size, color, bold, italic, underline,
// url, target, align, leftMargin, rightMargin, indent, leading from the constructor's arguments,
// the rest null. [I] Plain properties (Flash's are accessors that convert what's set: Ruffle's
// text_format.rs, MIT); formatOf converts them when a field takes the format.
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
