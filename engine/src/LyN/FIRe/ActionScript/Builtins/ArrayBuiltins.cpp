// The Array class's built-ins (docs/formats/fire.md 8.5): the constructor, the sort option constants on it and
// the prototype's methods push, pop, shift, unshift, reverse, join, toString, slice, splice, concat, sort and
// sortOn. They are generic over `length` and the index properties, as Flash's are.
// Was: array.cpp

#include <algorithm>

#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/Builtins/Builtins.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

// Array (ASconstructor 252; "push,pop,concat,shift,unshift,slice,join,splice,toString,sort,reverse,
// sortOn"; the sort constants on the class). The methods are generic over `length` and the index
// properties, after Ruffle's array.rs (MIT).
namespace {

// Array.sort's and Array.sortOn's option bits (the class's CASEINSENSITIVE, DESCENDING, UNIQUESORT,
// RETURNINDEXEDARRAY and NUMERIC constants)
constexpr i32 kCaseInsensitive = 1;
constexpr i32 kDescending = 2;
constexpr i32 kUniqueSort = 4;
constexpr i32 kReturnIndexedArray = 8;
constexpr i32 kNumeric = 16;

// The separator join and toString use when none is given
constexpr const char* kDefaultJoinSeparator = ",";

Object* self(Runtime& runtime, const Value& thisVal) {
    Object* object = runtime.toObject(thisVal);
    return object ? object : runtime.makeObject();
}

i32 absoluteIndex(i32 index, i32 length) { return index < 0 ? std::max(index + length, 0) : std::min(index, length); }

bool isArray(Object* object) { return object->cls() == Object::Class::Array; }

Value join(Runtime& runtime, Object* object, const std::string& separator) {
    const i32 length = arrayLength(runtime, object);
    std::string joined;
    for (i32 i = 0; i < length; i++) {
        if (i) joined += separator;
        joined += runtime.toString(arrayElement(runtime, object, i));
    }

    return Value(joined);
}

}  // namespace

