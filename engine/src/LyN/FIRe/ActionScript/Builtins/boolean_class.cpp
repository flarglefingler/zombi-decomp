// Boolean (ASconstructor 107; "valueOf,toString").
#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

namespace {
const Value* primitiveOf(const Value& thisVal, Object::Class cls) {
    Object* o = thisVal.object();
    if (o && o->cls() == cls) return &static_cast<PrimitiveObject*>(o)->value();
    return nullptr;
}
}  // namespace

void installBooleanClass(Runtime& rt, Object* global) {
    Runtime::Classes& c = rt.classes();
    Object* proto = rt.heap().make<PrimitiveObject>(Object::Class::Boolean, Value(false), Value(c.objectProto));
    c.booleanProto = proto;
    NativeFunction* ctor = rt.makeNative(
        [](Runtime& rt, const Value&, Args args) -> Value { return Value(!args.empty() && rt.toBoolean(args[0])); },
        [](Runtime& rt, const Value&, Args args) -> Value {
            return Value(rt.toObject(Value(!args.empty() && rt.toBoolean(args[0]))));
        },
        proto);
    c.boolean = ctor;
    global->define("Boolean", Value(static_cast<Object*>(ctor)), kDontEnum);
    rt.defineMethod(proto, "valueOf", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        if (thisVal.isBoolean()) return thisVal;
        const Value* v = primitiveOf(thisVal, Object::Class::Boolean);
        return v ? *v : Value();
    });

    rt.defineMethod(proto, "toString", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        const Value* p = thisVal.isBoolean() ? &thisVal : primitiveOf(thisVal, Object::Class::Boolean);
        return p ? Value(p->boolean() ? "true" : "false") : Value();
    });
}

}  // namespace LyN::FIRe::ActionScript
