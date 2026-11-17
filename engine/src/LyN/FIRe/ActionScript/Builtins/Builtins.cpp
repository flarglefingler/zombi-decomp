#include <cmath>

#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/DisplayList/DisplayObject.h"
#include "FIRe/ActionScript/Tweens.h"

// Builtins (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   builtins.cpp                      (no class of its own)
//   as_broadcaster.cpp                (no class of its own)
//   color.cpp                         (no class of its own)
//   fire_globals.cpp                  (no class of its own)
//   sound.cpp                         (no class of its own)

namespace LyN::FIRe::ActionScript {

void installBuiltins(Runtime& rt) {
    Runtime::Classes& c = rt.classes();

    // Object and Function first: every other object's prototypes
    c.objectProto = rt.heap().make<Object>();
    c.functionProto = rt.heap().make<Object>(Value(c.objectProto));

    // _global (0xAF9170's first object, 0xB06E50, made before Object is) has no prototype, as
    // Flash's: it traces "[type Object]" [I: Flash's; where FIRe's object takes Object.prototype
    // (the context's +0x508, 0xAE0A10) not traced]
    Object* global = rt.heap().make<Object>();
    rt.setGlobal(global);

    installObjectClass(rt, global);
    installFunctionClass(rt, global);
    installArrayClass(rt, global);
    installBooleanClass(rt, global);
    installStringClass(rt, global);
    installNumberClass(rt, global);
    installMovieClipClass(rt, global);
    installAsBroadcaster(rt, global);
    installGlobalFunctions(rt, global);
    installMath(rt, global);
    installTextFieldClass(rt, global);
    installTextFormatClass(rt, global);
    installErrorClasses(rt, global);
    installColorClass(rt, global);
    installSoundClass(rt, global);
    rt.extendedEvents().install(rt, global);
    installFireGlobals(rt, global);

    // 0xAF9170, after the bootstrap: every property of _global DontEnum
    for (auto& [name, p] : global->properties().entries()) p.attributes |= kDontEnum;
}

// AsBroadcaster: the bootstrap's (0xCFE390) empty function (so with a `prototype`, as any script
// function) with initialize, addListener and removeListener in script, done here natively with
// the script's steps (members looked up and called as it does them), and broadcastMessage
// (ASnative 101, 12).
namespace {

constexpr u8 kHidden = kDontEnum | kDontDelete;  // ASSetPropFlags(..., 131): 1 | 2 | 0x80

// removeListener(x): the first of this._listeners == x spliced out; true if one was
Value removeListener(Runtime& rt, Object* self, const Value& x) {
    Object* list = self->get(rt, "_listeners").object();
    for (i32 i = 0; rt.toBoolean(abstractLess(rt, Value(i), list ? list->get(rt, "length") : Value())); i++) {
        if (abstractEquals(rt, list->get(rt, std::to_string(i)), x)) {
            const Value spliceArgs[2] = {Value(i), Value(1)};
            list->callMethod(rt, "splice", spliceArgs);
            return Value(true);
        }
    }

    return Value(false);
}

// broadcastMessage(name, args...): each listener's method, by index up to the count at the start
Value broadcast(Runtime& rt, Object* self, Args args) {
    if (args.empty()) return Value();
    const std::string name = rt.toString(args[0]);
    Object* list = self->get(rt, "_listeners").object();
    if (!list) return Value();
    const i32 n = arrayLength(rt, list);
    for (i32 i = 0; i < n; i++)
        if (Object* l = arrayElement(rt, list, i).object()) l->callMethod(rt, name, args.subspan(1));

    return Value(n > 0);
}

void hide(Object* o, std::initializer_list<const char*> names) {
    for (const char* name : names)
        if (Property* p = o->properties().find(name)) p->attributes |= kHidden;
}

}  // namespace

void installAsBroadcaster(Runtime& rt, Object* global) {
    NativeFunction* b = rt.makeNative(nullptr, nullptr, rt.makeObject());
    global->define("AsBroadcaster", Value(static_cast<Object*>(b)), kDontEnum);

    // addListener(x): this.removeListener(x); this._listeners.push(x); true (a listener added again
    // moves to the end)
    NativeFunction* add = rt.makeNative([](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* self = rt.toObject(thisVal);
        if (!self) return Value(true);
        const Value x[1] = {arg(args, 0)};
        self->callMethod(rt, "removeListener", x);
        if (Object* list = self->get(rt, "_listeners").object()) list->callMethod(rt, "push", x);

        return Value(true);
    });

    NativeFunction* remove = rt.makeNative([](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* self = rt.toObject(thisVal);
        return self ? removeListener(rt, self, arg(args, 0)) : Value(false);
    });

    NativeFunction* message = rt.makeNative([](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* self = rt.toObject(thisVal);
        return self ? broadcast(rt, self, args) : Value();
    });

    // initialize(o): broadcastMessage, AsBroadcaster's addListener and removeListener as they are
    // now and an empty _listeners set on o, then hidden
    NativeFunction* init = rt.makeNative([message](Runtime& rt, const Value&, Args args) -> Value {
        Object* o = rt.toObject(arg(args, 0));
        if (!o) return Value();
        Object* from = rt.global()->get(rt, "AsBroadcaster").object();
        o->set(rt, "broadcastMessage", Value(static_cast<Object*>(message)));
        o->set(rt, "addListener", from ? from->get(rt, "addListener") : Value());
        o->set(rt, "removeListener", from ? from->get(rt, "removeListener") : Value());
        o->set(rt, "_listeners", Value(static_cast<Object*>(rt.makeArray())));
        hide(o, {"broadcastMessage", "addListener", "removeListener", "_listeners"});

        return Value();
    });

    b->define("broadcastMessage", Value(static_cast<Object*>(message)));
    b->define("addListener", Value(static_cast<Object*>(add)));
    b->define("removeListener", Value(static_cast<Object*>(remove)));
    b->define("initialize", Value(static_cast<Object*>(init)));

    // ASSetPropFlags(AsBroadcaster, null, 131)
    for (auto& [name, p] : b->properties().entries()) p.attributes |= kHidden;
}

// Color (the bootstrap's, ASnative 700: setRGB, setTransform, getRGB, getTransform on a target
// clip's colour transform). Only GreenSock's TintPlugin uses it, and no HUD tween tints.
namespace {
DisplayObject* targetOf(Runtime& rt, const Value& thisVal) {
    Object* o = thisVal.object();
    if (!o) return nullptr;
    Object* t = o->get(rt, "target").object();
    return t && t->cls() == Object::Class::Stage ? static_cast<StageObject*>(t)->display() : nullptr;
}
}  // namespace

void installColorClass(Runtime& rt, Object* global) {
    Object* proto = rt.makeObject();
    NativeFunction* ctor = rt.makeNative(
        nullptr,
        [](Runtime& rt, const Value& thisVal, Args args) -> Value {
            if (Object* o = thisVal.object()) o->define("target", arg(args, 0), kDontEnum);
            return thisVal;
        },
        proto);
    global->define("Color", Value(static_cast<Object*>(ctor)), kDontEnum);
    rt.defineMethod(proto, "setRGB", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        DisplayObject* d = targetOf(rt, thisVal);
        if (!d) return Value();
        const u32 rgb = toUint32(rt.toNumber(arg(args, 0)));
        ColorTransform c = d->colorTransform();
        c.mult[0] = c.mult[1] = c.mult[2] = 0;
        c.add[0] = i32(rgb >> 16 & 255);
        c.add[1] = i32(rgb >> 8 & 255);
        c.add[2] = i32(rgb & 255);
        d->setColorTransform(c);
        d->markScripted();

        return Value();
    });

