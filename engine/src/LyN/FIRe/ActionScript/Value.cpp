#include "FIRe/ActionScript/Value.h"

#include <cmath>
#include <cstring>
#include <vector>

#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/X87.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

// The functions on ActionScript values that need little or no engine state, in three parts:
//   1. the conversions: ToInt32 / ToUint32 and UTF-8 <-> UTF-16 (ActionScript's strings are UTF-16, the engine's
//      UTF-8; the number <-> string conversions are in NumberString.cpp),
//   2. `arith`: the dispatcher's number operations on the x87 registers' arithmetic (X87.h), bit for bit the exe's
//      (0xB23500 Add, 0xB24A00 Subtract, 0xB247B0 Multiply, 0xB23D30 Divide, 0xB244F0 Modulo),
//   3. the operators: Add2, Equals2, StrictEquals, Less2 and InstanceOf.
// Was: Conversions.cpp / Arithmetic.cpp / Operators.cpp (the class Value itself is all inline in Value.h).
// Specified by docs/formats/fire.md 8.5 (values and operators) and 8.11 (the x87 arithmetic).

namespace LyN::FIRe::ActionScript {

namespace {

// ToUint32's modulus, 2^32
constexpr f64 kTwoPow32 = 4294967296.0;

// UTF-8 and UTF-16 (the code points and their encodings)
constexpr u32 kReplacementCharacter = 0xFFFD;  // U+FFFD, what an invalid UTF-8 byte becomes
constexpr u32 kUtf8OneByteLimit = 0x80;        // code points below it take one byte (ASCII)
constexpr u32 kUtf8TwoByteLimit = 0x800;       // below it, two bytes
constexpr u32 kSupplementaryBase = 0x10000;  // from it up (outside the BMP), four bytes and a UTF-16 surrogate pair

// the lead byte of a sequence: its tag bits (mask, then value) and the payload bits it keeps
constexpr u32 kTwoByteLeadMask = 0xE0;
constexpr u32 kTwoByteLeadTag = 0xC0;
constexpr u32 kTwoBytePayload = 0x1F;
constexpr u32 kThreeByteLeadMask = 0xF0;
constexpr u32 kThreeByteLeadTag = 0xE0;
constexpr u32 kThreeBytePayload = 0x0F;
constexpr u32 kFourByteLeadMask = 0xF8;
constexpr u32 kFourByteLeadTag = 0xF0;
constexpr u32 kFourBytePayload = 0x07;

// a continuation byte: 10xxxxxx, six payload bits each
constexpr u32 kContinuationTag = 0x80;
constexpr u32 kContinuationPayload = 0x3F;
constexpr u32 kContinuationShift = 6;

// UTF-16 surrogates: the high ones (D800..DBFF) and the low ones (DC00..DFFF) carry ten payload bits each
constexpr u32 kHighSurrogateFirst = 0xD800;
constexpr u32 kLowSurrogateFirst = 0xDC00;  // also one past the last high surrogate
constexpr u32 kSurrogateEnd = 0xE000;  // one past the last low surrogate
constexpr u32 kSurrogatePayload = 0x3FF;
constexpr u32 kSurrogateShift = 10;

// How deep Equals2 follows a boolean or an object turned into another type before it gives up [I] (a guard
// of ours, not traced to the exe)
constexpr int kEqualsDepthLimit = 4;

// How many steps InstanceOf takes along the prototype chain and the interfaces before it gives up [I] (a guard
// against cycles, which the movies do not make; not traced to the exe)
constexpr int kInstanceOfStepLimit = 4096;

}  // namespace

i32 toInt32(f64 number) { return i32(toUint32(number)); }

u32 toUint32(f64 number) {
    if (!std::isfinite(number)) return 0;

    const f64 truncated = std::trunc(number);
    const f64 residue = std::fmod(truncated, kTwoPow32);

    return u32(i64(residue < 0 ? residue + kTwoPow32 : residue));
}

std::u16string toUtf16(const std::string& utf8) {
    std::u16string out;
    out.reserve(utf8.size());

    for (size_t i = 0; i < utf8.size();) {
        const u8 lead = u8(utf8[i]);
        u32 codePoint = kReplacementCharacter;
        size_t byteCount = 1;

        if (lead < kUtf8OneByteLimit) {
            codePoint = lead;
        } else if ((lead & kTwoByteLeadMask) == kTwoByteLeadTag && i + 1 < utf8.size()) {
            codePoint = (lead & kTwoBytePayload) << kContinuationShift | (u8(utf8[i + 1]) & kContinuationPayload);
            byteCount = 2;
        } else if ((lead & kThreeByteLeadMask) == kThreeByteLeadTag && i + 2 < utf8.size()) {
            codePoint = (lead & kThreeBytePayload) << (2 * kContinuationShift) |
                        (u8(utf8[i + 1]) & kContinuationPayload) << kContinuationShift |
                        (u8(utf8[i + 2]) & kContinuationPayload);
            byteCount = 3;
        } else if ((lead & kFourByteLeadMask) == kFourByteLeadTag && i + 3 < utf8.size()) {
            codePoint = (lead & kFourBytePayload) << (3 * kContinuationShift) |
                        (u8(utf8[i + 1]) & kContinuationPayload) << (2 * kContinuationShift) |
                        (u8(utf8[i + 2]) & kContinuationPayload) << kContinuationShift |
                        (u8(utf8[i + 3]) & kContinuationPayload);
            byteCount = 4;
        }

        i += byteCount;

        if (codePoint >= kSupplementaryBase) {
            codePoint -= kSupplementaryBase;
            out.push_back(char16_t(kHighSurrogateFirst + (codePoint >> kSurrogateShift)));
            out.push_back(char16_t(kLowSurrogateFirst + (codePoint & kSurrogatePayload)));
        } else {
            out.push_back(char16_t(codePoint));
        }
    }

    return out;
}

namespace {
void appendUtf8(std::string& out, u32 codePoint) {
    if (codePoint < kUtf8OneByteLimit) {
        out.push_back(char(codePoint));
    } else if (codePoint < kUtf8TwoByteLimit) {
        out.push_back(char(kTwoByteLeadTag | codePoint >> kContinuationShift));
        out.push_back(char(kContinuationTag | (codePoint & kContinuationPayload)));
    } else if (codePoint < kSupplementaryBase) {
        out.push_back(char(kThreeByteLeadTag | codePoint >> (2 * kContinuationShift)));
        out.push_back(char(kContinuationTag | (codePoint >> kContinuationShift & kContinuationPayload)));
        out.push_back(char(kContinuationTag | (codePoint & kContinuationPayload)));
    } else {
        out.push_back(char(kFourByteLeadTag | codePoint >> (3 * kContinuationShift)));
        out.push_back(char(kContinuationTag | (codePoint >> (2 * kContinuationShift) & kContinuationPayload)));
        out.push_back(char(kContinuationTag | (codePoint >> kContinuationShift & kContinuationPayload)));
        out.push_back(char(kContinuationTag | (codePoint & kContinuationPayload)));
    }
}
}  // namespace

std::string toUtf8(const std::u16string& utf16) {
    std::string out;
    out.reserve(utf16.size());

    for (size_t i = 0; i < utf16.size(); i++) {
        u32 codePoint = utf16[i];

        // a high surrogate followed by a low one makes one code point
        if (codePoint >= kHighSurrogateFirst && codePoint < kLowSurrogateFirst && i + 1 < utf16.size() &&
            utf16[i + 1] >= kLowSurrogateFirst && utf16[i + 1] < kSurrogateEnd) {
            codePoint = kSupplementaryBase + ((codePoint - kHighSurrogateFirst) << kSurrogateShift) +
                        (utf16[i + 1] - kLowSurrogateFirst);
            i++;
        }

        appendUtf8(out, codePoint);
    }

    return out;
}

std::string toUtf8(char16_t unit) {
    std::string out;
    appendUtf8(out, unit);

    return out;
}

bool isAscii(const std::string& text) {
    for (char character : text)
        if (u8(character) >= kUtf8OneByteLimit) return false;
    return true;
}

}  // namespace LyN::FIRe::ActionScript

