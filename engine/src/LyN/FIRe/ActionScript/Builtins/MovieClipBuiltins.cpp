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

// The three script classes of the display list, installed into the global object by Builtins.cpp:
//   MovieClip   MovieClip.prototype's methods (play, gotoAndStop, attachMovie, swapDepths, setMask, ...), and the
//               gotos, duplicateClip and removeClip that the timeline actions run too
//   TextField   TextField.prototype's methods, the properties a field answers in its script object (text, htmlText,
//               autoSize, textColor, ...) and TextField.StyleSheet
//   TextFormat  the TextFormat constructor, makeTextFormat (a field's format as an object) and formatOf (an object
//               as a field's format)
// Was: movie_clip.cpp, text_field.cpp, text_format.cpp
// Each part keeps its own comments, addresses and markers. The specs: docs/formats/fire.md.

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

// The arguments of the methods that take several: attachMovie(symbol, name, depth, initObject),
// createEmptyMovieClip(name, depth) and duplicateMovieClip(name, depth, initObject)
constexpr size_t kAttachSymbolArg = 0;
constexpr size_t kAttachNameArg = 1;
constexpr size_t kAttachDepthArg = 2;
constexpr size_t kAttachInitObjectArg = 3;
constexpr size_t kAttachMinArgs = 3;
constexpr size_t kCreateNameArg = 0;
constexpr size_t kCreateDepthArg = 1;
constexpr size_t kCreateMinArgs = 2;
constexpr size_t kDuplicateNameArg = 0;
constexpr size_t kDuplicateDepthArg = 1;
constexpr size_t kDuplicateInitObjectArg = 2;
constexpr size_t kDuplicateMinArgs = 2;

// The base the strict integer parse reads in (0xAF3480)
constexpr u32 kDecimalBase = 10;

const SpriteDef& emptySprite() {
    static const SpriteDef emptyDef = [] {
        SpriteDef sprite;
        sprite.frameCount = 1;
        sprite.frames.resize(1);
        return sprite;
    }();

    return emptyDef;
}

MovieClip* clipOf(const Value& thisVal) {
    Object* object = thisVal.object();
    return object && object->cls() == Object::Class::Stage ? static_cast<StageObject*>(object)->clip() : nullptr;
}

DisplayObject* displayOf(const Value& value) {
    Object* object = value.object();
    return object && object->cls() == Object::Class::Stage ? static_cast<StageObject*>(object)->display() : nullptr;
}

// A clip a script made: named, at its depth, then its first frame, the init object and its
// class's constructor at once
MovieClip* attach(Runtime& runtime, MovieClip& parent, std::unique_ptr<DisplayObject> child, const std::string& name,
                  i32 depth, Object* init) {
    child->setName(name);
    child->setPlacedByScript(true);
    DisplayObject* placed = parent.addChild(std::move(child), depth);
    if (ScriptHost* host = parent.host()) host->created(*placed);
    if (placed->kind() != DisplayObject::Kind::MovieClip) return nullptr;
    MovieClip* clip = static_cast<MovieClip*>(placed);
    if (auto* scripts = dynamic_cast<TimelineScripts*>(parent.host()))
        scripts->constructByScript(*clip, init);
    else
        clip->firstFrame();

    return clip;
}

// The white space FIRe's two number scans skip: space, tab, carriage return, line feed
bool isScanSpace(char character) {
    return character == ' ' || character == '\t' || character == '\r' || character == '\n';
}

// FIRe's number scan (0xAF3340, lenient): spaces, a sign, then a digit (or '.' and a digit)
bool startsWithNumber(const std::string& text) {
    size_t i = 0;
    while (i < text.size() && isScanSpace(text[i])) i++;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) i++;
    if (i < text.size() && std::isdigit(u8(text[i]))) return true;

    return i + 1 < text.size() && text[i] == '.' && std::isdigit(u8(text[i + 1]));
}