    rt.defineMethod(proto, "getRGB", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        DisplayObject* d = targetOf(rt, thisVal);
        if (!d) return Value();
        const ColorTransform& c = d->colorTransform();
        return Value(f64(u32(c.add[0] & 255) << 16 | u32(c.add[1] & 255) << 8 | u32(c.add[2] & 255)));
    });

    // {ra, rb, ga, gb, ba, bb, aa, ab}: the multipliers in percent, the additions
    rt.defineMethod(proto, "setTransform", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        DisplayObject* d = targetOf(rt, thisVal);
        Object* t = arg(args, 0).object();
        if (!d || !t) return Value();
        ColorTransform c = d->colorTransform();
        const char* mults[4] = {"ra", "ga", "ba", "aa"};
        const char* adds[4] = {"rb", "gb", "bb", "ab"};

        for (int i = 0; i < 4; i++) {
            const Value m = t->get(rt, mults[i]), a = t->get(rt, adds[i]);
            if (!m.isUndefined()) c.mult[i] = i32(rt.toNumber(m) * 256.0 / 100.0);
            if (!a.isUndefined()) c.add[i] = i32(rt.toNumber(a));
        }

        d->setColorTransform(c);
        d->markScripted();
        return Value();
    });

    rt.defineMethod(proto, "getTransform", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        DisplayObject* d = targetOf(rt, thisVal);
        if (!d) return Value();
        const ColorTransform& c = d->colorTransform();
        Object* o = rt.makeObject();
        const char* mults[4] = {"ra", "ga", "ba", "aa"};
        const char* adds[4] = {"rb", "gb", "bb", "ab"};

        for (int i = 0; i < 4; i++) {
            o->define(mults[i], Value(f64(c.mult[i]) * 100.0 / 256.0));
            o->define(adds[i], Value(f64(c.add[i])));
        }

        return Value(o);
    });
}

