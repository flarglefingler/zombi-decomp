#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

// ObjectBuiltins (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   error.cpp                         (no class of its own)
//   function_class.cpp                (no class of its own)
//   object_class.cpp                  (no class of its own)

namespace LyN::FIRe::ActionScript {

// Error and the bootstrap's AsSetupError ones (EvalError, ReferenceError, SyntaxError, TypeError,
// URIError): a message, a name on the prototype, toString the message. No movie throws.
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

// Function (the bootstrap's "6call,6apply", ASnative 101, 10-11). Ruffle's globals/function.rs
// (MIT) read for `this` and the depth they call with.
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

// Object (ASnative 101; the bootstrap's
// "6watch,6unwatch,6addProperty,valueOf,toString,hasOwnProperty,6isPrototypeOf,6isPropertyEnumerable",
// toLocaleString in script, Object.registerClass = ASnative(101, 8)). Ruffle's object.rs (MIT)
// read for the edge cases.
void installObjectClass(Runtime& rt, Object* global) {
    Runtime::Classes& c = rt.classes();
    Object* proto = c.objectProto;

    // Object(v): v as an object, for undefined / null a new one without a prototype (it traces
    // "[type Object]"); new Object(v): v as an object, else the new object (Ruffle's, MIT)
    NativeFunction* ctor = rt.makeNative(
        [](Runtime& rt, const Value&, Args args) -> Value {
            return Value(arg(args, 0).isNullish() ? rt.heap().make<Object>() : rt.toObject(arg(args, 0)));
        },
        [](Runtime& rt, const Value& thisVal, Args args) -> Value {
            return arg(args, 0).isNullish() ? thisVal : Value(rt.toObject(arg(args, 0)));
        },
        proto);
    c.object = ctor;
    global->define("Object", Value(static_cast<Object*>(ctor)), kDontEnum);

    rt.defineMethod(proto, "valueOf", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        return thisVal.isObject() ? thisVal : Value(rt.toObject(thisVal));
    });

    rt.defineMethod(proto, "toString", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        Object* o = thisVal.object();
        return Value(o && o->isFunction() ? "[type Function]" : "[object Object]");
    });

    rt.defineMethod(proto, "toLocaleString", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        Object* o = rt.toObject(thisVal);
        return o ? o->callMethod(rt, "toString", {}) : Value();
    });

    rt.defineMethod(proto, "hasOwnProperty", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = rt.toObject(thisVal);
        if (!o || args.empty()) return Value(false);
        return Value(o->hasOwn(rt.toString(args[0])));
    });

    rt.defineMethod(proto, "isPropertyEnumerable", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = rt.toObject(thisVal);
        if (!o || args.empty()) return Value(false);
        const Property* p = o->properties().find(rt.toString(args[0]));
        return Value(p && p->enumerable());
    });

    rt.defineMethod(proto, "isPrototypeOf", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = thisVal.object();
        Object* other = arg(args, 0).object();
        if (!o || !other) return Value(false);
        for (Object* p = other->proto().object(); p; p = p->proto().object())
            if (p == o) return Value(true);

        return Value(false);
    });

    // addProperty(name, getter, setter): a virtual property; a null setter makes it read-only
    rt.defineMethod(proto, "addProperty", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = thisVal.object();
        if (!o || args.empty()) return Value(false);
        const std::string name = rt.toString(args[0]);
        Function* getter = arg(args, 1).object() ? arg(args, 1).object()->asFunction() : nullptr;
        if (name.empty() || !arg(args, 1).isObject()) return Value(false);
        const Value& setterVal = arg(args, 2);
        if (setterVal.isObject()) {
            o->defineVirtual(name, getter, setterVal.object()->asFunction(), 0);
        } else if (setterVal.isNull()) {
            o->defineVirtual(name, getter, nullptr, kReadOnly);
        } else {
            return Value(false);
        }

        return Value(true);
    });

    // [I] watch / unwatch: no movie watches a property
    rt.defineMethod(proto, "watch", [](Runtime& rt, const Value&, Args) -> Value { return Value(false); });
    rt.defineMethod(proto, "unwatch", [](Runtime& rt, const Value&, Args) -> Value { return Value(false); });

    // Object.registerClass(symbol, constructor): the clips of that symbol made from now on get
    // the class's prototype and run its constructor
    rt.defineMethod(ctor, "registerClass", [](Runtime& rt, const Value&, Args args) -> Value {
        if (args.size() < 2) return Value(false);
        const Value& ctorVal = args[1];
        if (!ctorVal.isNullish() && !(ctorVal.object() && ctorVal.object()->isFunction())) return Value(false);
        rt.registerClass(rt.toString(args[0]), ctorVal);

        return Value(true);
    });
}

}  // namespace LyN::FIRe::ActionScript
