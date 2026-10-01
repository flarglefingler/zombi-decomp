// AsBroadcaster: the bootstrap's (0xCFE390) initialize, addListener (removeListener, then push:
// a listener moves to the end), removeListener (the first == match spliced out) in script, and
// broadcastMessage (ASnative 101, 12), done here natively with the same steps.
#include "fire/as/array_object.h"
#include "fire/as/builtins/builtins.h"
#include "fire/as/function.h"
#include "fire/as/operators.h"
#include "fire/as/runtime.h"

namespace fire::as {

namespace {

Value removeListener(Runtime& rt, Object* self, const Value& x) {
    Object* list = self->get(rt, "_listeners").object();
    if (!list) return Value(false);
    for (i32 i = 0; i < arrayLength(rt, list); i++) {
        if (abstractEquals(rt, arrayElement(rt, list, i), x)) {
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

}  // namespace

void installAsBroadcaster(Runtime& rt, Object* global) {
    NativeFunction* b = rt.makeNative(nullptr);
    global->define("AsBroadcaster", Value(static_cast<Object*>(b)), kDontEnum);
    const u8 hidden = kDontEnum | kDontDelete;  // ASSetPropFlags(o, null, 131): 1 | 2 | 0x80
    NativeFunction* add = rt.makeNative([](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* self = rt.toObject(thisVal);
        if (!self) return Value(true);
        removeListener(rt, self, arg(args, 0));
        if (Object* list = self->get(rt, "_listeners").object()) list->callMethod(rt, "push", args.first(std::min<size_t>(1, args.size())));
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
    b->define("addListener", Value(static_cast<Object*>(add)), hidden);
    b->define("removeListener", Value(static_cast<Object*>(remove)), hidden);
    b->define("broadcastMessage", Value(static_cast<Object*>(message)), hidden);
    NativeFunction* init = rt.makeNative([add, remove, message](Runtime& rt, const Value&, Args args) -> Value {
        Object* o = arg(args, 0).object();
        if (!o) return Value();
        o->define("broadcastMessage", Value(static_cast<Object*>(message)), kDontEnum | kDontDelete);
        o->define("addListener", Value(static_cast<Object*>(add)), kDontEnum | kDontDelete);
        o->define("removeListener", Value(static_cast<Object*>(remove)), kDontEnum | kDontDelete);
        o->define("_listeners", Value(static_cast<Object*>(rt.makeArray())), kDontEnum | kDontDelete);
        return Value();
    });
    b->define("initialize", Value(static_cast<Object*>(init)), hidden);
}

}  // namespace fire::as