// FIRe's strict integer parse (0xAF3480, base 10): spaces, a sign, then only digits, wrapping
std::optional<i32> strictInteger(const std::string& text) {
    size_t i = 0;
    while (i < text.size() && isScanSpace(text[i])) i++;
    bool negative = false;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) negative = text[i++] == '-';
    if (i >= text.size()) return std::nullopt;
    u32 value = 0;
    for (; i < text.size(); i++) {
        if (!std::isdigit(u8(text[i]))) return std::nullopt;
        value = value * kDecimalBase + u32(text[i] - '0');
    }

    return i32(negative ? 0u - value : value);
}

using ClipFn = Value (*)(Runtime& runtime, MovieClip& clip, Args args);

// A MovieClip method: `this` a clip, else undefined
void clipMethod(Runtime& runtime, Object* proto, const char* name, ClipFn function) {
    runtime.defineMethod(proto, name, [function](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        MovieClip* clip = clipOf(thisVal);
        return clip ? function(runtime, *clip, args) : Value();
    });
}

}  // namespace

void gotoFrameNumber(Runtime& runtime, MovieClip& clip, i32 frame1) {
    if (frame1 <= 0) return;
    clip.gotoFrame(u32(frame1 - 1));
}

void gotoLabel(Runtime& runtime, MovieClip& clip, const std::string& label) {
    if (!clip.gotoLabel(label) && runtime.traceLevel() >= 2)
        runtime.error("goto: no frame labelled '%s'", label.c_str());
}

void gotoFrameValue(Runtime& runtime, MovieClip& clip, const Value& frame, bool play, u16 sceneBias) {
    const std::string text = runtime.toString(frame);
    if (!startsWithNumber(text) && text.find_first_of(":/.") != std::string::npos) {
        runtime.error("goto: frame paths ('%s') aren't supported", text.c_str());
        return;
    }

    i32 frame0;
    if (const auto integer = strictInteger(text))
        frame0 = i32(u32(*integer) - 1);
    else if (const auto labelFrame = clip.labelFrame(text))
        frame0 = i32(*labelFrame);
    else
        return;
    if (frame0 < 0) return;
    clip.stop();
    clip.gotoFrame(u32(frame0) + sceneBias);
    if (play) clip.play();
}

void nextFrame(Runtime& runtime, MovieClip& clip) {
    clip.stop();
    if (clip.currentFrame() + 1 < clip.frameCount()) clip.gotoFrame(clip.currentFrame() + 1);
}

void prevFrame(Runtime& runtime, MovieClip& clip) {
    clip.stop();
    if (clip.currentFrame() > 0) clip.gotoFrame(clip.currentFrame() - 1);
}

// Ruffle's clone_sprite: the same character (an empty clip for a script-made one), its transform,
// colour transform and clip depth, at the depth in the same parent
MovieClip* duplicateClip(Runtime& runtime, DisplayObject& source, const std::string& name, i32 scriptDepth) {
    MovieClip* parent = source.parent();
    if (!parent) return nullptr;
    const i32 depth = scriptDepth + kScriptDepthOffset;
    if (depth < 0 || depth > kMaxDepth) return nullptr;
    std::unique_ptr<DisplayObject> copy;
    if (source.characterId() != 0)
        copy = parent->instantiate(source.characterId());
    else if (source.kind() == DisplayObject::Kind::MovieClip)
        copy = std::make_unique<MovieClip>(source.movie(), 0, emptySprite(), parent->host());
    if (!copy) return nullptr;
    copy->setMatrix(source.matrix());
    copy->setColorTransform(source.colorTransform());
    copy->setClipDepth(source.clipDepth());
    copy->setVisible(source.visible());

    return attach(runtime, *parent, std::move(copy), name, depth, nullptr);
}

void removeClip(Runtime& runtime, DisplayObject& display) {
    MovieClip* parent = display.parent();
    if (!parent) return;
    if (display.depth() < kScriptDepthOffset || display.depth() >= kMaxRemoveDepth) return;
    parent->removeChild(display.depth());
}