// One function of about 200 lines on purpose: cutting it into one function per method group (moves, reads,
// splice, concat, sorts) makes the compiler outline the groups and name their lambdas by the new functions, so
// the object code is no longer the original's (cleanup_asm_compare: installArrayClass differs); the groups
// stay in the order the methods are defined (the properties of the prototype and the heap's cells keep it).
void installArrayClass(Runtime& runtime, Object* global) {
    Runtime::Classes& classes = runtime.classes();
    Object* proto = runtime.heap().make<ArrayObject>(Value(classes.objectProto));
    classes.arrayProto = proto;

    auto construct = [](Runtime& runtime, const Value&, Args args) -> Value {
        ArrayObject* array = runtime.makeArray(args.size() == 1 && args[0].isNumber() ? Args() : args);
        if (args.size() == 1 && args[0].isNumber()) setArrayLength(runtime, array, toInt32(args[0].number()));

        return Value(static_cast<Object*>(array));
    };
    NativeFunction* constructor = runtime.makeNative(construct, construct, proto);
    classes.array = constructor;
    global->define("Array", Value(static_cast<Object*>(constructor)), kDontEnum);

    constructor->define("CASEINSENSITIVE", Value(kCaseInsensitive));
    constructor->define("DESCENDING", Value(kDescending));
    constructor->define("UNIQUESORT", Value(kUniqueSort));
    constructor->define("RETURNINDEXEDARRAY", Value(kReturnIndexedArray));
    constructor->define("NUMERIC", Value(kNumeric));

    // push, pop, shift, unshift and reverse: the methods that move elements in place
    runtime.defineMethod(proto, "push", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = self(runtime, thisVal);
        const i32 length = arrayLength(runtime, object);
        for (size_t i = 0; i < args.size(); i++) setArrayElement(runtime, object, length + i32(i), args[i]);

        setArrayLength(runtime, object, length + i32(args.size()));
        return Value(length + i32(args.size()));
    });

    runtime.defineMethod(proto, "pop", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        Object* object = self(runtime, thisVal);
        const i32 length = arrayLength(runtime, object);
        if (length <= 0) return Value();

        const Value last = arrayElement(runtime, object, length - 1);
        deleteArrayElement(runtime, object, length - 1);
        if (isArray(object)) setArrayLength(runtime, object, length - 1);

        return last;
    });

    runtime.defineMethod(proto, "shift", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        Object* object = self(runtime, thisVal);
        const i32 length = arrayLength(runtime, object);
        if (length <= 0) return Value();

        const Value first = arrayElement(runtime, object, 0);
        for (i32 i = 1; i < length; i++) {
            const Value element = arrayElement(runtime, object, i);
            deleteArrayElement(runtime, object, i - 1);
            setArrayElement(runtime, object, i - 1, element);
        }

        if (isArray(object)) setArrayLength(runtime, object, length - 1);
        return first;
    });

    runtime.defineMethod(proto, "unshift", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = self(runtime, thisVal);
        const i32 length = arrayLength(runtime, object);
        const i32 newLength = length + i32(args.size());

        for (i32 i = 0; i < length; i++) {
            const i32 from = length - i - 1;
            const i32 to = newLength - i - 1;
            const Value element = arrayElement(runtime, object, from);

            deleteArrayElement(runtime, object, to);
            setArrayElement(runtime, object, to, element);
        }

        for (size_t i = 0; i < args.size(); i++) {
            deleteArrayElement(runtime, object, i32(i));
            setArrayElement(runtime, object, i32(i), args[i]);
        }

        if (isArray(object)) setArrayLength(runtime, object, newLength);
        return Value(newLength);
    });

    runtime.defineMethod(proto, "reverse", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        Object* object = self(runtime, thisVal);
        const i32 length = arrayLength(runtime, object);
        for (i32 low = 0; low < length / 2; low++) {
            const i32 high = length - low - 1;
            const Value lowElement = arrayElement(runtime, object, low);
            const Value highElement = arrayElement(runtime, object, high);

            deleteArrayElement(runtime, object, low);
            deleteArrayElement(runtime, object, high);
            setArrayElement(runtime, object, low, highElement);
            setArrayElement(runtime, object, high, lowElement);
        }

        return Value(object);
    });

    // join, toString and slice: the methods that read elements out
    runtime.defineMethod(proto, "join", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = self(runtime, thisVal);
        const std::string separator =
            args.empty() || args[0].isUndefined() ? kDefaultJoinSeparator : runtime.toString(args[0]);

        return join(runtime, object, separator);
    });

    runtime.defineMethod(proto, "toString", [](Runtime& runtime, const Value& thisVal, Args) -> Value {
        return join(runtime, self(runtime, thisVal), kDefaultJoinSeparator);
    });

    runtime.defineMethod(proto, "slice", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = self(runtime, thisVal);
        const i32 length = arrayLength(runtime, object);
        const i32 start = absoluteIndex(runtime.toInt32(arg(args, 0)), length);
        const i32 end =
            args.size() > 1 && !args[1].isUndefined() ? absoluteIndex(runtime.toInt32(args[1]), length) : length;
        std::vector<Value> slice;

        for (i32 i = start; i < end; i++) slice.push_back(arrayElement(runtime, object, i));
        return Value(static_cast<Object*>(runtime.makeArray(slice)));
    });

    // splice: removes a run of elements, puts the new ones in its place and returns the removed ones
    runtime.defineMethod(proto, "splice", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        if (args.empty() || args[0].isUndefined()) return Value();

        Object* object = self(runtime, thisVal);
        const i32 length = arrayLength(runtime, object);
        const i32 start = absoluteIndex(runtime.toInt32(args[0]), length);
        i32 deleteCount = length - start;

        if (args.size() > 1) {
            if (args[1].isUndefined()) return Value();
            deleteCount = std::min(runtime.toInt32(args[1]), length - start);
        }

        if (deleteCount < 0) return Value();

        std::vector<Value> removed;
        for (i32 i = 0; i < deleteCount; i++) removed.push_back(arrayElement(runtime, object, start + i));

        const Args items = args.size() > 2 ? args.subspan(2) : Args();
        const i32 itemCount = i32(items.size());

        // moves the element at `index` to where it lands once the removed run is gone and the items are in
        auto moveOne = [&](i32 index) {
            const std::string name = std::to_string(index);
            if (object->has(runtime, name))
                setArrayElement(runtime, object, index - deleteCount + itemCount, object->get(runtime, name));
            else
                deleteArrayElement(runtime, object, index - deleteCount + itemCount);
        };

        if (itemCount > deleteCount) {
            for (i32 i = length - 1; i >= start + deleteCount; i--) moveOne(i);
        } else {
            for (i32 i = start + deleteCount; i < length; i++) moveOne(i);
        }

        for (i32 i = 0; i < itemCount; i++) setArrayElement(runtime, object, start + i, items[i]);

        setArrayLength(runtime, object, length - deleteCount + itemCount);
        return Value(static_cast<Object*>(runtime.makeArray(removed)));
    });

    // concat: the elements, then each argument's elements (an Array's) or the argument itself
    runtime.defineMethod(proto, "concat", [](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = self(runtime, thisVal);
        std::vector<Value> joined;
        const i32 length = arrayLength(runtime, object);

        for (i32 i = 0; i < length; i++) joined.push_back(arrayElement(runtime, object, i));

        for (const Value& argument : args) {
            if (Object* argumentObject = argument.object(); argumentObject && isArray(argumentObject)) {
                const i32 argumentLength = arrayLength(runtime, argumentObject);
                for (i32 i = 0; i < argumentLength; i++) joined.push_back(arrayElement(runtime, argumentObject, i));
            } else {
                joined.push_back(argument);
            }
        }

        return Value(static_cast<Object*>(runtime.makeArray(joined)));
    });

    // sort and sortOn
    // [I] sort and sortOn: no movie sorts; a stable sort by the options and compare function
    auto sortImpl = [](Runtime& runtime, Object* object, Value compare, i32 options,
                       const std::string& field) -> Value {
        const i32 length = arrayLength(runtime, object);
        std::vector<Value> items;
        for (i32 i = 0; i < length; i++) items.push_back(arrayElement(runtime, object, i));

        // the value an item sorts by: the item, or its `field` (sortOn)
        auto key = [&](const Value& item) {
            return field.empty() ? item : (item.object() ? item.object()->get(runtime, field) : Value());
        };

        auto less = [&](const Value& leftItem, const Value& rightItem) {
            const Value left = key(leftItem);
            const Value right = key(rightItem);
            bool isLess;
            if (compare.object()) {
                const Value pair[2] = {left, right};
                isLess = runtime.toNumber(runtime.call(compare, Value(), pair)) < 0;
            } else if (options & kNumeric) {
                isLess = runtime.toNumber(left) < runtime.toNumber(right);
            } else {
                std::string leftText = runtime.toString(left);
                std::string rightText = runtime.toString(right);
                if (options & kCaseInsensitive) {
                    for (char& character : leftText) character = char(std::tolower(u8(character)));
                    for (char& character : rightText) character = char(std::tolower(u8(character)));
                }

                isLess = toUtf16(leftText) < toUtf16(rightText);
            }

            return isLess;
        };

        std::stable_sort(items.begin(), items.end(), [&](const Value& left, const Value& right) {
            return (options & kDescending) ? less(right, left) : less(left, right);
        });

        for (i32 i = 0; i < length; i++) setArrayElement(runtime, object, i, items[i]);

        return Value(object);
    };

    runtime.defineMethod(proto, "sort", [sortImpl](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = self(runtime, thisVal);
        if (arg(args, 0).isObject()) return sortImpl(runtime, object, args[0], runtime.toInt32(arg(args, 1)), "");

        return sortImpl(runtime, object, Value(), args.empty() ? 0 : runtime.toInt32(args[0]), "");
    });

    runtime.defineMethod(proto, "sortOn", [sortImpl](Runtime& runtime, const Value& thisVal, Args args) -> Value {
        Object* object = self(runtime, thisVal);
        if (args.empty()) return Value();

        return sortImpl(runtime, object, Value(), runtime.toInt32(arg(args, 1)), runtime.toString(args[0]));
    });
}

}  // namespace LyN::FIRe::ActionScript
