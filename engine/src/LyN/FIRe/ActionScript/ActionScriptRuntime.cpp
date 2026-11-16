#include "FIRe/ActionScript/ActionScriptRuntime.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/ActionQueue.h"
#include "FIRe/ActionScript/ArrayObject.h"
#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Conversions.h"
#include "FIRe/ActionScript/Coverage.h"
#include "FIRe/ActionScript/ExtendedEvents.h"
#include "FIRe/ActionScript/Intervals.h"
#include "FIRe/ActionScript/Tween/Tweens.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/Movie.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "Gear/Logging/Trace.h"

namespace LyN::FIRe::ActionScript {

Runtime::Runtime(Host& host, u8 swfVersion)
    : host_(host), swfVersion_(swfVersion), queue_(std::make_unique<ActionQueue>()),
      extendedEvents_(std::make_unique<ExtendedEvents>()), intervals_(std::make_unique<Intervals>()),
      tweens_(std::make_unique<Tweens>()) {
    if (const char* t = Gear::traceText(Gear::Channel::FireScript)) traceLevel_ = std::atoi(t);
    installBuiltins(*this);
}

Runtime::~Runtime() {
    if (coverage().enabled) collectNativeCoverage(*this);
}

Object* Runtime::makeObject() { return heap_.make<Object>(Value(classes_.objectProto)); }

ArrayObject* Runtime::makeArray(Args elements) {
    ArrayObject* a = heap_.make<ArrayObject>(Value(classes_.arrayProto));
    for (size_t i = 0; i < elements.size(); i++) a->define(std::to_string(i), elements[i]);
    a->define("length", Value(f64(elements.size())), kDontEnum | kDontDelete);
    return a;
}

NativeFunction* Runtime::makeNative(NativeFn fn, NativeFn ctor, Object* prototype) {
    NativeFunction* f = heap_.make<NativeFunction>(Value(classes_.functionProto), std::move(fn), std::move(ctor));
    if (prototype) {
        prototype->define("constructor", Value(static_cast<Object*>(f)), kDontEnum);
        f->define("prototype", Value(prototype), kDontEnum | kDontDelete);
    }

    return f;
}

void Runtime::defineMethod(Object* object, const std::string& name, NativeFn fn, u8 attributes) {
    object->define(name, Value(static_cast<Object*>(makeNative(std::move(fn)))), attributes);
}

void Runtime::defineAccessor(Object* object, const std::string& name, NativeFn getter, NativeFn setter, u8 attributes) {
    object->defineVirtual(name, makeNative(std::move(getter)), setter ? makeNative(std::move(setter)) : nullptr,
                          attributes);
}

// ToNumber, SWF 7+: undefined and null NaN; an object by its valueOf (a clip NaN)
f64 Runtime::toNumber(const Value& v) {
    switch (v.type()) {
        case Value::Type::Undefined:
        case Value::Type::Null:
            return NAN;
        case Value::Type::Boolean:
            return v.boolean() ? 1.0 : 0.0;
        case Value::Type::Number:
            return v.number();
        case Value::Type::String:
            return stringToNumber(v.string());
        case Value::Type::Object: {
            const Value p = toPrimitive(v);
            return p.isObject() ? NAN : toNumber(p);
        }
    }

    return NAN;
}

// ToString: undefined "undefined" (SWF 7+; "" before), a boxed string its string, a clip its
// path, another object its toString ("[type Object]" or "[type Function]" when that gives no
// string)
std::string Runtime::toString(const Value& v) {
    switch (v.type()) {
        case Value::Type::Undefined:
            return swfVersion_ >= 7 ? "undefined" : "";
        case Value::Type::Null:
            return "null";
        case Value::Type::Boolean:
            return v.boolean() ? "true" : "false";
        case Value::Type::Number:
            return numberToString(v.number());
        case Value::Type::String:
            return v.string();
        case Value::Type::Object: {
            Object* o = v.object();
            if (o->cls() == Object::Class::String) return static_cast<PrimitiveObject*>(o)->value().string();
            if (o->cls() == Object::Class::Stage) {
                if (DisplayObject* d = static_cast<StageObject*>(o)->display()) return displayPath(*d);
            }

            const Value s = o->callMethod(*this, "toString", {});
            if (s.isString()) return s.string();
            return o->isFunction() ? "[type Function]" : "[type Object]";
        }
    }

    return "";
}

bool Runtime::toBoolean(const Value& v) const {
    switch (v.type()) {
        case Value::Type::Boolean:
            return v.boolean();
        case Value::Type::Number:
            return !std::isnan(v.number()) && v.number() != 0;
        case Value::Type::String:
            return !v.string().empty();
        case Value::Type::Object:
            return true;
        default:
            return false;
    }
}

i32 Runtime::toInt32(const Value& v) { return ActionScript::toInt32(toNumber(v)); }

Value Runtime::toPrimitive(const Value& v) {
    Object* o = v.object();
    if (!o || o->cls() == Object::Class::Stage) return v;
    const Value p = o->callMethod(*this, "valueOf", {});
    return p.isPrimitive() ? p : v;
}

Object* Runtime::toObject(const Value& v) {
    switch (v.type()) {
        case Value::Type::Object:
            return v.object();
        case Value::Type::String: {
            // a String's `length` (UTF-16 units) is its own property (the constructor's)
            PrimitiveObject* s = heap_.make<PrimitiveObject>(Object::Class::String, v, Value(classes_.stringProto));
            const f64 len = isAscii(v.string()) ? f64(v.string().size()) : f64(toUtf16(v.string()).size());
            s->define("length", Value(len), kDontEnum | kDontDelete);

            return s;
        }
        case Value::Type::Number:
            return heap_.make<PrimitiveObject>(Object::Class::Number, v, Value(classes_.numberProto));
        case Value::Type::Boolean:
            return heap_.make<PrimitiveObject>(Object::Class::Boolean, v, Value(classes_.booleanProto));
        default:
            return nullptr;
    }
}

std::string Runtime::typeOf(const Value& v) {
    switch (v.type()) {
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
            Object* o = v.object();
            if (o->isFunction()) return "function";
            if (o->cls() == Object::Class::Stage && static_cast<StageObject*>(o)->clip()) return "movieclip";
            return "object";
        }
    }

