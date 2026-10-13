// FIRe's own globals, made natively by the global set-up 0xAF9170 before the bootstrap:
// Localizer.getText (0xB10030), Timer.getMicroSec (0xB105A0), ASClass.register (0xB0FF60),
// fire.utils.Tween (0xB10610) and FireTween (0xB10A10). ExtendedEvents is extended_events.h's.
#include "fire/as/builtins/builtins.h"
#include "fire/as/function.h"
#include "fire/as/runtime.h"

namespace fire::as {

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
    // fire.utils.Tween and FireTween: FIRe's native tweens (begin, finish, duration, point1,
    // point2...: 0xB10610), used by the credits only. [I] Not implemented
    Object* fire = rt.makeObject();
    global->define("fire", Value(fire), kDontEnum);
    Object* utils = rt.makeObject();
    fire->define("utils", Value(utils));
    // HUD_MENU's getText wrapper calls fire.utils.Localizer.getText, the
    // namespace exported by FIRe's bootstrap (0xAF9170 / 0xB10030).
    utils->define("Localizer", Value(localizer));
    auto tween = [](Runtime& rt, const Value& thisVal, Args) -> Value {
        rt.error("FireTween (FIRe's native tween, 0xB10610) isn't implemented");
        return thisVal;
    };
    utils->define("Tween", Value(static_cast<Object*>(rt.makeNative(tween, tween, rt.makeObject()))));
    global->define("FireTween", Value(static_cast<Object*>(rt.makeNative(tween, tween, rt.makeObject()))), kDontEnum);
}

}  // namespace fire::as
