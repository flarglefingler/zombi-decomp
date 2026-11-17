#include <cmath>

#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/DisplayList/DisplayObject.h"
#include "FIRe/ActionScript/Tweens.h"

// The start of FIRe's built-in classes (docs/formats/fire.md 8.5), and the small ones that have no file of their own:
//   installBuiltins     makes _global and the two root prototypes, then installs every class in the bootstrap's order
//   AsBroadcaster       the event broadcaster (initialize, addListener, removeListener, broadcastMessage)
//   Color               setRGB, getRGB, setTransform, getTransform on a clip's colour transform
//   FIRe's own globals  Localizer, Timer, ASClass, fire.utils.Tween and FireTween
//   Sound               a stub: the movies have no sounds (docs/formats/fire.md 8.1)
// Was: builtins.cpp / as_broadcaster.cpp / color.cpp / fire_globals.cpp / sound.cpp
// Each part keeps its own comments, addresses and markers.

namespace LyN::FIRe::ActionScript {

void installBuiltins(Runtime& runtime) {
    Runtime::Classes& classes = runtime.classes();

    // Object and Function first: every other object's prototypes
    classes.objectProto = runtime.heap().make<Object>();
    classes.functionProto = runtime.heap().make<Object>(Value(classes.objectProto));

    // _global (0xAF9170's first object, 0xB06E50, made before Object is) has no prototype, as
    // Flash's: it traces "[type Object]" [I: Flash's; where FIRe's object takes Object.prototype
    // (the context's +0x508, 0xAE0A10) not traced]
    Object* global = runtime.heap().make<Object>();
    runtime.setGlobal(global);

    installObjectClass(runtime, global);
    installFunctionClass(runtime, global);
    installArrayClass(runtime, global);
    installBooleanClass(runtime, global);
    installStringClass(runtime, global);
    installNumberClass(runtime, global);
    installMovieClipClass(runtime, global);
    installAsBroadcaster(runtime, global);
    installGlobalFunctions(runtime, global);
    installMath(runtime, global);
    installTextFieldClass(runtime, global);
    installTextFormatClass(runtime, global);
    installErrorClasses(runtime, global);
    installColorClass(runtime, global);
    installSoundClass(runtime, global);
    runtime.extendedEvents().install(runtime, global);
    installFireGlobals(runtime, global);

    // 0xAF9170, after the bootstrap: every property of _global DontEnum
    for (auto& [name, property] : global->properties().entries()) property.attributes |= kDontEnum;
}

// AsBroadcaster: the bootstrap's (0xCFE390) empty function (so with a `prototype`, as any script
// function) with initialize, addListener and removeListener in script, done here natively with
// the script's steps (members looked up and called as it does them), and broadcastMessage
// (ASnative 101, 12).
namespace {

constexpr u8 kHidden = kDontEnum | kDontDelete;  // ASSetPropFlags(..., 131): 1 | 2 | 0x80

// removeListener(listener): the first of this._listeners == listener spliced out; true if one was
Value removeListener(Runtime& runtime, Object* self, const Value& listener) {
    Object* list = self->get(runtime, "_listeners").object();

    for (i32 i = 0; runtime.toBoolean(abstractLess(runtime, Value(i), list ? list->get(runtime, "length") : Value()));
         i++) {
        if (abstractEquals(runtime, list->get(runtime, std::to_string(i)), listener)) {
            const Value spliceArgs[2] = {Value(i), Value(1)};
            list->callMethod(runtime, "splice", spliceArgs);

            return Value(true);
        }
    }

    return Value(false);
}

// broadcastMessage(name, args...): each listener's method, by index up to the count at the start
Value broadcast(Runtime& runtime, Object* self, Args args) {
    if (args.empty()) return Value();

    const std::string name = runtime.toString(args[0]);
    Object* list = self->get(runtime, "_listeners").object();
    if (!list) return Value();

    const i32 count = arrayLength(runtime, list);

    for (i32 i = 0; i < count; i++) {
        if (Object* listener = arrayElement(runtime, list, i).object())
            listener->callMethod(runtime, name, args.subspan(1));
    }

    return Value(count > 0);
}

void hide(Object* object, std::initializer_list<const char*> names) {
    for (const char* name : names) {
        if (Property* property = object->properties().find(name)) property->attributes |= kHidden;
    }
}

}  // namespace

void installAsBroadcaster(Runtime& runtime, Object* global) {
    NativeFunction* broadcaster = runtime.makeNative(nullptr, nullptr, runtime.makeObject());
    global->define("AsBroadcaster", Value(static_cast<Object*>(broadcaster)), kDontEnum);

    // addListener(listener): this.removeListener(listener); this._listeners.push(listener); true (a listener
    // added again moves to the end)
    NativeFunction* addListenerFunction =
        runtime.makeNative([](Runtime& runtime, const Value& thisVal, Args args) -> Value {
            Object* self = runtime.toObject(thisVal);
            if (!self) return Value(true);

            const Value listenerArgs[1] = {arg(args, 0)};
            self->callMethod(runtime, "removeListener", listenerArgs);

            if (Object* list = self->get(runtime, "_listeners").object())
                list->callMethod(runtime, "push", listenerArgs);

            return Value(true);
        });

    NativeFunction* removeListenerFunction =
        runtime.makeNative([](Runtime& runtime, const Value& thisVal, Args args) -> Value {
            Object* self = runtime.toObject(thisVal);

            return self ? removeListener(runtime, self, arg(args, 0)) : Value(false);
        });

    NativeFunction* broadcastMessageFunction =
        runtime.makeNative([](Runtime& runtime, const Value& thisVal, Args args) -> Value {
            Object* self = runtime.toObject(thisVal);

            return self ? broadcast(runtime, self, args) : Value();
        });

    // initialize(object): broadcastMessage, AsBroadcaster's addListener and removeListener as they are
    // now and an empty _listeners set on the object, then hidden
    NativeFunction* initializeFunction =
        runtime.makeNative([broadcastMessageFunction](Runtime& runtime, const Value&, Args args) -> Value {
            Object* object = runtime.toObject(arg(args, 0));
            if (!object) return Value();

            Object* from = runtime.global()->get(runtime, "AsBroadcaster").object();

            object->set(runtime, "broadcastMessage", Value(static_cast<Object*>(broadcastMessageFunction)));
            object->set(runtime, "addListener", from ? from->get(runtime, "addListener") : Value());
            object->set(runtime, "removeListener", from ? from->get(runtime, "removeListener") : Value());
            object->set(runtime, "_listeners", Value(static_cast<Object*>(runtime.makeArray())));

            hide(object, {"broadcastMessage", "addListener", "removeListener", "_listeners"});

            return Value();
        });

    broadcaster->define("broadcastMessage", Value(static_cast<Object*>(broadcastMessageFunction)));
    broadcaster->define("addListener", Value(static_cast<Object*>(addListenerFunction)));
    broadcaster->define("removeListener", Value(static_cast<Object*>(removeListenerFunction)));
    broadcaster->define("initialize", Value(static_cast<Object*>(initializeFunction)));

    // ASSetPropFlags(AsBroadcaster, null, 131)
    for (auto& [name, property] : broadcaster->properties().entries()) property.attributes |= kHidden;
}

// Color (the bootstrap's, ASnative 700: setRGB, setTransform, getRGB, getTransform on a target
// clip's colour transform). Only GreenSock's TintPlugin uses it, and no HUD tween tints.
namespace {

// A colour transform keeps four channels (red, green, blue, alpha); a multiplier of 256 is 100 per cent
constexpr int kColorChannelCount = 4;
constexpr int kRedChannel = 0;
constexpr int kGreenChannel = 1;
constexpr int kBlueChannel = 2;
constexpr f64 kMultiplierOne = 256.0;  // the fixed-point multiplier that means 100 per cent
constexpr f64 kPercent = 100.0;

// setRGB / getRGB: 0xRRGGBB, one byte per channel
constexpr u32 kColorChannelMask = 0xFF;  // 255
constexpr u32 kRedShift = 16;
constexpr u32 kGreenShift = 8;

DisplayObject* targetOf(Runtime& runtime, const Value& thisVal) {
    Object* colorObject = thisVal.object();
    if (!colorObject) return nullptr;

    Object* target = colorObject->get(runtime, "target").object();

    return target && target->cls() == Object::Class::Stage ? static_cast<StageObject*>(target)->display() : nullptr;
}

}  // namespace

void installColorClass(Runtime& runtime, Object* global) {
    Object* proto = runtime.makeObject();
    NativeFunction* constructor = runtime.makeNative(
        nullptr,
        [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
            if (Object* colorObject = thisVal.object()) colorObject->define("target", arg(args, 0), kDontEnum);

            return thisVal;
        },
        proto);
    global->define("Color", Value(static_cast<Object*>(constructor)), kDontEnum);

    runtime.defineMethod(proto, "setRGB", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        DisplayObject* display = targetOf(runtime, thisVal);
        if (!display) return Value();

        const u32 rgb = toUint32(runtime.toNumber(arg(args, 0)));
        ColorTransform transform = display->colorTransform();

        transform.mult[kRedChannel] = transform.mult[kGreenChannel] = transform.mult[kBlueChannel] = 0;
        transform.add[kRedChannel] = i32(rgb >> kRedShift & kColorChannelMask);
        transform.add[kGreenChannel] = i32(rgb >> kGreenShift & kColorChannelMask);
        transform.add[kBlueChannel] = i32(rgb & kColorChannelMask);

        display->setColorTransform(transform);
        display->markScripted();

        return Value();
    });