namespace LyN::FIRe::ActionScript::arith {

using x87::Extended;
using x87::Precision;

namespace {

bool sameBits(f64 left, f64 right) {
    u64 leftBits, rightBits;
    std::memcpy(&leftBits, &left, 8);
    std::memcpy(&rightBits, &right, 8);

    return leftBits == rightBits || (std::isnan(left) && std::isnan(right));
}

// The census's slot of a precision: single, double, extended
int index(Precision which) {
    if (which == Precision::Single) return 0;
    if (which == Precision::Double) return 1;
    return 2;
}

// One operation at the precision now in force; with the census on, also at the other two
template <class Operation>
f64 run(Operation operation) {
    const Precision now = x87::precision();
    const f64 result = operation(now);

    if (coverage().enabled) {
        NumberCensus& census = coverage().arithmetic;
        const int slot = index(now);

        census.total[slot]++;
        if (!sameBits(result, operation(Precision::Double))) census.differFromDouble[slot]++;
        if (!sameBits(result, operation(Precision::Extended))) census.differFromExtended[slot]++;
    }

    return made(result);
}

}  // namespace

// 0xB07100 / 0xB07070: a value that is a whole number from 0 up is kept as an int, so -0 (equal
// to the int 0) becomes 0; everything else is stored as it is
f64 made(f64 result) { return result == 0 ? 0.0 : result; }

f64 add(f64 left, f64 right) {
    return run([&](Precision atPrecision) {
        return Extended::add(Extended::fromDouble(left), Extended::fromDouble(right), atPrecision).toDouble();
    });
}

f64 subtract(f64 left, f64 right) {
    return run([&](Precision atPrecision) {
        return Extended::sub(Extended::fromDouble(left), Extended::fromDouble(right), atPrecision).toDouble();
    });
}

f64 multiply(f64 left, f64 right) {
    return run([&](Precision atPrecision) {
        return Extended::mul(Extended::fromDouble(left), Extended::fromDouble(right), atPrecision).toDouble();
    });
}

f64 divide(f64 dividend, f64 divisor) {
    return run([&](Precision atPrecision) {
        const Extended extendedDividend = Extended::fromDouble(dividend);
        if (divisor != 0) return Extended::div(extendedDividend, Extended::fromDouble(divisor), atPrecision).toDouble();

        // 0xB32B90: a zero divisor gives the dividend times infinity, 0 / 0 NaN
        if (dividend != 0) return Extended::mul(extendedDividend, Extended::infinity(false), atPrecision).toDouble();
        return f64(NAN);
    });
}

// 0xB32C90: _CIfmod is exact (FPREM), so the register's remainder is the double's
f64 modulo(f64 dividend, f64 divisor) {
    if (divisor == 0) return NAN;
    return made(std::fmod(dividend, divisor));
}

}  // namespace LyN::FIRe::ActionScript::arith

