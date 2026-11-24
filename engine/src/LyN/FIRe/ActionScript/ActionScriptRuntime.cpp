// The ActionScript runtime (ActionScriptRuntime.h; docs/formats/fire.md 8.5): builds the heap, the action
// queue and the built-in classes for one movie, makes objects, arrays and native functions, converts values
// (ToNumber, ToString, ToBoolean, ToInt32, ToPrimitive, ToObject, typeof), calls and constructs functions,
// keeps the classes registered for symbols (Object.registerClass), logs the errors a movie's code hits,
// runs FIRe's random generator (0xB32DF0) and marks the roots for the collector between frames.

#include "FIRe/ActionScript/ActionScriptRuntime.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/ActionQueue.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/Tweens.h"
#include "FIRe/Movie.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "Gear/Logging/Trace.h"

namespace LyN::FIRe::ActionScript {

namespace {

// ToString of undefined: "undefined" from this SWF version on, the empty string before it (Flash 7)
constexpr u8 kSwfVersionUndefinedIsText = 7;

// The longest error message kept (vsnprintf cuts the rest)
constexpr size_t kErrorMessageSize = 512;

// The coded log line of a script error (Gear::logCoded, channel "FIRe")
constexpr int kScriptErrorLogCode = 9007;

// FIRe's random generator (0xB32DF0), see Runtime::random
constexpr u32 kRandomStateMask = 0x7FFFFFFFu;           // the register and the result are 31 bits
constexpr u32 kRandomFeedbackTaps = 0x48000000u;        // xored in when the bit shifted out was 1
constexpr u32 kRandomScrambleMultiplier = 0x8e000u;     // first multiplier of the register's scramble
constexpr u32 kRandomScrambleSmallMultiplier = 0x47u;   // second multiplier of the register's scramble
constexpr int kRandomScrambleShift = 0x15;              // the arithmetic shift in the scramble and in the output
constexpr u32 kRandomPolynomialSquare = 0x3d73u;        // scrambled * scrambled * this ...
constexpr u32 kRandomPolynomialLinear = 0xc0ae5u;       // ... + this, times scrambled ...
constexpr u32 kRandomPolynomialConstant = 0xd208dd0du;  // ... + this
constexpr u32 kRandomOutputMultiplier = 0x2000u;        // the output mix's multiplier (a shift by 13)

}  // namespace

Runtime::Runtime(Host& host, u8 swfVersion)
    : host_(host), swfVersion_(swfVersion), queue_(std::make_unique<ActionQueue>()),
      extendedEvents_(std::make_unique<ExtendedEvents>()), intervals_(std::make_unique<Intervals>()),
      tweens_(std::make_unique<Tweens>()) {
    if (const char* levelText = Gear::traceText(Gear::Channel::FireScript)) traceLevel_ = std::atoi(levelText);
    installBuiltins(*this);
}

Runtime::~Runtime() {
    if (coverage().enabled) collectNativeCoverage(*this);
}

Object* Runtime::makeObject() { return heap_.make<Object>(Value(classes_.objectProto)); }

ArrayObject* Runtime::makeArray(Args elements) {
    ArrayObject* array = heap_.make<ArrayObject>(Value(classes_.arrayProto));
    for (size_t i = 0; i < elements.size(); i++) array->define(std::to_string(i), elements[i]);

    array->define("length", Value(f64(elements.size())), kDontEnum | kDontDelete);
    return array;
}

NativeFunction* Runtime::makeNative(NativeFn function, NativeFn constructor, Object* prototype) {
    NativeFunction* native =
        heap_.make<NativeFunction>(Value(classes_.functionProto), std::move(function), std::move(constructor));
    if (prototype) {
        prototype->define("constructor", Value(static_cast<Object*>(native)), kDontEnum);
        native->define("prototype", Value(prototype), kDontEnum | kDontDelete);
    }

    return native;
}

void Runtime::defineMethod(Object* object, const std::string& name, NativeFn function, u8 attributes) {
    object->define(name, Value(static_cast<Object*>(makeNative(std::move(function)))), attributes);
}

void Runtime::defineAccessor(Object* object, const std::string& name, NativeFn getter, NativeFn setter, u8 attributes) {
    object->defineVirtual(name, makeNative(std::move(getter)), setter ? makeNative(std::move(setter)) : nullptr,
                          attributes);
}

// ToNumber, SWF 7+: undefined and null NaN; an object by its valueOf (a clip NaN)
f64 Runtime::toNumber(const Value& value) {
    switch (value.type()) {
        case Value::Type::Undefined:
        case Value::Type::Null:
            return NAN;
        case Value::Type::Boolean:
            return value.boolean() ? 1.0 : 0.0;
        case Value::Type::Number:
            return value.number();
        case Value::Type::String:
            return stringToNumber(value.string());
        case Value::Type::Object: {
            const Value primitive = toPrimitive(value);
            return primitive.isObject() ? NAN : toNumber(primitive);
        }
    }

    return NAN;
}

// ToString: undefined "undefined" (SWF 7+; "" before), a boxed string its string, a clip its
// path, another object its toString ("[type Object]" or "[type Function]" when that gives no
// string)
std::string Runtime::toString(const Value& value) {
    switch (value.type()) {
        case Value::Type::Undefined:
            return swfVersion_ >= kSwfVersionUndefinedIsText ? "undefined" : "";
        case Value::Type::Null:
            return "null";
        case Value::Type::Boolean:
            return value.boolean() ? "true" : "false";
        case Value::Type::Number:
            return numberToString(value.number());
        case Value::Type::String:
            return value.string();
        case Value::Type::Object: {
            Object* object = value.object();
            if (object->cls() == Object::Class::String) {
                return static_cast<PrimitiveObject*>(object)->value().string();
            }

            if (object->cls() == Object::Class::Stage) {
                if (DisplayObject* display = static_cast<StageObject*>(object)->display()) {
                    return displayPath(*display);
                }
            }

            const Value text = object->callMethod(*this, "toString", {});
            if (text.isString()) return text.string();

            return object->isFunction() ? "[type Function]" : "[type Object]";
        }
    }

    return "";
}

bool Runtime::toBoolean(const Value& value) const {
    switch (value.type()) {
        case Value::Type::Boolean:
            return value.boolean();
        case Value::Type::Number:
            return !std::isnan(value.number()) && value.number() != 0;
        case Value::Type::String:
            return !value.string().empty();
        case Value::Type::Object:
            return true;
        default:
            return false;
    }
}

i32 Runtime::toInt32(const Value& value) { return ActionScript::toInt32(toNumber(value)); }

Value Runtime::toPrimitive(const Value& value) {
    Object* object = value.object();
    if (!object || object->cls() == Object::Class::Stage) return value;

    const Value primitive = object->callMethod(*this, "valueOf", {});
    return primitive.isPrimitive() ? primitive : value;
}

Object* Runtime::toObject(const Value& value) {
    switch (value.type()) {
        case Value::Type::Object:
            return value.object();
        case Value::Type::String: {
            // a String's `length` (UTF-16 units) is its own property (the constructor's)
            PrimitiveObject* boxed =
                heap_.make<PrimitiveObject>(Object::Class::String, value, Value(classes_.stringProto));
            const f64 length =
                isAscii(value.string()) ? f64(value.string().size()) : f64(toUtf16(value.string()).size());

            boxed->define("length", Value(length), kDontEnum | kDontDelete);

            return boxed;
        }
        case Value::Type::Number:
            return heap_.make<PrimitiveObject>(Object::Class::Number, value, Value(classes_.numberProto));
        case Value::Type::Boolean:
            return heap_.make<PrimitiveObject>(Object::Class::Boolean, value, Value(classes_.booleanProto));
        default:
            return nullptr;
    }
}

std::string Runtime::typeOf(const Value& value) {
    switch (value.type()) {
        case Value::Type::Undefined:
            return "undefined";
        case Value::Type::Null:
            return "null";
        case Value::Type::Boolean:
            return "boolean";
        case Value::Type::Number:
            return "number";
        case Value::Type::String:
            return "string";
        case Value::Type::Object: {
            Object* object = value.object();
            if (object->isFunction()) return "function";
            if (object->cls() == Object::Class::Stage && static_cast<StageObject*>(object)->clip()) return "movieclip";

            return "object";
        }
    }

    return "undefined";
}

Value Runtime::call(const Value& function, const Value& thisVal, Args args) {
    Function* callee = function.object() ? function.object()->asFunction() : nullptr;
    return callee ? callee->call(*this, thisVal, args, 0) : Value();
}

Value Runtime::construct(const Value& function, Args args) {
    Function* callee = function.object() ? function.object()->asFunction() : nullptr;
    return callee ? callee->construct(*this, args) : Value();
}

// Object.registerClass (ASnative 101, 8): a function for the symbol, anything else removes it
void Runtime::registerClass(const std::string& symbol, Value constructor) {
    if (constructor.object() && constructor.object()->isFunction())
        registered_[symbol] = constructor;
    else
        registered_.erase(symbol);
}

Function* Runtime::registeredClass(const std::string& symbol) {
    auto entry = registered_.find(symbol);
    return entry == registered_.end() ? nullptr : entry->second.object()->asFunction();
}

// A clip's object takes its symbol's registered class's prototype, else MovieClip's (Ruffle's
// construct_as_avm1_object, MIT); a text field's is TextField's
StageObject* Runtime::objectFor(DisplayObject& display) {
    if (StageObject* existing = display.scriptObject()) return existing;

    Value proto;
    if (display.kind() == DisplayObject::Kind::TextField) {
        proto = Value(classes_.textFieldProto);
    } else {
        proto = Value(classes_.movieClipProto);
        const std::string symbol = display.movie().exportName(display.characterId());
        if (Function* constructor = symbol.empty() ? nullptr : registeredClass(symbol)) {
            const Value registeredProto = constructor->get(*this, "prototype");
            if (registeredProto.isObject()) proto = registeredProto;
        }
    }

    StageObject* object = heap_.make<StageObject>(proto, &display);
    display.setScriptObject(object);
    return object;
}

void Runtime::error(const char* fmt, ...) {
    char message[kErrorMessageSize];
    va_list arguments;
    va_start(arguments, fmt);
    std::vsnprintf(message, sizeof message, fmt, arguments);
    va_end(arguments);

    errors_++;
    if (errorsSeen_.insert(message).second) {
        errorList_.push_back(message);
        Gear::logCoded("FIRe", Gear::Severity::Warning, kScriptErrorLogCode, "ActionScript: %s", message);
    }
}

void Runtime::traceOutput(const std::string& text) {
    if (traceSink_)
        traceSink_(text);
    else
        LOG_INFO(Gear::Module::Fire, "fire trace: %s", text.c_str());
}

// FIRe's generator (0xB32DF0, `Math.random` 0xB2DE10 case 0xB x 2^-31 and `random(n)` 0xB32E70 %
// n): a shift register on a state seeded when it is 0 (at first use, and again whenever the register
// comes to 0) from the clock's milliseconds, 31 bits (0xC3A5C0; here the movie's getTimer, which
// the offline runs take from the engine's clock so they repeat), then hashed
u32 Runtime::random() {
    if (randomState_ == 0) randomState_ = host_.timer() & kRandomStateMask;

    u32 state = randomState_;
    state = (state & 1) == 0 ? state >> 1 : (state >> 1) ^ kRandomFeedbackTaps;
    randomState_ = state;

    const i32 scrambled = i32((state * kRandomScrambleMultiplier) ^ (state * kRandomScrambleSmallMultiplier)) -
                          (i32(state * kRandomScrambleSmallMultiplier) >> kRandomScrambleShift);
    const u32 polynomial =
        ((u32(scrambled) * u32(scrambled) * kRandomPolynomialSquare + kRandomPolynomialLinear) * u32(scrambled) +
         kRandomPolynomialConstant) &
        kRandomStateMask;
    const u32 mixed = polynomial + u32(scrambled);

    return (((mixed * kRandomOutputMultiplier) ^ mixed) - u32(i32(mixed) >> kRandomScrambleShift)) & kRandomStateMask;
}

size_t Runtime::collect(const std::function<void(Tracer&)>& roots) {
    return heap_.collect([&](Tracer& tracer) {
        tracer.mark(global_);

        for (Object* prototype : {classes_.objectProto, classes_.functionProto, classes_.arrayProto,
                                  classes_.stringProto, classes_.numberProto, classes_.booleanProto,
                                  classes_.movieClipProto, classes_.textFieldProto, classes_.textFormatProto})
            tracer.mark(prototype);

        for (Function* constructor :
             {classes_.object, classes_.array, classes_.string, classes_.number, classes_.boolean, classes_.textFormat})
            tracer.mark(constructor);

        for (const Value& globalRegister : globalRegisters) tracer.mark(globalRegister);
        for (const auto& [symbol, registeredConstructor] : registered_) tracer.mark(registeredConstructor);

        queue_->trace(tracer);
        extendedEvents_->trace(tracer);
        intervals_->trace(tracer);
        tweens_->trace(tracer);
        roots(tracer);
    });
}

}  // namespace LyN::FIRe::ActionScript
