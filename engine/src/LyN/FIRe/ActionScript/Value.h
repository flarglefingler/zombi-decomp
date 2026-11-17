#pragma once

#include <string>
#include <utility>

#include "Gear/Types.h"

// Value (header): Value.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Value.h                           Value
//   Conversions.h                     (no class of its own)
//   Arithmetic.h                      (no class of its own)
//   Operators.h                       (no class of its own)

namespace LyN::FIRe::ActionScript {

class Object;
class Runtime;

// An ActionScript value (the SWF specification's AVM1, SWF 5-8; docs/formats/fire.md 8.5):
// undefined, null, a boolean, a number (an IEEE double), a string or an object. Strings are kept
// in UTF-8 here; ActionScript's are UTF-16, which the String methods index (strings.h). Movie
// clips and text fields are objects (StageObject) that lose their display object when it goes.
class Value {
public:
    enum class Type : u8 { Undefined, Null, Boolean, Number, String, Object };

    Value() = default;
    explicit Value(bool b) : type_(Type::Boolean), b_(b) {}
    explicit Value(f64 n) : type_(Type::Number), n_(n) {}
    explicit Value(i32 n) : type_(Type::Number), n_(n) {}
    explicit Value(u32 n) : type_(Type::Number), n_(n) {}
    explicit Value(std::string s) : type_(Type::String), s_(std::move(s)) {}
    explicit Value(const char* s) : type_(Type::String), s_(s) {}

    // nullptr gives null
    explicit Value(Object* o) : type_(o ? Type::Object : Type::Null), o_(o) {}

    static Value undefined() { return {}; }
    static Value null() {
        Value v;
        v.type_ = Type::Null;
        return v;
    }

    Type type() const { return type_; }
    bool isUndefined() const { return type_ == Type::Undefined; }
    bool isNull() const { return type_ == Type::Null; }
    bool isNullish() const { return type_ == Type::Undefined || type_ == Type::Null; }
    bool isBoolean() const { return type_ == Type::Boolean; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isObject() const { return type_ == Type::Object; }
    bool isPrimitive() const { return type_ != Type::Object; }

    bool boolean() const { return b_; }
    f64 number() const { return n_; }
    const std::string& string() const { return s_; }
    Object* object() const { return type_ == Type::Object ? o_ : nullptr; }

private:
    Type type_ = Type::Undefined;
    bool b_ = false;
    f64 n_ = 0;
    Object* o_ = nullptr;
    std::string s_;
};

// The conversions between numbers and strings that need no objects, and ActionScript's UTF-16
// strings over the engine's UTF-8 ones. The number conversions are FIRe's own x87 routines,
// transcribed (number_string.cpp, docs/formats/fire.md 8.11); they round at the precision
// x87::precision() holds.
// ToString of a number (0xAF2E10): integers in the int32 range as such, others with 15 significant
// digits, rounded half up on the 16th, exponential below 1e-5 and from 1e15 ("1e+21", "1.5e-7").
std::string numberToString(f64 n);

// ToNumber of a string (0xAFF110): "0x..." hexadecimal and "0..." octal integers (an int32, NaN
// past it), else a decimal number with optional sign, fraction and exponent, leading white space
// allowed, nothing after it (NaN otherwise; "" is NaN).
f64 stringToNumber(const std::string& s);

// parseFloat: the longest decimal prefix after white space (NaN if none).
f64 parseFloatPrefix(const std::string& s);

// parseInt(s, radix): radix 0 when not given (auto-detects "0x" and octal "0").
f64 parseIntString(const std::string& s, i32 radix, bool radixGiven);

// ECMA ToInt32 / ToUint32 (wrapping modulo 2^32, NaN and infinities 0).
i32 toInt32(f64 n);
u32 toUint32(f64 n);

// UTF-8 <-> UTF-16 (invalid UTF-8 bytes become U+FFFD)
std::u16string toUtf16(const std::string& s);
std::string toUtf8(const std::u16string& s);
std::string toUtf8(char16_t c);

// True when every byte is ASCII (then UTF-16 indices are byte indices)
bool isAscii(const std::string& s);

}  // namespace LyN::FIRe::ActionScript

namespace LyN::FIRe::ActionScript::arith {

// The dispatcher's number operations (0xB201F0's Add 0xB23500, Subtract 0xB24A00, Multiply
// 0xB247B0, Divide 0xB23D30, Modulo 0xB244F0, Increment 0xB241D0, Decrement 0xB23C60, Add2's
// numeric case 0xB231E0): the operands are doubles, the operation happens in the x87 registers at
// the precision of the call (as/x87.h) and the result is stored as a double and pushed through the
// number maker (0xB07100 / 0xB07070), which turns a negative zero into 0.
// docs/formats/fire.md 8.11.
// The number maker: a result is an int when it is a non-negative whole number below 2^28 (which has
// no sign of zero) and a double otherwise
f64 made(f64 result);

f64 add(f64 a, f64 b);
f64 subtract(f64 a, f64 b);
f64 multiply(f64 a, f64 b);

// 0xB32B90: a zero divisor gives an infinity of the dividend's sign (a zero dividend NaN) whatever
// the zero's sign
f64 divide(f64 a, f64 b);

// 0xB32C90: NaN for a zero divisor, else fmod
f64 modulo(f64 a, f64 b);

}  // namespace LyN::FIRe::ActionScript::arith

namespace LyN::FIRe::ActionScript {

// The operators' algorithms (ECMA-262 2nd edition's, with Flash 8's differences; Ruffle's value.rs,
// MIT, read for them): Add2, Equals2, StrictEquals, Less2 / Greater, InstanceOf.
// a + b: concatenation when either primitive is a string, else numeric addition
Value add2(Runtime& rt, const Value& a, const Value& b);

// a == b (SWF 6+)
bool abstractEquals(Runtime& rt, const Value& a, const Value& b);

// a === b (NaN equals NaN in Flash)
bool strictEquals(const Value& a, const Value& b);

// a < b: true, false, or undefined when a number is NaN
Value abstractLess(Runtime& rt, const Value& a, const Value& b);

// object instanceof ctor: ctor.prototype on the object's __proto__ chain (or an interface)
bool instanceOf(Runtime& rt, const Value& object, const Value& ctor);

// An object's own stored `prototype`, made an object (instanceof's, ImplementsOp's)
Object* ownPrototype(Runtime& rt, Object* o);

}  // namespace LyN::FIRe::ActionScript
