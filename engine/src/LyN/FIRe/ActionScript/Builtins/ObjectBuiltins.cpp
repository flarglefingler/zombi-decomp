#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

// The root classes of the ActionScript object model (docs/formats/fire.md 8.5):
//   Error     Error and the bootstrap's EvalError, ReferenceError, SyntaxError, TypeError and URIError
//   Function  call and apply (the bootstrap's ASnative 101, 10-11)
//   Object    the base methods every object has, and Object.registerClass (ASnative 101)
// Was: error.cpp / function_class.cpp / object_class.cpp
// Each part keeps its own comments, addresses and markers.

namespace LyN::FIRe::ActionScript {

// Error and the bootstrap's AsSetupError ones (EvalError, ReferenceError, SyntaxError, TypeError,
// URIError): a message, a name on the prototype, toString the message. No movie throws.
void installErrorClasses(Runtime& runtime, Object* global) {
    auto make = [&](const std::string& name, Object* parentProto) {
        Object* proto = runtime.heap().make<Object>(Value(parentProto));
        NativeFunction* constructor = runtime.makeNative(
            nullptr,
            [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
                if (Object* error = thisVal.object(); error && !args.empty() && !args[0].isUndefined())
                    error->set(runtime, "message", args[0]);

                return thisVal;
            },
            proto);
        proto->define("name", Value(name));
        proto->define("message", Value(name));
        global->define(name, Value(static_cast<Object*>(constructor)), kDontEnum);

        return proto;
    };

    Object* errorProto = make("Error", runtime.classes().objectProto);
    runtime.defineMethod(errorProto, "toString", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        Object* error = thisVal.object();

        return error ? Value(runtime.toString(error->get(runtime, "message"))) : Value();
    });

    for (const char* className : {"EvalError", "ReferenceError", "SyntaxError", "TypeError", "URIError"})
        make(className, errorProto);
}

// Function (the bootstrap's "6call,6apply", ASnative 101, 10-11). Ruffle's globals/function.rs
// (MIT) read for `this` and the depth they call with.
namespace {

// The depth call and apply run the function at (Ruffle's globals/function.rs)
constexpr u8 kCallApplyDepth = 1;

// call / apply's `this`: an object as it is, a primitive boxed, else _global
Value callThis(Runtime& runtime, const Value& thisValue) {
    if (thisValue.isNullish()) return Value(runtime.global());

    return Value(runtime.toObject(thisValue));
}

}  // namespace

void installFunctionClass(Runtime& runtime, Object* global) {
    Runtime::Classes& classes = runtime.classes();
    Object* proto = classes.functionProto;

    NativeFunction* constructor = runtime.makeNative(
        [](Runtime& runtime, const Value&, Args args) -> Value {
            return args.empty() ? Value(runtime.heap().make<Object>()) : args[0];
        },
        [](Runtime& runtime, const Value& thisVal, Args args) -> Value { return args.empty() ? thisVal : args[0]; },
        proto);
    global->define("Function", Value(static_cast<Object*>(constructor)), kDontEnum);

    runtime.defineMethod(
        proto, "call",
        [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
            Function* function = thisVal.object() ? thisVal.object()->asFunction() : nullptr;
            if (!function) return Value();

            return function->call(runtime, callThis(runtime, arg(args, 0)), args.size() > 1 ? args.subspan(1) : Args(),
                                  kCallApplyDepth);
        },
        kDontEnum | kDontDelete);

    runtime.defineMethod(
        proto, "apply",
        [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
            Function* function = thisVal.object() ? thisVal.object()->asFunction() : nullptr;
            if (!function) return Value();

            std::vector<Value> list;
            if (Object* array = arg(args, 1).object()) {
                const i32 count = arrayLength(runtime, array);
                for (i32 i = 0; i < count; i++) list.push_back(arrayElement(runtime, array, i));
            }

            return function->call(runtime, callThis(runtime, arg(args, 0)), list, kCallApplyDepth);
        },
        kDontEnum | kDontDelete);
}

