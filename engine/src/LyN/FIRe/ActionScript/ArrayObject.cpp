#include "FIRe/ActionScript/ArrayObject.h"

#include <algorithm>
#include <string>

#include "FIRe/ActionScript/Conversions.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

ArrayObject::ArrayObject(Value proto) : Object(std::move(proto)) {
    define("length", Value(0), kDontEnum | kDontDelete);
}

i32 arrayIndex(const std::string& name) {
    if (name.empty() || name.size() > 10) return -1;
    if (name.size() > 1 && name[0] == '0') return -1;
    i64 v = 0;
    for (char c : name) {
        if (c < '0' || c > '9') return -1;
        v = v * 10 + (c - '0');
    }

    return v > 0x7FFFFFFF ? -1 : i32(v);
}

bool ArrayObject::setLocal(Runtime& rt, const std::string& name, const Value& value) {
    if (name == "length") {
        const i32 newLength = rt.toInt32(value);
        const Property* old = properties().find("length");
        if (old && old->value.isNumber()) {
            const i32 oldLength = ActionScript::toInt32(old->value.number());

            // deleted as `delete` does: a DontDelete element stays (Ruffle's set_length, MIT)
            for (i32 i = std::max(newLength, 0); i < oldLength; i++) {
                const Property* e = properties().find(std::to_string(i));
                if (e && !(e->attributes & kDontDelete)) properties().erase(std::to_string(i));
            }
        }

        return false;  // then stored
    }

    const i32 index = arrayIndex(name);
    if (index >= 0) {
        const Property* len = properties().find("length");
        const i32 length = len && len->value.isNumber() ? ActionScript::toInt32(len->value.number()) : 0;
        if (index >= length) properties().insert("length").value = Value(f64(index) + 1);
    }

    return false;
}

i32 arrayLength(Runtime& rt, Object* o) { return rt.toInt32(o->get(rt, "length")); }

void setArrayLength(Runtime& rt, Object* o, i32 length) { o->set(rt, "length", Value(length)); }

Value arrayElement(Runtime& rt, Object* o, i32 index) { return o->get(rt, std::to_string(index)); }

void setArrayElement(Runtime& rt, Object* o, i32 index, const Value& value) {
    o->set(rt, std::to_string(index), value);
}

void deleteArrayElement(Runtime& rt, Object* o, i32 index) { o->remove(rt, std::to_string(index)); }

}  // namespace LyN::FIRe::ActionScript
