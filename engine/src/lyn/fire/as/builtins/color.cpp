// Color (the bootstrap's, ASnative 700: setRGB, setTransform, getRGB, getTransform on a target
// clip's colour transform). Only GreenSock's TintPlugin uses it, and no HUD tween tints.
#include <cmath>

#include "fire/as/builtins/builtins.h"
#include "fire/as/conversions.h"
#include "fire/as/function.h"
#include "fire/as/runtime.h"
#include "fire/as/stage_object.h"
#include "fire/display_list/display_object.h"

namespace fire::as {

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
    NativeFunction* ctor = rt.makeNative(nullptr,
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

}  // namespace fire::as