// FIRe's own globals, made natively by the global set-up 0xAF9170 before the bootstrap:
// Localizer.getText (0xB10030), Timer.getMicroSec (0xB105A0), ASClass.register (0xB0FF60),
// fire.utils.Tween (0xB10610) and FireTween (0xB10A10). ExtendedEvents is extended_events.h's.
void installFireGlobals(Runtime& rt, Object* global) {
    // Localizer.getText(id, args...): the host's text for the id (0xB10030 -> the host's +0x510
    // interface, 0xB079D0), undefined when it has none. [I] Stage 4 gives the host the DLL's
    // rabbids::FireLocalizer; until then there's no text (HUD.feu doesn't call it)
    Object* localizer = rt.makeObject();
    global->define("Localizer", Value(localizer), kDontEnum);
    rt.defineMethod(localizer, "getText", [](Runtime& rt, const Value&, Args args) -> Value {
        if (args.empty() || !args[0].isString()) return Value();
        return rt.host().localize(rt, args);
    });

    // Timer.getMicroSec(): a microsecond clock, 31 bits (0xB105A0 -> 0xAB8740) [I: getTimer's
    // clock in microseconds]
    Object* timer = rt.makeObject();
    global->define("Timer", Value(timer), kDontEnum);
    rt.defineMethod(timer, "getMicroSec", [](Runtime& rt, const Value&, Args) -> Value {
        return Value(f64((u64(rt.host().timer()) * 1000) & 0x7FFFFFFF));
    });

    // ASClass.register(path): [I] what it registers (0xB0FF60 -> 0xB10460 per dotted prefix) isn't
    // traced; no movie calls it
    Object* asClass = rt.makeObject();
    global->define("ASClass", Value(asClass), kDontEnum);
    rt.defineMethod(asClass, "register", [](Runtime& rt, const Value&, Args) -> Value {
        rt.error("ASClass.register isn't implemented");
        return Value();
    });

    // 0xB10610 / 0xB10A10: the same native constructor in both namespaces.
    Object* fire = rt.makeObject();
    global->define("fire", Value(fire), kDontEnum);
    Object* utils = rt.makeObject();
    fire->define("utils", Value(utils));

    // HUD_MENU's getText wrapper calls fire.utils.Localizer.getText, the
    // namespace exported by FIRe's bootstrap (0xAF9170 / 0xB10030).
    utils->define("Localizer", Value(localizer));
    auto tween = [](Runtime& rt, const Value& self, Args args) -> Value {
        return rt.tweens().construct(rt, self, args);
    };
    utils->define("Tween", Value(static_cast<Object*>(rt.makeNative(tween, tween, rt.makeObject()))));
    global->define("FireTween", Value(static_cast<Object*>(rt.makeNative(tween, tween, rt.makeObject()))), kDontEnum);
}

// Sound (the bootstrap's, ASnative 500): the movies have no sounds (fire.md 8.1); only GreenSock's
// VolumePlugin touches a Sound, so the methods do nothing and the volume reads 100.
void installSoundClass(Runtime& rt, Object* global) {
    Object* proto = rt.makeObject();
    NativeFunction* ctor =
        rt.makeNative(nullptr, [](Runtime& rt, const Value& thisVal, Args) -> Value { return thisVal; }, proto);

    global->define("Sound", Value(static_cast<Object*>(ctor)), kDontEnum);
    for (const char* n : {"getVolume", "getPan"})
        rt.defineMethod(proto, n, [](Runtime& rt, const Value&, Args) -> Value { return Value(100); });
    for (const char* n :
         {"setVolume", "setPan", "setTransform", "getTransform", "stop", "attachSound", "start", "loadSound"})
        rt.defineMethod(proto, n, [](Runtime& rt, const Value&, Args) -> Value { return Value(); });
}

}  // namespace LyN::FIRe::ActionScript
