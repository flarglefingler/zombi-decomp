#include <cmath>
#include <cstring>

#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/Value.h"

// The classes of the primitive values (docs/formats/fire.md 8.5): a primitive boxed in an object, and the methods the
// scripts call on it:
//   Boolean (ASconstructor 107)   valueOf, toString
//   Number  (ASconstructor 106)   valueOf, toString(radix), NaN, the infinities, MIN_VALUE, MAX_VALUE
//   String  (ASconstructor 251)   the text methods, indexed in UTF-16 code units, and String.fromCharCode
// primitiveOf (the helper just below) unboxes a Boolean or a Number and is kept once.
// Was: boolean_class.cpp / number_class.cpp / string_class.cpp
// Each part keeps its own comments, addresses and markers.

namespace LyN::FIRe::ActionScript {

// Boolean (ASconstructor 107; "valueOf,toString").
namespace {

const Value* primitiveOf(const Value& thisVal, Object::Class cls) {
    Object* object = thisVal.object();
    if (object && object->cls() == cls) return &static_cast<PrimitiveObject*>(object)->value();

    return nullptr;
}

}  // namespace

void installBooleanClass(Runtime& runtime, Object* global) {
    Runtime::Classes& classes = runtime.classes();
    Object* proto =
        runtime.heap().make<PrimitiveObject>(Object::Class::Boolean, Value(false), Value(classes.objectProto));

    classes.booleanProto = proto;

    NativeFunction* constructor =
        runtime.makeNative([](Runtime& runtime, const Value&,
                              Args args) -> Value { return Value(!args.empty() && runtime.toBoolean(args[0])); },
                           [](Runtime& runtime, const Value&, Args args) -> Value {
                               return Value(runtime.toObject(Value(!args.empty() && runtime.toBoolean(args[0]))));
                           },
                           proto);
    classes.boolean = constructor;
    global->define("Boolean", Value(static_cast<Object*>(constructor)), kDontEnum);

    runtime.defineMethod(proto, "valueOf", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        if (thisVal.isBoolean()) return thisVal;

        const Value* primitive = primitiveOf(thisVal, Object::Class::Boolean);

        return primitive ? *primitive : Value();
    });

    runtime.defineMethod(proto, "toString", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        const Value* primitive = thisVal.isBoolean() ? &thisVal : primitiveOf(thisVal, Object::Class::Boolean);

        return primitive ? Value(primitive->boolean() ? "true" : "false") : Value();
    });
}

// Number (ASconstructor 106; "valueOf,toString"; NaN, POSITIVE_INFINITY, NEGATIVE_INFINITY,
// MIN_VALUE, MAX_VALUE).
// primitiveOf (the helper above) serves this part too: the old number_class source had the same body.
namespace {

// toString(radix): the radix of plain ToString, and the radixes the integer part is written in
constexpr i32 kDecimalRadix = 10;
constexpr i32 kMinRadix = 2;
constexpr i32 kMaxRadix = 36;
constexpr u32 kDecimalDigitCount = 10;  // the digit values 0-9 are written '0'-'9', 10 and up 'a' and on

// FIRe's bootstrap (0xCFE390) pushes these as doubles: 0x3D3C25C268497682 (about 1e-13) and
// 0x42DFFFFFFFFFF900 (about 2^47)
constexpr u64 kNumberMinValueBits = 0x3D3C25C268497682ull;
constexpr u64 kNumberMaxValueBits = 0x42DFFFFFFFFFF900ull;

}  // namespace