// Object (ASnative 101; the bootstrap's
// "6watch,6unwatch,6addProperty,valueOf,toString,hasOwnProperty,6isPrototypeOf,6isPropertyEnumerable",
// toLocaleString in script, Object.registerClass = ASnative(101, 8)). Ruffle's object.rs (MIT)
// read for the edge cases.
void installObjectClass(Runtime& runtime, Object* global) {
    Runtime::Classes& classes = runtime.classes();
    Object* proto = classes.objectProto;

    // Object(v): v as an object, for undefined / null a new one without a prototype (it traces
    // "[type Object]"); new Object(v): v as an object, else the new object (Ruffle's, MIT)
    NativeFunction* constructor = runtime.makeNative(
        [](Runtime& runtime, const Value&, Args args) -> Value {
            return Value(arg(args, 0).isNullish() ? runtime.heap().make<Object>() : runtime.toObject(arg(args, 0)));
        },
        [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
            return arg(args, 0).isNullish() ? thisVal : Value(runtime.toObject(arg(args, 0)));
        },
        proto);
    classes.object = constructor;
    global->define("Object", Value(static_cast<Object*>(constructor)), kDontEnum);

    runtime.defineMethod(proto, "valueOf", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        return thisVal.isObject() ? thisVal : Value(runtime.toObject(thisVal));
    });

    runtime.defineMethod(proto, "toString", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        Object* object = thisVal.object();

        return Value(object && object->isFunction() ? "[type Function]" : "[object Object]");
    });

    runtime.defineMethod(proto, "toLocaleString", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        Object* object = runtime.toObject(thisVal);

        return object ? object->callMethod(runtime, "toString", {}) : Value();
    });

    runtime.defineMethod(proto, "hasOwnProperty", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = runtime.toObject(thisVal);
        if (!object || args.empty()) return Value(false);

        return Value(object->hasOwn(runtime.toString(args[0])));
    });

    runtime.defineMethod(proto, "isPropertyEnumerable", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = runtime.toObject(thisVal);
        if (!object || args.empty()) return Value(false);

        const Property* property = object->properties().find(runtime.toString(args[0]));

        return Value(property && property->enumerable());
    });

    runtime.defineMethod(proto, "isPrototypeOf", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = thisVal.object();
        Object* other = arg(args, 0).object();
        if (!object || !other) return Value(false);

        for (Object* ancestor = other->proto().object(); ancestor; ancestor = ancestor->proto().object()) {
            if (ancestor == object) return Value(true);
        }

        return Value(false);
    });

    // addProperty(name, getter, setter): a virtual property; a null setter makes it read-only
    runtime.defineMethod(proto, "addProperty", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = thisVal.object();
        if (!object || args.empty()) return Value(false);

        const std::string name = runtime.toString(args[0]);
        Function* getter = arg(args, 1).object() ? arg(args, 1).object()->asFunction() : nullptr;
        if (name.empty() || !arg(args, 1).isObject()) return Value(false);

        const Value& setterValue = arg(args, 2);
        if (setterValue.isObject()) {
            object->defineVirtual(name, getter, setterValue.object()->asFunction(), 0);
        } else if (setterValue.isNull()) {
            object->defineVirtual(name, getter, nullptr, kReadOnly);
        } else {
            return Value(false);
        }

        return Value(true);
    });

    // [I] watch / unwatch: no movie watches a property
    runtime.defineMethod(proto, "watch", [](Runtime& runtime, const Value&, Args) -> Value { return Value(false); });
    runtime.defineMethod(proto, "unwatch", [](Runtime& runtime, const Value&, Args) -> Value { return Value(false); });

    // Object.registerClass(symbol, constructor): the clips of that symbol made from now on get
    // the class's prototype and run its constructor
    runtime.defineMethod(constructor, "registerClass", [](Runtime& runtime, const Value&, Args args) -> Value {
        if (args.size() < 2) return Value(false);

        const Value& classConstructor = args[1];
        if (!classConstructor.isNullish() && !(classConstructor.object() && classConstructor.object()->isFunction()))
            return Value(false);

        runtime.registerClass(runtime.toString(args[0]), classConstructor);

        return Value(true);
    });
}

}  // namespace LyN::FIRe::ActionScript
