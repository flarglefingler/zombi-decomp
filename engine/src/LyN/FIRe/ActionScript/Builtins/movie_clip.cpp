// MovieClip (the bootstrap's MovieClip.prototype: ASnative 900's "attachMovie,swapDepths,
// localToGlobal,globalToLocal,hitTest,getBounds,getBytesTotal,getBytesLoaded,6attachAudio,
// 6attachVideo,6getDepth,6setMask,play,stop,nextFrame,prevFrame,gotoAndPlay,gotoAndStop,
// duplicateMovieClip,removeMovieClip,startDrag,stopDrag,7getNextHighestDepth,7getInstanceAtDepth,
// getSWFVersion,8attachBitmap", 901's createEmptyMovieClip and the drawing API, useHandCursor and
// enabled true; getURL, loadMovie, unloadMovie, loadVariables in script). After Ruffle's
// globals/movie_clip.rs (MIT) for the depths and gotos.
#include "FIRe/ActionScript/Builtins/movie_clip_methods.h"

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
#include "FIRe/DisplayList/TextField.h"

namespace LyN::FIRe::ActionScript {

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

}  // namespace LyN::FIRe::ActionScript
