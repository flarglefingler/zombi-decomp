#include "fire/as/operators.h"

#include <cmath>

#include "fire/as/conversions.h"
#include "fire/as/object.h"
#include "fire/as/runtime.h"

namespace fire::as {

Value add2(Runtime& rt, const Value& a, const Value& b) {
    const Value pa = rt.toPrimitive(a), pb = rt.toPrimitive(b);
    if (pa.isString() || pb.isString()) return Value(rt.toString(pa) + rt.toString(pb));
    return Value(rt.toNumber(pa) + rt.toNumber(pb));
}

namespace {
bool equalsImpl(Runtime& rt, const Value& a, const Value& b, int depth) {
    using T = Value::Type;
    if (a.isNullish() && b.isNullish()) return true;
    if (a.type() == b.type()) {
        switch (a.type()) {
            case T::Boolean: return a.boolean() == b.boolean();
            case T::String: return a.string() == b.string();
            case T::Object: return a.object() == b.object();
            case T::Number: return a.number() == b.number() || (std::isnan(a.number()) && std::isnan(b.number()));
            default: return true;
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
        case T::Null: return true;
        case T::Boolean: return a.boolean() == b.boolean();
        case T::Number: return a.number() == b.number() || (std::isnan(a.number()) && std::isnan(b.number()));
        case T::String: return a.string() == b.string();
        case T::Object: return a.object() == b.object();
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

bool instanceOf(Runtime& rt, const Value& object, const Value& ctor) {
    Object* o = object.object();
    Object* c = ctor.object();
    if (!o || !c) return false;
    Object* proto = c->get(rt, "prototype").object();
    if (!proto) return false;
    int guard = 0;
    for (Object* p = o->proto().object(); p && guard < 256; p = p->proto().object(), guard++)
        if (p == proto) return true;
    return false;
}

}  // namespace fire::as
