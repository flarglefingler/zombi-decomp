// Number (ASconstructor 106; "valueOf,toString"; NaN, POSITIVE_INFINITY, NEGATIVE_INFINITY,
// MIN_VALUE, MAX_VALUE).
#include <cmath>
#include <cstring>

#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Conversions.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

namespace {
const Value* primitiveOf(const Value& thisVal, Object::Class cls) {
    Object* o = thisVal.object();
    if (o && o->cls() == cls) return &static_cast<PrimitiveObject*>(o)->value();
    return nullptr;
}
}  // namespace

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

}  // namespace LyN::FIRe::ActionScript
