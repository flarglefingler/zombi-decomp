// Error and the bootstrap's AsSetupError ones (EvalError, ReferenceError, SyntaxError, TypeError,
// URIError): a message, a name on the prototype, toString the message. No movie throws.
#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

void installErrorClasses(Runtime& rt, Object* global) {
    auto make = [&](const std::string& name, Object* parentProto) {
        Object* proto = rt.heap().make<Object>(Value(parentProto));
        NativeFunction* ctor = rt.makeNative(
            nullptr,
            [](Runtime& rt, const Value& thisVal, Args args) -> Value {
                if (Object* o = thisVal.object(); o && !args.empty() && !args[0].isUndefined())
                    o->set(rt, "message", args[0]);
                return thisVal;
            },
            proto);
        proto->define("name", Value(name));
        proto->define("message", Value(name));
        global->define(name, Value(static_cast<Object*>(ctor)), kDontEnum);

        return proto;
    };

    Object* errorProto = make("Error", rt.classes().objectProto);
    rt.defineMethod(errorProto, "toString", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        Object* o = thisVal.object();
        return o ? Value(rt.toString(o->get(rt, "message"))) : Value();
    });

    for (const char* n : {"EvalError", "ReferenceError", "SyntaxError", "TypeError", "URIError"}) make(n, errorProto);
}

}  // namespace LyN::FIRe::ActionScript
