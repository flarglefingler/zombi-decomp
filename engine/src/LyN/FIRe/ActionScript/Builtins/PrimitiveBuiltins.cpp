#include <cmath>
#include <cstring>

#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/Value.h"

// PrimitiveBuiltins (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   boolean_class.cpp                 (no class of its own)
//   number_class.cpp                  (no class of its own)
//   string_class.cpp                  (no class of its own)

namespace LyN::FIRe::ActionScript {

// Boolean (ASconstructor 107; "valueOf,toString").
namespace {
const Value* primitiveOf(const Value& thisVal, Object::Class cls) {
    Object* o = thisVal.object();
    if (o && o->cls() == cls) return &static_cast<PrimitiveObject*>(o)->value();
    return nullptr;
}
}  // namespace

void installBooleanClass(Runtime& rt, Object* global) {
    Runtime::Classes& c = rt.classes();
    Object* proto = rt.heap().make<PrimitiveObject>(Object::Class::Boolean, Value(false), Value(c.objectProto));
    c.booleanProto = proto;
    NativeFunction* ctor = rt.makeNative(
        [](Runtime& rt, const Value&, Args args) -> Value { return Value(!args.empty() && rt.toBoolean(args[0])); },
        [](Runtime& rt, const Value&, Args args) -> Value {
            return Value(rt.toObject(Value(!args.empty() && rt.toBoolean(args[0]))));
        },
        proto);
    c.boolean = ctor;
    global->define("Boolean", Value(static_cast<Object*>(ctor)), kDontEnum);
    rt.defineMethod(proto, "valueOf", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        if (thisVal.isBoolean()) return thisVal;
        const Value* v = primitiveOf(thisVal, Object::Class::Boolean);
        return v ? *v : Value();
    });

    rt.defineMethod(proto, "toString", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        const Value* p = thisVal.isBoolean() ? &thisVal : primitiveOf(thisVal, Object::Class::Boolean);
        return p ? Value(p->boolean() ? "true" : "false") : Value();
    });
}

// Number (ASconstructor 106; "valueOf,toString"; NaN, POSITIVE_INFINITY, NEGATIVE_INFINITY,
// MIN_VALUE, MAX_VALUE).
// primitiveOf (the helper above) serves this part too: the old number_class source had the same body.
void installNumberClass(Runtime& rt, Object* global) {
    Runtime::Classes& c = rt.classes();
    Object* proto = rt.heap().make<PrimitiveObject>(Object::Class::Number, Value(0.0), Value(c.objectProto));
    c.numberProto = proto;
    NativeFunction* ctor = rt.makeNative(
        [](Runtime& rt, const Value&, Args args) -> Value { return Value(args.empty() ? 0.0 : rt.toNumber(args[0])); },
        [](Runtime& rt, const Value&, Args args) -> Value {
            return Value(rt.toObject(Value(args.empty() ? 0.0 : rt.toNumber(args[0]))));
        },
        proto);
    c.number = ctor;
    global->define("Number", Value(static_cast<Object*>(ctor)), kDontEnum);
    const u8 constant = kDontEnum | kDontDelete | kReadOnly;
    ctor->define("NaN", Value(f64(NAN)), constant);
    ctor->define("POSITIVE_INFINITY", Value(f64(INFINITY)), constant);
    ctor->define("NEGATIVE_INFINITY", Value(f64(-INFINITY)), constant);

    // FIRe's bootstrap (0xCFE390) pushes these, not IEEE's extremes: about 1e-13 and 2^47 (doubles
    // 0x3D3C25C268497682 and 0x42DFFFFFFFFFF900)
    auto fromBits = [](u64 bits) {
        f64 d;
        std::memcpy(&d, &bits, 8);
        return d;
    };

    ctor->define("MIN_VALUE", Value(fromBits(0x3D3C25C268497682ull)), constant);
    ctor->define("MAX_VALUE", Value(fromBits(0x42DFFFFFFFFFF900ull)), constant);

    rt.defineMethod(proto, "valueOf", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        if (thisVal.isNumber()) return thisVal;
        const Value* v = primitiveOf(thisVal, Object::Class::Number);
        return v ? *v : Value();
    });

    // toString(radix): radix 10 as ToString, another (2-36) the integer part in it
    rt.defineMethod(proto, "toString", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        const Value* p = thisVal.isNumber() ? &thisVal : primitiveOf(thisVal, Object::Class::Number);
        if (!p) return Value();
        const f64 n = p->number();
        const i32 radix = args.empty() || args[0].isUndefined() ? 10 : rt.toInt32(args[0]);
        if (radix == 10 || radix < 2 || radix > 36 || !std::isfinite(n)) return Value(numberToString(n));
        i64 v = i64(n);
        const bool neg = v < 0;
        u64 u = neg ? u64(-v) : u64(v);
        std::string s;

        do {
            const u32 d = u32(u % u64(radix));
            s.insert(s.begin(), char(d < 10 ? '0' + d : 'a' + d - 10));
            u /= u64(radix);
        } while (u);

        return Value(neg ? "-" + s : s);
    });
}