void installNumberClass(Runtime& runtime, Object* global) {
    Runtime::Classes& classes = runtime.classes();
    Object* proto = runtime.heap().make<PrimitiveObject>(Object::Class::Number, Value(0.0), Value(classes.objectProto));
    classes.numberProto = proto;

    NativeFunction* constructor =
        runtime.makeNative([](Runtime& runtime, const Value&,
                              Args args) -> Value { return Value(args.empty() ? 0.0 : runtime.toNumber(args[0])); },
                           [](Runtime& runtime, const Value&, Args args) -> Value {
                               return Value(runtime.toObject(Value(args.empty() ? 0.0 : runtime.toNumber(args[0]))));
                           },
                           proto);
    classes.number = constructor;
    global->define("Number", Value(static_cast<Object*>(constructor)), kDontEnum);

    const u8 constant = kDontEnum | kDontDelete | kReadOnly;
    constructor->define("NaN", Value(f64(NAN)), constant);
    constructor->define("POSITIVE_INFINITY", Value(f64(INFINITY)), constant);
    constructor->define("NEGATIVE_INFINITY", Value(f64(-INFINITY)), constant);

    // FIRe's bootstrap (0xCFE390) pushes these, not IEEE's extremes: about 1e-13 and 2^47 (doubles
    // 0x3D3C25C268497682 and 0x42DFFFFFFFFFF900)
    auto fromBits = [](u64 bits) {
        f64 value;
        std::memcpy(&value, &bits, sizeof(value));

        return value;
    };

    constructor->define("MIN_VALUE", Value(fromBits(kNumberMinValueBits)), constant);
    constructor->define("MAX_VALUE", Value(fromBits(kNumberMaxValueBits)), constant);

    runtime.defineMethod(proto, "valueOf", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        if (thisVal.isNumber()) return thisVal;

        const Value* primitive = primitiveOf(thisVal, Object::Class::Number);

        return primitive ? *primitive : Value();
    });

    // toString(radix): radix 10 as ToString, another (2-36) the integer part in it
    runtime.defineMethod(proto, "toString", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        const Value* primitive = thisVal.isNumber() ? &thisVal : primitiveOf(thisVal, Object::Class::Number);
        if (!primitive) return Value();

        const f64 number = primitive->number();
        const i32 radix = args.empty() || args[0].isUndefined() ? kDecimalRadix : runtime.toInt32(args[0]);
        if (radix == kDecimalRadix || radix < kMinRadix || radix > kMaxRadix || !std::isfinite(number))
            return Value(numberToString(number));

        i64 integerPart = i64(number);
        const bool negative = integerPart < 0;
        u64 magnitude = negative ? u64(-integerPart) : u64(integerPart);
        std::string digits;

        do {
            const u32 digit = u32(magnitude % u64(radix));
            digits.insert(digits.begin(),
                          char(digit < kDecimalDigitCount ? '0' + digit : 'a' + digit - kDecimalDigitCount));
            magnitude /= u64(radix);
        } while (magnitude);

        return Value(negative ? "-" + digits : digits);
    });
}

// String (ASconstructor 251; "valueOf,toString,toUpperCase,toLowerCase,charAt,charCodeAt,concat,
// indexOf,lastIndexOf,slice,substring,split,substr", String.fromCharCode). Indices are UTF-16
// code units. After Ruffle's string.rs (MIT).
namespace {

std::u16string self(Runtime& runtime, const Value& thisVal) { return toUtf16(runtime.toString(thisVal)); }

size_t clampIndex(i32 i, size_t len) { return i < 0 ? 0 : std::min<size_t>(size_t(i), len); }

size_t wrapIndex(i32 i, size_t len) {
    if (i < 0) return size_t(-i64(i)) >= len ? 0 : len - size_t(-i64(i));

    return std::min<size_t>(size_t(i), len);
}

// The code points the case tables below cut at (Unicode): ASCII, Latin-1 and Cyrillic
constexpr int kAsciiCaseOffset = 32;  // 'a' - 'A', and the same distance in Latin-1 and in Cyrillic's main block
constexpr int kCyrillicExtensionCaseOffset = 80;  // 0x50: the capitals 0x400-0x40F and the smalls 0x450-0x45F

constexpr char16_t kLatin1SmallFirst = 0xE0;
constexpr char16_t kLatin1SmallLast = 0xFE;
constexpr char16_t kDivisionSign = 0xF7;  // between the Latin-1 letters, not a letter
constexpr char16_t kLatin1CapitalFirst = 0xC0;
constexpr char16_t kLatin1CapitalLast = 0xDE;
constexpr char16_t kMultiplicationSign = 0xD7;  // between the Latin-1 letters, not a letter

constexpr char16_t kCyrillicSmallFirst = 0x430;
constexpr char16_t kCyrillicSmallLast = 0x44F;
constexpr char16_t kCyrillicCapitalFirst = 0x410;
constexpr char16_t kCyrillicCapitalLast = 0x42F;
constexpr char16_t kCyrillicExtensionSmallFirst = 0x450;
constexpr char16_t kCyrillicExtensionSmallLast = 0x45F;
constexpr char16_t kCyrillicExtensionCapitalFirst = 0x400;
constexpr char16_t kCyrillicExtensionCapitalLast = 0x40F;

// [I] Flash's case tables (swf_to_uppercase) aren't reproduced: ASCII, Latin-1 and Cyrillic
char16_t upper(char16_t character) {
    if (character >= u'a' && character <= u'z') return character - kAsciiCaseOffset;
    if ((character >= kLatin1SmallFirst && character <= kLatin1SmallLast && character != kDivisionSign))
        return character - kAsciiCaseOffset;
    if (character >= kCyrillicSmallFirst && character <= kCyrillicSmallLast) return character - kAsciiCaseOffset;
    if (character >= kCyrillicExtensionSmallFirst && character <= kCyrillicExtensionSmallLast)
        return character - kCyrillicExtensionCaseOffset;

    return character;
}

char16_t lower(char16_t character) {
    if (character >= u'A' && character <= u'Z') return character + kAsciiCaseOffset;
    if ((character >= kLatin1CapitalFirst && character <= kLatin1CapitalLast && character != kMultiplicationSign))
        return character + kAsciiCaseOffset;
    if (character >= kCyrillicCapitalFirst && character <= kCyrillicCapitalLast) return character + kAsciiCaseOffset;
    if (character >= kCyrillicExtensionCapitalFirst && character <= kCyrillicExtensionCapitalLast)
        return character + kCyrillicExtensionCaseOffset;

    return character;
}

}  // namespace