// One function of about 170 lines, a list of method registrations. Cutting it into three step functions (the playback
// methods, the depth methods, the creation methods) was tried: it changed the compiled code of the file (the
// lambdas' instances and the file's other functions), so it stays whole.
void installMovieClipClass(Runtime& runtime, Object* global) {
    Runtime::Classes& classes = runtime.classes();
    Object* proto = runtime.makeObject();
    classes.movieClipProto = proto;

    // `MovieClip` is an empty function in the bootstrap (a clip isn't made with new)
    NativeFunction* constructor = runtime.makeNative(nullptr, nullptr, proto);
    global->define("MovieClip", Value(static_cast<Object*>(constructor)), kDontEnum);
    proto->define("useHandCursor", Value(true));
    proto->define("enabled", Value(true));

    clipMethod(runtime, proto, "play", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        clip.play();
        return Value();
    });

    clipMethod(runtime, proto, "stop", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        clip.stop();
        return Value();
    });

    clipMethod(runtime, proto, "nextFrame", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        nextFrame(runtime, clip);
        return Value();
    });

    clipMethod(runtime, proto, "prevFrame", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        prevFrame(runtime, clip);
        return Value();
    });

    clipMethod(runtime, proto, "gotoAndStop", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        gotoFrameValue(runtime, clip, arg(args, 0), false, 0);
        return Value();
    });

    clipMethod(runtime, proto, "gotoAndPlay", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        gotoFrameValue(runtime, clip, arg(args, 0), true, 0);
        return Value();
    });

    clipMethod(runtime, proto, "getDepth", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        return Value(clip.depth() - kScriptDepthOffset);
    });

    clipMethod(runtime, proto, "getNextHighestDepth", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        return Value(std::max(clip.highestDepth() - (kScriptDepthOffset - 1), 0));
    });

    clipMethod(runtime, proto, "getInstanceAtDepth", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        if (args.empty()) return Value();
        DisplayObject* child = clip.childAt(runtime.toInt32(args[0]) + kScriptDepthOffset);
        if (!child) return Value();
        if (child->kind() != DisplayObject::Kind::MovieClip && child->kind() != DisplayObject::Kind::TextField)
            return Value(static_cast<Object*>(runtime.objectFor(clip)));

        return Value(static_cast<Object*>(runtime.objectFor(*child)));
    });

    clipMethod(runtime, proto, "getSWFVersion", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        return Value(i32(clip.movie().version()));
    });

    // [I] the movie's size for both: a FIRe movie is in memory whole
    clipMethod(runtime, proto, "getBytesLoaded", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        return Value(f64(clip.movie().byteSize()));
    });

    clipMethod(runtime, proto, "getBytesTotal", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        return Value(f64(clip.movie().byteSize()));
    });

    clipMethod(runtime, proto, "attachMovie", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        if (args.size() < kAttachMinArgs) return Value();
        const std::string symbol = runtime.toString(args[kAttachSymbolArg]);
        const std::string name = runtime.toString(args[kAttachNameArg]);
        const i32 depth = runtime.toInt32(args[kAttachDepthArg]) + kScriptDepthOffset;

        if (depth < 0 || depth > kMaxDepth) return Value();
        auto id = clip.movie().exported(symbol);
        if (!id) {
            runtime.error("attachMovie: no symbol '%s'", symbol.c_str());
            return Value();
        }

        std::unique_ptr<DisplayObject> instance = clip.instantiate(*id);
        if (!instance) return Value();
        MovieClip* made =
            attach(runtime, clip, std::move(instance), name, depth, arg(args, kAttachInitObjectArg).object());

        return made ? Value(static_cast<Object*>(runtime.objectFor(*made))) : Value();
    });

    clipMethod(runtime, proto, "createEmptyMovieClip", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        if (args.size() < kCreateMinArgs) return Value();
        const std::string name = runtime.toString(args[kCreateNameArg]);
        const i32 depth = runtime.toInt32(args[kCreateDepthArg]) + kScriptDepthOffset;
        auto empty = std::make_unique<MovieClip>(clip.movie(), 0, emptySprite(), clip.host());
        MovieClip* made = attach(runtime, clip, std::move(empty), name, depth, nullptr);

        return made ? Value(static_cast<Object*>(runtime.objectFor(*made))) : Value();
    });

    clipMethod(runtime, proto, "duplicateMovieClip", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        if (args.size() < kDuplicateMinArgs) return Value();
        MovieClip* made = duplicateClip(runtime, clip, runtime.toString(args[kDuplicateNameArg]),
                                        runtime.toInt32(args[kDuplicateDepthArg]));
        if (made && arg(args, kDuplicateInitObjectArg).object()) {
            Object* init = args[kDuplicateInitObjectArg].object();
            StageObject* duplicate = runtime.objectFor(*made);
            std::vector<std::string> keys = init->keys(runtime);

            for (size_t i = keys.size(); i-- > 0;) duplicate->set(runtime, keys[i], init->get(runtime, keys[i]));
        }

        return made ? Value(static_cast<Object*>(runtime.objectFor(*made))) : Value();
    });

    runtime.defineMethod(proto, "removeMovieClip", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        if (DisplayObject* display = displayOf(thisVal)) removeClip(runtime, *display);
        return Value();
    });

    // swapDepths(depth or clip): moves the clip, taking the other's place
    clipMethod(runtime, proto, "swapDepths", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        MovieClip* parent = clip.parent();
        if (!parent || args.empty()) return Value();
        i32 depth;
        if (args[0].isNumber()) {
            depth = ActionScript::toInt32(args[0].number()) + kScriptDepthOffset;
        } else {
            DisplayObject* other = displayOf(args[0]);
            if (!other) {
                const std::string path = runtime.toString(args[0]);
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
    clipMethod(runtime, proto, "setMask", [](Runtime& runtime, MovieClip& clip, Args args) -> Value {
        if (args.empty()) return Value();
        if (args[0].isUndefined() || args[0].isNull()) {
            clip.unlinkMask();
            return Value(true);
        }

        DisplayObject* mask = displayOf(args[0]);
        if (!mask) {
            MovieClip* root = &clip;
            while (root->parent()) root = root->parent();
            mask = root->find(runtime.toString(args[0]));
        }

        return Value(mask && clip.linkMask(*mask));
    });

    for (const char* name : {"startDrag", "stopDrag", "attachAudio", "attachVideo"})
        runtime.defineMethod(proto, name, [](Runtime&, const Value&, Args) -> Value { return Value(); });

    // what no movie calls
    for (const char* name : {"localToGlobal", "globalToLocal", "hitTest", "getBounds", "attachBitmap", "beginFill",
                             "beginGradientFill", "moveTo", "lineTo", "curveTo", "lineStyle", "endFill", "clear",
                             "createTextField", "getURL", "loadMovie", "unloadMovie", "loadVariables"}) {
        const std::string methodName = name;
        runtime.defineMethod(proto, name, [methodName](Runtime& runtime, const Value&, Args) -> Value {
            runtime.error("MovieClip.%s isn't implemented", methodName.c_str());
            return Value();
        });
    }
}

// TextField (ASconstructor 104; its prototype's "6getTextFormat,6setTextFormat,6removeTextField,
// 6getNewTextFormat,6setNewTextFormat,6getDepth,7replaceText,..." and AsBroadcaster.initialize;
// the field's properties in its object, MovieClipBuiltins.h). Ruffle's text_field.rs (MIT) read
// for the properties' conversions.
namespace {

// UTF-8 (what utf8 writes): a code point below kAsciiLimit is one byte, below kTwoByteLimit two, below
// kThreeByteLimit three, else four; the first byte carries the lead tag of its length, each following
// byte kContinuationLead and kContinuationBits of the code point
constexpr u32 kAsciiLimit = 0x80;
constexpr u32 kTwoByteLimit = 0x800;
constexpr u32 kThreeByteLimit = 0x10000;
constexpr u32 kTwoByteLead = 0xC0;
constexpr u32 kThreeByteLead = 0xE0;
constexpr u32 kFourByteLead = 0xF0;
constexpr u32 kContinuationLead = 0x80;
constexpr u32 kContinuationMask = 0x3F;
constexpr int kContinuationBits = 6;

// A colour as a script number is 0xRRGGBB; a colour made from one is opaque
constexpr int kRedShift = 16;
constexpr int kGreenShift = 8;
constexpr u8 kOpaque = 255;

// The length of "__zd_style_", the prefix of the keys setStyle stores a sheet's styles under (the field keeps its
// assigned sheet under "__zd_stylesheet"); the key strings stay literals in the code: a named constant array
// for them changed the compiled string constructions
constexpr size_t kStylePrefixLength = 11;

// The base a CSS colour ("#RRGGBB") is read in
constexpr int kHexBase = 16;

// A field's height, margins, indent and leading are in twips (1/20 of a pixel); a TextFormat's are in pixels
constexpr f32 kTwipsPerPixel = 20.0f;

std::string utf8(const std::u32string& text) {
    std::string out;
    for (char32_t codePoint : text) {
        if (codePoint < kAsciiLimit) {
            out.push_back(char(codePoint));
        } else if (codePoint < kTwoByteLimit) {
            out.push_back(char(kTwoByteLead | codePoint >> kContinuationBits));
            out.push_back(char(kContinuationLead | (codePoint & kContinuationMask)));
        } else if (codePoint < kThreeByteLimit) {
            out.push_back(char(kThreeByteLead | codePoint >> (2 * kContinuationBits)));
            out.push_back(char(kContinuationLead | (codePoint >> kContinuationBits & kContinuationMask)));
            out.push_back(char(kContinuationLead | (codePoint & kContinuationMask)));
        } else {
            out.push_back(char(kFourByteLead | codePoint >> (3 * kContinuationBits)));
            out.push_back(char(kContinuationLead | (codePoint >> (2 * kContinuationBits) & kContinuationMask)));
            out.push_back(char(kContinuationLead | (codePoint >> kContinuationBits & kContinuationMask)));
            out.push_back(char(kContinuationLead | (codePoint & kContinuationMask)));
        }
    }

    return out;
}

// The field's text without its markup, paragraphs joined by '\r'
std::string plainTextOf(const TextField& field) {
    if (!field.html()) return field.text();
    std::string out;
    const std::vector<TextParagraph> paragraphs = parseHtmlText(field.text(), TextFormat{});
    for (size_t i = 0; i < paragraphs.size(); i++) {
        if (i) out += '\r';
        for (const TextRun& run : paragraphs[i].runs) out += utf8(run.text);
    }

    return out;
}

TextField* fieldOf(const Value& thisVal) {
    Object* object = thisVal.object();
    return object && object->cls() == Object::Class::Stage ? static_cast<StageObject*>(object)->textField() : nullptr;
}

}  // namespace

bool isTextFieldProperty(const std::string& name) {
    static const char* kNames[] = {"text",         "htmlText",   "html",       "autoSize",   "wordWrap", "multiline",
                                   "textWidth",    "textHeight", "textColor",  "length",     "scroll",   "maxscroll",
                                   "bottomScroll", "hscroll",    "maxhscroll", "embedFonts", "type",     "styleSheet"};

    for (const char* propertyName : kNames)
        if (name == propertyName) return true;
    return false;
}

bool getTextFieldProperty(Runtime& runtime, TextField& field, const std::string& name, Value& out) {
    if (name == "text") {
        out = Value(plainTextOf(field));
    } else if (name == "htmlText") {
        // [I] Flash returns its own HTML regenerated from the formats; this is the text as set
        out = Value(field.text());
    } else if (name == "html") {
        out = Value(field.html());
    } else if (name == "autoSize") {
        static const char* kModes[] = {"none", "left", "center", "right"};
        out = Value(kModes[field.autoSize()]);
    } else if (name == "wordWrap") {
        out = Value(field.wordWrap());
    } else if (name == "multiline") {
        out = Value(field.multiline());
    } else if (name == "textWidth" || name == "textHeight") {
        const TextLayout& layout = runtime.host().layout(field);
        out = Value(std::trunc(f64(name == "textWidth" ? layout.textWidth : layout.textHeight)));
    } else if (name == "styleSheet") {
        out = runtime.objectFor(field)->get(runtime, "__zd_stylesheet");
    } else if (name == "textColor") {
        Rgba color = field.def().color;
        if (field.newFormat().color) color = *field.newFormat().color;
        out = Value(f64(u32(color.r) << kRedShift | u32(color.g) << kGreenShift | color.b));
    } else if (name == "length") {
        out = Value(f64(toUtf16(plainTextOf(field)).size()));
    } else if (name == "scroll" || name == "maxscroll" || name == "bottomScroll") {
        out = Value(1);  // [I] the HUD's fields don't scroll
    } else if (name == "hscroll" || name == "maxhscroll") {
        out = Value(0);
    } else if (name == "embedFonts") {
        out = Value(field.def().has(EditTextDef::kUseOutlines));
    } else if (name == "type") {
        out = Value(field.def().has(EditTextDef::kReadOnly) ? "dynamic" : "input");
    } else {
        return false;
    }

    return true;
}

bool setTextFieldProperty(Runtime& runtime, TextField& field, const std::string& name, const Value& value) {
    if (name == "text") {
        field.setText(runtime.toString(value));
    } else if (name == "htmlText") {
        field.setHtmlText(runtime.toString(value));
    } else if (name == "html") {
        field.setHtml(runtime.toBoolean(value));
    } else if (name == "autoSize") {
        TextField::AutoSize autoSize = TextField::kNone;
        if (value.isBoolean()) {
            autoSize = value.boolean() ? TextField::kLeft : TextField::kNone;
        } else {
            std::string mode = runtime.toString(value);
            for (char& character : mode) character = char(std::tolower(u8(character)));
            if (mode == "left")
                autoSize = TextField::kLeft;
            else if (mode == "center")
                autoSize = TextField::kCenter;
            else if (mode == "right")
                autoSize = TextField::kRight;
            else
                autoSize = TextField::kNone;
        }

        field.setAutoSize(autoSize);
    } else if (name == "wordWrap") {
        field.setWordWrap(runtime.toBoolean(value));
    } else if (name == "multiline") {
        field.setMultiline(runtime.toBoolean(value));
    } else if (name == "styleSheet") {
        // 0xB278F0 cases 0x3B/0x3C -> 0xB1D380: retain the sheet and reparse the field.
        // [I, T33] Copy supported styles at assignment; later sheet mutation is not mirrored.
        runtime.objectFor(field)->define("__zd_stylesheet", value, kDontEnum);
        std::unordered_map<std::string, TextField::Format> styles;
        if (Object* sheet = value.object()) {
            for (const auto& [propertyName, property] : sheet->properties().entries()) {
                if (!propertyName.starts_with("__zd_style_")) continue;
                Object* style = property.value.object();
                if (!style) continue;
                TextField::Format format;
                auto string = [&](const char* key) { return runtime.toString(style->get(runtime, key)); };
                if (style->has(runtime, "fontFamily")) format.font = string("fontFamily");
                if (style->has(runtime, "fontSize")) format.size = std::strtof(string("fontSize").c_str(), nullptr);
                if (style->has(runtime, "color")) {
                    const std::string color = string("color");
                    const u32 rgb =
                        u32(std::strtoul(color.c_str() + (color.starts_with("#") ? 1 : 0), nullptr, kHexBase));

                    format.color = Rgba{u8(rgb >> kRedShift), u8(rgb >> kGreenShift), u8(rgb), kOpaque};
                }

                if (style->has(runtime, "fontWeight")) format.bold = string("fontWeight") == "bold";
                if (style->has(runtime, "fontStyle")) format.italic = string("fontStyle") == "italic";
                if (style->has(runtime, "textDecoration")) format.underline = string("textDecoration") == "underline";
                if (style->has(runtime, "textAlign")) {
                    const std::string align = string("textAlign");

                    // (an if chain for this nested ternary changed the compiled code of the file: kept)
                    format.align = align == "center"    ? EditTextDef::kCenter
                                   : align == "right"   ? EditTextDef::kRight
                                   : align == "justify" ? EditTextDef::kJustify
                                                        : EditTextDef::kLeft;
                }

                styles.emplace(propertyName.substr(kStylePrefixLength), std::move(format));
            }
        }

        field.setStyles(std::move(styles));
    } else if (name == "textColor") {
        const u32 rgb = toUint32(runtime.toNumber(value));
        TextField::Format format;
        format.color = Rgba{u8(rgb >> kRedShift), u8(rgb >> kGreenShift), u8(rgb), kOpaque};
        field.setCurrentFormat(format);
        field.setNewFormat(format);
    } else if (isTextFieldProperty(name)) {
        // read-only, or nothing to change in FIRe's fields
    } else {
        return false;
    }

    return true;
}

void installTextFieldClass(Runtime& runtime, Object* global) {
    Runtime::Classes& classes = runtime.classes();
    Object* proto = runtime.makeObject();
    classes.textFieldProto = proto;
    NativeFunction* constructor = runtime.makeNative(nullptr, nullptr, proto);
    global->define("TextField", Value(static_cast<Object*>(constructor)), kDontEnum);

    // AsBroadcaster.initialize(TextField.prototype): its listeners are the prototype's
    const Value broadcasterArgs[1] = {Value(proto)};
    runtime.global()->get(runtime, "AsBroadcaster").object()->callMethod(runtime, "initialize", broadcasterArgs);

    runtime.defineMethod(proto, "getDepth", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        TextField* field = fieldOf(thisVal);
        return field ? Value(field->depth() - kScriptDepthOffset) : Value();
    });

    runtime.defineMethod(proto, "removeTextField", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        TextField* field = fieldOf(thisVal);
        if (field && field->parent() && field->depth() >= kScriptDepthOffset)
            field->parent()->removeChild(field->depth());
        return Value();
    });

    runtime.defineMethod(proto, "getTextFormat", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        TextField* field = fieldOf(thisVal);
        return field ? Value(makeTextFormat(runtime, *field, true)) : Value();
    });

    runtime.defineMethod(proto, "getNewTextFormat", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        TextField* field = fieldOf(thisVal);
        return field ? Value(makeTextFormat(runtime, *field, false)) : Value();
    });

    // setTextFormat(format) / (index, format) / (begin, end, format): [I] over the whole text
    runtime.defineMethod(proto, "setTextFormat", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        TextField* field = fieldOf(thisVal);
        if (!field || args.empty()) return Value();
        Object* textFormat = args.back().object();
        if (!textFormat) return Value();
        field->setCurrentFormat(formatOf(runtime, textFormat));

        return Value();
    });

    runtime.defineMethod(proto, "setNewTextFormat", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        TextField* field = fieldOf(thisVal);
        Object* textFormat = arg(args, 0).object();
        if (field && textFormat) field->setNewFormat(formatOf(runtime, textFormat));
        return Value();
    });

    for (const char* name :
         {"replaceText", "getLineMetrics", "getCharIndex", "getCharPos", "deleteText", "insertText", "getCharLine"}) {
        const std::string methodName = name;
        runtime.defineMethod(proto, name, [methodName](Runtime& runtime, const Value&, Args) -> Value {
            runtime.error("TextField.%s isn't implemented", methodName.c_str());
            return Value();
        });
    }

    // TextField.StyleSheet: the credits supply their CSS through setStyle; 0xB1B230 consumes it.
    Object* sheetProto = runtime.makeObject();
    NativeFunction* sheet = runtime.makeNative(
        nullptr, [](Runtime& runtime, const Value& thisVal, Args) -> Value { return thisVal; }, sheetProto);

    constructor->define("StyleSheet", Value(static_cast<Object*>(sheet)), kDontEnum);
    runtime.defineMethod(sheetProto, "setStyle", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        if (Object* object = thisVal.object())
            object->set(runtime, "__zd_style_" + runtime.toString(arg(args, 0)), arg(args, 1));
        return Value();
    });

    runtime.defineMethod(sheetProto, "getStyle", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = thisVal.object();
        return object ? object->get(runtime, "__zd_style_" + runtime.toString(arg(args, 0))) : Value();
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

// The constructor's arguments are the first 13 of the fields (font ... leading)
constexpr size_t kCtorArgs = 13;

const char* alignName(u8 alignment) {
    switch (alignment) {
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

Object* makeTextFormat(Runtime& runtime, const TextField& field, bool current) {
    Object* textFormat = runtime.heap().make<Object>(Value(runtime.classes().textFormatProto));
    for (const char* fieldName : kFields) textFormat->define(fieldName, Value::null());
    const EditTextDef& def = field.def();
    TextField::Format format;
    if (const FontDef* font = field.movie().font(def.fontId)) format.font = font->name;
    format.size = def.height / kTwipsPerPixel;
    format.color = def.color;
    format.align = def.align;
    format.leftMargin = def.leftMargin / kTwipsPerPixel;
    format.rightMargin = def.rightMargin / kTwipsPerPixel;
    format.indent = def.indent / kTwipsPerPixel;
    format.leading = def.leading / kTwipsPerPixel;
    format.bold = format.italic = format.underline = false;
    format.merge(field.newFormat());

    if (current) format.merge(field.currentFormat());
    textFormat->define("font", Value(*format.font));
    textFormat->define("size", Value(f64(*format.size)));
    textFormat->define(
        "color", Value(f64(u32(format.color->r) << kRedShift | u32(format.color->g) << kGreenShift | format.color->b)));
    textFormat->define("bold", Value(*format.bold));
    textFormat->define("italic", Value(*format.italic));
    textFormat->define("underline", Value(*format.underline));
    textFormat->define("align", Value(alignName(*format.align)));
    textFormat->define("leftMargin", Value(f64(*format.leftMargin)));
    textFormat->define("rightMargin", Value(f64(*format.rightMargin)));
    textFormat->define("indent", Value(f64(*format.indent)));
    textFormat->define("leading", Value(f64(*format.leading)));

    return textFormat;
}

TextField::Format formatOf(Runtime& runtime, Object* textFormat) {
    TextField::Format format;
    auto number = [&](const char* name, std::optional<f32>& out) {
        const Value value = textFormat->get(runtime, name);
        if (!value.isNullish()) out = f32(runtime.toNumber(value));
    };

    const Value font = textFormat->get(runtime, "font");
    if (!font.isNullish()) format.font = runtime.toString(font);
    number("size", format.size);
    const Value color = textFormat->get(runtime, "color");
    if (!color.isNullish()) {
        const u32 rgb = toUint32(runtime.toNumber(color));
        format.color = Rgba{u8(rgb >> kRedShift), u8(rgb >> kGreenShift), u8(rgb), kOpaque};
    }

    for (auto [name, flag] : {std::pair{"bold", &format.bold}, std::pair{"italic", &format.italic},
                              std::pair{"underline", &format.underline}}) {
        const Value value = textFormat->get(runtime, name);
        if (!value.isNullish()) *flag = runtime.toBoolean(value);
    }

    const Value align = textFormat->get(runtime, "align");
    if (!align.isNullish()) {
        const std::string alignment = runtime.toString(align);

        // (an if chain for this nested ternary changed the compiled code of the file: kept)
        format.align = alignment == "right"     ? EditTextDef::kRight
                       : alignment == "center"  ? EditTextDef::kCenter
                       : alignment == "justify" ? EditTextDef::kJustify
                                                : EditTextDef::kLeft;
    }

    number("leading", format.leading);
    number("letterSpacing", format.letterSpacing);
    number("leftMargin", format.leftMargin);
    number("rightMargin", format.rightMargin);
    number("indent", format.indent);

    return format;
}

void installTextFormatClass(Runtime& runtime, Object* global) {
    Runtime::Classes& classes = runtime.classes();
    Object* proto = runtime.makeObject();
    classes.textFormatProto = proto;
    NativeFunction* constructor = runtime.makeNative(
        nullptr,
        [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
            Object* object = thisVal.object();
            if (!object) return thisVal;
            for (size_t i = 0; i < sizeof(kFields) / sizeof(kFields[0]); i++)
                object->define(kFields[i],
                               i < kCtorArgs && i < args.size() && !args[i].isUndefined() ? args[i] : Value::null());

            return thisVal;
        },
        proto);
    classes.textFormat = constructor;
    global->define("TextFormat", Value(static_cast<Object*>(constructor)), kDontEnum);
}

}  // namespace LyN::FIRe::ActionScript