    return "undefined";
}

Value Runtime::call(const Value& fn, const Value& thisVal, Args args) {
    Function* f = fn.object() ? fn.object()->asFunction() : nullptr;
    return f ? f->call(*this, thisVal, args, 0) : Value();
}

Value Runtime::construct(const Value& fn, Args args) {
    Function* f = fn.object() ? fn.object()->asFunction() : nullptr;
    return f ? f->construct(*this, args) : Value();
}

// Object.registerClass (ASnative 101, 8): a function for the symbol, anything else removes it
void Runtime::registerClass(const std::string& symbol, Value constructor) {
    if (constructor.object() && constructor.object()->isFunction())
        registered_[symbol] = constructor;
    else
        registered_.erase(symbol);
}

Function* Runtime::registeredClass(const std::string& symbol) {
    auto it = registered_.find(symbol);
    return it == registered_.end() ? nullptr : it->second.object()->asFunction();
}

// A clip's object takes its symbol's registered class's prototype, else MovieClip's (Ruffle's
// construct_as_avm1_object, MIT); a text field's is TextField's
StageObject* Runtime::objectFor(DisplayObject& display) {
    if (StageObject* o = display.scriptObject()) return o;
    Value proto;
    if (display.kind() == DisplayObject::Kind::TextField) {
        proto = Value(classes_.textFieldProto);
    } else {
        proto = Value(classes_.movieClipProto);
        const std::string symbol = display.movie().exportName(display.characterId());
        if (Function* ctor = symbol.empty() ? nullptr : registeredClass(symbol)) {
            const Value p = ctor->get(*this, "prototype");
            if (p.isObject()) proto = p;
        }
    }

    StageObject* o = heap_.make<StageObject>(proto, &display);
    display.setScriptObject(o);
    return o;
}

void Runtime::error(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    errors_++;
    if (errorsSeen_.insert(buf).second) {
        errorList_.push_back(buf);
        Gear::logCoded("FIRe", Gear::Severity::Warning, 9007, "ActionScript: %s", buf);
    }
}

void Runtime::traceOutput(const std::string& text) {
    if (traceSink_)
        traceSink_(text);
    else
        LOG_INFO("fire trace: %s", text.c_str());
}

// FIRe's generator (0xB32DF0, `Math.random` 0xB2DE10 case 0xB x 2^-31 and `random(n)` 0xB32E70 %
// n): a shift register on a state seeded when it is 0 (at first use, and again whenever the register
// comes to 0) from the clock's milliseconds, 31 bits (0xC3A5C0; here the movie's getTimer, which
// the offline runs take from the engine's clock so they repeat), then hashed
u32 Runtime::random() {
    if (randomState_ == 0) randomState_ = host_.timer() & 0x7FFFFFFFu;
    u32 s = randomState_;
    s = (s & 1) == 0 ? s >> 1 : (s >> 1) ^ 0x48000000u;
    randomState_ = s;
    const i32 a = i32((s * 0x8e000u) ^ (s * 0x47u)) - (i32(s * 0x47u) >> 0x15);
    u32 u = ((u32(a) * u32(a) * 0x3d73u + 0xc0ae5u) * u32(a) + 0xd208dd0du & 0x7FFFFFFFu) + u32(a);

    return ((u * 0x2000u ^ u) - u32(i32(u) >> 0x15)) & 0x7FFFFFFFu;
}

size_t Runtime::collect(const std::function<void(Tracer&)>& roots) {
    return heap_.collect([&](Tracer& t) {
        t.mark(global_);
        for (Object* o : {classes_.objectProto, classes_.functionProto, classes_.arrayProto, classes_.stringProto,
                          classes_.numberProto, classes_.booleanProto, classes_.movieClipProto, classes_.textFieldProto,
                          classes_.textFormatProto})
            t.mark(o);
        for (Function* f :
             {classes_.object, classes_.array, classes_.string, classes_.number, classes_.boolean, classes_.textFormat})
            t.mark(f);
        for (const Value& r : globalRegisters) t.mark(r);
        for (const auto& [name, v] : registered_) t.mark(v);
        queue_->trace(t);
        extendedEvents_->trace(t);
        intervals_->trace(t);
        tweens_->trace(t);
        roots(t);
    });
}

}  // namespace LyN::FIRe::ActionScript
