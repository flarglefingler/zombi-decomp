#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionNames.h"

#include "FIRe/ActionScript/Activation.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/Scope.h"
#include "FIRe/ActionScript/StageObject.h"

namespace LyN::FIRe::ActionScript {

// Ruffle's FunctionObject::construct (core/src/avm1/function.rs, MIT): the new object's
// __proto__ is the function's `prototype`; `__constructor__` (DontEnum) is the function (SWF 7+
// don't set `constructor`); a script constructor's return value is ignored
Value Function::construct(Runtime& rt, Args args) {
    Object* object = rt.heap().make<Object>(get(rt, "prototype"));
    object->define("__constructor__", Value(this), kDontEnum);
    if (rt.swfVersion() < 7) object->define("constructor", Value(this), kDontEnum);
    const Value result = callConstructor(rt, Value(object), args, 1);

    return nativeConstructor() ? result : Value(object);
}

void Function::constructOn(Runtime& rt, Object* object, Args args, u8 depth) {
    object->define("__constructor__", Value(this), kDontEnum);
    if (rt.swfVersion() < 7) object->define("constructor", Value(this), kDontEnum);
    callConstructor(rt, Value(object), args, depth);
}

Value NativeFunction::call(Runtime& rt, const Value& thisVal, Args args, u8 depth) {
    calls_++;
    if (coverage().enabled) signatures_[callSignature(thisVal, args)]++;
    return fn_ ? fn_(rt, thisVal, args) : Value();
}

Value NativeFunction::callConstructor(Runtime& rt, const Value& thisVal, Args args, u8 depth) {
    return ctor_ ? ctor_(rt, thisVal, args) : call(rt, thisVal, args, depth);
}

Value ScriptFunction::call(Runtime& rt, const Value& thisVal, Args args, u8 depth) {
    return Activation::runFunction(rt, *this, thisVal, args, depth);
}

void ScriptFunction::trace(Tracer& t) {
    Function::trace(t);
    t.mark(scope_);
    t.mark(baseClip_);
}

}  // namespace LyN::FIRe::ActionScript