    runtime.defineMethod(proto, "getRGB", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        DisplayObject* display = targetOf(runtime, thisVal);
        if (!display) return Value();

        const ColorTransform& transform = display->colorTransform();

        return Value(f64(u32(transform.add[kRedChannel] & kColorChannelMask) << kRedShift |
                         u32(transform.add[kGreenChannel] & kColorChannelMask) << kGreenShift |
                         u32(transform.add[kBlueChannel] & kColorChannelMask)));
    });

    // {ra, rb, ga, gb, ba, bb, aa, ab}: the multipliers in percent, the additions
    runtime.defineMethod(proto, "setTransform", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        DisplayObject* display = targetOf(runtime, thisVal);
        Object* transformObject = arg(args, 0).object();
        if (!display || !transformObject) return Value();

        ColorTransform transform = display->colorTransform();

        // (mults / adds: the property names of the multipliers and the additions, by channel)
        const char* mults[kColorChannelCount] = {"ra", "ga", "ba", "aa"};
        const char* adds[kColorChannelCount] = {"rb", "gb", "bb", "ab"};

        for (int i = 0; i < kColorChannelCount; i++) {
            const Value multiplier = transformObject->get(runtime, mults[i]);
            const Value addition = transformObject->get(runtime, adds[i]);

            if (!multiplier.isUndefined())
                transform.mult[i] = i32(runtime.toNumber(multiplier) * kMultiplierOne / kPercent);
            if (!addition.isUndefined()) transform.add[i] = i32(runtime.toNumber(addition));
        }

        display->setColorTransform(transform);
        display->markScripted();

        return Value();
    });

    runtime.defineMethod(proto, "getTransform", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        DisplayObject* display = targetOf(runtime, thisVal);
        if (!display) return Value();

        const ColorTransform& transform = display->colorTransform();
        Object* transformObject = runtime.makeObject();

        // (mults / adds: the property names of the multipliers and the additions, by channel)
        const char* mults[kColorChannelCount] = {"ra", "ga", "ba", "aa"};
        const char* adds[kColorChannelCount] = {"rb", "gb", "bb", "ab"};

        for (int i = 0; i < kColorChannelCount; i++) {
            transformObject->define(mults[i], Value(f64(transform.mult[i]) * kPercent / kMultiplierOne));
            transformObject->define(adds[i], Value(f64(transform.add[i])));
        }

        return Value(transformObject);
    });
}

