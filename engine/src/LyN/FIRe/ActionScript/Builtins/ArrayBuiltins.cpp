#include <algorithm>

#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

// ArrayBuiltins (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   array.cpp                         (no class of its own)

namespace LyN::FIRe::ActionScript {

// Array (ASconstructor 252; "push,pop,concat,shift,unshift,slice,join,splice,toString,sort,reverse,
// sortOn"; the sort constants on the class). The methods are generic over `length` and the index
// properties, after Ruffle's array.rs (MIT).
namespace {

Object* self(Runtime& rt, const Value& thisVal) {
    Object* o = rt.toObject(thisVal);
    return o ? o : rt.makeObject();
}

i32 absoluteIndex(i32 index, i32 length) { return index < 0 ? std::max(index + length, 0) : std::min(index, length); }

bool isArray(Object* o) { return o->cls() == Object::Class::Array; }

Value join(Runtime& rt, Object* o, const std::string& sep) {
    const i32 n = arrayLength(rt, o);
    std::string out;
    for (i32 i = 0; i < n; i++) {
        if (i) out += sep;
        out += rt.toString(arrayElement(rt, o, i));
    }

    return Value(out);
}

constexpr i32 kCaseInsensitive = 1, kDescending = 2, kUniqueSort = 4, kReturnIndexedArray = 8, kNumeric = 16;

}  // namespace

void installArrayClass(Runtime& rt, Object* global) {
    Runtime::Classes& c = rt.classes();
    Object* proto = rt.heap().make<ArrayObject>(Value(c.objectProto));
    c.arrayProto = proto;
    auto construct = [](Runtime& rt, const Value&, Args args) -> Value {
        ArrayObject* a = rt.makeArray(args.size() == 1 && args[0].isNumber() ? Args() : args);
        if (args.size() == 1 && args[0].isNumber()) setArrayLength(rt, a, toInt32(args[0].number()));
        return Value(static_cast<Object*>(a));
    };
    NativeFunction* ctor = rt.makeNative(construct, construct, proto);
    c.array = ctor;
    global->define("Array", Value(static_cast<Object*>(ctor)), kDontEnum);
    ctor->define("CASEINSENSITIVE", Value(kCaseInsensitive));
    ctor->define("DESCENDING", Value(kDescending));
    ctor->define("UNIQUESORT", Value(kUniqueSort));
    ctor->define("RETURNINDEXEDARRAY", Value(kReturnIndexedArray));
    ctor->define("NUMERIC", Value(kNumeric));

    rt.defineMethod(proto, "push", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = self(rt, thisVal);
        const i32 n = arrayLength(rt, o);
        for (size_t i = 0; i < args.size(); i++) setArrayElement(rt, o, n + i32(i), args[i]);
        setArrayLength(rt, o, n + i32(args.size()));

        return Value(n + i32(args.size()));
    });

