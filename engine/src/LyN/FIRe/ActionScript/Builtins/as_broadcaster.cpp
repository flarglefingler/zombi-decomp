// AsBroadcaster: the bootstrap's (0xCFE390) empty function (so with a `prototype`, as any script
// function) with initialize, addListener and removeListener in script, done here natively with
// the script's steps (members looked up and called as it does them), and broadcastMessage
// (ASnative 101, 12).
#include "FIRe/ActionScript/ArrayObject.h"
#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/Operators.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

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

}  // namespace LyN::FIRe::ActionScript
