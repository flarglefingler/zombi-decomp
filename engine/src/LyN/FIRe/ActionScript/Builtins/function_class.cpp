// Function (the bootstrap's "6call,6apply", ASnative 101, 10-11). Ruffle's globals/function.rs
// (MIT) read for `this` and the depth they call with.
#include "FIRe/ActionScript/ArrayObject.h"
#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

namespace {
// call / apply's `this`: an object as it is, a primitive boxed, else _global
Value callThis(Runtime& rt, const Value& v) {
    if (v.isNullish()) return Value(rt.global());
    return Value(rt.toObject(v));
}
}  // namespace

void installFunctionClass(Runtime& rt, Object* global) {
    Runtime::Classes& c = rt.classes();
    Object* proto = c.functionProto;
    NativeFunction* ctor = rt.makeNative(
        [](Runtime& rt, const Value&, Args args) -> Value {
            return args.empty() ? Value(rt.heap().make<Object>()) : args[0];
        },
        [](Runtime& rt, const Value& thisVal, Args args) -> Value { return args.empty() ? thisVal : args[0]; }, proto);
    global->define("Function", Value(static_cast<Object*>(ctor)), kDontEnum);

    rt.defineMethod(
        proto, "call",
        [](Runtime& rt, const Value& thisVal, Args args) -> Value {
            Function* f = thisVal.object() ? thisVal.object()->asFunction() : nullptr;
            if (!f) return Value();
            return f->call(rt, callThis(rt, arg(args, 0)), args.size() > 1 ? args.subspan(1) : Args(), 1);
        },
        kDontEnum | kDontDelete);
    rt.defineMethod(
        proto, "apply",
        [](Runtime& rt, const Value& thisVal, Args args) -> Value {
            Function* f = thisVal.object() ? thisVal.object()->asFunction() : nullptr;
            if (!f) return Value();
            std::vector<Value> list;
            if (Object* a = arg(args, 1).object()) {
                const i32 n = arrayLength(rt, a);
                for (i32 i = 0; i < n; i++) list.push_back(arrayElement(rt, a, i));
            }

            return f->call(rt, callThis(rt, arg(args, 0)), list, 1);
        },
        kDontEnum | kDontDelete);
}

}  // namespace LyN::FIRe::ActionScript