namespace LyN::FIRe::ActionScript {

Value add2(Runtime& rt, const Value& left, const Value& right) {
    // the right operand (the stack's top) made primitive first (FIRe's 0xB231E0, as Flash)
    const Value primitiveRight = rt.toPrimitive(right);
    const Value primitiveLeft = rt.toPrimitive(left);

    if (primitiveLeft.isString() || primitiveRight.isString())
        return Value(rt.toString(primitiveLeft) + rt.toString(primitiveRight));

    return Value(arith::add(rt.toNumber(primitiveLeft), rt.toNumber(primitiveRight)));
}

namespace {
// (abstractEquals passes its operands swapped, so `first` is the right operand of `==` and `second` the left one)
bool equalsImpl(Runtime& rt, const Value& first, const Value& second, int depth) {
    using ValueType = Value::Type;

    if (first.isNullish() && second.isNullish()) return true;

    if (first.type() == second.type()) {
        switch (first.type()) {
            case ValueType::Boolean:
                return first.boolean() == second.boolean();
            case ValueType::String:
                return first.string() == second.string();
            case ValueType::Object:
                return first.object() == second.object();
            case ValueType::Number:
                return first.number() == second.number();  // 0xAF9C10 case 1: NaN is not equal to itself
            default:
                return true;
        }
    }

    if (depth > kEqualsDepthLimit) return false;

    if (first.isBoolean()) return equalsImpl(rt, Value(first.boolean() ? 1.0 : 0.0), second, depth + 1);
    if (second.isBoolean()) return equalsImpl(rt, first, Value(second.boolean() ? 1.0 : 0.0), depth + 1);

    if (first.isNumber() && second.isString()) return first.number() == rt.toNumber(second);
    if (first.isString() && second.isNumber()) return rt.toNumber(first) == second.number();

    if (first.isObject() || second.isObject()) {
        const Value& object = first.isObject() ? first : second;
        const Value& other = first.isObject() ? second : first;
        const Value primitive = rt.toPrimitive(object);

        return primitive.isPrimitive() && equalsImpl(rt, other, primitive, depth + 1);
    }

    return false;
}
}  // namespace

// Ruffle's abstract_eq for SWF 6+ (core/src/avm1/value.rs, MIT): null and undefined equal each
// other only, a boolean compares as 0 or 1, a string with a number as a number, an object by its
// valueOf when that's a primitive (a clip never)
bool abstractEquals(Runtime& rt, const Value& left, const Value& right) { return equalsImpl(rt, right, left, 0); }

bool strictEquals(const Value& left, const Value& right) {
    using ValueType = Value::Type;

    if (left.type() != right.type()) return false;

    switch (left.type()) {
        case ValueType::Undefined:
        case ValueType::Null:
            return true;
        case ValueType::Boolean:
            return left.boolean() == right.boolean();
        case ValueType::Number:
            return left.number() == right.number();  // 0x66 -> 0xAF9C10 case 1
        case ValueType::String:
            return left.string() == right.string();
        case ValueType::Object:
            return left.object() == right.object();
    }

    return false;
}

// Ruffle's abstract_lt: valueOf for objects (an object that stays one compares false), strings
// by UTF-16 units, numbers with undefined for NaN
Value abstractLess(Runtime& rt, const Value& left, const Value& right) {
    const Value primitiveLeft = rt.toPrimitive(left);
    if (primitiveLeft.isObject() && primitiveLeft.object()->cls() != Object::Class::Stage) return Value(false);

    const Value primitiveRight = rt.toPrimitive(right);
    if (primitiveRight.isObject() && primitiveRight.object()->cls() != Object::Class::Stage) return Value(false);

    if (primitiveLeft.isString() && primitiveRight.isString())
        return Value(toUtf16(primitiveLeft.string()) < toUtf16(primitiveRight.string()));

    const f64 leftNumber = rt.toNumber(primitiveLeft);
    const f64 rightNumber = rt.toNumber(primitiveRight);
    if (std::isnan(leftNumber) || std::isnan(rightNumber)) return Value();

    return Value(leftNumber < rightNumber);
}

// An object's own stored `prototype` (no getter, not inherited: Ruffle's Object::prototype)
Object* ownPrototype(Runtime& rt, Object* object) {
    const Property* property = object ? object->properties().find("prototype") : nullptr;

    return property && !property->isVirtual ? rt.toObject(property->value) : nullptr;
}

// An object (never a primitive) against the class's own `prototype` (the class and the prototype
// made objects): each prototype of the chain, and depth first the interfaces (prototypes) each
// one implements (Ruffle's Value::instance_of and is_instance_of, MIT)
bool instanceOf(Runtime& rt, const Value& object, const Value& ctor) {
    Object* instance = object.object();
    if (!instance) return false;

    Object* classPrototype = ownPrototype(rt, rt.toObject(ctor));
    if (!classPrototype) return false;

    std::vector<Object*> pending;
    int steps = 0;

    for (Object* level = instance->proto().object(); level && steps < kInstanceOfStepLimit;
         level = level->proto().object()) {
        pending.push_back(level);

        while (!pending.empty() && steps++ < kInstanceOfStepLimit) {
            Object* candidate = pending.back();
            pending.pop_back();

            if (candidate == classPrototype) return true;
            pending.insert(pending.end(), candidate->interfaces().begin(), candidate->interfaces().end());
        }
    }

    return false;
}

}  // namespace LyN::FIRe::ActionScript