// FIRe's own globals, made natively by the global set-up 0xAF9170 before the bootstrap:
// Localizer.getText (0xB10030), Timer.getMicroSec (0xB105A0), ASClass.register (0xB0FF60),
// fire.utils.Tween (0xB10610) and FireTween (0xB10A10). ExtendedEvents is extended_events.h's.
namespace {

constexpr u64 kMicrosecondsPerMillisecond = 1000;
constexpr u64 kTimerMask31Bits = 0x7FFFFFFF;  // Timer.getMicroSec's 31 bits (0xB105A0)

}  // namespace

void installFireGlobals(Runtime& runtime, Object* global) {
    // Localizer.getText(id, args...): the host's text for the id (0xB10030 -> the host's +0x510
    // interface, 0xB079D0), undefined when it has none. [I] Stage 4 gives the host the DLL's
    // rabbids::FireLocalizer; until then there's no text (HUD.feu doesn't call it)
    Object* localizer = runtime.makeObject();
    global->define("Localizer", Value(localizer), kDontEnum);
    runtime.defineMethod(localizer, "getText", [](Runtime& runtime, const Value&, Args args) -> Value {
        if (args.empty() || !args[0].isString()) return Value();

        return runtime.host().localize(runtime, args);
    });

    // Timer.getMicroSec(): a microsecond clock, 31 bits (0xB105A0 -> 0xAB8740) [I: getTimer's
    // clock in microseconds]
    Object* timer = runtime.makeObject();
    global->define("Timer", Value(timer), kDontEnum);
    runtime.defineMethod(timer, "getMicroSec", [](Runtime& runtime, const Value&, Args) -> Value {
        return Value(f64((u64(runtime.host().timer()) * kMicrosecondsPerMillisecond) & kTimerMask31Bits));
    });

    // ASClass.register(path): [I] what it registers (0xB0FF60 -> 0xB10460 per dotted prefix) isn't
    // traced; no movie calls it
    Object* asClass = runtime.makeObject();
    global->define("ASClass", Value(asClass), kDontEnum);
    runtime.defineMethod(asClass, "register", [](Runtime& runtime, const Value&, Args) -> Value {
        runtime.error("ASClass.register isn't implemented");

        return Value();
    });

    // 0xB10610 / 0xB10A10: the same native constructor in both namespaces.
    Object* fire = runtime.makeObject();
    global->define("fire", Value(fire), kDontEnum);
    Object* utils = runtime.makeObject();
    fire->define("utils", Value(utils));

    // HUD_MENU's getText wrapper calls fire.utils.Localizer.getText, the
    // namespace exported by FIRe's bootstrap (0xAF9170 / 0xB10030).
    utils->define("Localizer", Value(localizer));

    auto tween = [](Runtime& runtime, const Value& self, Args args) -> Value {
        return runtime.tweens().construct(runtime, self, args);
    };
    utils->define("Tween", Value(static_cast<Object*>(runtime.makeNative(tween, tween, runtime.makeObject()))));
    global->define("FireTween", Value(static_cast<Object*>(runtime.makeNative(tween, tween, runtime.makeObject()))),
                   kDontEnum);
}

// Sound (the bootstrap's, ASnative 500): the movies have no sounds (fire.md 8.1); only GreenSock's
// VolumePlugin touches a Sound, so the methods do nothing and the volume reads 100.
namespace {

constexpr i32 kSoundFullVolume = 100;  // what getVolume and getPan read

}  // namespace

void installSoundClass(Runtime& runtime, Object* global) {
    Object* proto = runtime.makeObject();
    NativeFunction* constructor = runtime.makeNative(
        nullptr, [](Runtime& runtime, const Value& thisVal, Args) -> Value { return thisVal; }, proto);

    global->define("Sound", Value(static_cast<Object*>(constructor)), kDontEnum);

    for (const char* methodName : {"getVolume", "getPan"}) {
        runtime.defineMethod(proto, methodName,
                             [](Runtime& runtime, const Value&, Args) -> Value { return Value(kSoundFullVolume); });
    }

    for (const char* methodName :
         {"setVolume", "setPan", "setTransform", "getTransform", "stop", "attachSound", "start", "loadSound"}) {
        runtime.defineMethod(proto, methodName, [](Runtime& runtime, const Value&, Args) -> Value { return Value(); });
    }
}

}  // namespace LyN::FIRe::ActionScript
