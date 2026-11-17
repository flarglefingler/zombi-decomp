#pragma once

#include <string>
#include <utility>

#include "Gear/Types.h"

// The ActionScript value and the plain functions on values: the six types of AVM1 (Value), the
// conversions between numbers and strings that need no objects (ToInt32, UTF-8 <-> UTF-16), the number
// operations of the dispatcher in the `arith` namespace (checked bit for bit against the exe's x87 code),
// and the comparison and logic operators (Add2, Equals2, StrictEquals, Less2, InstanceOf).
// Was: Value.h (Value), Conversions.h, Arithmetic.h, Operators.h (functions only; their sources are in Value.cpp).
// Specified by docs/formats/fire.md 8.5 (values), 8.11 (number conversions and x87 arithmetic).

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
    explicit Value(bool flag) : type_(Type::Boolean), boolean_(flag) {}
    explicit Value(f64 number) : type_(Type::Number), number_(number) {}
    explicit Value(i32 number) : type_(Type::Number), number_(number) {}
    explicit Value(u32 number) : type_(Type::Number), number_(number) {}
    explicit Value(std::string text) : type_(Type::String), string_(std::move(text)) {}
    explicit Value(const char* text) : type_(Type::String), string_(text) {}

    // nullptr gives null
    explicit Value(Object* object) : type_(object ? Type::Object : Type::Null), object_(object) {}

    static Value undefined() { return {}; }
    static Value null() {
        Value value;
        value.type_ = Type::Null;
        return value;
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

    bool boolean() const { return boolean_; }
    f64 number() const { return number_; }
    const std::string& string() const { return string_; }
    Object* object() const { return type_ == Type::Object ? object_ : nullptr; }

private:
    Type type_ = Type::Undefined;
    bool boolean_ = false;
    f64 number_ = 0;
    Object* object_ = nullptr;
    std::string string_;
};

// The conversions between numbers and strings that need no objects, and ActionScript's UTF-16
// strings over the engine's UTF-8 ones. The number conversions are FIRe's own x87 routines,
// transcribed (number_string.cpp, docs/formats/fire.md 8.11); they round at the precision
// x87::precision() holds.
// ToString of a number (0xAF2E10): integers in the int32 range as such, others with 15 significant
// digits, rounded half up on the 16th, exponential below 1e-5 and from 1e15 ("1e+21", "1.5e-7").
std::string numberToString(f64 number);

// ToNumber of a string (0xAFF110): "0x..." hexadecimal and "0..." octal integers (an int32, NaN
// past it), else a decimal number with optional sign, fraction and exponent, leading white space
// allowed, nothing after it (NaN otherwise; "" is NaN).
f64 stringToNumber(const std::string& text);

// parseFloat: the longest decimal prefix after white space (NaN if none).
f64 parseFloatPrefix(const std::string& text);

// parseInt(s, radix): radix 0 when not given (auto-detects "0x" and octal "0").
f64 parseIntString(const std::string& text, i32 radix, bool radixGiven);

// ECMA ToInt32 / ToUint32 (wrapping modulo 2^32, NaN and infinities 0).
i32 toInt32(f64 number);
u32 toUint32(f64 number);

// UTF-8 <-> UTF-16 (invalid UTF-8 bytes become U+FFFD)
std::u16string toUtf16(const std::string& utf8);
std::string toUtf8(const std::u16string& utf16);
std::string toUtf8(char16_t unit);

// True when every byte is ASCII (then UTF-16 indices are byte indices)
bool isAscii(const std::string& text);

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

f64 add(f64 left, f64 right);
f64 subtract(f64 left, f64 right);
f64 multiply(f64 left, f64 right);

// 0xB32B90: a zero divisor gives an infinity of the dividend's sign (a zero dividend NaN) whatever
// the zero's sign
f64 divide(f64 dividend, f64 divisor);

// 0xB32C90: NaN for a zero divisor, else fmod
f64 modulo(f64 dividend, f64 divisor);

}  // namespace LyN::FIRe::ActionScript::arith

namespace LyN::FIRe::ActionScript {

// The operators' algorithms (ECMA-262 2nd edition's, with Flash 8's differences; Ruffle's value.rs,
// MIT, read for them): Add2, Equals2, StrictEquals, Less2 / Greater, InstanceOf.
// a + b: concatenation when either primitive is a string, else numeric addition
Value add2(Runtime& rt, const Value& left, const Value& right);

// a == b (SWF 6+)
bool abstractEquals(Runtime& rt, const Value& left, const Value& right);

// a === b (NaN equals NaN in Flash)
bool strictEquals(const Value& left, const Value& right);

// a < b: true, false, or undefined when a number is NaN
Value abstractLess(Runtime& rt, const Value& left, const Value& right);

// object instanceof ctor: ctor.prototype on the object's __proto__ chain (or an interface)
bool instanceOf(Runtime& rt, const Value& object, const Value& ctor);

// An object's own stored `prototype`, made an object (instanceof's, ImplementsOp's)
Object* ownPrototype(Runtime& rt, Object* object);

}  // namespace LyN::FIRe::ActionScript
