#include "FIRe/ActionScript/Value.h"

#include <cmath>
#include <cstring>
#include <vector>

#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/X87.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

// Value (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Conversions.cpp                   (no class of its own)
//   Arithmetic.cpp                    (no class of its own)
//   Operators.cpp                     (no class of its own)

namespace LyN::FIRe::ActionScript {

i32 toInt32(f64 n) { return i32(toUint32(n)); }

u32 toUint32(f64 n) {
    if (!std::isfinite(n)) return 0;
    const f64 t = std::trunc(n);
    const f64 m = std::fmod(t, 4294967296.0);
    return u32(i64(m < 0 ? m + 4294967296.0 : m));
}

std::u16string toUtf16(const std::string& s) {
    std::u16string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const u8 c = u8(s[i]);
        u32 cp = 0xFFFD;
        size_t n = 1;

        if (c < 0x80) {
            cp = c;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            cp = (c & 0x1F) << 6 | (u8(s[i + 1]) & 0x3F);
            n = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
            cp = (c & 0x0F) << 12 | (u8(s[i + 1]) & 0x3F) << 6 | (u8(s[i + 2]) & 0x3F);
            n = 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
            cp = (c & 0x07) << 18 | (u8(s[i + 1]) & 0x3F) << 12 | (u8(s[i + 2]) & 0x3F) << 6 | (u8(s[i + 3]) & 0x3F);
            n = 4;
        }

        i += n;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back(char16_t(0xD800 + (cp >> 10)));
            out.push_back(char16_t(0xDC00 + (cp & 0x3FF)));
        } else {
            out.push_back(char16_t(cp));
        }
    }

    return out;
}

namespace {
void appendUtf8(std::string& out, u32 cp) {
    if (cp < 0x80) {
        out.push_back(char(cp));
    } else if (cp < 0x800) {
        out.push_back(char(0xC0 | cp >> 6));
        out.push_back(char(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(char(0xE0 | cp >> 12));
        out.push_back(char(0x80 | (cp >> 6 & 0x3F)));
        out.push_back(char(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(char(0xF0 | cp >> 18));
        out.push_back(char(0x80 | (cp >> 12 & 0x3F)));
        out.push_back(char(0x80 | (cp >> 6 & 0x3F)));
        out.push_back(char(0x80 | (cp & 0x3F)));
    }
}
}  // namespace

std::string toUtf8(const std::u16string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        u32 cp = s[i];
        if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (s[i + 1] - 0xDC00);
            i++;
        }

        appendUtf8(out, cp);
    }

    return out;
}

std::string toUtf8(char16_t c) {
    std::string out;
    appendUtf8(out, c);
    return out;
}

bool isAscii(const std::string& s) {
    for (char c : s)
        if (u8(c) >= 0x80) return false;
    return true;
}

}  // namespace LyN::FIRe::ActionScript

namespace LyN::FIRe::ActionScript::arith {

using x87::Extended;
using x87::Precision;

namespace {

bool sameBits(f64 a, f64 b) {
    u64 x, y;
    std::memcpy(&x, &a, 8);
    std::memcpy(&y, &b, 8);
    return x == y || (std::isnan(a) && std::isnan(b));
}

int index(Precision p) { return p == Precision::Single ? 0 : p == Precision::Double ? 1 : 2; }

// One operation at the precision now in force; with the census on, also at the other two
template <class Op>
f64 run(Op op) {
    const Precision now = x87::precision();
    const f64 result = op(now);
    if (coverage().enabled) {
        NumberCensus& c = coverage().arithmetic;
        const int i = index(now);
        c.total[i]++;
        if (!sameBits(result, op(Precision::Double))) c.differFromDouble[i]++;
        if (!sameBits(result, op(Precision::Extended))) c.differFromExtended[i]++;
    }

    return made(result);
}

}  // namespace

// 0xB07100 / 0xB07070: a value that is a whole number from 0 up is kept as an int, so -0 (equal
// to the int 0) becomes 0; everything else is stored as it is
f64 made(f64 result) { return result == 0 ? 0.0 : result; }

f64 add(f64 a, f64 b) {
    return run(
        [&](Precision p) { return Extended::add(Extended::fromDouble(a), Extended::fromDouble(b), p).toDouble(); });
}

f64 subtract(f64 a, f64 b) {
    return run(
        [&](Precision p) { return Extended::sub(Extended::fromDouble(a), Extended::fromDouble(b), p).toDouble(); });
}

f64 multiply(f64 a, f64 b) {
    return run(
        [&](Precision p) { return Extended::mul(Extended::fromDouble(a), Extended::fromDouble(b), p).toDouble(); });
}

f64 divide(f64 a, f64 b) {
    return run([&](Precision p) {
        const Extended x = Extended::fromDouble(a);
        if (b != 0) return Extended::div(x, Extended::fromDouble(b), p).toDouble();

        // 0xB32B90: a zero divisor gives the dividend times infinity, 0 / 0 NaN
        if (a != 0) return Extended::mul(x, Extended::infinity(false), p).toDouble();
        return f64(NAN);
    });
}

// 0xB32C90: _CIfmod is exact (FPREM), so the register's remainder is the double's
f64 modulo(f64 a, f64 b) {
    if (b == 0) return NAN;
    return made(std::fmod(a, b));
}

}  // namespace LyN::FIRe::ActionScript::arith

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