// String (ASconstructor 251; "valueOf,toString,toUpperCase,toLowerCase,charAt,charCodeAt,concat,
// indexOf,lastIndexOf,slice,substring,split,substr", String.fromCharCode). Indices are UTF-16
// code units. After Ruffle's string.rs (MIT).
namespace {

std::u16string self(Runtime& rt, const Value& thisVal) { return toUtf16(rt.toString(thisVal)); }

size_t clampIndex(i32 i, size_t len) { return i < 0 ? 0 : std::min<size_t>(size_t(i), len); }
size_t wrapIndex(i32 i, size_t len) {
    if (i < 0) return size_t(-i64(i)) >= len ? 0 : len - size_t(-i64(i));
    return std::min<size_t>(size_t(i), len);
}

// [I] Flash's case tables (swf_to_uppercase) aren't reproduced: ASCII, Latin-1 and Cyrillic
char16_t upper(char16_t c) {
    if (c >= u'a' && c <= u'z') return c - 32;
    if ((c >= 0xE0 && c <= 0xFE && c != 0xF7)) return c - 32;
    if (c >= 0x430 && c <= 0x44F) return c - 32;
    if (c >= 0x450 && c <= 0x45F) return c - 80;

    return c;
}

char16_t lower(char16_t c) {
    if (c >= u'A' && c <= u'Z') return c + 32;
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7)) return c + 32;
    if (c >= 0x410 && c <= 0x42F) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;

    return c;
}

}  // namespace