    rt.defineMethod(proto, "pop", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        Object* o = self(rt, thisVal);
        const i32 n = arrayLength(rt, o);
        if (n <= 0) return Value();
        const Value last = arrayElement(rt, o, n - 1);
        deleteArrayElement(rt, o, n - 1);
        if (isArray(o)) setArrayLength(rt, o, n - 1);

        return last;
    });

    rt.defineMethod(proto, "shift", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        Object* o = self(rt, thisVal);
        const i32 n = arrayLength(rt, o);
        if (n <= 0) return Value();
        const Value first = arrayElement(rt, o, 0);
        for (i32 i = 1; i < n; i++) {
            const Value e = arrayElement(rt, o, i);
            deleteArrayElement(rt, o, i - 1);
            setArrayElement(rt, o, i - 1, e);
        }

        if (isArray(o)) setArrayLength(rt, o, n - 1);
        return first;
    });

    rt.defineMethod(proto, "unshift", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = self(rt, thisVal);
        const i32 n = arrayLength(rt, o);
        const i32 m = n + i32(args.size());

        for (i32 i = 0; i < n; i++) {
            const i32 from = n - i - 1, to = m - i - 1;
            const Value e = arrayElement(rt, o, from);
            deleteArrayElement(rt, o, to);
            setArrayElement(rt, o, to, e);
        }

        for (size_t i = 0; i < args.size(); i++) {
            deleteArrayElement(rt, o, i32(i));
            setArrayElement(rt, o, i32(i), args[i]);
        }

        if (isArray(o)) setArrayLength(rt, o, m);
        return Value(m);
    });

    rt.defineMethod(proto, "reverse", [](Runtime& rt, const Value& thisVal, Args) -> Value {
        Object* o = self(rt, thisVal);
        const i32 n = arrayLength(rt, o);
        for (i32 lo = 0; lo < n / 2; lo++) {
            const i32 hi = n - lo - 1;
            const Value a = arrayElement(rt, o, lo), b = arrayElement(rt, o, hi);
            deleteArrayElement(rt, o, lo);
            deleteArrayElement(rt, o, hi);
            setArrayElement(rt, o, lo, b);
            setArrayElement(rt, o, hi, a);
        }

        return Value(o);
    });

    rt.defineMethod(proto, "join", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = self(rt, thisVal);
        const std::string sep = args.empty() || args[0].isUndefined() ? "," : rt.toString(args[0]);
        return join(rt, o, sep);
    });

    rt.defineMethod(proto, "toString",
                    [](Runtime& rt, const Value& thisVal, Args) -> Value { return join(rt, self(rt, thisVal), ","); });
    rt.defineMethod(proto, "slice", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = self(rt, thisVal);
        const i32 n = arrayLength(rt, o);
        const i32 start = absoluteIndex(rt.toInt32(arg(args, 0)), n);
        const i32 end = args.size() > 1 && !args[1].isUndefined() ? absoluteIndex(rt.toInt32(args[1]), n) : n;
        std::vector<Value> out;

        for (i32 i = start; i < end; i++) out.push_back(arrayElement(rt, o, i));
        return Value(static_cast<Object*>(rt.makeArray(out)));
    });

    rt.defineMethod(proto, "splice", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        if (args.empty() || args[0].isUndefined()) return Value();
        Object* o = self(rt, thisVal);
        const i32 n = arrayLength(rt, o);
        const i32 start = absoluteIndex(rt.toInt32(args[0]), n);
        i32 del = n - start;

        if (args.size() > 1) {
            if (args[1].isUndefined()) return Value();
            del = std::min(rt.toInt32(args[1]), n - start);
        }

        if (del < 0) return Value();
        std::vector<Value> removed;
        for (i32 i = 0; i < del; i++) removed.push_back(arrayElement(rt, o, start + i));
        const Args items = args.size() > 2 ? args.subspan(2) : Args();
        const i32 k = i32(items.size());
        auto moveOne = [&](i32 i) {
            const std::string name = std::to_string(i);
            if (o->has(rt, name))
                setArrayElement(rt, o, i - del + k, o->get(rt, name));
            else
                deleteArrayElement(rt, o, i - del + k);
        };

        if (k > del) {
            for (i32 i = n - 1; i >= start + del; i--) moveOne(i);
        } else {
            for (i32 i = start + del; i < n; i++) moveOne(i);
        }

        for (i32 i = 0; i < k; i++) setArrayElement(rt, o, start + i, items[i]);
        setArrayLength(rt, o, n - del + k);
        return Value(static_cast<Object*>(rt.makeArray(removed)));
    });

    rt.defineMethod(proto, "concat", [](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = self(rt, thisVal);
        std::vector<Value> out;
        const i32 n = arrayLength(rt, o);

        for (i32 i = 0; i < n; i++) out.push_back(arrayElement(rt, o, i));
        for (const Value& a : args) {
            if (Object* ao = a.object(); ao && isArray(ao)) {
                const i32 m = arrayLength(rt, ao);
                for (i32 i = 0; i < m; i++) out.push_back(arrayElement(rt, ao, i));
            } else {
                out.push_back(a);
            }
        }

        return Value(static_cast<Object*>(rt.makeArray(out)));
    });

    // [I] sort and sortOn: no movie sorts; a stable sort by the options and compare function
    auto sortImpl = [](Runtime& rt, Object* o, Value compare, i32 options, const std::string& field) -> Value {
        const i32 n = arrayLength(rt, o);
        std::vector<Value> items;
        for (i32 i = 0; i < n; i++) items.push_back(arrayElement(rt, o, i));
        auto key = [&](const Value& v) {
            return field.empty() ? v : (v.object() ? v.object()->get(rt, field) : Value());
        };
        auto less = [&](const Value& a0, const Value& b0) {
            const Value a = key(a0), b = key(b0);
            bool r;
            if (compare.object()) {
                const Value pair[2] = {a, b};
                r = rt.toNumber(rt.call(compare, Value(), pair)) < 0;
            } else if (options & kNumeric) {
                r = rt.toNumber(a) < rt.toNumber(b);
            } else {
                std::string x = rt.toString(a), y = rt.toString(b);
                if (options & kCaseInsensitive) {
                    for (char& ch : x) ch = char(std::tolower(u8(ch)));
                    for (char& ch : y) ch = char(std::tolower(u8(ch)));
                }
                r = toUtf16(x) < toUtf16(y);
            }
            return r;
        };
        std::stable_sort(items.begin(), items.end(), [&](const Value& a, const Value& b) {
            return (options & kDescending) ? less(b, a) : less(a, b);
        });
        for (i32 i = 0; i < n; i++) setArrayElement(rt, o, i, items[i]);
        return Value(o);
    };

    rt.defineMethod(proto, "sort", [sortImpl](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = self(rt, thisVal);
        if (arg(args, 0).isObject()) return sortImpl(rt, o, args[0], rt.toInt32(arg(args, 1)), "");
        return sortImpl(rt, o, Value(), args.empty() ? 0 : rt.toInt32(args[0]), "");
    });

    rt.defineMethod(proto, "sortOn", [sortImpl](Runtime& rt, const Value& thisVal, Args args) -> Value {
        Object* o = self(rt, thisVal);
        if (args.empty()) return Value();
        return sortImpl(rt, o, Value(), rt.toInt32(arg(args, 1)), rt.toString(args[0]));
    });
}

}  // namespace LyN::FIRe::ActionScript
