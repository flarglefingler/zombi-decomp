#include "FIRe/ActionScript/Operators.h"

#include <cmath>
#include <vector>

#include "FIRe/ActionScript/Arithmetic.h"
#include "FIRe/ActionScript/Conversions.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

Value add2(Runtime& rt, const Value& a, const Value& b) {
    // the right operand (the stack's top) made primitive first (FIRe's 0xB231E0, as Flash)
    const Value pb = rt.toPrimitive(b);
    const Value pa = rt.toPrimitive(a);
    if (pa.isString() || pb.isString()) return Value(rt.toString(pa) + rt.toString(pb));

    return Value(arith::add(rt.toNumber(pa), rt.toNumber(pb)));
}

namespace {
bool equalsImpl(Runtime& rt, const Value& a, const Value& b, int depth) {
    using T = Value::Type;
    if (a.isNullish() && b.isNullish()) return true;
    if (a.type() == b.type()) {
        switch (a.type()) {
            case T::Boolean:
                return a.boolean() == b.boolean();
            case T::String:
                return a.string() == b.string();
            case T::Object:
                return a.object() == b.object();
            case T::Number:
                return a.number() == b.number();  // 0xAF9C10 case 1: NaN is not equal to itself
            default:
                return true;
        }
    }

    if (depth > 4) return false;
    if (a.isBoolean()) return equalsImpl(rt, Value(a.boolean() ? 1.0 : 0.0), b, depth + 1);
    if (b.isBoolean()) return equalsImpl(rt, a, Value(b.boolean() ? 1.0 : 0.0), depth + 1);
    if (a.isNumber() && b.isString()) return a.number() == rt.toNumber(b);
    if (a.isString() && b.isNumber()) return rt.toNumber(a) == b.number();
    if (a.isObject() || b.isObject()) {
        const Value& obj = a.isObject() ? a : b;
        const Value& other = a.isObject() ? b : a;
        const Value prim = rt.toPrimitive(obj);

        return prim.isPrimitive() && equalsImpl(rt, other, prim, depth + 1);
    }

    return false;
}
}  // namespace

// Ruffle's abstract_eq for SWF 6+ (core/src/avm1/value.rs, MIT): null and undefined equal each
// other only, a boolean compares as 0 or 1, a string with a number as a number, an object by its
// valueOf when that's a primitive (a clip never)
bool abstractEquals(Runtime& rt, const Value& a, const Value& b) { return equalsImpl(rt, b, a, 0); }

bool strictEquals(const Value& a, const Value& b) {
    using T = Value::Type;
    if (a.type() != b.type()) return false;
    switch (a.type()) {
        case T::Undefined:
        case T::Null:
            return true;
        case T::Boolean:
            return a.boolean() == b.boolean();
        case T::Number:
            return a.number() == b.number();  // 0x66 -> 0xAF9C10 case 1
        case T::String:
            return a.string() == b.string();
        case T::Object:
            return a.object() == b.object();
    }

    return false;
}

// Ruffle's abstract_lt: valueOf for objects (an object that stays one compares false), strings
// by UTF-16 units, numbers with undefined for NaN
Value abstractLess(Runtime& rt, const Value& a, const Value& b) {
    const Value pa = rt.toPrimitive(a);
    if (pa.isObject() && pa.object()->cls() != Object::Class::Stage) return Value(false);
    const Value pb = rt.toPrimitive(b);
    if (pb.isObject() && pb.object()->cls() != Object::Class::Stage) return Value(false);
    if (pa.isString() && pb.isString()) return Value(toUtf16(pa.string()) < toUtf16(pb.string()));
    const f64 x = rt.toNumber(pa), y = rt.toNumber(pb);
    if (std::isnan(x) || std::isnan(y)) return Value();

    return Value(x < y);
}

// An object's own stored `prototype` (no getter, not inherited: Ruffle's Object::prototype)
Object* ownPrototype(Runtime& rt, Object* o) {
    const Property* p = o ? o->properties().find("prototype") : nullptr;
    return p && !p->isVirtual ? rt.toObject(p->value) : nullptr;
}

// An object (never a primitive) against the class's own `prototype` (the class and the prototype
// made objects): each prototype of the chain, and depth first the interfaces (prototypes) each
// one implements (Ruffle's Value::instance_of and is_instance_of, MIT)
bool instanceOf(Runtime& rt, const Value& object, const Value& ctor) {
    Object* o = object.object();
    if (!o) return false;
    Object* proto = ownPrototype(rt, rt.toObject(ctor));
    if (!proto) return false;
    std::vector<Object*> stack;
    int guard = 0;
    for (Object* p = o->proto().object(); p && guard < 4096; p = p->proto().object()) {
        stack.push_back(p);
        while (!stack.empty() && guard++ < 4096) {
            Object* i = stack.back();
            stack.pop_back();
            if (i == proto) return true;
            stack.insert(stack.end(), i->interfaces().begin(), i->interfaces().end());
        }
    }

    return false;
}

}  // namespace LyN::FIRe::ActionScript