void installStringClass(Runtime& rt, Object* global) {
    Runtime::Classes& c = rt.classes();
    Object* proto = rt.heap().make<PrimitiveObject>(Object::Class::String, Value(""), Value(c.objectProto));
    c.stringProto = proto;
    NativeFunction* ctor =
        rt.makeNative([](Runtime& rt, const Value&,
                         Args args) -> Value { return Value(args.empty() ? std::string() : rt.toString(args[0])); },
                      [](Runtime& rt, const Value&, Args args) -> Value {
                          return Value(rt.toObject(Value(args.empty() ? std::string() : rt.toString(args[0]))));
                      },
                      proto);
    c.string = ctor;
    global->define("String", Value(static_cast<Object*>(ctor)), kDontEnum);

    auto valueOf = [](Runtime& rt, const Value& thisVal, Args) -> Value {
        if (thisVal.isString()) return thisVal;
        Object* o = thisVal.object();
        if (o && o->cls() == Object::Class::String) return static_cast<PrimitiveObject*>(o)->value();
        return Value();
    };
    rt.defineMethod(proto, "valueOf", valueOf);
    rt.defineMethod(proto, "toString", valueOf);
    rt.defineMethod(proto, "toUpperCase", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        std::u16string s = self(rt, thisVal);
        for (char16_t& ch : s) ch = upper(ch);
        return Value(toUtf8(s));
    });

    rt.defineMethod(proto, "toLowerCase", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        std::u16string s = self(rt, thisVal);
        for (char16_t& ch : s) ch = lower(ch);
        return Value(toUtf8(s));
    });

    rt.defineMethod(proto, "charAt", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        const std::u16string s = self(rt, thisVal);
        const i32 i = rt.toInt32(arg(args, 0));
        return Value(i >= 0 && size_t(i) < s.size() ? toUtf8(s.substr(size_t(i), 1)) : std::string());
    });

    rt.defineMethod(proto, "charCodeAt", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        const std::u16string s = self(rt, thisVal);
        const i32 i = rt.toInt32(arg(args, 0));
        return Value(i >= 0 && size_t(i) < s.size() ? f64(s[size_t(i)]) : f64(NAN));
    });

    rt.defineMethod(proto, "concat", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        std::string s = rt.toString(thisVal);
        for (const Value& a : args) s += rt.toString(a);
        return Value(s);
    });

    rt.defineMethod(proto, "indexOf", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        if (args.empty()) return Value();
        const std::u16string s = self(rt, thisVal), p = toUtf16(rt.toString(args[0]));
        const size_t start = args.size() > 1 && !args[1].isUndefined() ? size_t(std::max(0, rt.toInt32(args[1]))) : 0;
        if (start > s.size()) return Value(-1);
        const size_t at = s.find(p, start);

        return Value(at == std::u16string::npos ? -1 : i32(at));
    });

    rt.defineMethod(proto, "lastIndexOf", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        if (args.empty()) return Value();
        const std::u16string s = self(rt, thisVal), p = toUtf16(rt.toString(args[0]));
        size_t end = s.size();
        if (args.size() > 1 && !args[1].isUndefined()) {
            const i32 n = rt.toInt32(args[1]);
            if (n < 0) return Value(-1);
            end = std::min(s.size(), size_t(n) + p.size());
        }

        const size_t at = s.substr(0, end).rfind(p);
        return Value(at == std::u16string::npos ? -1 : i32(at));
    });

    rt.defineMethod(proto, "slice", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        if (args.empty()) return Value();
        const std::u16string s = self(rt, thisVal);
        const size_t a = wrapIndex(rt.toInt32(args[0]), s.size());
        const size_t b =
            args.size() > 1 && !args[1].isUndefined() ? wrapIndex(rt.toInt32(args[1]), s.size()) : s.size();

        return Value(a < b ? toUtf8(s.substr(a, b - a)) : std::string());
    });

    rt.defineMethod(proto, "substring", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        if (args.empty()) return Value();
        const std::u16string s = self(rt, thisVal);
        size_t a = clampIndex(rt.toInt32(args[0]), s.size());
        size_t b = args.size() > 1 && !args[1].isUndefined() ? clampIndex(rt.toInt32(args[1]), s.size()) : s.size();

        if (b < a) std::swap(a, b);
        return Value(toUtf8(s.substr(a, b - a)));
    });

    rt.defineMethod(proto, "substr", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        if (args.empty()) return Value();
        const std::u16string s = self(rt, thisVal);
        const size_t a = wrapIndex(rt.toInt32(args[0]), s.size());
        const i32 len = args.size() > 1 && !args[1].isUndefined() ? rt.toInt32(args[1]) : i32(s.size());
        const size_t b = wrapIndex(i32(a) + len, s.size());

        return Value(a < b ? toUtf8(s.substr(a, b - a)) : std::string());
    });

    rt.defineMethod(proto, "split", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        const std::u16string s = self(rt, thisVal);
        size_t limit = SIZE_MAX;
        if (args.size() > 1 && !args[1].isUndefined()) limit = size_t(std::max(0, rt.toInt32(args[1])));
        std::vector<Value> parts;
        if (args.empty() || args[0].isUndefined()) {
            parts.emplace_back(toUtf8(s));
        } else {
            const std::u16string d = toUtf16(rt.toString(args[0]));
            if (d.empty()) {
                for (size_t i = 0; i < s.size() && parts.size() < limit; i++)
                    parts.emplace_back(toUtf8(s.substr(i, 1)));
            } else {
                size_t start = 0;
                while (parts.size() < limit) {
                    const size_t at = s.find(d, start);
                    if (at == std::u16string::npos) {
                        parts.emplace_back(toUtf8(s.substr(start)));
                        break;
                    }

                    parts.emplace_back(toUtf8(s.substr(start, at - start)));
                    start = at + d.size();
                }
            }
        }

        return Value(static_cast<Object*>(rt.makeArray(parts)));
    });

    rt.defineMethod(ctor, "fromCharCode", [](Runtime& rt, const Value&, Args args) -> Value {
        std::u16string s;
        for (const Value& a : args) {
            const u16 ch = u16(toUint32(rt.toNumber(a)));
            if (!ch) break;
            s.push_back(char16_t(ch));
        }

        return Value(toUtf8(s));
    });
}

}  // namespace LyN::FIRe::ActionScript