void installStringClass(Runtime& runtime, Object* global) {
    Runtime::Classes& classes = runtime.classes();
    Object* proto = runtime.heap().make<PrimitiveObject>(Object::Class::String, Value(""), Value(classes.objectProto));
    classes.stringProto = proto;

    NativeFunction* constructor = runtime.makeNative(
        [](Runtime& runtime, const Value&, Args args) -> Value {
            return Value(args.empty() ? std::string() : runtime.toString(args[0]));
        },
        [](Runtime& runtime, const Value&, Args args) -> Value {
            return Value(runtime.toObject(Value(args.empty() ? std::string() : runtime.toString(args[0]))));
        },
        proto);
    classes.string = constructor;
    global->define("String", Value(static_cast<Object*>(constructor)), kDontEnum);

    auto valueOf = [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        if (thisVal.isString()) return thisVal;

        Object* object = thisVal.object();
        if (object && object->cls() == Object::Class::String) return static_cast<PrimitiveObject*>(object)->value();

        return Value();
    };
    runtime.defineMethod(proto, "valueOf", valueOf);
    runtime.defineMethod(proto, "toString", valueOf);

    runtime.defineMethod(proto, "toUpperCase", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        std::u16string text = self(runtime, thisVal);
        for (char16_t& character : text) character = upper(character);

        return Value(toUtf8(text));
    });

    runtime.defineMethod(proto, "toLowerCase", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        std::u16string text = self(runtime, thisVal);
        for (char16_t& character : text) character = lower(character);

        return Value(toUtf8(text));
    });

    runtime.defineMethod(proto, "charAt", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        const std::u16string text = self(runtime, thisVal);
        const i32 i = runtime.toInt32(arg(args, 0));

        return Value(i >= 0 && size_t(i) < text.size() ? toUtf8(text.substr(size_t(i), 1)) : std::string());
    });

    runtime.defineMethod(proto, "charCodeAt", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        const std::u16string text = self(runtime, thisVal);
        const i32 i = runtime.toInt32(arg(args, 0));

        return Value(i >= 0 && size_t(i) < text.size() ? f64(text[size_t(i)]) : f64(NAN));
    });

    runtime.defineMethod(proto, "concat", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        std::string text = runtime.toString(thisVal);
        for (const Value& argument : args) text += runtime.toString(argument);

        return Value(text);
    });

    runtime.defineMethod(proto, "indexOf", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        if (args.empty()) return Value();

        const std::u16string text = self(runtime, thisVal);
        const std::u16string pattern = toUtf16(runtime.toString(args[0]));
        const size_t start =
            args.size() > 1 && !args[1].isUndefined() ? size_t(std::max(0, runtime.toInt32(args[1]))) : 0;

        if (start > text.size()) return Value(-1);

        const size_t foundAt = text.find(pattern, start);

        return Value(foundAt == std::u16string::npos ? -1 : i32(foundAt));
    });

    runtime.defineMethod(proto, "lastIndexOf", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        if (args.empty()) return Value();

        const std::u16string text = self(runtime, thisVal);
        const std::u16string pattern = toUtf16(runtime.toString(args[0]));
        size_t end = text.size();

        if (args.size() > 1 && !args[1].isUndefined()) {
            const i32 fromIndex = runtime.toInt32(args[1]);
            if (fromIndex < 0) return Value(-1);

            end = std::min(text.size(), size_t(fromIndex) + pattern.size());
        }

        const size_t foundAt = text.substr(0, end).rfind(pattern);

        return Value(foundAt == std::u16string::npos ? -1 : i32(foundAt));
    });

    runtime.defineMethod(proto, "slice", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        if (args.empty()) return Value();

        const std::u16string text = self(runtime, thisVal);
        const size_t start = wrapIndex(runtime.toInt32(args[0]), text.size());
        const size_t end =
            args.size() > 1 && !args[1].isUndefined() ? wrapIndex(runtime.toInt32(args[1]), text.size()) : text.size();

        return Value(start < end ? toUtf8(text.substr(start, end - start)) : std::string());
    });

    runtime.defineMethod(proto, "substring", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        if (args.empty()) return Value();

        const std::u16string text = self(runtime, thisVal);
        size_t start = clampIndex(runtime.toInt32(args[0]), text.size());
        size_t end =
            args.size() > 1 && !args[1].isUndefined() ? clampIndex(runtime.toInt32(args[1]), text.size()) : text.size();

        if (end < start) std::swap(start, end);

        return Value(toUtf8(text.substr(start, end - start)));
    });

    runtime.defineMethod(proto, "substr", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        if (args.empty()) return Value();

        const std::u16string text = self(runtime, thisVal);
        const size_t start = wrapIndex(runtime.toInt32(args[0]), text.size());
        const i32 length = args.size() > 1 && !args[1].isUndefined() ? runtime.toInt32(args[1]) : i32(text.size());
        const size_t end = wrapIndex(i32(start) + length, text.size());

        return Value(start < end ? toUtf8(text.substr(start, end - start)) : std::string());
    });

    runtime.defineMethod(proto, "split", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        const std::u16string text = self(runtime, thisVal);
        size_t limit = SIZE_MAX;
        if (args.size() > 1 && !args[1].isUndefined()) limit = size_t(std::max(0, runtime.toInt32(args[1])));

        std::vector<Value> parts;
        if (args.empty() || args[0].isUndefined()) {
            parts.emplace_back(toUtf8(text));
        } else {
            const std::u16string delimiter = toUtf16(runtime.toString(args[0]));
            if (delimiter.empty()) {
                for (size_t i = 0; i < text.size() && parts.size() < limit; i++)
                    parts.emplace_back(toUtf8(text.substr(i, 1)));
            } else {
                size_t start = 0;
                while (parts.size() < limit) {
                    const size_t foundAt = text.find(delimiter, start);
                    if (foundAt == std::u16string::npos) {
                        parts.emplace_back(toUtf8(text.substr(start)));
                        break;
                    }

                    parts.emplace_back(toUtf8(text.substr(start, foundAt - start)));
                    start = foundAt + delimiter.size();
                }
            }
        }

        return Value(static_cast<Object*>(runtime.makeArray(parts)));
    });

    runtime.defineMethod(constructor, "fromCharCode", [](Runtime& runtime, const Value&, Args args) -> Value {
        std::u16string text;
        for (const Value& argument : args) {
            const u16 character = u16(toUint32(runtime.toNumber(argument)));
            if (!character) break;

            text.push_back(char16_t(character));
        }

        return Value(toUtf8(text));
    });
}

}  // namespace LyN::FIRe::ActionScript
